#pragma once
#include <cstdint>

namespace Coop::Gameplay {

class RaceCoordinator {
public:
    struct GridSlotPlacement {
        float pos[3];
        float dir[3];
    };

    static void InstallLateHooks();
    static void OnFrameTick();
    static void OnSessionReset();

    static int LastWinningHumanPlayerIndex(); // 0 = P1, 1 = P2, -1 = none

    // Pure helpers exposed for unit testing Career/Boss AI opponent counts, starting grid & Co-op victory
    static void ComputeCoopGridLayout(
        int aiCount,
        int humanCount,
        const float startPos[3],
        const float startDir[3],
        GridSlotPlacement* outAiSlots,
        GridSlotPlacement* outHumanSlots);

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

    static int ResolveCoopTeamRanking(
        bool isCoopCareer,
        bool targetIsHuman,
        int individualRank,
        bool p1WonFirst,
        bool p2WonFirst,
        bool isScriptedPrologueLoss);

    static bool ResolveCoopPostRaceWinFlag(
        bool origWon,
        bool isCoopCareer,
        bool p1WonFirst,
        bool p2WonFirst,
        bool isScriptedPrologueLoss);

    static bool ShouldBlockBossProgressReset(
        bool isCoopCareer,
        bool p1WonFirst,
        bool p2WonFirst,
        bool isScriptedPrologueLoss);
};

} // namespace Coop::Gameplay
