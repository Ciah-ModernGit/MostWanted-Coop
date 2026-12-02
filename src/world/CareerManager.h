#pragma once
#include "game/GameTypes.h"
#include <cstdint>

namespace Coop::World {

class CareerManager {
public:
    static void InstallLateHooks();

    // Per-frame tick invoked on the main game thread
    static void OnFrameTick();

    static Game::SessionMode CurrentSessionMode();
    static bool IsCoopCareerSplitActive();
    static bool IsAnySplitScreenActive();

    static bool IsCoopCareerModeEnabled();
    static void SetCoopCareerModeEnabled(bool enabled);

    static bool IsMovieOrNisPlaying();
    static float CurrentPlayerSeparationMeters();
    static bool IsSeparationNoticeActive();

    // Pure helper exposed for unit testing Career-aware GetUserMode mediation
    static int EvaluateCareerAwareUserMode(Game::SessionMode mode, int rawSimUserMode, bool allowQuickRaceAI);
};

} // namespace Coop::World
