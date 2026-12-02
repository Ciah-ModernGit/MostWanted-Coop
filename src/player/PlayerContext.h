#pragma once
#include "game/GameTypes.h"
#include <cstdint>

namespace Coop::Player {

struct PlayerStats {
    uint32_t racesEntered   = 0;
    uint32_t racesWon       = 0;
    uint32_t bossWins       = 0;
    uint32_t pursuitsEvaded = 0;
    uint32_t timesBusted    = 0;
    int32_t  totalBounty    = 0;
    int32_t  totalCashWon   = 0;
};

struct PlayerRuntimeState {
    void*    localPlayer        = nullptr; // LocalPlayer* / IPlayer*
    void*    vehicle            = nullptr; // IVehicle*
    void*    simable            = nullptr; // ISimable*
    uint8_t* eView              = nullptr; // eView* (View(1) for P1, View(2) for P2)
    int      ioModulePort       = -1;
    int      configuredDevice   = -1;      // 0..3 XInput, -1 KB Set A, -2 KB Set B
    bool     padConnected       = false;

    // Active Event / Pursuit status
    bool     inRace             = false;
    bool     finishedRace       = false;
    bool     knockedOut         = false;
    bool     bustedInSession    = false;
    uint32_t bustTickMs         = 0;
    uint32_t finishTickMs       = 0;
    float    finishTimeSec      = 0.0f;
    int      racePosition       = 0;
};

class PlayerContext {
public:
    static constexpr int kNumPlayers = 2; // 0 = Player 1 (Upper), 1 = Player 2 (Lower)

    static void InitializeDefaults();
    static PlayerContext& Get(int playerIndex);
    static void RefreshEngineBindings();
    static void ResetSessionEventState();

    int Index() const { return m_index; }
    const char* Alias() const { return m_alias; }
    void SetAlias(const char* name);

    int32_t Cash() const { return m_cash; }
    void SetCash(int32_t amount);
    void AddCash(int32_t delta);

    uint32_t CurrentCarHandle() const { return m_currentCarHandle; }
    void SetCurrentCarHandle(uint32_t handle) { m_currentCarHandle = handle; }

    uint32_t ActiveCarModelHash() const { return m_activeCarModelHash; }
    void SetActiveCarModelHash(uint32_t hash) { m_activeCarModelHash = hash; }

    Game::FEPlayerCarDBBlob& CarStable() { return m_carStable; }
    const Game::FEPlayerCarDBBlob& CarStable() const { return m_carStable; }

    Game::FECustomizationRecord& FallbackCustomization() { return m_fallbackCust; }
    const Game::FECustomizationRecord& FallbackCustomization() const { return m_fallbackCust; }

    // Resolves the active car's vehicle model hash and customization record from CarStable (or fallback)
    bool ResolveActiveVehicleConfig(uint32_t& outModelHash, Game::FECustomizationRecord& outCust) const;

    PlayerStats& Stats() { return m_stats; }
    const PlayerStats& Stats() const { return m_stats; }

    PlayerRuntimeState& Runtime() { return m_runtime; }
    const PlayerRuntimeState& Runtime() const { return m_runtime; }

private:
    int                         m_index              = 0;
    char                        m_alias[32]          = {};
    int32_t                     m_cash               = 35000;
    uint32_t                    m_currentCarHandle   = 0xFFFFFFFFu;
    uint32_t                    m_activeCarModelHash = 0;
    Game::FEPlayerCarDBBlob     m_carStable{};
    Game::FECustomizationRecord m_fallbackCust{};
    PlayerStats                 m_stats{};
    PlayerRuntimeState          m_runtime{};
};

} // namespace Coop::Player
