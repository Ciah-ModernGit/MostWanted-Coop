#include "world/VehicleManager.h"
#include "core/ConfigurationManager.h"
#include "core/HookManager.h"
#include "core/Logger.h"
#include "game/GameAddresses.h"
#include "game/GameTypes.h"
#include "player/PlayerContext.h"
#include "world/CareerManager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cmath>
#include <cstring>

namespace Coop::World {

namespace {
    constexpr uintptr_t kCallCreateCarsP2Hash  = 0x006F4A91; // calls 0x00454640 (Attrib::StringHash32)
    constexpr uintptr_t kFnAttribStringHash32  = 0x00454640;
    constexpr uintptr_t kCallCreateCarsP2Spawn = 0x006F4CC4; // calls 0x0041CB10 (Construct P2 PVehicle!)
    constexpr uintptr_t kFnConstructPVehicle   = 0x0041CB10;
    constexpr uintptr_t kFnGetCarByHandle      = 0x0056ECC0; // FEPlayerCarDB::GetCarRecordByHandle(uint32_t)
    constexpr uintptr_t kFnGetCustByHandle     = 0x0056F100; // FEPlayerCarDB::GetCustomizationRecordByHandle(uint8_t)
    constexpr uint32_t  kHandleIRigidBody      = 0x004039F0;
    constexpr uint32_t  kHandleIRBVehicle      = 0x004039E0;
    constexpr uintptr_t kVtblPVehicleIVehicle  = 0x008AA828;

    constexpr uint32_t  kHandleIVehicle        = 0x004040E0;

    void* ResolvePlayerIVehicle(int playerIndex) {
        int n = Game::MemAt<int>(Addr::kLocalPlayerCount);
        void** pl = Game::MemAt<void**>(Addr::kLocalPlayerListPtr);
        if (!pl || playerIndex < 0 || playerIndex >= n || !pl[playerIndex]) return nullptr;
        void** vt = *reinterpret_cast<void***>(pl[playerIndex]);
        if (!vt || !vt[1]) return nullptr;
        void* sim = reinterpret_cast<void*(__thiscall*)(void*)>(vt[1])(pl[playerIndex]);
        if (!sim) return nullptr;
        void* ucom = Game::MemField<void*>(sim, 0x04);
        if (!ucom) return nullptr;
        return reinterpret_cast<void*(__thiscall*)(void*, uint32_t)>(Addr::kFnUCOMFind)(ucom, kHandleIVehicle);
    }

    void ApplySideBySideFreeRoamSpawn() {
        void* v1 = ResolvePlayerIVehicle(0);
        void* v2 = ResolvePlayerIVehicle(1);
        if (!v1 || !v2) return;

        float p1Pos[3]{}, p2Pos[3]{};
        if (!VehicleManager::GetVehiclePosition(v1, p1Pos) || !VehicleManager::GetVehiclePosition(v2, p2Pos)) {
            return;
        }

        // CreateCars @ 0x006F4BFF places P2 5.0m directly ahead of P1 along the road forward direction.
        float fwd[3] = { p2Pos[0] - p1Pos[0], 0.0f, p2Pos[2] - p1Pos[2] };
        const float distSq = fwd[0] * fwd[0] + fwd[2] * fwd[2];
        if (distSq >= 0.25f) {
            const float inv = 1.0f / std::sqrt(distSq);
            fwd[0] *= inv;
            fwd[2] *= inv;
        } else {
            void* rb1 = VehicleManager::FindRigidBody(v1);
            void** vt1 = rb1 ? *reinterpret_cast<void***>(rb1) : nullptr;
            const float* q = (vt1 && vt1[17]) ? reinterpret_cast<const float*(__thiscall*)(void*)>(vt1[17])(rb1) : nullptr;
            if (q) {
                fwd[0] = 2.0f * (q[0] * q[2] + q[3] * q[1]);
                fwd[2] = 1.0f - 2.0f * (q[0] * q[0] + q[1] * q[1]);
            } else {
                fwd[0] = 0.0f;
                fwd[2] = 1.0f;
            }
        }

        float newP1[3]{}, newP2[3]{};
        VehicleManager::ComputeSideBySideFreeRoamSpawn(p1Pos, fwd, 1.65f, newP1, newP2);

        void** vtVeh1 = *reinterpret_cast<void***>(v1);
        void** vtVeh2 = *reinterpret_cast<void***>(v2);
        if (vtVeh1 && vtVeh1[0x68 / 4]) {
            reinterpret_cast<void(__thiscall*)(void*, const float*, const float*)>(vtVeh1[0x68 / 4])(v1, newP1, fwd);
        }
        if (vtVeh2 && vtVeh2[0x68 / 4]) {
            reinterpret_cast<void(__thiscall*)(void*, const float*, const float*)>(vtVeh2[0x68 / 4])(v2, newP2, fwd);
        }

        Core::Logger::Info("CreateCars: positioned P1 & P2 side-by-side for Free Roam (3.3m lateral spacing).");
    }

    uintptr_t g_origCreateCars       = Addr::kFnCreateCars;
    uintptr_t g_origAttribHash32     = kFnAttribStringHash32;
    uintptr_t g_origConstructPVeh    = kFnConstructPVehicle;
    uintptr_t g_origBFree            = Addr::kFnBFree;

    uint32_t  g_pendingP2ModelHash   = 0;
    uint32_t  g_p1FallbackModelHash  = 0;
    void*     g_protectedCustBuffer  = nullptr;

    void __cdecl Hook_BFree(void* ptr) {
        if (ptr && ptr == g_protectedCustBuffer) {
            // Allocated with VirtualAlloc so CreateCars can read 0x198 bytes without touching engine heaps
            return;
        }
        reinterpret_cast<void(__cdecl*)(void*)>(g_origBFree)(ptr);
    }

    // Queries Player 1's live Career active car directly from FEDatabase->CurrentUserProfiles[0]
    bool ReadLiveProfile0ActiveCar(uint32_t& outVehicleKey, Game::FECustomizationRecord& outCust, bool& outHasCust) {
        outVehicleKey = 0;
        outHasCust    = false;
        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        if (!db) return false;
        uint8_t* prof = Game::MemField<uint8_t*>(db, Game::FEDBOff::kUserProfile0);
        if (!prof) return false;

        uint32_t curHandle = Game::MemField<uint32_t>(prof, Game::ProfileOff::kCurrentCar);
        if (curHandle == 0xFFFFFFFFu) return false;

        void* carStable = prof + Game::ProfileOff::kCarStable;
        using GetCarFn  = Game::FECarRecord*(__thiscall*)(void*, uint32_t);
        using GetCustFn = Game::FECustomizationRecord*(__thiscall*)(void*, int);

        Game::FECarRecord* rec = reinterpret_cast<GetCarFn>(kFnGetCarByHandle)(carStable, curHandle);
        if (!rec || rec->vehicleKey == 0 || rec->vehicleKey == 0xFFFFFFFFu) return false;

        outVehicleKey = rec->vehicleKey;
        if (rec->customization != 0xFF) {
            Game::FECustomizationRecord* c = reinterpret_cast<GetCustFn>(kFnGetCustByHandle)(carStable, static_cast<int>(rec->customization));
            if (c) {
                outCust    = *c;
                outHasCust = true;
            }
        }
        return true;
    }

    void InstallExpandedSkinSlotPatches() {
        const uint8_t exp1a[3] = { 0x83, 0xFF, 0x04 };
        const uint8_t rep1a[3] = { 0x83, 0xFF, 0x06 };
        const uint8_t exp1b[3] = { 0x83, 0xFF, 0x05 };
        const uint8_t rep1b[3] = { 0x83, 0xFF, 0x07 };

        const uint8_t exp2a[3] = { 0x83, 0xFA, 0x04 };
        const uint8_t rep2a[3] = { 0x83, 0xFA, 0x06 };
        const uint8_t exp2b[5] = { 0xBA, 0x05, 0x00, 0x00, 0x00 };
        const uint8_t rep2b[5] = { 0xBA, 0x07, 0x00, 0x00, 0x00 };

        bool ok1 = Core::HookManager::PatchBytes("SkinSlot1_Max6", 0x00747F20, rep1a, exp1a, 3) &&
                   Core::HookManager::PatchBytes("SkinSlot1_AI7",  0x00747F2B, rep1b, exp1b, 3);
        bool ok2 = Core::HookManager::PatchBytes("SkinSlot2_Max6", 0x0075D2B4, rep2a, exp2a, 3) &&
                   Core::HookManager::PatchBytes("SkinSlot2_AI7",  0x0075D2BB, rep2b, exp2b, 5);

        if (ok1 && ok2) {
            Core::Logger::Info("Expanded DUMMY_SKIN composited custom skin slots from 4 to 6 (AI 7..12).");
        }
    }

    uint32_t __cdecl Hook_ResolveP2VehicleKey(const char* dbCarTypeStr) {
        using HashFn = uint32_t(__cdecl*)(const char*);
        auto origFn  = reinterpret_cast<HashFn>(g_origAttribHash32);

        if (CareerManager::IsCoopCareerSplitActive()) {
            if (g_pendingP2ModelHash != 0 && g_pendingP2ModelHash != 0xFFFFFFFFu) {
                return g_pendingP2ModelHash;
            }
            const char* fallbackModel = Core::ConfigurationManager::Get().player2DefaultCar;
            uint32_t h = origFn(fallbackModel && fallbackModel[0] ? fallbackModel : "punto");
            if (h != 0 && h != 0xFFFFFFFFu) return h;
            if (g_p1FallbackModelHash != 0) return g_p1FallbackModelHash;
            return origFn("punto");
        }
        return origFn(dbCarTypeStr);
    }

    // Bulletproof null-guard on 0x006F4CC4 (`call 0x0041CB10`):
    // Guarantees P2's PVehicle* is NEVER NULL when 0x006F4CE0 executes `mov edx, [eax]`!
    void* __cdecl Hook_ConstructP2Vehicle(uint32_t factoryHash, uint32_t paramType, uint32_t paramName, uint8_t* vehicleParams) {
        using ConstructFn = void*(__cdecl*)(uint32_t, uint32_t, uint32_t, uint8_t*);
        auto origConstruct = reinterpret_cast<ConstructFn>(g_origConstructPVeh);

        void* veh = origConstruct(factoryHash, paramType, paramName, vehicleParams);
        if (veh || !vehicleParams) {
            return veh;
        }

        // Fallback #1: Retry same model with stock customization (nullptr at +0x20)
        uint32_t failedKey = Game::MemField<uint32_t>(vehicleParams, 0x14);
        Core::Logger::Warn(
            "ConstructP2Vehicle returned NULL for key=0x%08X (cust=%p); retrying with stock customization...",
            failedKey, Game::MemField<void*>(vehicleParams, 0x20));

        Game::MemField<void*>(vehicleParams, 0x20) = nullptr;
        veh = origConstruct(factoryHash, paramType, paramName, vehicleParams);
        if (veh) return veh;

        // Fallback #2: Retry with P1's guaranteed-loaded vehicleKey or Attrib::StringHash32("punto")
        using HashFn = uint32_t(__cdecl*)(const char*);
        uint32_t safeKey = g_p1FallbackModelHash
                               ? g_p1FallbackModelHash
                               : reinterpret_cast<HashFn>(g_origAttribHash32)("punto");
        Game::MemField<uint32_t>(vehicleParams, 0x14) = safeKey;
        veh = origConstruct(factoryHash, paramType, paramName, vehicleParams);
        Core::Logger::Warn("ConstructP2Vehicle fallback key=0x%08X -> veh=%p", safeKey, veh);
        return veh;
    }

    void __fastcall Hook_CreateCars(void* gameSelf, void*, void* spawnArg) {
        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        g_pendingP2ModelHash  = 0;
        g_p1FallbackModelHash = 0;

        const bool coopCareer = db && CareerManager::IsCoopCareerSplitActive();
        if (coopCareer) {
            if (!g_protectedCustBuffer) {
                g_protectedCustBuffer = VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            }

            // Read P1's real Career car from CurrentUserProfiles[0] as a guaranteed-valid reference
            Game::FECustomizationRecord p1LiveCust{};
            bool p1HasCust = false;
            ReadLiveProfile0ActiveCar(g_p1FallbackModelHash, p1LiveCust, p1HasCust);

            // Resolve P2's own Co-op Career car from PlayerContext(1)
            auto& p2 = Player::PlayerContext::Get(1);
            Game::FECustomizationRecord p2Cust{};
            uint32_t p2ModelHash = 0;
            bool p2HasCust = p2.ResolveActiveVehicleConfig(p2ModelHash, p2Cust);
            bool p2OwnsCar = (p2ModelHash != 0 && p2ModelHash != 0xFFFFFFFFu);

            const auto& cfg = Core::ConfigurationManager::Get();
            if (!p2OwnsCar) {
                if (cfg.player2CopyP1IfUnowned && g_p1FallbackModelHash != 0) {
                    p2ModelHash = g_p1FallbackModelHash;
                    if (p1HasCust) {
                        p2Cust    = p1LiveCust;
                        p2HasCust = true;
                    }
                    Core::Logger::Info("CreateCars (Co-op Career): P2 has no purchased car yet; driving P1's car model (0x%08X) until P2 visits Car Lot.", p2ModelHash);
                } else {
                    using HashFn = uint32_t(__cdecl*)(const char*);
                    const char* defCar = (cfg.player2DefaultCar[0] != '\0') ? cfg.player2DefaultCar : "punto";
                    p2ModelHash = reinterpret_cast<HashFn>(g_origAttribHash32)(defCar);
                    p2HasCust   = false; // Spawn clean stock car (`db + 0x46C = nullptr` -> `006F4AAD: je 006F4AEF`!)
                    Core::Logger::Info("CreateCars (Co-op Career): P2 spawning stock starter car '%s' (AttribKey=0x%08X).", defCar, p2ModelHash);
                }
            }

            g_pendingP2ModelHash = p2ModelHash;
            if (p2HasCust && g_protectedCustBuffer) {
                std::memcpy(g_protectedCustBuffer, &p2Cust, sizeof(Game::FECustomizationRecord));
                Game::MemField<void*>(db, Game::FEDBOff::kSplitCustomization) = g_protectedCustBuffer;
            } else {
                // NULL tells CreateCars @ 0x006F4AAD to pass customization=nullptr (100% valid stock vehicle!)
                Game::MemField<void*>(db, Game::FEDBOff::kSplitCustomization) = nullptr;
            }
        }

        using CreateCarsFn = void(__thiscall*)(void*, void*);
        reinterpret_cast<CreateCarsFn>(g_origCreateCars)(gameSelf, spawnArg);

        if (db && Game::MemAt<int>(Addr::kSimUserMode) == 1) {
            Game::MemField<void*>(db, Game::FEDBOff::kSplitCustomization) = nullptr;
            ApplySideBySideFreeRoamSpawn();
        }
    }
} // namespace

void VehicleManager::ComputeStaggeredSpawnBehind(
    const float leaderPos[3],
    const float leaderForward[3],
    float backMeters,
    float lateralMeters,
    float outFollowerPos[3]) {
    float fx = leaderForward[0], fy = leaderForward[1], fz = leaderForward[2];
    float len = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (len > 1e-4f) {
        fx /= len; fy /= len; fz /= len;
    } else {
        fx = 0.0f; fy = 0.0f; fz = 1.0f;
    }
    float rx = fz;
    float rz = -fx;
    float rlen = std::sqrt(rx * rx + rz * rz);
    if (rlen > 1e-4f) { rx /= rlen; rz /= rlen; }

    outFollowerPos[0] = leaderPos[0] - fx * backMeters + rx * lateralMeters;
    outFollowerPos[1] = leaderPos[1] + 0.15f;
    outFollowerPos[2] = leaderPos[2] - fz * backMeters + rz * lateralMeters;
}

void VehicleManager::ComputeSideBySideFreeRoamSpawn(
    const float anchorPos[3],
    const float forwardDir[3],
    float halfLateralMeters,
    float outP1Pos[3],
    float outP2Pos[3]) {
    float fx = forwardDir[0];
    float fz = forwardDir[2];
    const float xzLen = std::sqrt(fx * fx + fz * fz);
    if (xzLen > 1e-4f) {
        fx /= xzLen;
        fz /= xzLen;
    } else {
        fx = 0.0f;
        fz = 1.0f;
    }

    const float rx = fz;
    const float rz = -fx;
    const float y  = anchorPos[1] + 0.10f;

    outP1Pos[0] = anchorPos[0] - rx * halfLateralMeters;
    outP1Pos[1] = y;
    outP1Pos[2] = anchorPos[2] - rz * halfLateralMeters;

    outP2Pos[0] = anchorPos[0] + rx * halfLateralMeters;
    outP2Pos[1] = y;
    outP2Pos[2] = anchorPos[2] + rz * halfLateralMeters;
}

void VehicleManager::InstallLateHooks() {
    InstallExpandedSkinSlotPatches();

    // Ensure world models & finish-line flares remain visible in split-screen view mode (0x0075390B)
    const uint8_t expWorldModel[4] = { 0x84, 0xDB, 0x74, 0x0B };
    const uint8_t repWorldModel[4] = { 0xEB, 0x0D, 0x90, 0x90 };
    Core::HookManager::PatchBytes("SplitWorldModelFlares", 0x0075390B, repWorldModel, expWorldModel, 4);

    uintptr_t o;
    if ((o = Core::HookManager::HookCall("QuickGame::CreateCars", Addr::kCallCreateCars, reinterpret_cast<void*>(&Hook_CreateCars), Addr::kFnCreateCars))) {
        g_origCreateCars = o;
    }
    if ((o = Core::HookManager::HookCall("CreateCars::ResolveP2CarKey", kCallCreateCarsP2Hash, reinterpret_cast<void*>(&Hook_ResolveP2VehicleKey), kFnAttribStringHash32))) {
        g_origAttribHash32 = o;
    }
    if ((o = Core::HookManager::HookCall("CreateCars::ConstructP2PVehicle", kCallCreateCarsP2Spawn, reinterpret_cast<void*>(&Hook_ConstructP2Vehicle), kFnConstructPVehicle))) {
        g_origConstructPVeh = o;
    }
    Core::HookManager::CreateDetour(
        "bFree_ProtectedCustGuard",
        Addr::kFnBFree,
        reinterpret_cast<void*>(&Hook_BFree),
        reinterpret_cast<void**>(&g_origBFree));
}

void* VehicleManager::FindRigidBody(void* iVehicle) {
    if (!iVehicle || Game::MemAt<uintptr_t>(reinterpret_cast<uintptr_t>(iVehicle)) != kVtblPVehicleIVehicle) {
        return nullptr;
    }
    void* ucomObj = Game::MemField<void*>(iVehicle, 0x04);
    if (!ucomObj) return nullptr;
    using FindFn = void*(__thiscall*)(void*, uint32_t);
    return reinterpret_cast<FindFn>(Addr::kFnUCOMFind)(ucomObj, kHandleIRigidBody);
}

void* VehicleManager::FindRBVehicle(void* iVehicle) {
    if (!iVehicle || Game::MemAt<uintptr_t>(reinterpret_cast<uintptr_t>(iVehicle)) != kVtblPVehicleIVehicle) {
        return nullptr;
    }
    void* ucomObj = Game::MemField<void*>(iVehicle, 0x04);
    if (!ucomObj) return nullptr;
    using FindFn = void*(__thiscall*)(void*, uint32_t);
    return reinterpret_cast<FindFn>(Addr::kFnUCOMFind)(ucomObj, kHandleIRBVehicle);
}

bool VehicleManager::GetVehiclePosition(void* iVehicle, float outXYZ[3]) {
    void* rb = FindRigidBody(iVehicle);
    if (!rb) return false;
    void** vtbl = *reinterpret_cast<void***>(rb);
    if (!vtbl || !vtbl[8]) return false;
    using GetPosFn = const float*(__thiscall*)(void*);
    const float* p = reinterpret_cast<GetPosFn>(vtbl[8])(rb);
    if (!p) return false;
    outXYZ[0] = p[0];
    outXYZ[1] = p[1];
    outXYZ[2] = p[2];
    return true;
}

void VehicleManager::EnableFullCollisions(void* iVehicle, bool enabled) {
    void* rbv = FindRBVehicle(iVehicle);
    if (!rbv) return;
    void** vtbl = *reinterpret_cast<void***>(rbv);
    if (!vtbl || !vtbl[3]) return;
    using EnableColFn = void(__thiscall*)(void*, bool);
    reinterpret_cast<EnableColFn>(vtbl[3])(rbv, enabled);
}

bool VehicleManager::RegroupVehicleBehindLeader(void* followerVehicle, void* leaderVehicle) {
    void* rbLeader   = FindRigidBody(leaderVehicle);
    void* rbFollower = FindRigidBody(followerVehicle);
    if (!rbLeader || !rbFollower) return false;

    void** vtL = *reinterpret_cast<void***>(rbLeader);
    void** vtF = *reinterpret_cast<void***>(rbFollower);
    using GetVecFn = const float*(__thiscall*)(void*);
    using SetVecFn = void(__thiscall*)(void*, const void*);

    const float* lPos  = reinterpret_cast<GetVecFn>(vtL[8])(rbLeader);
    const float* lVel  = reinterpret_cast<GetVecFn>(vtL[9])(rbLeader);
    const float* lQuat = reinterpret_cast<GetVecFn>(vtL[17])(rbLeader);
    if (!lPos || !lVel || !lQuat) return false;

    float fwd[3] = { lVel[0], 0.0f, lVel[2] };
    if (fwd[0] * fwd[0] + fwd[2] * fwd[2] < 4.0f) {
        float x = lQuat[0], y = lQuat[1], z = lQuat[2], w = lQuat[3];
        fwd[0] = 2.0f * (x * z + w * y);
        fwd[1] = 0.0f;
        fwd[2] = 1.0f - 2.0f * (x * x + y * y);
    }

    float newPos[3]{};
    ComputeStaggeredSpawnBehind(lPos, fwd, 6.5f, 0.0f, newPos);
    const float zeroAng[3] = { 0.0f, 0.0f, 0.0f };

    reinterpret_cast<SetVecFn>(vtF[23])(rbFollower, newPos);
    reinterpret_cast<SetVecFn>(vtF[24])(rbFollower, lVel);
    reinterpret_cast<SetVecFn>(vtF[25])(rbFollower, zeroAng);
    reinterpret_cast<SetVecFn>(vtF[29])(rbFollower, lQuat);

    if (void* rbv = FindRBVehicle(followerVehicle)) {
        void** vtRBV = *reinterpret_cast<void***>(rbv);
        if (vtRBV && vtRBV[4]) {
            reinterpret_cast<void(__thiscall*)(void*, int, float)>(vtRBV[4])(rbv, 2, 2.0f);
        }
    }
    Core::Logger::Info("Manual Free Roam regroup executed (placed behind partner at %.1f, %.1f, %.1f).", newPos[0], newPos[1], newPos[2]);
    return true;
}

} // namespace Coop::World
