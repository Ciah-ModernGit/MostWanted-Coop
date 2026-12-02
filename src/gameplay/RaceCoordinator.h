#pragma once
#include <cstdint>

namespace Coop::Gameplay {

class RaceCoordinator {
public:
    static void InstallLateHooks();
    static void OnFrameTick();
    static void OnSessionReset();

    static int LastWinningHumanPlayerIndex(); // 0 = P1, 1 = P2, -1 = none

    // Pure helpers exposed for unit testing Career/Boss AI opponent counts & Co-op team victory rules
    static int ComputeInitRacersNumOpponentsReturn(
        int origOpponents,
        bool isSplitScreen,
        bool isCareerMode,
        bool isBossRace,
        int maxAIRacers,
        bool bossExtraHelperAI);

    static bool EvaluateCoopTeamRaceVictory(
        int p1Ranking,
        int p2Ranking,
        bool isScriptedPrologueLoss);
};

} // namespace Coop::Gameplay
