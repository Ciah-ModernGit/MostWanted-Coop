#include "gameplay/PursuitCoordinator.h"
#include "core/ConfigurationManager.h"
#include "core/HookManager.h"
#include "core/Logger.h"
#include "game/GameAddresses.h"
#include "game/GameTypes.h"
#include "player/PlayerContext.h"
#include "render/CameraManager.h"
#include "ui/NativeUIManager.h"
#include "world/CareerManager.h"
#include "world/VehicleManager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Coop::Gameplay {

namespace {
    constexpr uint32_t kHandleIPerpetrator = 0x004037E0;
    constexpr uint32_t kHandleIPursuitAI   = 0x004038E0;
    constexpr uintptr_t kFnAITargetAcquire = 0x00423860;

    // IPursuit verified offsets
    constexpr int kPursuitOffBustTimer  = 0xDC;  // float (0..5.0s; >= 5.0 triggers BUSTED!)
    constexpr int kPursuitOffPerpBusted = 0xE8;  // uint8_t
    constexpr int kPursuitOffEvadeLevel = 0xFC;  // float (0..1)
    constexpr int kPursuitOffCoolLeft   = 0x100; // float
    constexpr int kPursuitOffCoolNeed   = 0x104; // float
    constexpr int kPursuitOffStatus     = 0x218; // int (0=chase, 1=backup, 2=cooldown, 3=busted, 4=evaded)

    PursuitPlayerHudState   g_hudState[2]{};
    CoopPursuitEpisodeState g_episodeState{};
    int      g_spawnForPlayer      = -1;
    int      g_teamBustCulprit     = -1;
    DWORD    g_teamBustBannerUntil = 0;
    DWORD    g_lastSyncTickMs      = 0;
    DWORD    g_lastRetargetMs      = 0;
    uint8_t* g_speechGuardStub     = nullptr;

    uintptr_t g_origUpdateRoadBlocks    = 0x00439EE0;
    uintptr_t g_origUpdateCopPriorities = 0x00426D50;
    uintptr_t g_origSpawnAhead          = 0x0041EED0;
    uintptr_t g_origSpawnBehind         = 0x00426850;
    uintptr_t g_origUpdateSupport       = 0x0043E770;
    void*     g_origGetBasePos          = nullptr;
    void*     g_origCoolDown1           = nullptr;
    void*     g_origCoolDown2           = nullptr;
    void*     g_origCoolDown3           = nullptr;
    void*     g_origRecordPursuitResult = nullptr;

    int PlayerIndexFromSimable(void* sim) {
        if (!sim) return -1;
        int n     = Game::MemAt<int>(Addr::kLocalPlayerCount);
        void** pl = Game::MemAt<void**>(Addr::kLocalPlayerListPtr);
        for (int i = 0; pl && i < n && i < 2; ++i) {
            if (!pl[i]) continue;
            void** vt = *reinterpret_cast<void***>(pl[i]);
            if (vt && vt[1] && reinterpret_cast<void*(__thiscall*)(void*)>(vt[1])(pl[i]) == sim) {
                return i;
            }
        }
        return -1;
    }

    void* GetPlayerSimable(int idx) {
        int n     = Game::MemAt<int>(Addr::kLocalPlayerCount);
        void** pl = Game::MemAt<void**>(Addr::kLocalPlayerListPtr);
        if (!pl || idx < 0 || idx >= n || !pl[idx]) return nullptr;
        void** vt = *reinterpret_cast<void***>(pl[idx]);
        return (vt && vt[1]) ? reinterpret_cast<void*(__thiscall*)(void*)>(vt[1])(pl[idx]) : nullptr;
    }

    const float* GetSimablePosition(void* sim) {
        if (!sim) return nullptr;
        void** vt = *reinterpret_cast<void***>(sim);
        if (!vt || !vt[0x54 / 4]) return nullptr;
        void* rb = reinterpret_cast<void*(__thiscall*)(void*)>(vt[0x54 / 4])(sim);
        if (!rb) return nullptr;
        void** rvt = *reinterpret_cast<void***>(rb);
        return (rvt && rvt[8]) ? reinterpret_cast<const float*(__thiscall*)(void*)>(rvt[8])(rb) : nullptr;
    }

    uint8_t* FindPursuitForPlayer(uint8_t* copMgr, int playerIdx) {
        if (!copMgr) return nullptr;
        void** head = Game::MemField<void**>(copMgr, 0xD4);
        if (!head) return nullptr;
        int guard = 0;
        for (void** node = static_cast<void**>(head[0]); node && node != head && guard < 16; node = static_cast<void**>(node[0]), ++guard) {
            auto* pur = static_cast<uint8_t*>(node[2]);
            if (!pur || Game::MemField<int>(pur, kPursuitOffStatus) == 4) continue;
            void** vt = *reinterpret_cast<void***>(pur);
            if (!vt || !vt[2]) continue;
            uint8_t* tgt = reinterpret_cast<uint8_t*(__thiscall*)(void*)>(vt[2])(pur);
            if (tgt && PlayerIndexFromSimable(Game::MemField<void*>(tgt, 0x1C)) == playerIdx) {
                return pur;
            }
        }
        return nullptr;
    }

    int PursuitTargetPlayer(uint8_t* pursuit) {
        if (!pursuit) return -1;
        void** vt = *reinterpret_cast<void***>(pursuit);
        if (!vt || !vt[2]) return -1;
        uint8_t* tgt = reinterpret_cast<uint8_t*(__thiscall*)(void*)>(vt[2])(pursuit);
        return tgt ? PlayerIndexFromSimable(Game::MemField<void*>(tgt, 0x1C)) : -1;
    }

    void StartPursuitOnPlayer(int playerIdx, int heatLevel) {
        void* mgr = Game::MemAt<void*>(Addr::kICopMgrPtr);
        int n     = Game::MemAt<int>(Addr::kLocalPlayerCount);
        void** pl = Game::MemAt<void**>(Addr::kLocalPlayerListPtr);
        if (!mgr || !pl || n < 2 || !pl[playerIdx]) return;

        if (heatLevel < 1) heatLevel = 1;
        if (heatLevel > 5) heatLevel = 5;

        // AICopManager::PursueAtHeatLevel (vtable[0x34/4]) starts a pursuit on LocalPlayer[0];
        // temporarily swap pl[0] <-> pl[1] to start an authentic pursuit on Player 2!
        void* saved0 = pl[0];
        if (playerIdx == 1) {
            pl[0] = pl[1];
            pl[1] = saved0;
        }
        void** vt = *reinterpret_cast<void***>(mgr);
        if (vt && vt[0x34 / 4]) {
            reinterpret_cast<void(__thiscall*)(void*, int)>(vt[0x34 / 4])(mgr, heatLevel);
        }
        if (playerIdx == 1) {
            pl[1] = pl[0];
            pl[0] = saved0;
        }
        Core::Logger::Info("PursuitCoordinator: started pursuit on Player %d at Heat %d.", playerIdx + 1, heatLevel);
    }

    float ReadVehicleHeat(void* iVehicle) {
        if (!iVehicle) return 1.0f;
        void* ucom = Game::MemField<void*>(iVehicle, 0x04);
        if (!ucom) return 1.0f;
        using FindFn = void*(__thiscall*)(void*, uint32_t);
        void* perp = reinterpret_cast<FindFn>(Addr::kFnUCOMFind)(ucom, kHandleIPerpetrator);
        if (!perp) return 1.0f;
        void** vt = *reinterpret_cast<void***>(perp);
        if (!vt || !vt[1]) return 1.0f;
        float h = reinterpret_cast<float(__thiscall*)(void*)>(vt[1])(perp);
        return h < 1.0f ? 1.0f : h;
    }

    void SetVehicleHeat(void* iVehicle, float heat) {
        if (!iVehicle || heat < 1.0f) return;
        void* ucom = Game::MemField<void*>(iVehicle, 0x04);
        if (!ucom) return;
        using FindFn = void*(__thiscall*)(void*, uint32_t);
        void* perp = reinterpret_cast<FindFn>(Addr::kFnUCOMFind)(ucom, kHandleIPerpetrator);
        if (!perp) return;
        void** vt = *reinterpret_cast<void***>(perp);
        if (vt && vt[2]) {
            reinterpret_cast<void(__thiscall*)(void*, float)>(vt[2])(perp, heat);
        }
    }

    void CoolDownP2CareerCarsSafely(uintptr_t perRecFn) {
        auto& stable = Player::PlayerContext::Get(1).CarStable();
        for (int i = 0; i < 200; ++i) {
            const auto* rec = stable.CarRecordAt(i);
            if (!rec || rec->careerHandle >= 25) continue;
            auto* cRec = stable.CareerRecordAt(rec->careerHandle);
            if (cRec && cRec->raw[0] != 0xFFu && perRecFn != 0) {
                reinterpret_cast<void(__thiscall*)(void*)>(perRecFn)(cRec);
            }
        }
    }

    void __cdecl Hook_CoolDownAllCars1(int playerIdx) {
        if (playerIdx < 0 || playerIdx >= 2) return;
        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        void* prof  = db ? Game::MemField<void*>(db, Game::FEDBOff::kUserProfile0 + playerIdx * 4) : nullptr;
        if (prof) {
            reinterpret_cast<void(__cdecl*)(int)>(g_origCoolDown1)(playerIdx);
        } else if (playerIdx == 1) {
            CoolDownP2CareerCarsSafely(Addr::kFnCareerRecCoolDown1);
        }
    }

    void __cdecl Hook_CoolDownAllCars2(int playerIdx) {
        if (playerIdx < 0 || playerIdx >= 2) return;
        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        void* prof  = db ? Game::MemField<void*>(db, Game::FEDBOff::kUserProfile0 + playerIdx * 4) : nullptr;
        if (prof) {
            reinterpret_cast<void(__cdecl*)(int)>(g_origCoolDown2)(playerIdx);
        } else if (playerIdx == 1) {
            CoolDownP2CareerCarsSafely(0);
        }
    }

    void __cdecl Hook_CoolDownAllCars3(int playerIdx) {
        if (playerIdx < 0 || playerIdx >= 2) return;
        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        void* prof  = db ? Game::MemField<void*>(db, Game::FEDBOff::kUserProfile0 + playerIdx * 4) : nullptr;
        if (prof) {
            reinterpret_cast<void(__cdecl*)(int)>(g_origCoolDown3)(playerIdx);
        } else if (playerIdx == 1) {
            CoolDownP2CareerCarsSafely(Addr::kFnCareerRecCoolDown3);
        }
    }

    void __fastcall Hook_RecordPursuitResult(void* copMgr, void*, void* pursuit) {
        const int pIdx = PursuitTargetPlayer(static_cast<uint8_t*>(pursuit));
        uint8_t* db    = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        const int status = pursuit ? Game::MemField<int>(pursuit, kPursuitOffStatus) : -1;
        const bool busted = pursuit && (Game::MemField<uint8_t>(pursuit, kPursuitOffPerpBusted) != 0 || status == 3);

        if (pIdx == 1) {
            void* prof1 = db ? Game::MemField<void*>(db, Game::FEDBOff::kUserProfile1) : nullptr;
            if (!prof1) {
                if (!busted) {
                    ++Player::PlayerContext::Get(1).Stats().pursuitsEvaded;
                    Core::Logger::Info("PursuitCoordinator: Player 2 evaded pursuit cleanly (safely bypassed NULL UserProfile[1]).");
                    if (g_hudState[0].inPursuit) {
                        UI::NativeUIManager::ShowBannerNotice("PLAYER 2 EVADED! FREE ROAM - WAIT FOR PLAYER 1", 3500);
                    } else {
                        UI::NativeUIManager::ShowBannerNotice("BOTH PLAYERS EVADED! GARAGES UNLOCKED", 3000);
                    }
                }
                return;
            }
        }

        reinterpret_cast<void(__thiscall*)(void*, void*)>(g_origRecordPursuitResult)(copMgr, pursuit);

        if (pIdx == 0 && Game::MemAt<int>(Addr::kSimUserMode) == 1 && !busted) {
            if (g_hudState[1].inPursuit) {
                UI::NativeUIManager::ShowBannerNotice("PLAYER 1 EVADED! FREE ROAM - WAIT FOR PLAYER 2", 3500);
            } else {
                UI::NativeUIManager::ShowBannerNotice("BOTH PLAYERS EVADED! GARAGES UNLOCKED", 3000);
            }
        }
    }

    // Speech::Manager::FlushSpeechForActor @ 0x00709DEA null-deref guard when cops despawn in split-screen!
    void InstallSpeechFlushNullGuard() {
        const uint8_t exp[12] = { 0x8B, 0x0D, 0x30, 0x22, 0x99, 0x00, 0x8B, 0x91, 0x88, 0x00, 0x00, 0x00 };
        const auto* site = reinterpret_cast<const uint8_t*>(0x00709DEA);
        if (std::memcmp(site, exp, sizeof(exp)) != 0) return;

        g_speechGuardStub = static_cast<uint8_t*>(VirtualAlloc(nullptr, 48, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!g_speechGuardStub) return;

        int k = 0;
        g_speechGuardStub[k++] = 0x8B; g_speechGuardStub[k++] = 0x0D; // mov ecx, [0x00992230]
        uint32_t speechMgrAddr = 0x00992230u;
        std::memcpy(g_speechGuardStub + k, &speechMgrAddr, 4); k += 4;
        g_speechGuardStub[k++] = 0x85; g_speechGuardStub[k++] = 0xC9; // test ecx, ecx
        g_speechGuardStub[k++] = 0x0F; g_speechGuardStub[k++] = 0x84; // jz 0x00709E08
        int32_t relEnd = static_cast<int32_t>(0x00709E08 - (reinterpret_cast<uintptr_t>(g_speechGuardStub) + k + 4));
        std::memcpy(g_speechGuardStub + k, &relEnd, 4); k += 4;
        g_speechGuardStub[k++] = 0x8B; g_speechGuardStub[k++] = 0x91; // mov edx, [ecx+0x88]
        uint32_t off88 = 0x88u;
        std::memcpy(g_speechGuardStub + k, &off88, 4); k += 4;
        g_speechGuardStub[k++] = 0xE9;                                // jmp 0x00709DF6
        int32_t relCont = static_cast<int32_t>(0x00709DF6 - (reinterpret_cast<uintptr_t>(g_speechGuardStub) + k + 4));
        std::memcpy(g_speechGuardStub + k, &relCont, 4); k += 4;

        uint8_t jmp[6] = { 0xE9, 0, 0, 0, 0, 0x90 };
        int32_t relStub = static_cast<int32_t>(reinterpret_cast<uintptr_t>(g_speechGuardStub) - (0x00709DEA + 5));
        std::memcpy(jmp + 1, &relStub, 4);
        Core::HookManager::PatchBytes("SpeechFlushNullGuard", 0x00709DEA, jmp, exp, 6);
    }

    // AISpawnManager::GetBasePosition @ 0x0040B0D0: use Player 2's camera (`View(2)`) when spawning cops for Player 2!
    void __fastcall Hook_AISpawnGetBasePosition(void* self, void*, float* outPos) {
        if (Game::MemAt<int>(Addr::kSimUserMode) == 1 && g_spawnForPlayer == 1) {
            uint8_t* v2 = Render::CameraManager::GetPlayerView(1);
            uint8_t* cam = v2 ? Game::MemField<uint8_t*>(v2, Game::EViewOff::kCamera) : nullptr;
            if (cam) {
                outPos[0] = -Game::MemField<float>(cam, 0x44);
                outPos[1] =  Game::MemField<float>(cam, 0x48);
                outPos[2] =  Game::MemField<float>(cam, 0x40);
                return;
            }
        }
        using OrigFn = void(__thiscall*)(void*, float*);
        reinterpret_cast<OrigFn>(g_origGetBasePos)(self, outPos);
    }

    bool __fastcall Hook_SpawnAheadOfTarget(void* mgrBase, void*, uint8_t* pursuit, float* pos, float* dir, float dist) {
        int prev = g_spawnForPlayer;
        if (Game::MemAt<int>(Addr::kSimUserMode) == 1) {
            int pIdx = PursuitTargetPlayer(pursuit);
            if (pIdx >= 0) g_spawnForPlayer = pIdx;
        }
        using OrigFn = bool(__thiscall*)(void*, void*, float*, float*, float);
        bool ok = reinterpret_cast<OrigFn>(g_origSpawnAhead)(mgrBase, pursuit, pos, dir, dist);
        g_spawnForPlayer = prev;
        return ok;
    }

    void __fastcall Hook_SpawnBehindTarget(void* mgrBase, void*, uint8_t* pursuit, void* vehicle) {
        int pIdx = (Game::MemAt<int>(Addr::kSimUserMode) == 1) ? PursuitTargetPlayer(pursuit) : -1;
        int n = Game::MemAt<int>(Addr::kLocalPlayerCount);
        void** pl = Game::MemAt<void**>(Addr::kLocalPlayerListPtr);
        bool swap = (pIdx == 1 && pl && n >= 2 && pl[1]);
        if (swap) { void* t = pl[0]; pl[0] = pl[1]; pl[1] = t; }
        reinterpret_cast<void(__thiscall*)(void*, void*, void*)>(g_origSpawnBehind)(mgrBase, pursuit, vehicle);
        if (swap) { void* t = pl[0]; pl[0] = pl[1]; pl[1] = t; }
    }

    void __fastcall Hook_UpdateSupportCops(void* mgrBase, void*, uint8_t* pursuit) {
        int prev = g_spawnForPlayer;
        if (Game::MemAt<int>(Addr::kSimUserMode) == 1) {
            g_spawnForPlayer = PursuitTargetPlayer(pursuit);
        }
        reinterpret_cast<void(__thiscall*)(void*, void*)>(g_origUpdateSupport)(mgrBase, pursuit);
        g_spawnForPlayer = prev;
    }

    // Prevent TrySpawnCop -> UpdateCopPriorities from despawning cops right in front of Player 2!
    void __fastcall Hook_UpdateCopPriorities(uint8_t* base, void*, int wantCount) {
        if (Game::MemAt<int>(Addr::kSimUserMode) != 1) {
            reinterpret_cast<void(__thiscall*)(void*, int)>(g_origUpdateCopPriorities)(base, wantCount);
            return;
        }
        // Only recycle cops that are > 140m from BOTH players and offscreen > 3.0s
        if (wantCount <= Game::MemField<int>(base, 0x8C)) return;
        uint8_t* mgr = base + 0x54;
        void** cops  = Game::MemField<void**>(mgr, 0x74);
        int nc       = Game::MemField<int>(mgr, 0x7C);
        const float* p0 = GetSimablePosition(GetPlayerSimable(0));
        const float* p1 = GetSimablePosition(GetPlayerSimable(1));

        void* bestCop = nullptr;
        float bestMinDistSq = 140.0f * 140.0f;
        for (int i = 0; cops && i < nc && i < 40; ++i) {
            void* v = cops[i];
            if (!v) continue;
            void** vt = *reinterpret_cast<void***>(v);
            if (!vt || !reinterpret_cast<bool(__thiscall*)(void*)>(vt[0x88 / 4])(v)) continue;
            float offscreenSec = reinterpret_cast<float(__thiscall*)(void*)>(vt[0x60 / 4])(v);
            if (offscreenSec < 3.0f) continue;

            void* sim = reinterpret_cast<void*(__thiscall*)(void*)>(vt[1])(v);
            const float* cp = GetSimablePosition(sim);
            if (!cp) continue;

            float minDistSq = 1e12f;
            const float* players[2] = { p0, p1 };
            for (const float* pp : players) {
                if (!pp) continue;
                float dx = cp[0] - pp[0], dy = cp[1] - pp[1], dz = cp[2] - pp[2];
                float d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < minDistSq) minDistSq = d2;
            }
            if (minDistSq > bestMinDistSq) {
                bestMinDistSq = minDistSq;
                bestCop = v;
            }
        }
        if (bestCop) {
            reinterpret_cast<void(__thiscall*)(void*, void*)>(0x00406450)(base, bestCop); // RemoveActiveCopVehicle
        }
    }

    // Roadblock handoff: when the front player clears a roadblock, hand it to the trailing partner so it stays!
    void __fastcall Hook_UpdateRoadBlocks(uint8_t* base, void*) {
        if (Game::MemAt<int>(Addr::kSimUserMode) == 1) {
            uint8_t* mgr = base + 0x54;
            uint8_t* pur[2] = { FindPursuitForPlayer(mgr, 0), FindPursuitForPlayer(mgr, 1) };
            void** head = Game::MemField<void**>(base, 0x134);
            int guard = 0;
            for (void** node = head ? static_cast<void**>(head[0]) : nullptr;
                 node && node != head && guard < 24;
                 node = static_cast<void**>(node[0]), ++guard) {
                void* rb = node[2];
                if (!rb) continue;
                void** rbVt = *reinterpret_cast<void***>(rb);
                if (!rbVt || reinterpret_cast<bool(__thiscall*)(void*)>(rbVt[0x24 / 4])(rb)) continue;

                const float* c = reinterpret_cast<const float*(__thiscall*)(void*)>(rbVt[0x38 / 4])(rb);
                const float* d = reinterpret_cast<const float*(__thiscall*)(void*)>(rbVt[0x3C / 4])(rb);
                auto* owner    = static_cast<uint8_t*>(reinterpret_cast<void*(__thiscall*)(void*)>(rbVt[0x1C / 4])(rb));
                int pIdx       = owner ? PursuitTargetPlayer(owner) : -1;
                if (c && d && pIdx >= 0 && pIdx <= 1) {
                    int other = 1 - pIdx;
                    const float* posOwner = GetSimablePosition(GetPlayerSimable(pIdx));
                    const float* posOther = GetSimablePosition(GetPlayerSimable(other));
                    if (posOwner && posOther && pur[other]) {
                        float vOwn[3] = { c[0] - posOwner[0], c[1] - posOwner[1], c[2] - posOwner[2] };
                        float vOth[3] = { c[0] - posOther[0], c[1] - posOther[1], c[2] - posOther[2] };
                        bool ownerPast = (vOwn[0] * d[0] + vOwn[1] * d[1] + vOwn[2] * d[2]) < 0.0f;
                        bool otherPast = (vOth[0] * d[0] + vOth[1] * d[1] + vOth[2] * d[2]) < 0.0f;
                        void** otherPurVt = *reinterpret_cast<void***>(pur[other]);
                        bool otherHasBlock = otherPurVt && reinterpret_cast<void*(__thiscall*)(void*)>(otherPurVt[0x3C / 4])(pur[other]) != nullptr;
                        if (ownerPast && !otherPast && !otherHasBlock) {
                            reinterpret_cast<void(__thiscall*)(void*, void*)>(otherPurVt[0x80 / 4])(pur[other], rb);
                            reinterpret_cast<void(__thiscall*)(void*, void*)>(rbVt[0x18 / 4])(rb, pur[other]);
                            if (Game::MemField<void*>(owner, 0x84) == rb) {
                                Game::MemField<void*>(owner, 0x84) = nullptr;
                            }
                            Core::Logger::Info("PursuitCoordinator: handed active roadblock from P%d to trailing P%d.", pIdx + 1, other + 1);
                        }
                    }
                }
            }
        }
        reinterpret_cast<void(__thiscall*)(void*)>(g_origUpdateRoadBlocks)(base);
    }

    // Dynamically retarget nearby cops so police swarm BOTH Player 1 and Player 2 without bias!
    void RetargetNearbyCopsFairly(uint8_t* copMgr, uint8_t* pur0, uint8_t* pur1) {
        void* sim0 = GetPlayerSimable(0);
        void* sim1 = GetPlayerSimable(1);
        const float* p0 = GetSimablePosition(sim0);
        const float* p1 = GetSimablePosition(sim1);
        if (!sim0 || !sim1 || !p0 || !p1) return;

        uint8_t** copList = Game::MemAt<uint8_t**>(Addr::kAICopListPtr);
        int copCount      = Game::MemAt<int>(Addr::kAICopListCount);
        if (!copList || copCount <= 1 || copCount > 32) return;

        int targetingCount[2] = { 0, 0 };
        for (int i = 0; i < copCount; ++i) {
            uint8_t* cop = copList[i];
            if (!cop) continue;
            void** vt = *reinterpret_cast<void***>(cop);
            if (!vt || !reinterpret_cast<bool(__thiscall*)(void*)>(vt[0x88 / 4])(cop)) continue;
            void* ai = reinterpret_cast<void*(__thiscall*)(void*)>(vt[0xAC / 4])(cop);
            if (!ai) continue;
            void** aiVt = *reinterpret_cast<void***>(ai);
            if (aiVt[0xA4 / 4] && reinterpret_cast<void*(__thiscall*)(void*)>(aiVt[0xA4 / 4])(ai) != nullptr) continue; // skip roadblock cops
            uint8_t* tgt = reinterpret_cast<uint8_t*(__thiscall*)(void*)>(aiVt[0x64 / 4])(ai);
            int who = tgt ? PlayerIndexFromSimable(Game::MemField<void*>(tgt, 0x1C)) : -1;
            if (who == 0 || who == 1) ++targetingCount[who];
        }

        for (int i = 0; i < copCount; ++i) {
            uint8_t* cop = copList[i];
            if (!cop) continue;
            void** vt = *reinterpret_cast<void***>(cop);
            if (!vt || !reinterpret_cast<bool(__thiscall*)(void*)>(vt[0x88 / 4])(cop)) continue;
            void* ai = reinterpret_cast<void*(__thiscall*)(void*)>(vt[0xAC / 4])(cop);
            if (!ai) continue;
            void** aiVt = *reinterpret_cast<void***>(ai);
            if (aiVt[0xA4 / 4] && reinterpret_cast<void*(__thiscall*)(void*)>(aiVt[0xA4 / 4])(ai) != nullptr) continue;

            uint8_t* tgt = reinterpret_cast<uint8_t*(__thiscall*)(void*)>(aiVt[0x64 / 4])(ai);
            int curWho = tgt ? PlayerIndexFromSimable(Game::MemField<void*>(tgt, 0x1C)) : -1;
            if (curWho != 0 && curWho != 1) continue;

            void* copSim = reinterpret_cast<void*(__thiscall*)(void*)>(vt[1])(cop);
            const float* cp = GetSimablePosition(copSim);
            if (!cp) continue;

            float d0 = std::sqrt((cp[0]-p0[0])*(cp[0]-p0[0]) + (cp[1]-p0[1])*(cp[1]-p0[1]) + (cp[2]-p0[2])*(cp[2]-p0[2]));
            float d1 = std::sqrt((cp[0]-p1[0])*(cp[0]-p1[0]) + (cp[1]-p1[1])*(cp[1]-p1[1]) + (cp[2]-p1[2])*(cp[2]-p1[2]));

            float distCur   = (curWho == 0) ? d0 : d1;
            float distOther = (curWho == 0) ? d1 : d0;
            if (PursuitCoordinator::ShouldRetargetCopToOtherPlayer(distCur, distOther, targetingCount[curWho])) {
                int nextWho = 1 - curWho;
                void* nextSim = (nextWho == 0) ? sim0 : sim1;
                reinterpret_cast<void(__thiscall*)(void*, void*)>(kFnAITargetAcquire)(tgt, nextSim);
                --targetingCount[curWho];
                ++targetingCount[nextWho];
            }
        }

        // Also prioritize whichever pursuit currently has fewer cops in AICopManager's pursuit list
        if (pur0 && pur1) {
            void** head = Game::MemField<void**>(copMgr, 0xD4);
            void** first = head ? static_cast<void**>(head[0]) : nullptr;
            if (first && first != head) {
                int c0 = reinterpret_cast<int(__thiscall*)(void*)>((*reinterpret_cast<void***>(pur0))[0x0C / 4])(pur0);
                int c1 = reinterpret_cast<int(__thiscall*)(void*)>((*reinterpret_cast<void***>(pur1))[0x0C / 4])(pur1);
                uint8_t* needMore = (c1 < c0) ? pur1 : ((c0 < c1) ? pur0 : nullptr);
                if (needMore && first[2] != needMore) {
                    int g = 0;
                    for (void** n = static_cast<void**>(first[0]); n && n != head && g < 12; n = static_cast<void**>(n[0]), ++g) {
                        if (n[2] == needMore) {
                            void* tmp = first[2];
                            first[2] = n[2];
                            n[2] = tmp;
                            break;
                        }
                    }
                }
            }
        }
    }
} // namespace

bool PursuitCoordinator::ShouldRetargetCopToOtherPlayer(
    float distToCurrentTarget,
    float distToOtherPlayer,
    int currentTargetCopCount) {
    // Keep at least 1 cop on the current player; switch if the cop is within 95m of the other player
    // and meaningfully closer to the other player!
    if (currentTargetCopCount <= 1) return false;
    if (distToOtherPlayer > 95.0f) return false;
    return (distToOtherPlayer * 1.45f) < distToCurrentTarget;
}

bool PursuitCoordinator::EvaluateSharedTeamBust(bool p1Busted, bool p2Busted, bool sharedTeamBustConfig) {
    if (sharedTeamBustConfig) {
        return p1Busted || p2Busted;
    }
    return p1Busted && p2Busted;
}

int PursuitCoordinator::EvaluatePartnerPursuitSync(
    CoopPursuitEpisodeState& state,
    bool inPursuit0, bool activeChase0, int cops0,
    bool inPursuit1, bool activeChase1, int cops1,
    uint32_t nowMs) {
    if (!inPursuit0 && !inPursuit1) {
        if (state.episodeActive) {
            if (state.bothClearSinceMs == 0) {
                state.bothClearSinceMs = nowMs == 0 ? 1u : nowMs;
            } else if (nowMs - state.bothClearSinceMs >= 2500u) {
                state = CoopPursuitEpisodeState{};
            }
        }
        state.prevInPursuit[0] = false;
        state.prevInPursuit[1] = false;
        return -1;
    }

    state.episodeActive    = true;
    state.bothClearSinceMs = 0;

    if (state.prevInPursuit[0] && !inPursuit0) {
        state.playerEvaded[0] = true;
    }
    if (state.prevInPursuit[1] && !inPursuit1) {
        state.playerEvaded[1] = true;
    }
    if (inPursuit0 && inPursuit1) {
        state.partnerSynced = true;
    }

    state.prevInPursuit[0] = inPursuit0;
    state.prevInPursuit[1] = inPursuit1;

    if (!state.partnerSynced) {
        if (inPursuit0 && activeChase0 && cops0 > 0 && !inPursuit1 && !state.playerEvaded[1]) {
            state.partnerSynced    = true;
            state.prevInPursuit[1] = true;
            return 1;
        }
        if (inPursuit1 && activeChase1 && cops1 > 0 && !inPursuit0 && !state.playerEvaded[0]) {
            state.partnerSynced    = true;
            state.prevInPursuit[0] = true;
            return 0;
        }
    }
    return -1;
}

void PursuitCoordinator::InstallLateHooks() {
    InstallSpeechFlushNullGuard();

    Core::HookManager::CreateDetour("Pursuit::CoolDownCars1",       Addr::kFnCoolDownAllCars1,    reinterpret_cast<void*>(&Hook_CoolDownAllCars1),    &g_origCoolDown1);
    Core::HookManager::CreateDetour("Pursuit::CoolDownCars2",       Addr::kFnCoolDownAllCars2,    reinterpret_cast<void*>(&Hook_CoolDownAllCars2),    &g_origCoolDown2);
    Core::HookManager::CreateDetour("Pursuit::CoolDownCars3",       Addr::kFnCoolDownAllCars3,    reinterpret_cast<void*>(&Hook_CoolDownAllCars3),    &g_origCoolDown3);
    Core::HookManager::CreateDetour("AICopManager::RecordPursuit",  Addr::kFnRecordPursuitResult, reinterpret_cast<void*>(&Hook_RecordPursuitResult), &g_origRecordPursuitResult);

    if (Core::ConfigurationManager::Get().enableCoopPursuits) {
        // Enable cop car engine/siren audio (0x004E643C: 74 08 -> 90 90) & SoundAI (0x007207E7: 74 4C -> 90 90)
        const uint8_t expCopSnd[2]  = { 0x74, 0x08 };
        const uint8_t expSoundAI[2] = { 0x74, 0x4C };
        const uint8_t nops[2]       = { 0x90, 0x90 };
        Core::HookManager::PatchBytes("SplitCopCarSounds", Addr::kPatchCopCarSoundJe, nops, expCopSnd, 2);
        Core::HookManager::PatchBytes("SplitSoundAI",      Addr::kPatchSoundAIJe,     nops, expSoundAI, 2);
    }

    Core::HookManager::CreateDetour(
        "AISpawnManager::GetBasePosition",
        0x0040B0D0,
        reinterpret_cast<void*>(&Hook_AISpawnGetBasePosition),
        &g_origGetBasePos);

    uintptr_t o;
    if ((o = Core::HookManager::HookCall("SpawnCopBehindTarget", 0x00426989, reinterpret_cast<void*>(&Hook_SpawnBehindTarget), 0x00426850))) {
        g_origSpawnBehind = o;
    }
    Core::HookManager::HookCall("SpawnAhead_Reinforce", 0x0042EB18, reinterpret_cast<void*>(&Hook_SpawnAheadOfTarget), 0x0041EED0);
    Core::HookManager::HookCall("SpawnAhead_Pursuit",   0x00431438, reinterpret_cast<void*>(&Hook_SpawnAheadOfTarget), 0x0041EED0);
    if ((o = Core::HookManager::HookCall("SpawnAhead_Rhinos", 0x0041F34F, reinterpret_cast<void*>(&Hook_SpawnAheadOfTarget), 0x0041EED0))) {
        g_origSpawnAhead = o;
    }
    if ((o = Core::HookManager::HookCall("UpdateSupportCops", 0x0043EB7F, reinterpret_cast<void*>(&Hook_UpdateSupportCops), 0x0043E770))) {
        g_origUpdateSupport = o;
    }
    if ((o = Core::HookManager::HookCall("UpdateCopPriorities", 0x0042E721, reinterpret_cast<void*>(&Hook_UpdateCopPriorities), 0x00426D50))) {
        g_origUpdateCopPriorities = o;
    }
    if ((o = Core::HookManager::HookCall("UpdateRoadBlocks", 0x0043EF4A, reinterpret_cast<void*>(&Hook_UpdateRoadBlocks), 0x00439EE0))) {
        g_origUpdateRoadBlocks = o;
    }

    Core::Logger::Info(
        "PursuitCoordinator hooks installed (SharedHeat=%d, SharedTeamBust=%d).",
        Core::ConfigurationManager::Get().sharedHeat ? 1 : 0,
        Core::ConfigurationManager::Get().sharedTeamBust ? 1 : 0);
}

void PursuitCoordinator::OnRaceOrSessionReset() {
    g_hudState[0]          = PursuitPlayerHudState{};
    g_hudState[1]          = PursuitPlayerHudState{};
    g_episodeState         = CoopPursuitEpisodeState{};
    g_teamBustCulprit      = -1;
    g_teamBustBannerUntil  = 0;
}

void PursuitCoordinator::OnFrameTick() {
    const auto& cfg = Core::ConfigurationManager::Get();
    if (!cfg.enabled || !cfg.enableCoopPursuits ||
        Game::MemAt<int>(Addr::kSimUserMode) != 1 ||
        Game::MemAt<int>(Addr::kGameFlowState) != static_cast<int>(Game::FlowState::InGame)) {
        g_hudState[0]  = PursuitPlayerHudState{};
        g_hudState[1]  = PursuitPlayerHudState{};
        g_episodeState = CoopPursuitEpisodeState{};
        return;
    }

    uint8_t* copMgr = Game::MemAt<uint8_t*>(Addr::kICopMgrPtr);
    if (!copMgr) return;

    Player::PlayerContext::RefreshEngineBindings();
    void* veh[2] = {
        Player::PlayerContext::Get(0).Runtime().vehicle,
        Player::PlayerContext::Get(1).Runtime().vehicle
    };

    uint8_t* pur[2] = {
        FindPursuitForPlayer(copMgr, 0),
        FindPursuitForPlayer(copMgr, 1)
    };

    DWORD now = GetTickCount();

    // 1. Update per-player HUD pursuit telemetry (Bust meter, Evade/Cooldown meter, Heat, Cop count)
    bool bustedNow[2] = { false, false };
    for (int i = 0; i < 2; ++i) {
        PursuitPlayerHudState& hs = g_hudState[i];
        uint8_t* p = pur[i];
        if (!p) {
            hs = PursuitPlayerHudState{};
            continue;
        }
        hs.inPursuit = true;
        int status   = Game::MemField<int>(p, kPursuitOffStatus);
        uint8_t perpBusted = Game::MemField<uint8_t>(p, kPursuitOffPerpBusted);
        float bustT  = Game::MemField<float>(p, kPursuitOffBustTimer);
        float evade  = Game::MemField<float>(p, kPursuitOffEvadeLevel);

        hs.inCooldown   = (status == 2);
        hs.isBusted     = (perpBusted != 0) || (status == 3) || (bustT >= 5.0f);
        bustedNow[i]    = hs.isBusted;
        hs.bustMeter01  = bustT <= 0.0f ? 0.0f : (bustT >= 5.0f ? 1.0f : bustT / 5.0f);
        hs.evadeMeter01 = evade <= 0.0f ? 0.0f : (evade >= 1.0f ? 1.0f : evade);
        hs.heatLevel    = static_cast<int>(ReadVehicleHeat(veh[i]) + 0.1f);
        void** pvt      = *reinterpret_cast<void***>(p);
        hs.copsChasing  = (pvt && pvt[0x0C / 4]) ? reinterpret_cast<int(__thiscall*)(void*)>(pvt[0x0C / 4])(p) : 0;
    }

    // 2. SHARED TEAM BUST: If EITHER Player 1 or Player 2 is busted, BOTH players get busted together!
    if (EvaluateSharedTeamBust(bustedNow[0], bustedNow[1], cfg.sharedTeamBust)) {
        if (g_teamBustCulprit < 0) {
            g_teamBustCulprit = bustedNow[1] && !bustedNow[0] ? 1 : 0;
            g_teamBustBannerUntil = now + 5500;
            ++Player::PlayerContext::Get(0).Stats().timesBusted;
            ++Player::PlayerContext::Get(1).Stats().timesBusted;

            char msg[128] = {};
            std::snprintf(
                msg, sizeof(msg),
                "TEAM BUSTED! PLAYER %d CAUGHT BY POLICE!",
                g_teamBustCulprit + 1);
            UI::NativeUIManager::ShowBannerNotice(msg, 5000);
            Core::Logger::Info("SHARED TEAM BUST triggered (Player %d was caught -> busting both players!).", g_teamBustCulprit + 1);
        }

        // If Player 2 got caught while Player 1's pursuit is still running, force Player 1's pursuit BustTimer
        // past 5.0s so NFSMW's native RPD Busted arrest sequence triggers cleanly for the whole session!
        if (bustedNow[1] && !bustedNow[0]) {
            if (!pur[0]) {
                StartPursuitOnPlayer(0, g_hudState[1].heatLevel > 0 ? g_hudState[1].heatLevel : 1);
                pur[0] = FindPursuitForPlayer(copMgr, 0);
            }
            if (pur[0]) {
                Game::MemField<float>(pur[0], kPursuitOffBustTimer) = 5.5f;
                g_hudState[0].bustMeter01 = 1.0f;
                g_hudState[0].isBusted    = true;
            }
        } else if (bustedNow[0] && !bustedNow[1] && pur[1]) {
            Game::MemField<float>(pur[1], kPursuitOffBustTimer) = 5.5f;
            g_hudState[1].bustMeter01 = 1.0f;
            g_hudState[1].isBusted    = true;
        }
        return;
    } else {
        g_teamBustCulprit = -1;
    }

    // 3. Every 300ms: Sync partner once when a fresh pursuit starts, without re-triggering escaped players
    //    and without forcing artificial reinforcements past NFSMW's native Heat-level caps & Cooldown rules.
    const int st0 = pur[0] ? Game::MemField<int>(pur[0], kPursuitOffStatus) : -1;
    const int st1 = pur[1] ? Game::MemField<int>(pur[1], kPursuitOffStatus) : -1;
    const bool activeChase0 = (pur[0] != nullptr) && (st0 == 0 || st0 == 1);
    const bool activeChase1 = (pur[1] != nullptr) && (st1 == 0 || st1 == 1);

    if (now - g_lastSyncTickMs >= 300) {
        g_lastSyncTickMs = now;

        // Keep AICopManager active cop cap at vanilla 8 so pursuits obey native Heat limits and remain escapable
        int& maxCopLimit = Game::MemField<int>(copMgr, 0x98 - 0x54);
        if (maxCopLimit == 16) {
            maxCopLimit = 8;
        }

        float h0 = ReadVehicleHeat(veh[0]);
        float h1 = ReadVehicleHeat(veh[1]);
        float maxHeat = h0 > h1 ? h0 : h1;
        int intHeat = static_cast<int>(maxHeat);
        if (intHeat < 1) intHeat = 1;

        const int syncTarget = EvaluatePartnerPursuitSync(
            g_episodeState,
            pur[0] != nullptr, activeChase0, g_hudState[0].copsChasing,
            pur[1] != nullptr, activeChase1, g_hudState[1].copsChasing,
            now);
        if (syncTarget == 1 && veh[1]) {
            StartPursuitOnPlayer(1, intHeat);
            pur[1] = FindPursuitForPlayer(copMgr, 1);
        } else if (syncTarget == 0 && veh[0]) {
            StartPursuitOnPlayer(0, intHeat);
            pur[0] = FindPursuitForPlayer(copMgr, 0);
        }

        if (cfg.sharedHeat && activeChase0 && activeChase1) {
            if (h0 + 0.05f < maxHeat) SetVehicleHeat(veh[0], maxHeat);
            if (h1 + 0.05f < maxHeat) SetVehicleHeat(veh[1], maxHeat);
        }
    }

    // 4. Every 450ms: Fairly retarget chasing cops ONLY while BOTH players are in active chase (never disrupt Cooldown!)
    if (pur[0] && pur[1] && activeChase0 && activeChase1 && now - g_lastRetargetMs >= 450) {
        g_lastRetargetMs = now;
        RetargetNearbyCopsFairly(copMgr, pur[0], pur[1]);
    }
}

const PursuitPlayerHudState& PursuitCoordinator::GetPlayerHudState(int playerIndex) {
    return g_hudState[playerIndex <= 0 ? 0 : 1];
}

bool PursuitCoordinator::IsTeamBustedBannerActive() {
    return g_teamBustBannerUntil != 0 && static_cast<int>(g_teamBustBannerUntil - GetTickCount()) > 0;
}

int PursuitCoordinator::WhoTriggeredTeamBust() {
    return g_teamBustCulprit;
}

} // namespace Coop::Gameplay
