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

class PursuitCoordinator {
public:
    static void InstallLateHooks();
    static void OnFrameTick();
    static void OnRaceOrSessionReset();

    static const PursuitPlayerHudState& GetPlayerHudState(int playerIndex);
    static bool IsTeamBustedBannerActive();
    static int WhoTriggeredTeamBust(); // 0 = P1, 1 = P2, -1 = none

    // Pure logic helper exposed for unit testing Shared Team Bust & closer-player cop retargeting
    static bool ShouldRetargetCopToOtherPlayer(float distToCurrentTarget, float distToOtherPlayer, int currentTargetCopCount);
    static bool EvaluateSharedTeamBust(bool p1Busted, bool p2Busted, bool sharedTeamBustConfig);
};

} // namespace Coop::Gameplay
