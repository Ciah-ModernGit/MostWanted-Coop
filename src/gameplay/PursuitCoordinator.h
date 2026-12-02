#pragma once
#include <cstdint>

namespace Coop::Gameplay {

struct PursuitPlayerHudState {
    bool  inPursuit    = false;
    bool  inCooldown   = false;
    bool  isBusted     = false;
    float bustMeter01  = 0.0f; // 0..1 (1 = BUSTED!)
    float evadeMeter01 = 0.0f; // 0..1 (1 = EVADED / Cooldown progress)
    int   heatLevel    = 1;
    int   copsChasing  = 0;
};

struct CoopPursuitEpisodeState {
    bool     episodeActive     = false;
    bool     partnerSynced     = false;
    bool     prevInPursuit[2]  = { false, false };
    bool     playerEvaded[2]   = { false, false };
    uint32_t bothClearSinceMs  = 0;
};

class PursuitCoordinator {
public:
    static void InstallLateHooks();
    static void OnFrameTick();
    static void OnRaceOrSessionReset();

    static const PursuitPlayerHudState& GetPlayerHudState(int playerIndex);
    static bool IsTeamBustedBannerActive();
    static int WhoTriggeredTeamBust(); // 0 = P1, 1 = P2, -1 = none

    // Pure logic helpers exposed for unit testing Shared Team Bust, closer-player retargeting,
    // and once-per-episode partner pursuit sync (prevents infinite ping-pong evasion lock).
    static bool ShouldRetargetCopToOtherPlayer(float distToCurrentTarget, float distToOtherPlayer, int currentTargetCopCount);
    static bool EvaluateSharedTeamBust(bool p1Busted, bool p2Busted, bool sharedTeamBustConfig);
    static int EvaluatePartnerPursuitSync(
        CoopPursuitEpisodeState& state,
        bool inPursuit0, bool activeChase0, int cops0,
        bool inPursuit1, bool activeChase1, int cops1,
        uint32_t nowMs);
};

} // namespace Coop::Gameplay
