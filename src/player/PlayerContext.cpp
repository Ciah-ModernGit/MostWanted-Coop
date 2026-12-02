#include "player/PlayerContext.h"
#include "core/ConfigurationManager.h"
#include "game/GameAddresses.h"
#include <cstdio>
#include <cstring>

namespace Coop::Player {

namespace {
    PlayerContext g_players[PlayerContext::kNumPlayers];
} // namespace

void PlayerContext::InitializeDefaults() {
    const auto& cfg = Core::ConfigurationManager::Get();
    for (int i = 0; i < kNumPlayers; ++i) {
        PlayerContext& p = g_players[i];
        p.m_index = i;
        std::snprintf(p.m_alias, sizeof(p.m_alias), "PLAYER %d", i + 1);
        p.m_cash               = (i == 0) ? 35000 : cfg.player2StartingCash;
        p.m_currentCarHandle   = 0xFFFFFFFFu;
        // IMPORTANT: Leave m_activeCarModelHash = 0 until resolved via Attrib::StringHash32 (0x00454640)
        // or read from FECarRecord::vehicleKey! Never store bStringHash (0x5CC240) here!
        p.m_activeCarModelHash = 0u;

        std::memset(&p.m_carStable, 0, sizeof(p.m_carStable));
        for (int s = 0; s < 200; ++s) {
            if (auto* rec = p.m_carStable.CarRecordAt(s)) {
                rec->handle        = 0xFFFFFFFFu;
                rec->feKey         = 0xFFFFFFFFu;
                rec->vehicleKey    = 0xFFFFFFFFu;
                rec->filterBits    = 0;
                rec->customization = 0xFF;
                rec->careerHandle  = 0xFF;
            }
        }
        std::memset(&p.m_fallbackCust, 0xFF, sizeof(p.m_fallbackCust));
        p.m_stats = PlayerStats{};
        p.m_runtime = PlayerRuntimeState{};
        p.m_runtime.configuredDevice = (i == 0) ? cfg.player1Device : cfg.player2Device;
    }
}

PlayerContext& PlayerContext::Get(int playerIndex) {
    int idx = (playerIndex <= 0) ? 0 : 1;
    return g_players[idx];
}

void PlayerContext::SetAlias(const char* name) {
    if (!name || name[0] == '\0') return;
    strncpy_s(m_alias, sizeof(m_alias), name, _TRUNCATE);
}

void PlayerContext::SetCash(int32_t amount) {
    m_cash = amount < 0 ? 0 : amount;
}

void PlayerContext::AddCash(int32_t delta) {
    int64_t next = static_cast<int64_t>(m_cash) + delta;
    if (next < 0) next = 0;
    if (next > 999999999ll) next = 999999999ll;
    m_cash = static_cast<int32_t>(next);
    if (delta > 0) {
        m_stats.totalCashWon += delta;
    }
}

bool PlayerContext::ResolveActiveVehicleConfig(uint32_t& outModelHash, Game::FECustomizationRecord& outCust) const {
    if (m_currentCarHandle != 0xFFFFFFFFu) {
        for (int i = 0; i < 200; ++i) {
            const auto* rec = m_carStable.CarRecordAt(i);
            if (rec && rec->handle == m_currentCarHandle && rec->vehicleKey != 0xFFFFFFFFu && rec->vehicleKey != 0) {
                outModelHash = rec->vehicleKey;
                if (rec->customization < 75) {
                    const auto* cust = m_carStable.CustomizationAt(rec->customization);
                    if (cust) {
                        outCust = *cust;
                        return true;
                    }
                }
                return false; // Model hash found, but stock customization (no custom record)
            }
        }
    }
    // Check first Career-owned car (filterBits & 0x20000 or 0xF0000) in CarStable
    for (int i = 0; i < 200; ++i) {
        const auto* rec = m_carStable.CarRecordAt(i);
        if (rec && rec->handle != 0xFFFFFFFFu && (rec->filterBits & 0xF0000u) != 0 &&
            rec->vehicleKey != 0xFFFFFFFFu && rec->vehicleKey != 0) {
            outModelHash = rec->vehicleKey;
            if (rec->customization < 75 && m_carStable.CustomizationAt(rec->customization)) {
                outCust = *m_carStable.CustomizationAt(rec->customization);
                return true;
            }
            return false;
        }
    }
    outModelHash = (m_activeCarModelHash != 0xFFFFFFFFu) ? m_activeCarModelHash : 0u;
    return false;
}

void PlayerContext::RefreshEngineBindings() {
    if (Game::MemAt<int>(Addr::kGameFlowState) != static_cast<int>(Game::FlowState::InGame)) {
        return;
    }

    int count   = Game::MemAt<int>(Addr::kLocalPlayerCount);
    void** list = Game::MemAt<void**>(Addr::kLocalPlayerListPtr);

    for (int i = 0; i < kNumPlayers; ++i) {
        PlayerRuntimeState& rt = g_players[i].m_runtime;
        rt.eView       = reinterpret_cast<uint8_t*>(Addr::kEViewsBase + (i + 1) * 0x70);
        rt.localPlayer = (list && i < count) ? list[i] : nullptr;
        rt.simable     = nullptr;
        rt.vehicle     = nullptr;
        if (rt.localPlayer) {
            void** vtbl = *reinterpret_cast<void***>(rt.localPlayer);
            if (vtbl && vtbl[1]) {
                using GetSimFn = void*(__thiscall*)(void*);
                rt.simable = reinterpret_cast<GetSimFn>(vtbl[1])(rt.localPlayer);
            }
        }
    }

    uintptr_t playersBucket = Addr::kVehicleListsBase + 1 * 0x60;
    void** vehBegin         = Game::MemAt<void**>(playersBucket + 0x04);
    uint32_t vehCount       = Game::MemAt<uint32_t>(playersBucket + 0x0C);
    if (vehBegin && vehCount <= 16) {
        for (uint32_t v = 0; v < vehCount; ++v) {
            void* iv = vehBegin[v];
            if (!iv) continue;
            void** vt = *reinterpret_cast<void***>(iv);
            if (!vt || !vt[1]) continue;
            using GetSimFn = void*(__thiscall*)(void*);
            void* vSim = reinterpret_cast<GetSimFn>(vt[1])(iv);
            for (int i = 0; i < kNumPlayers; ++i) {
                if (vSim && g_players[i].m_runtime.simable == vSim) {
                    g_players[i].m_runtime.vehicle = iv;
                }
            }
        }
    }
}

void PlayerContext::ResetSessionEventState() {
    for (int i = 0; i < kNumPlayers; ++i) {
        auto& rt = g_players[i].m_runtime;
        rt.inRace          = false;
        rt.finishedRace    = false;
        rt.knockedOut      = false;
        rt.bustedInSession = false;
        rt.bustTickMs      = 0;
        rt.finishTickMs    = 0;
        rt.finishTimeSec   = 0.0f;
        rt.racePosition    = 0;
    }
}

} // namespace Coop::Player
