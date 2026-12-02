#pragma once
#include "game/GameTypes.h"
#include <cstdint>

namespace Coop::World {

enum class FreeRoamTriggerKind : uint8_t {
    None = 0,
    SafeHouse,
    CarLot,
    CustomShop,
    RaceEvent,
};

struct CoopTriggerConsentState {
    FreeRoamTriggerKind kind            = FreeRoamTriggerKind::None;
    char                locName[32]     = {};
    uint32_t            eventId         = 0;
    float               worldPos[3]     = {};
    bool                hasWorldPos     = false;
    bool                playerInside[2] = { false, false };
    bool                playerAgreed[2] = { false, false };
    bool                committed       = false;
};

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

    static const CoopTriggerConsentState& GetFreeRoamTriggerState();
    static FreeRoamTriggerKind LastCommittedTriggerKind();

    // Pure helpers exposed for unit testing Career-aware GetUserMode & Free Roam trigger consent
    static int EvaluateCareerAwareUserMode(Game::SessionMode mode, int rawSimUserMode, bool allowQuickRaceAI);
    static int ChooseTriggerAnchorPlayer(int lastHitSlot, uint32_t elapsedMs, bool p1Valid, bool p2Valid);
    static bool EvaluateTriggerConsent(
        CoopTriggerConsentState& st,
        bool p1Inside, bool p2Inside,
        bool p1AgreeEdge, bool p2AgreeEdge,
        bool p1CancelEdge, bool p2CancelEdge);
};

} // namespace Coop::World
