#include "gameplay/RaceCoordinator.h"
#include "core/ConfigurationManager.h"
#include "core/HookManager.h"
#include "core/Logger.h"
#include "game/GameAddresses.h"
#include "game/GameTypes.h"
#include "garage/GarageManager.h"
#include "player/PlayerContext.h"
#include "save/SaveManager.h"
#include "ui/NativeUIManager.h"
#include "world/CareerManager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Coop::Gameplay {

namespace {
    // Verified speed.exe v1.3 Race / GRaceParameters / GRaceStatus addresses
    constexpr uintptr_t kCallGetNumOpponents    = 0x0061DCB7; // calls 0x005FACD0
    constexpr uintptr_t kFnGetNumOpponents      = 0x005FACD0;
    constexpr uintptr_t kCallGetOpponentChar    = 0x0061DCC8; // calls 0x005FD2D0
    constexpr uintptr_t kFnGetOpponentChar      = 0x005FD2D0;
    constexpr uintptr_t kFnIsBossRace           = 0x005FBD90; // bool __thiscall(GRaceParameters*)
    constexpr uintptr_t kFnGetRaceType          = 0x005FAA20; // int __thiscall(GRaceParameters*) (0x0057A920 + 5 + 0x800FA = 0x005FAA1F? wait: use 0x0061DC97 target!)
    constexpr uintptr_t kFnGetStartPos          = 0x005FAD10; // void __thiscall(GRaceParameters*, float* out3)
    constexpr uintptr_t kFnGetStartDir          = 0x005FAE00; // void __thiscall(GRaceParameters*, float* out3)
    constexpr uintptr_t kCallSplitWarp          = 0x00611613; // calls 0x0060D820
    constexpr uintptr_t kFnSplitWarp            = 0x0060D820;
    constexpr uintptr_t kPatchWinnerProfileSlot = 0x00611B21; // 8B 10 8B C8 FF 52 1C (7 bytes)
    constexpr uintptr_t kCallGetCareerWinCash   = 0x00611BA5; // calls 0x005FB920
    constexpr uintptr_t kFnGetCareerWinCash     = 0x005FB920;
    constexpr uintptr_t kCallKnockOut           = 0x0061146A; // calls 0x00600210
    constexpr uintptr_t kFnKnockOut             = 0x00600210;

    constexpr uintptr_t kFnGetRacerCount        = 0x005DBEF0; // int __thiscall(GRaceStatus*) -> mov eax, [ecx+0x1958]; ret
    constexpr uintptr_t kFnGetRacerInfo         = 0x005DBED0; // uint8_t* __thiscall(GRaceStatus*, int idx) -> imul 0x194 + 0x18
    constexpr uintptr_t kFnSetSavedStartPos     = 0x005DC750; // void __thiscall(GRacerInfo*, const float* pos, const float* dir)
    constexpr uintptr_t kFnHandOverToPostFinish = 0x005E9240; // void __thiscall(GRacerInfo*)
    constexpr uintptr_t kFnVaultHashLower       = 0x004549B0; // uint32_t __cdecl(const char*)
    constexpr uintptr_t kFnMakeOpponentRecord   = 0x005E1880; // void* __cdecl(uint32_t hash)
    constexpr uint32_t  kHandleIVehicle         = 0x004040E0;

    int       g_lastOrigOpponents      = 0;
    int       g_lastWinningHumanIndex  = -1;
    uintptr_t g_origGetNumOpponents    = kFnGetNumOpponents;
    uintptr_t g_origGetOpponentChar    = kFnGetOpponentChar;
    uintptr_t g_origSplitWarp          = kFnSplitWarp;
    uintptr_t g_origGetCareerWinCash   = kFnGetCareerWinCash;
    uintptr_t g_origKnockOut           = kFnKnockOut;

    int GetPlayerIndexForSimable(void* sim) {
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

    int __cdecl Hook_InitRacersGetUserMode() {
        int raw = Game::MemAt<int>(Addr::kSimUserMode);
        bool allowQR = Core::ConfigurationManager::Get().maxAIRacers > 0;
        return World::CareerManager::EvaluateCareerAwareUserMode(
            World::CareerManager::CurrentSessionMode(), raw, allowQR);
    }

    int __fastcall Hook_GetNumOpponents(void* raceParams, void*) {
        using OrigFn = int(__thiscall*)(void*);
        int orig = reinterpret_cast<OrigFn>(g_origGetNumOpponents)(raceParams);
        g_lastOrigOpponents = orig;

        const bool isSplit = (Game::MemAt<int>(Addr::kSimUserMode) == 1);
        if (!isSplit) return orig;

        uint8_t* rs = Game::MemAt<uint8_t*>(Addr::kGRaceStatusPtr);
        const bool isCareer = rs && (Game::MemField<int>(rs, 0x1964) == 2);
        const bool isBoss   = raceParams && reinterpret_cast<bool(__thiscall*)(void*)>(kFnIsBossRace)(raceParams);

        const auto& cfg = Core::ConfigurationManager::Get();
        int ret = RaceCoordinator::ComputeInitRacersNumOpponentsReturn(
            orig, isSplit, isCareer, isBoss, cfg.maxAIRacers, cfg.bossExtraHelperAI);

        Core::Logger::Info(
            "RaceCoordinator::InitRacers: Career=%d Boss=%d origOpponents=%d -> AI_to_spawn=%d (+ 2 Human Co-op Players).",
            isCareer ? 1 : 0, isBoss ? 1 : 0, orig, ret - 1);
        return ret;
    }

    const void* __fastcall Hook_GetOpponentChar(void* raceParams, void*, int index) {
        using OrigFn = const void*(__thiscall*)(void*, int);
        if (index < g_lastOrigOpponents) {
            const void* rec = reinterpret_cast<OrigFn>(g_origGetOpponentChar)(raceParams, index);
            if (rec) return rec;
        }
        // Fallback AI character preset ("character_smart") for Quick Race AI or optional Boss helper AI
        uint32_t hash = reinterpret_cast<uint32_t(__cdecl*)(const char*)>(kFnVaultHashLower)("character_smart");
        return reinterpret_cast<const void*(__cdecl*)(uint32_t)>(kFnMakeOpponentRecord)(hash);
    }

    // Arranges all racers (AI, Blacklist Boss, Player 1, Player 2) onto a clean 2-wide starting grid
    // so SplitWarp never teleports P1/P2 on top of the Boss or AI opponents, and updates SavedStartPosition
    // so Restart Race uses the exact same collision-free grid!
    void __cdecl Hook_SplitWarp() {
        uint8_t* rs = Game::MemAt<uint8_t*>(Addr::kGRaceStatusPtr);
        void* params = rs ? Game::MemField<void*>(rs, 0x1968) : nullptr;
        if (!rs || !params || Game::MemAt<int>(Addr::kSimUserMode) != 1) {
            reinterpret_cast<void(__cdecl*)()>(g_origSplitWarp)();
            return;
        }

        int totalRacers = reinterpret_cast<int(__thiscall*)(void*)>(kFnGetRacerCount)(rs);
        // Check race type via 0x005FA920 (called at 0x0061DC97: 0x0061DC9C + 0xFFFDCD86 = 0x005FA922 -> 0x005FA920? Wait: 0xDC9C - 0x2327A = 0xAA22 -> 0x005FAA20!)
        int raceType = reinterpret_cast<int(__thiscall*)(void*)>(0x005FAA20)(params);

        // For 2-car solo/PvP events (e.g. Tollbooth, 0-AI Quick Race) or Drag lane races (type 5),
        // let vanilla SplitWarp handle lane placement if totalRacers <= 2.
        if (totalRacers <= 2 || raceType == 5) {
            reinterpret_cast<void(__cdecl*)()>(g_origSplitWarp)();
            return;
        }

        float startPos[3]{}, startDir[3]{};
        reinterpret_cast<void(__thiscall*)(void*, float*)>(kFnGetStartPos)(params, startPos);
        reinterpret_cast<void(__thiscall*)(void*, float*)>(kFnGetStartDir)(params, startDir);

        // Normalize horizontal forward vector (NFSMW world: Z is up!)
        float fwdLen = std::sqrt(startDir[0] * startDir[0] + startDir[1] * startDir[1]);
        float fx = (fwdLen > 1e-3f) ? (startDir[0] / fwdLen) : 1.0f;
        float fy = (fwdLen > 1e-3f) ? (startDir[1] / fwdLen) : 0.0f;
        float fz = startDir[2];
        // Right vector in XY plane (Z-up right-handed: right = fwd x up = (fy, -fx, 0))
        float rx = fy;
        float ry = -fx;

        // Collect AI/Boss racers first (front rows), then Human Player 1 & Player 2 (back row side-by-side)
        uint8_t* orderedRacers[16] = {};
        int orderedCount = 0;

        for (int pass = 0; pass < 2; ++pass) {
            for (int i = 0; i < totalRacers && orderedCount < 16; ++i) {
                uint8_t* ri = reinterpret_cast<uint8_t*(__thiscall*)(void*, int)>(kFnGetRacerInfo)(rs, i);
                if (!ri) continue;
                void* sim = Game::MemField<void*>(ri, 0x00);
                bool isHuman = (GetPlayerIndexForSimable(sim) >= 0);
                if ((pass == 0 && !isHuman) || (pass == 1 && isHuman)) {
                    orderedRacers[orderedCount++] = ri;
                }
            }
        }

        constexpr float kLateralHalfSpan = 2.05f; // 4.1m lateral center-to-center spacing
        constexpr float kRowSpacing      = 7.25f; // 7.25m longitudinal row spacing

        for (int slot = 0; slot < orderedCount; ++slot) {
            uint8_t* ri = orderedRacers[slot];
            void* sim   = Game::MemField<void*>(ri, 0x00);
            if (!sim) continue;

            int row  = slot / 2;
            int col  = slot % 2; // 0 = left, 1 = right
            float latOffset  = (col == 0 ? -kLateralHalfSpan : kLateralHalfSpan);
            float backOffset = static_cast<float>(row) * kRowSpacing;

            float pos[3] = {
                startPos[0] - fx * backOffset + rx * latOffset,
                startPos[1] - fy * backOffset + ry * latOffset,
                startPos[2] - fz * (backOffset * 0.25f) + 0.30f
            };
            float dir[3] = { startDir[0], startDir[1], startDir[2] };

            void* ucom = Game::MemField<void*>(sim, 0x04);
            if (ucom) {
                void* iVeh = reinterpret_cast<void*(__thiscall*)(void*, uint32_t)>(Addr::kFnUCOMFind)(ucom, kHandleIVehicle);
                if (iVeh) {
                    void** vt = *reinterpret_cast<void***>(iVeh);
                    if (vt && vt[0x68 / 4]) {
                        reinterpret_cast<void(__thiscall*)(void*, const float*, const float*)>(vt[0x68 / 4])(iVeh, dir, pos);
                    }
                }
            }
            reinterpret_cast<void(__thiscall*)(void*, const float*, const float*)>(kFnSetSavedStartPos)(ri, pos, dir);
        }

        Core::Logger::Info("RaceCoordinator: arranged %d racers onto 2-wide Co-op starting grid.", orderedCount);
    }

    // Called from patched 0x00611B21 inside NotifyRaceFinished when a human player finishes in 1st place!
    int __stdcall Hook_ResolveWinningProfileSlot(void* iPlayer) {
        if (!iPlayer) return 0;
        void** vt = *reinterpret_cast<void***>(iPlayer);
        int actualPlayerIdx = (vt && vt[0x1C / 4])
            ? reinterpret_cast<int(__thiscall*)(void*)>(vt[0x1C / 4])(iPlayer)
            : 0;
        if (actualPlayerIdx < 0 || actualPlayerIdx > 1) actualPlayerIdx = 0;

        g_lastWinningHumanIndex = actualPlayerIdx;

        uint8_t* rs = Game::MemAt<uint8_t*>(Addr::kGRaceStatusPtr);
        const bool isCareer = rs && (Game::MemField<int>(rs, 0x1964) == 2);
        if (isCareer && World::CareerManager::IsCoopCareerSplitActive()) {
            void* params = Game::MemField<void*>(rs, 0x1968);
            bool isBoss  = params && reinterpret_cast<bool(__thiscall*)(void*)>(kFnIsBossRace)(params);

            auto& winStats = Player::PlayerContext::Get(actualPlayerIdx).Stats();
            ++winStats.racesWon;
            if (isBoss) ++winStats.bossWins;

            char banner[128] = {};
            std::snprintf(
                banner, sizeof(banner),
                isBoss
                    ? "CO-OP BOSS VICTORY! PLAYER %d DEFEATED RIVAL!"
                    : "CO-OP VICTORY! PLAYER %d FINISHED 1ST FOR THE TEAM!",
                actualPlayerIdx + 1);
            UI::NativeUIManager::ShowBannerNotice(banner, 4500);

            Core::Logger::Info(
                "Co-op Career Team Victory! Player %d finished 1st (BossRace=%d) -> routing Career unlock to Profile[0].",
                actualPlayerIdx + 1, isBoss ? 1 : 0);

            // CRITICAL: Always return 0 in Career mode so NotifyRaceFinished updates CurrentUserProfiles[0]
            // (CurrentUserProfiles[1] is NULL in Career and would crash at 0x00611BAE if 1 were returned!).
            return 0;
        }
        return actualPlayerIdx;
    }

    // Hooked at 0x00611BA5 inside NotifyRaceFinished Career cash reward block
    float __fastcall Hook_GetCareerWinCash(void* raceParams, void*) {
        using OrigFn = float(__thiscall*)(void*);
        float cash = reinterpret_cast<OrigFn>(g_origGetCareerWinCash)(raceParams);
        if (World::CareerManager::IsCoopCareerSplitActive() && cash > 0.0f) {
            int32_t cashInt = static_cast<int32_t>(cash);
            Garage::GarageManager::AwardPlayer2Cash(cashInt, "Co-op Career Race Victory");
            Player::PlayerContext::Get(0).Stats().totalCashWon += cashInt;
            Player::PlayerContext::Get(1).Stats().totalCashWon += cashInt;
        }
        return cash;
    }

    // Hooked at 0x0061146A: GRacerInfo::KnockOut
    void __fastcall Hook_KnockOut(uint8_t* racerInfo, void*) {
        reinterpret_cast<void(__thiscall*)(void*)>(g_origKnockOut)(racerInfo);
        if (!racerInfo || Game::MemAt<int>(Addr::kSimUserMode) != 1) return;

        void* knockedSim = Game::MemField<void*>(racerInfo, 0x00);
        int knockedPlayer = GetPlayerIndexForSimable(knockedSim);
        if (knockedPlayer < 0 || knockedPlayer > 1) return;

        Player::PlayerContext::Get(knockedPlayer).Runtime().knockedOut = true;
        int otherPlayer = 1 - knockedPlayer;

        // Check if partner is still racing; if so, park the knocked-out car cleanly while partner continues!
        uint8_t* rs = Game::MemAt<uint8_t*>(Addr::kGRaceStatusPtr);
        bool partnerAlive = false;
        if (rs) {
            int count = reinterpret_cast<int(__thiscall*)(void*)>(kFnGetRacerCount)(rs);
            for (int i = 0; i < count; ++i) {
                uint8_t* ri = reinterpret_cast<uint8_t*(__thiscall*)(void*, int)>(kFnGetRacerInfo)(rs, i);
                if (!ri) continue;
                if (GetPlayerIndexForSimable(Game::MemField<void*>(ri, 0x00)) == otherPlayer &&
                    Game::MemField<uint8_t>(ri, 0x1E) == 0) {
                    partnerAlive = true;
                    break;
                }
            }
        }

        if (partnerAlive) {
            reinterpret_cast<void(__thiscall*)(void*)>(kFnHandOverToPostFinish)(racerInfo);
            char msg[112] = {};
            std::snprintf(msg, sizeof(msg), "PLAYER %d KNOCKED OUT - PLAYER %d STILL RACING!", knockedPlayer + 1, otherPlayer + 1);
            UI::NativeUIManager::ShowBannerNotice(msg, 4000);
            Core::Logger::Info("RaceCoordinator: Player %d knocked out; partner Player %d continues racing.", knockedPlayer + 1, otherPlayer + 1);
        }
    }
} // namespace

int RaceCoordinator::ComputeInitRacersNumOpponentsReturn(
    int origOpponents,
    bool isSplitScreen,
    bool isCareerMode,
    bool isBossRace,
    int maxAIRacers,
    bool bossExtraHelperAI) {
    if (!isSplitScreen) {
        return origOpponents;
    }

    int desiredAI = 0;
    if (isCareerMode) {
        if (origOpponents <= 0) {
            // Solo/Tollbooth event: 0 AI cars -> return 1 because engine computes (1 - 2 + ret) = 0!
            desiredAI = 0;
        } else if (isBossRace) {
            // Preserve the genuine Blacklist Boss (+1 optional helper if enabled), capped at 4 AI (6 total cars)
            desiredAI = origOpponents + (bossExtraHelperAI ? 1 : 0);
            if (desiredAI < 1) desiredAI = 1;
            if (desiredAI > 4) desiredAI = 4;
        } else {
            int cap = maxAIRacers > 0 ? maxAIRacers : origOpponents;
            if (cap > 4) cap = 4;
            desiredAI = (origOpponents < cap) ? origOpponents : cap;
        }
    } else {
        // Quick Race Split-Screen
        desiredAI = maxAIRacers < 0 ? 0 : (maxAIRacers > 4 ? 4 : maxAIRacers);
    }

    // Engine computes: aiToSpawn = 1 - humanCount(2) + returnValue = returnValue - 1
    return desiredAI + 1;
}

bool RaceCoordinator::EvaluateCoopTeamRaceVictory(
    int p1Ranking,
    int p2Ranking,
    bool isScriptedPrologueLoss) {
    if (isScriptedPrologueLoss) return false;
    return (p1Ranking == 1) || (p2Ranking == 1);
}

void RaceCoordinator::InstallLateHooks() {
    Core::HookManager::HookCall(
        "InitRacersGetUserMode",
        Addr::kCallUserModeInitRacers,
        reinterpret_cast<void*>(&Hook_InitRacersGetUserMode),
        Addr::kFnSimGetUserMode);

    uintptr_t o;
    if ((o = Core::HookManager::HookCall("GRaceParameters::GetNumOpponents", kCallGetNumOpponents, reinterpret_cast<void*>(&Hook_GetNumOpponents), kFnGetNumOpponents))) {
        g_origGetNumOpponents = o;
    }
    if ((o = Core::HookManager::HookCall("GRaceParameters::GetOpponentChar", kCallGetOpponentChar, reinterpret_cast<void*>(&Hook_GetOpponentChar), kFnGetOpponentChar))) {
        g_origGetOpponentChar = o;
    }
    if ((o = Core::HookManager::HookCall("RaceStart::SplitWarp", kCallSplitWarp, reinterpret_cast<void*>(&Hook_SplitWarp), kFnSplitWarp))) {
        g_origSplitWarp = o;
    }
    if ((o = Core::HookManager::HookCall("NotifyRaceFinished::GetCashValue", kCallGetCareerWinCash, reinterpret_cast<void*>(&Hook_GetCareerWinCash), kFnGetCareerWinCash))) {
        g_origGetCareerWinCash = o;
    }
    if ((o = Core::HookManager::HookCall("GRacerInfo::KnockOut", kCallKnockOut, reinterpret_cast<void*>(&Hook_KnockOut), kFnKnockOut))) {
        g_origKnockOut = o;
    }

    // Patch 0x00611B21 (8B 10 8B C8 FF 52 1C -> 50 E8 <rel32> 90) so Player 2 finishing 1st in Career
    // awards Co-op Team Victory cleanly to Career Profile[0] without touching NULL Profile[1]!
    const uint8_t expSlot[7] = { 0x8B, 0x10, 0x8B, 0xC8, 0xFF, 0x52, 0x1C };
    uint8_t repSlot[7] = { 0x50, 0xE8, 0, 0, 0, 0, 0x90 };
    int32_t rel = static_cast<int32_t>(
        reinterpret_cast<uintptr_t>(&Hook_ResolveWinningProfileSlot) - (kPatchWinnerProfileSlot + 6));
    std::memcpy(repSlot + 2, &rel, 4);
    Core::HookManager::PatchBytes("CoopCareerWinnerProfileSlot", kPatchWinnerProfileSlot, repSlot, expSlot, 7);

    Core::Logger::Info("RaceCoordinator hooks installed (Career AI, Blacklist Boss preservation, 2-wide grid, Team Victory).");
}

void RaceCoordinator::OnSessionReset() {
    g_lastWinningHumanIndex = -1;
    g_lastOrigOpponents     = 0;
}

void RaceCoordinator::OnFrameTick() {
    if (!Core::ConfigurationManager::Get().enabled) return;
    if (Game::MemAt<int>(Addr::kSimUserMode) != 1 ||
        Game::MemAt<int>(Addr::kGameFlowState) != static_cast<int>(Game::FlowState::InGame)) {
        return;
    }

    uint8_t* rs = Game::MemAt<uint8_t*>(Addr::kGRaceStatusPtr);
    if (!rs || !Game::MemField<void*>(rs, 0x1968)) return;

    int count = reinterpret_cast<int(__thiscall*)(void*)>(kFnGetRacerCount)(rs);
    for (int i = 0; i < count && i < 16; ++i) {
        uint8_t* ri = reinterpret_cast<uint8_t*(__thiscall*)(void*, int)>(kFnGetRacerInfo)(rs, i);
        if (!ri) continue;
        int pIdx = GetPlayerIndexForSimable(Game::MemField<void*>(ri, 0x00));
        if (pIdx == 0 || pIdx == 1) {
            auto& rt        = Player::PlayerContext::Get(pIdx).Runtime();
            rt.inRace       = true;
            rt.racePosition = Game::MemField<int>(ri, 0x10);
            rt.finishedRace = Game::MemField<uint8_t>(ri, 0x21) != 0;
            rt.knockedOut   = Game::MemField<uint8_t>(ri, 0x1E) != 0;
        }
    }
}

int RaceCoordinator::LastWinningHumanPlayerIndex() {
    return g_lastWinningHumanIndex;
}

} // namespace Coop::Gameplay
