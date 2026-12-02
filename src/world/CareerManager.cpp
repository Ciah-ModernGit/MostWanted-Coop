#include "world/CareerManager.h"
#include "core/ConfigurationManager.h"
#include "core/HookManager.h"
#include "core/Logger.h"
#include "game/GameAddresses.h"
#include "garage/GarageManager.h"
#include "gameplay/PursuitCoordinator.h"
#include "gameplay/RaceCoordinator.h"
#include "input/InputRouter.h"
#include "player/PlayerContext.h"
#include "render/CameraManager.h"
#include "ui/NativeUIManager.h"
#include "world/VehicleManager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Coop::World {

namespace {
    Game::SessionMode g_sessionMode       = Game::SessionMode::SinglePlayer;
    bool              g_coopCareerEnabled = true;
    float             g_separationMeters  = 0.0f;
    DWORD             g_regroupHoldStart  = 0;
    void*             g_collisionVehicle[Player::PlayerContext::kNumPlayers]{};

    uintptr_t g_origSimInit         = Addr::kFnSimInit;
    uintptr_t g_origUpdateCamMovers = Addr::kFnUpdateCamMovers;
    void*     g_origBeginLoadRegion = nullptr;
    void*     g_origEndUnloadRegion = nullptr;

    uintptr_t g_origCanEngage       = 0x00569030;
    uintptr_t g_origSetLocTrigger   = 0x0057BDE0;
    uintptr_t g_origSetEventTrigger = 0x0057BD10;
    uintptr_t g_origClearTrigger    = 0x0057BEA0;
    uintptr_t g_origCommitLocTransition = 0x0058C640;
    uintptr_t g_origFEngHudCtor         = Addr::kFnFEngHudCtor;
    void*     g_origScriptPlayerIsLocal = nullptr;

    CoopTriggerConsentState g_triggerConsent{};
    FreeRoamTriggerKind     g_lastCommittedKind  = FreeRoamTriggerKind::None;
    void*                   g_activeEngageable   = nullptr;
    bool                    g_allowVanillaEngage = false;
    bool                    g_prevTriggerAgree[2]  = { false, false };
    bool                    g_prevTriggerCancel[2] = { false, false };
    int                     g_lastTriggerHitSlot       = -1;
    DWORD                   g_lastTriggerHitTickMs     = 0;
    DWORD                   g_pendingLocFallbackUntilMs = 0;

    FreeRoamTriggerKind ClassifyLocationName(const char* locName) {
        if (!locName || !locName[0]) return FreeRoamTriggerKind::None;
        if (_stricmp(locName, "safehouse") == 0)  return FreeRoamTriggerKind::SafeHouse;
        if (_stricmp(locName, "carlot") == 0)     return FreeRoamTriggerKind::CarLot;
        if (_stricmp(locName, "customshop") == 0) return FreeRoamTriggerKind::CustomShop;
        return FreeRoamTriggerKind::None;
    }

    bool IsInFreeRoamCoopTriggerContext() {
        if (!Core::ConfigurationManager::Get().enabled) return false;
        if (Game::MemAt<int>(Addr::kSimUserMode) != 1) return false;
        if (Game::MemAt<int>(Addr::kGameFlowState) != static_cast<int>(Game::FlowState::InGame)) return false;
        if (CareerManager::IsMovieOrNisPlaying()) return false;
        uint8_t* raceStatus = Game::MemAt<uint8_t*>(Addr::kGRaceStatusPtr);
        if (raceStatus && Game::MemField<void*>(raceStatus, 0x1968) != nullptr) return false;
        if (Gameplay::PursuitCoordinator::GetPlayerHudState(0).inPursuit ||
            Gameplay::PursuitCoordinator::GetPlayerHudState(1).inPursuit) {
            return false;
        }
        return true;
    }

    float HorizDistSq(const float* a, const float* b) {
        const float dx = a[0] - b[0];
        const float dz = a[2] - b[2];
        return dx * dx + dz * dz;
    }

    void* ResolveLiveEngageable() {
        int n = Game::MemAt<int>(Addr::kLocalPlayerCount);
        void** list = Game::MemAt<void**>(Addr::kLocalPlayerListPtr);
        if (!list || n <= 0 || !list[0]) return nullptr;
        void* localP1 = list[0];
        void** lpVt = *reinterpret_cast<void***>(localP1);
        if (!lpVt || !lpVt[8]) return nullptr;
        void* hud = reinterpret_cast<void*(__thiscall*)(void*)>(lpVt[8])(localP1);
        if (!hud) return nullptr;
        void* ucomObj = Game::MemField<void*>(hud, 0x04);
        if (!ucomObj) return nullptr;
        return reinterpret_cast<void*(__thiscall*)(void*, uint32_t)>(Addr::kFnUcomFind)(ucomObj, 0x005659C0u);
    }

    void* __fastcall Hook_FEngHudCtor(void* hud, void*, int hudType, const char* pkgName, void* player, int port) {
        void* res = reinterpret_cast<void*(__thiscall*)(void*, int, const char*, void*, int)>(g_origFEngHudCtor)(
            hud, hudType, pkgName, player, port);
        if (Core::ConfigurationManager::Get().enabled && hud != nullptr && hudType == 3 &&
            Game::MemField<void*>(hud, 0x328) == nullptr) {
            void* mem = reinterpret_cast<void*(__cdecl*)(size_t)>(Addr::kFnGameAlloc)(0x58);
            if (mem) {
                reinterpret_cast<void*(__thiscall*)(void*, void*, const char*, int)>(Addr::kFnEngageMechanicCtor)(
                    mem, reinterpret_cast<uint8_t*>(hud) + 0x08, pkgName, port);
                Game::MemField<void*>(hud, 0x328) = mem;
                Core::Logger::Info(
                    "Attached Engage_Mechanic (IEngageable) to Split-Screen P1 HUD (%s) for Co-op Free Roam triggers.",
                    pkgName ? pkgName : "HUD_Player1.fng");
            }
        }
        return res;
    }

    bool __cdecl Hook_ScriptPlayerIsLocal(void* simable) {
        const bool isLocal = reinterpret_cast<bool(__cdecl*)(void*)>(g_origScriptPlayerIsLocal)(simable);
        if (isLocal && simable != nullptr && Game::MemAt<int>(Addr::kSimUserMode) == 1) {
            const int n = Game::MemAt<int>(Addr::kLocalPlayerCount);
            void** list = Game::MemAt<void**>(Addr::kLocalPlayerListPtr);
            const int limit = (n < 2) ? n : 2;
            for (int i = 0; i < limit; ++i) {
                if (!list || !list[i]) continue;
                void** lpVt = *reinterpret_cast<void***>(list[i]);
                if (!lpVt || !lpVt[1]) continue;
                void* pSim = reinterpret_cast<void*(__thiscall*)(void*)>(lpVt[1])(list[i]);
                if (pSim == simable) {
                    g_lastTriggerHitSlot   = i;
                    g_lastTriggerHitTickMs = GetTickCount();
                    break;
                }
            }
        }
        return isLocal;
    }

    void CaptureTriggerWorldPos(CoopTriggerConsentState& st) {
        Player::PlayerContext::RefreshEngineBindings();
        void* v1 = Player::PlayerContext::Get(0).Runtime().vehicle;
        void* v2 = Player::PlayerContext::Get(1).Runtime().vehicle;
        float pos1[3]{}, pos2[3]{};
        const bool ok1 = v1 && VehicleManager::GetVehiclePosition(v1, pos1);
        const bool ok2 = v2 && VehicleManager::GetVehiclePosition(v2, pos2);
        const uint32_t elapsed = (g_lastTriggerHitTickMs != 0)
            ? static_cast<uint32_t>(GetTickCount() - g_lastTriggerHitTickMs)
            : 0xFFFFFFFFu;
        const int anchor = CareerManager::ChooseTriggerAnchorPlayer(g_lastTriggerHitSlot, elapsed, ok1, ok2);
        if (anchor == 1) {
            std::memcpy(st.worldPos, pos2, sizeof(st.worldPos));
            st.hasWorldPos = true;
        } else if (anchor == 0) {
            std::memcpy(st.worldPos, pos1, sizeof(st.worldPos));
            st.hasWorldPos = true;
        }
    }

    DWORD g_lastPursuitBlockToastMs = 0;

    void NotifyPursuitBlocksEntryIfApplicable() {
        if (!Core::ConfigurationManager::Get().enabled) return;
        if (Game::MemAt<int>(Addr::kSimUserMode) != 1) return;
        if (Game::MemAt<int>(Addr::kGameFlowState) != static_cast<int>(Game::FlowState::InGame)) return;
        if (CareerManager::IsMovieOrNisPlaying()) return;
        uint8_t* raceStatus = Game::MemAt<uint8_t*>(Addr::kGRaceStatusPtr);
        if (raceStatus && Game::MemField<void*>(raceStatus, 0x1968) != nullptr) return;

        const bool p0 = Gameplay::PursuitCoordinator::GetPlayerHudState(0).inPursuit;
        const bool p1 = Gameplay::PursuitCoordinator::GetPlayerHudState(1).inPursuit;
        if (!p0 && !p1) return;

        const DWORD now = GetTickCount();
        if (now - g_lastPursuitBlockToastMs < 3000u) return;
        g_lastPursuitBlockToastMs = now;

        if (p0 && !p1) {
            UI::NativeUIManager::ShowBannerNotice("WAIT FOR PLAYER 1 TO EVADE POLICE BEFORE ENTERING!", 3000);
        } else if (!p0 && p1) {
            UI::NativeUIManager::ShowBannerNotice("WAIT FOR PLAYER 2 TO EVADE POLICE BEFORE ENTERING!", 3000);
        } else {
            UI::NativeUIManager::ShowBannerNotice("BOTH PLAYERS MUST EVADE POLICE BEFORE ENTERING!", 3000);
        }
    }

    void ResetTriggerConsentState() {
        g_triggerConsent = CoopTriggerConsentState{};
        g_activeEngageable = nullptr;
        g_prevTriggerAgree[0] = g_prevTriggerAgree[1] = false;
        g_prevTriggerCancel[0] = g_prevTriggerCancel[1] = false;
    }

    bool __fastcall Hook_CanEngage(void* eng, void*) {
        if (Game::MemAt<int>(Addr::kSimUserMode) == 1 && Core::ConfigurationManager::Get().enabled) {
            return g_allowVanillaEngage;
        }
        return reinterpret_cast<bool(__thiscall*)(void*)>(g_origCanEngage)(eng);
    }

    void __fastcall Hook_SetLocationTrigger(void* eng, void*, const char* locName) {
        reinterpret_cast<void(__thiscall*)(void*, const char*)>(g_origSetLocTrigger)(eng, locName);
        if (!IsInFreeRoamCoopTriggerContext()) {
            NotifyPursuitBlocksEntryIfApplicable();
            return;
        }

        const FreeRoamTriggerKind kind = ClassifyLocationName(locName);
        if (kind == FreeRoamTriggerKind::None) return;

        const bool changed = (g_triggerConsent.kind != kind) ||
                             (_stricmp(g_triggerConsent.locName, locName ? locName : "") != 0);
        g_activeEngageable = eng;
        if (changed || !g_triggerConsent.hasWorldPos) {
            g_triggerConsent = CoopTriggerConsentState{};
            g_triggerConsent.kind = kind;
            strncpy_s(g_triggerConsent.locName, sizeof(g_triggerConsent.locName), locName ? locName : "", _TRUNCATE);
            CaptureTriggerWorldPos(g_triggerConsent);
            Core::Logger::Info("Co-op Free Roam trigger armed: '%s'", g_triggerConsent.locName);
        }
    }

    void __fastcall Hook_SetEventTrigger(void* eng, void*, uint32_t eventId) {
        reinterpret_cast<void(__thiscall*)(void*, uint32_t)>(g_origSetEventTrigger)(eng, eventId);
        if (!IsInFreeRoamCoopTriggerContext() || eventId == 0) {
            if (eventId != 0) NotifyPursuitBlocksEntryIfApplicable();
            return;
        }

        const bool changed = (g_triggerConsent.kind != FreeRoamTriggerKind::RaceEvent) ||
                             (g_triggerConsent.eventId != eventId);
        g_activeEngageable = eng;
        if (changed || !g_triggerConsent.hasWorldPos) {
            g_triggerConsent = CoopTriggerConsentState{};
            g_triggerConsent.kind    = FreeRoamTriggerKind::RaceEvent;
            g_triggerConsent.eventId = eventId;
            CaptureTriggerWorldPos(g_triggerConsent);
            Core::Logger::Info("Co-op Free Roam race trigger armed: eventId=0x%08X", eventId);
        }
    }

    void __fastcall Hook_ClearTrigger(void* eng, void*) {
        if (Game::MemAt<int>(Addr::kSimUserMode) == 1 && Core::ConfigurationManager::Get().enabled &&
            g_triggerConsent.kind != FreeRoamTriggerKind::None && g_triggerConsent.hasWorldPos) {
            Player::PlayerContext::RefreshEngineBindings();
            void* v1 = Player::PlayerContext::Get(0).Runtime().vehicle;
            void* v2 = Player::PlayerContext::Get(1).Runtime().vehicle;
            float p1[3]{}, p2[3]{};
            constexpr float kKeepSq = 22.0f * 22.0f;
            bool near1 = v1 && VehicleManager::GetVehiclePosition(v1, p1) && (HorizDistSq(p1, g_triggerConsent.worldPos) <= kKeepSq);
            bool near2 = v2 && VehicleManager::GetVehiclePosition(v2, p2) && (HorizDistSq(p2, g_triggerConsent.worldPos) <= kKeepSq);
            if (near1 || near2) {
                return; // Keep trigger alive as long as at least one player car remains inside the zone!
            }
        }
        ResetTriggerConsentState();
        reinterpret_cast<void(__thiscall*)(void*)>(g_origClearTrigger)(eng);
    }

    void __fastcall Hook_DoLocationTransition(void* eng, void*) {
        g_pendingLocFallbackUntilMs = 0;
        if (Game::MemAt<int>(Addr::kSimUserMode) == 1 && Core::ConfigurationManager::Get().enabled && eng) {
            const char* locName = Game::MemField<const char*>(eng, 0x14);
            if (locName && _stricmp(locName, "customshop") == 0) {
                uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
                uint8_t* prof0 = db ? Game::MemField<uint8_t*>(db, Game::FEDBOff::kUserProfile0) : nullptr;
                if (prof0) {
                    const uint32_t curCar = Game::MemField<uint32_t>(prof0, Game::ProfileOff::kCurrentCar);
                    void* rec = reinterpret_cast<void*(__thiscall*)(void*, uint32_t)>(Addr::kFnGetCarRecordByHandle)(
                        prof0 + Game::ProfileOff::kCarStable, curCar);
                    if (rec && Game::MemField<uint8_t>(rec, 0x10) == 0xFFu) {
                        Core::Logger::Warn(
                            "Blocked entering customshop because P1 current car handle=0x%08X has customization=0xFF.",
                            curCar);
                        UI::NativeUIManager::ShowBannerNotice(
                            "P1 CAR CANNOT BE CUSTOMIZED (CHANGE CAR IN SAFE HOUSE)", 3500);
                    }
                }
            }
        }
        reinterpret_cast<void(__thiscall*)(void*)>(g_origCommitLocTransition)(eng);
    }

    void CommitFreeRoamTrigger() {
        void* eng = ResolveLiveEngageable();
        if (!eng) eng = g_activeEngageable;
        if (!eng) return;

        const FreeRoamTriggerKind committedKind = g_triggerConsent.kind;
        g_lastCommittedKind = committedKind;
        void** engVt = *reinterpret_cast<void***>(eng);
        if (!engVt) return;

        int n = Game::MemAt<int>(Addr::kLocalPlayerCount);
        void** list = Game::MemAt<void**>(Addr::kLocalPlayerListPtr);
        void* localP1 = (list && n > 0) ? list[0] : nullptr;
        void* simH = localP1 ? Game::MemField<void*>(localP1, 0x298) : nullptr;
        if (!simH) {
            simH = Player::PlayerContext::Get(0).Runtime().simable;
        }

        Core::Logger::Info(
            "Co-op mutual trigger confirmed (%s, event=0x%08X) -> entering cleanly!",
            g_triggerConsent.locName[0] ? g_triggerConsent.locName : "race",
            g_triggerConsent.eventId);

        Garage::GarageManager::EnsurePlayer1RestoredBeforeWorldOrSave();

        g_allowVanillaEngage = true;
        if (committedKind == FreeRoamTriggerKind::RaceEvent && engVt[8]) {
            reinterpret_cast<void(__thiscall*)(void*, void*)>(engVt[8])(eng, simH);
        } else if (engVt[9]) {
            reinterpret_cast<void(__thiscall*)(void*, void*)>(engVt[9])(eng, simH);
            if (committedKind != FreeRoamTriggerKind::RaceEvent &&
                committedKind != FreeRoamTriggerKind::None) {
                g_pendingLocFallbackUntilMs = GetTickCount() + 250u;
            }
        }
        g_allowVanillaEngage = false;

        ResetTriggerConsentState();
    }

    void UpdateFreeRoamTriggerConsent() {
        if (!IsInFreeRoamCoopTriggerContext()) {
            g_pendingLocFallbackUntilMs = 0;
            if (g_triggerConsent.kind != FreeRoamTriggerKind::None) {
                ResetTriggerConsentState();
            }
            return;
        }

        if (g_pendingLocFallbackUntilMs != 0 &&
            static_cast<int>(GetTickCount() - g_pendingLocFallbackUntilMs) >= 0) {
            g_pendingLocFallbackUntilMs = 0;
            void* liveEng = ResolveLiveEngageable();
            if (liveEng && Game::MemField<const char*>(liveEng, 0x14) != nullptr) {
                Core::Logger::Info("Co-op Free Roam location fallback: invoking DoLocationTransition directly.");
                Hook_DoLocationTransition(liveEng, nullptr);
                return;
            }
        }

        if (g_triggerConsent.kind == FreeRoamTriggerKind::None) return;

        Player::PlayerContext::RefreshEngineBindings();
        void* v1 = Player::PlayerContext::Get(0).Runtime().vehicle;
        void* v2 = Player::PlayerContext::Get(1).Runtime().vehicle;
        float pos1[3]{}, pos2[3]{};
        constexpr float kZoneSq = 24.0f * 24.0f;
        bool p1In = false;
        bool p2In = false;
        if (g_triggerConsent.hasWorldPos) {
            p1In = v1 && VehicleManager::GetVehiclePosition(v1, pos1) && (HorizDistSq(pos1, g_triggerConsent.worldPos) <= kZoneSq);
            p2In = v2 && VehicleManager::GetVehiclePosition(v2, pos2) && (HorizDistSq(pos2, g_triggerConsent.worldPos) <= kZoneSq);
        } else {
            p1In = (v1 != nullptr);
            p2In = (v2 != nullptr);
        }

        if (!p1In && !p2In) {
            void* oldEng = g_activeEngageable;
            ResetTriggerConsentState();
            if (oldEng) {
                reinterpret_cast<void(__thiscall*)(void*)>(g_origClearTrigger)(oldEng);
            }
            return;
        }

        bool a0 = false, c0 = false, a1 = false, c1 = false;
        Input::InputRouter::PollPlayerTriggerConsent(0, a0, c0);
        Input::InputRouter::PollPlayerTriggerConsent(1, a1, c1);

        const bool agreeEdge0  = a0 && !g_prevTriggerAgree[0];
        const bool agreeEdge1  = a1 && !g_prevTriggerAgree[1];
        const bool cancelEdge0 = c0 && !g_prevTriggerCancel[0];
        const bool cancelEdge1 = c1 && !g_prevTriggerCancel[1];
        g_prevTriggerAgree[0]  = a0;
        g_prevTriggerAgree[1]  = a1;
        g_prevTriggerCancel[0] = c0;
        g_prevTriggerCancel[1] = c1;

        if (CareerManager::EvaluateTriggerConsent(
                g_triggerConsent, p1In, p2In,
                agreeEdge0, agreeEdge1, cancelEdge0, cancelEdge1)) {
            CommitFreeRoamTrigger();
        }
    }

    bool IsCareerProfilePastIntro(uint8_t* db) {
        if (!db) return false;
        uint8_t* prof = Game::MemField<uint8_t*>(db, Game::FEDBOff::kUserProfile0);
        if (!prof) return false;
        uint8_t bin = Game::MemField<uint8_t>(prof, Game::ProfileOff::kCurrentBin);
        uint32_t curCar = Game::MemField<uint32_t>(prof, Game::ProfileOff::kCurrentCar);
        // Blacklist bins 1..15 represent active Rockport Career; bin 16 without an owned car is D-Day intro
        if (bin >= 1 && bin <= 15) return true;
        return curCar != 0xFFFFFFFFu && curCar != 0u;
    }

    // Called from patched 0x00666EA3 inside BeginLoadingRegion (0x00666DE0):
    // Returns 1 when entering 2-player split-screen (QuickRace OR Co-op Career), else 0!
    int __cdecl Helper_GetRegionSplitMode() {
        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        if (!db) return 0;
        uint8_t modeMask = Game::MemField<uint8_t>(db, Game::FEDBOff::kGameMode);
        uint8_t numPl    = Game::MemField<uint8_t>(db, Game::FEDBOff::kNumPlayers);
        return ((modeMask & 0x05u) != 0 && numPl == 2) ? 1 : 0;
    }

    // Detoured at 0x00666DE0: GameFlowManager::BeginLoadingRegion (runs BEFORE LoadInGameSplitScreen,
    // CarLoader 2P mode, TrackStreamer 2P mode, Audio 2P listeners, and Sim::Init!)
    void __fastcall Hook_BeginLoadingRegion(void* gfSelf, void*) {
        Garage::GarageManager::EnsurePlayer1RestoredBeforeWorldOrSave();

        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        uint32_t gameMode = db ? Game::MemField<uint32_t>(db, Game::FEDBOff::kGameMode) : 0u;
        const bool inCareer = (gameMode & Game::kGameModeCareer) != 0;

        if (db && Core::ConfigurationManager::Get().enabled && inCareer && g_coopCareerEnabled && IsCareerProfilePastIntro(db)) {
            Game::MemField<uint8_t>(db, Game::FEDBOff::kNumPlayers) = 2;
            int p2Port = Input::InputRouter::GetPlayerIOModulePort(1);
            if (p2Port >= 0) {
                Game::MemField<int8_t>(db, Game::FEDBOff::kJoyPort1) = static_cast<int8_t>(p2Port);
            }
            Render::CameraManager::ApplySplitScreenNearCameras();
            g_sessionMode = Game::SessionMode::CoopCareerSplit;
            Core::Logger::Info(
                "BeginLoadingRegion: Configured 2-Player Co-op Career region (FEGameMode=0x%X, NumPlayers=2, P2Port=%d -> loading InGameSplitScreen.bun).",
                gameMode, p2Port);
        } else if (db && inCareer) {
            Game::MemField<uint8_t>(db, Game::FEDBOff::kNumPlayers) = 1;
            g_sessionMode = Game::SessionMode::SinglePlayer;
        }

        reinterpret_cast<void(__thiscall*)(void*)>(g_origBeginLoadRegion)(gfSelf);
    }

    // Detoured at 0x006595E0: EndUnloadRegion when leaving InGame back to FrontEnd
    void __fastcall Hook_EndUnloadRegion(void* gfSelf, void*) {
        reinterpret_cast<void(__thiscall*)(void*)>(g_origEndUnloadRegion)(gfSelf);
        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        if (db && (Game::MemField<uint32_t>(db, Game::FEDBOff::kGameMode) & Game::kGameModeCareer) != 0) {
            Game::MemField<uint8_t>(db, Game::FEDBOff::kNumPlayers) = 1;
            Render::CameraManager::RestoreSinglePlayerCamera();
        }
    }

    // Hooked at 0x00662ACF: StateBeginGameFlowLoadTrack -> Sim::Init(activityHash, userMode)
    void __cdecl Hook_SimInit(uint32_t activityHash, int userMode) {
        Garage::GarageManager::EnsurePlayer1RestoredBeforeWorldOrSave();

        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        uint32_t gameMode = db ? Game::MemField<uint32_t>(db, Game::FEDBOff::kGameMode) : 0u;
        bool inCareer = (gameMode & Game::kGameModeCareer) != 0;

        if (Core::ConfigurationManager::Get().enabled && inCareer && g_coopCareerEnabled && IsCareerProfilePastIntro(db)) {
            userMode = 1;
            Game::MemField<uint8_t>(db, Game::FEDBOff::kNumPlayers) = 2;
            int p2Port = Input::InputRouter::GetPlayerIOModulePort(1);
            if (p2Port >= 0) {
                Game::MemField<int8_t>(db, Game::FEDBOff::kJoyPort1) = static_cast<int8_t>(p2Port);
            }
            Render::CameraManager::ApplySplitScreenNearCameras();
            g_sessionMode = Game::SessionMode::CoopCareerSplit;
            Core::Logger::Info(
                "Entering Co-op Career Split-Screen session (activity=0x%08X, FEGameMode=0x%X, P2Port=%d).",
                activityHash, gameMode, p2Port);
        } else if (userMode == 1) {
            g_sessionMode = Game::SessionMode::QuickRaceSplit;
            Core::Logger::Info("Entering Quick Race Split-Screen session (activity=0x%08X).", activityHash);
        } else {
            g_sessionMode = Game::SessionMode::SinglePlayer;
        }

        Player::PlayerContext::ResetSessionEventState();
        Gameplay::RaceCoordinator::OnSessionReset();
        Gameplay::PursuitCoordinator::OnRaceOrSessionReset();
        ResetTriggerConsentState();
        g_lastTriggerHitSlot        = -1;
        g_lastTriggerHitTickMs      = 0;
        g_pendingLocFallbackUntilMs = 0;
        g_collisionVehicle[0] = nullptr;
        g_collisionVehicle[1] = nullptr;
        reinterpret_cast<void(__cdecl*)(uint32_t, int)>(g_origSimInit)(activityHash, userMode);
    }

    int __cdecl Hook_CareerGetUserMode() {
        int raw = Game::MemAt<int>(Addr::kSimUserMode);
        return CareerManager::EvaluateCareerAwareUserMode(g_sessionMode, raw, false);
    }

    // Hooked at 0x00480C16: UpdateCameraMovers(float dT)
    // Enables View(2)->Active during streaming prediction so TrackStreamer loads Rockport around BOTH players,
    // while automatically quieting slot 1 during .vp6 FMV / NIS scenes so movies never starve for streamer memory!
    void __cdecl Hook_UpdateCameraMovers(uint32_t dTBits) {
        uint8_t* v2 = Render::CameraManager::GetPlayerView(1);
        const auto* moverHead = v2 ? reinterpret_cast<const Render::EngineListNode*>(v2 + Game::EViewOff::kMoverList) : nullptr;
        bool v2HasMover = moverHead && moverHead->next && moverHead->next != moverHead;
        bool quietForMovie = CareerManager::IsMovieOrNisPlaying();

        bool tempActivateV2 = Core::ConfigurationManager::Get().enabled &&
                              Game::MemAt<int>(Addr::kSimUserMode) == 1 &&
                              v2 && v2HasMover && !quietForMovie &&
                              Game::MemField<int8_t>(v2, Game::EViewOff::kActive) == 0;

        if (tempActivateV2) {
            Game::MemField<int8_t>(v2, Game::EViewOff::kActive) = 1;
        }

        reinterpret_cast<void(__cdecl*)(uint32_t)>(g_origUpdateCamMovers)(dTBits);

        if (tempActivateV2) {
            Game::MemField<int8_t>(v2, Game::EViewOff::kActive) = 0;
        }
    }

    void UpdateFreeRoamSeparationAndRegroup() {
        g_separationMeters = 0.0f;
        if (Game::MemAt<int>(Addr::kSimUserMode) != 1 ||
            Game::MemAt<int>(Addr::kGameFlowState) != static_cast<int>(Game::FlowState::InGame)) {
            g_regroupHoldStart = 0;
            return;
        }

        Player::PlayerContext::RefreshEngineBindings();
        void* v1 = Player::PlayerContext::Get(0).Runtime().vehicle;
        void* v2 = Player::PlayerContext::Get(1).Runtime().vehicle;

        // Apply the optional collision override only after bindings become stable.
        // Track pointer changes so we do not call into the physics interface every frame.
        void* currentVehicles[Player::PlayerContext::kNumPlayers] = { v1, v2 };
        for (int i = 0; i < Player::PlayerContext::kNumPlayers; ++i) {
            if (currentVehicles[i] != g_collisionVehicle[i]) {
                if (currentVehicles[i]) {
                    VehicleManager::EnableFullCollisions(currentVehicles[i], true);
                }
                g_collisionVehicle[i] = currentVehicles[i];
            }
        }

        if (!v1 || !v2) return;

        float pos1[3]{}, pos2[3]{};
        if (!VehicleManager::GetVehiclePosition(v1, pos1) || !VehicleManager::GetVehiclePosition(v2, pos2)) {
            return;
        }

        float dx = pos1[0] - pos2[0];
        float dy = pos1[1] - pos2[1];
        float dz = pos1[2] - pos2[2];
        g_separationMeters = std::sqrt(dx * dx + dy * dy + dz * dz);

        // Optional manual regroup in Free Roam (never auto-teleports!)
        const int regroupVk = Core::ConfigurationManager::Get().manualRegroupKey;
        uint8_t* raceStatus = Game::MemAt<uint8_t*>(Addr::kGRaceStatusPtr);
        bool inActiveRace   = raceStatus && Game::MemField<void*>(raceStatus, 0x1968) != nullptr;
        if (regroupVk > 0 && !inActiveRace && !CareerManager::IsMovieOrNisPlaying()) {
            bool held = (GetAsyncKeyState(regroupVk) & 0x8000) != 0;
            DWORD now = GetTickCount();
            if (held) {
                if (g_regroupHoldStart == 0) {
                    g_regroupHoldStart = now;
                } else if (now - g_regroupHoldStart >= 900) {
                    VehicleManager::RegroupVehicleBehindLeader(v2, v1);
                    g_regroupHoldStart = now + 3000; // cooldown
                }
            } else {
                g_regroupHoldStart = 0;
            }
        }
    }
} // namespace

int CareerManager::EvaluateCareerAwareUserMode(Game::SessionMode mode, int rawSimUserMode, bool allowQuickRaceAI) {
    if (mode == Game::SessionMode::CoopCareerSplit) {
        return 0; // Unlock full Career triggers, AI opponents, rankings, milestones, and post-race flow!
    }
    if (mode == Game::SessionMode::QuickRaceSplit && allowQuickRaceAI) {
        return 0;
    }
    return rawSimUserMode;
}

int CareerManager::ChooseTriggerAnchorPlayer(int lastHitSlot, uint32_t elapsedMs, bool p1Valid, bool p2Valid) {
    if (lastHitSlot == 1 && elapsedMs <= 250u && p2Valid) return 1;
    if (lastHitSlot == 0 && elapsedMs <= 250u && p1Valid) return 0;
    return p1Valid ? 0 : (p2Valid ? 1 : -1);
}

bool CareerManager::EvaluateTriggerConsent(
    CoopTriggerConsentState& st,
    bool p1Inside, bool p2Inside,
    bool p1AgreeEdge, bool p2AgreeEdge,
    bool p1CancelEdge, bool p2CancelEdge) {
    st.playerInside[0] = p1Inside;
    st.playerInside[1] = p2Inside;

    if (!p1Inside && !p2Inside) {
        st.playerAgreed[0] = false;
        st.playerAgreed[1] = false;
        st.committed       = false;
        return false;
    }

    if (p1CancelEdge) st.playerAgreed[0] = false;
    if (p2CancelEdge) st.playerAgreed[1] = false;

    if (p1AgreeEdge) st.playerAgreed[0] = !st.playerAgreed[0];
    if (p2AgreeEdge) st.playerAgreed[1] = !st.playerAgreed[1];

    const bool mutualVote = st.playerAgreed[0] && st.playerAgreed[1];
    const bool bothInsideConfirm =
        p1Inside && p2Inside && (p1AgreeEdge || p2AgreeEdge || st.playerAgreed[0] || st.playerAgreed[1]);

    if (mutualVote || bothInsideConfirm) {
        st.committed = true;
        return true;
    }
    return false;
}

const CoopTriggerConsentState& CareerManager::GetFreeRoamTriggerState() {
    return g_triggerConsent;
}

FreeRoamTriggerKind CareerManager::LastCommittedTriggerKind() {
    return g_lastCommittedKind;
}

void CareerManager::InstallLateHooks() {
    g_coopCareerEnabled = Core::ConfigurationManager::Get().autoEnableCoopCareer;

    uintptr_t o;
    if ((o = Core::HookManager::HookCall("LoadTrack::SimInit", Addr::kCallSimInit, reinterpret_cast<void*>(&Hook_SimInit), Addr::kFnSimInit))) {
        g_origSimInit = o;
    }
    if ((o = Core::HookManager::HookCall("UpdateCameraMovers", Addr::kCallUpdateCamMovers, reinterpret_cast<void*>(&Hook_UpdateCameraMovers), Addr::kFnUpdateCamMovers))) {
        g_origUpdateCamMovers = o;
    }

    // Redirect Career-hostile Sim::GetUserMode sites so Career Free Roam + Career Races + Post-Race work in 2P!
    // (Note: kCallUserModeCalcRank @ 0x006058B0 is detoured directly by RaceCoordinator::Hook_CalculateRanking.)
    const uintptr_t careerSites[] = {
        Addr::kCallUserModeGManager,
        Addr::kCallUserModeIsSplit,
        Addr::kCallUserModePostRace,
        Addr::kCallUserModeHandoff,
        Addr::kCallUserModePostClean,
        0x0054277D,
        0x0054FE03,
    };
    for (uintptr_t site : careerSites) {
        Core::HookManager::HookCall("CareerAwareGetUserMode", site, reinterpret_cast<void*>(&Hook_CareerGetUserMode), Addr::kFnSimGetUserMode);
    }

    // CRITICAL FIX for 0x0059EB03 & 0x005B7EE7 HUD_Player1.fng / Minimap crash + Career Split-Screen:
    // 1) Hook BeginLoadingRegion (0x00666DE0) & EndUnloadRegion (0x006595E0) so db->NumPlayers == 2 BEFORE
    //    region bundles, CarLoader 2P mode, TrackStreamer 2P mode, and Audio 2P listeners initialize!
    Core::HookManager::CreateDetour("GameFlow::BeginLoadingRegion", 0x00666DE0, reinterpret_cast<void*>(&Hook_BeginLoadingRegion), &g_origBeginLoadRegion);
    Core::HookManager::CreateDetour("GameFlow::EndUnloadRegion",    0x006595E0, reinterpret_cast<void*>(&Hook_EndUnloadRegion),    &g_origEndUnloadRegion);

    // 2) Patch 0x00666EA3 (11 bytes: mov eax, [0x0091CF90]; test [eax+0x12C], bl) -> call Helper_GetRegionSplitMode; jmp 0x00666EBE
    const uint8_t expRegSplit[11] = { 0xA1, 0x90, 0xCF, 0x91, 0x00, 0x84, 0x98, 0x2C, 0x01, 0x00, 0x00 };
    uint8_t repRegSplit[11]       = { 0xE8, 0, 0, 0, 0, 0xEB, 0x14, 0x90, 0x90, 0x90, 0x90 };
    int32_t relHelper = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&Helper_GetRegionSplitMode) - (0x00666EA3 + 5));
    std::memcpy(repRegSplit + 1, &relHelper, 4);
    Core::HookManager::PatchBytes("CareerRegionCarLoaderSplit", 0x00666EA3, repRegSplit, expRegSplit, 11);

    // 3) Widen FEGameMode split-screen checks from 0x04 (QuickRace) to 0x05 (QuickRace | Career):
    //    Single-player Career remains 100% untouched because all sites also check db->NumPlayers == 2!
    const uint8_t expEaxMode4[7] = { 0xF6, 0x80, 0x2C, 0x01, 0x00, 0x00, 0x04 };
    const uint8_t repEaxMode5[7] = { 0xF6, 0x80, 0x2C, 0x01, 0x00, 0x00, 0x05 };
    Core::HookManager::PatchBytes("CareerLoadSplitScreenBun",  0x00666BEE, repEaxMode5, expEaxMode4, 7);
    Core::HookManager::PatchBytes("CareerTrackStreamerSplit",  0x00659575, repEaxMode5, expEaxMode4, 7);
    Core::HookManager::PatchBytes("CareerAudioSplitListeners", 0x004D16A7, repEaxMode5, expEaxMode4, 7);
    Core::HookManager::PatchBytes("CareerIsSplitSessionFlag",  0x0064B050, repEaxMode5, expEaxMode4, 7);
    Core::HookManager::PatchBytes("CareerFEInputSplitA",       0x005592C2, repEaxMode5, expEaxMode4, 7);
    Core::HookManager::PatchBytes("CareerFEInputSplitB",       0x0055945C, repEaxMode5, expEaxMode4, 7);

    const uint8_t expEcxMode4[7] = { 0xF6, 0x81, 0x2C, 0x01, 0x00, 0x00, 0x04 };
    const uint8_t repEcxMode5[7] = { 0xF6, 0x81, 0x2C, 0x01, 0x00, 0x00, 0x05 };
    Core::HookManager::PatchBytes("CareerFEDBIsSplitScreen",   0x00469120, repEcxMode5, expEcxMode4, 7);

    const uint8_t expEdiMode4[7] = { 0xF6, 0x87, 0x2C, 0x01, 0x00, 0x00, 0x04 };
    const uint8_t repEdiMode5[7] = { 0xF6, 0x87, 0x2C, 0x01, 0x00, 0x00, 0x05 };
    Core::HookManager::PatchBytes("CareerHudSplitFlag",        0x00590069, repEdiMode5, expEdiMode4, 7);

    // 4) Attach Engage_Mechanic to Split-Screen P1 HUD + track P1/P2 trigger attribution + hook IEngageable!
    if ((o = Core::HookManager::HookCall("LocalPlayer::FEngHudCtor", Addr::kCallFEngHudCtor, reinterpret_cast<void*>(&Hook_FEngHudCtor), Addr::kFnFEngHudCtor))) {
        g_origFEngHudCtor = o;
    }
    Core::HookManager::CreateDetour("Script::PlayerIsLocal", Addr::kFnScriptPlayerIsLocal, reinterpret_cast<void*>(&Hook_ScriptPlayerIsLocal), &g_origScriptPlayerIsLocal);

    if ((o = Core::HookManager::HookVtableSlot("IEngageable::CanEngage", Addr::kVtblEngageableCanEngage, reinterpret_cast<void*>(&Hook_CanEngage), 0x00569030))) {
        g_origCanEngage = o;
    }
    if ((o = Core::HookManager::HookVtableSlot("IEngageable::SetLocTrigger", Addr::kVtblEngageableSetLoc, reinterpret_cast<void*>(&Hook_SetLocationTrigger), 0x0057BDE0))) {
        g_origSetLocTrigger = o;
    }
    if ((o = Core::HookManager::HookVtableSlot("IEngageable::SetEventTrigger", Addr::kVtblEngageableSetEvent, reinterpret_cast<void*>(&Hook_SetEventTrigger), 0x0057BD10))) {
        g_origSetEventTrigger = o;
    }
    if ((o = Core::HookManager::HookVtableSlot("IEngageable::ClearTrigger", Addr::kVtblEngageableClear, reinterpret_cast<void*>(&Hook_ClearTrigger), 0x0057BEA0))) {
        g_origClearTrigger = o;
    }
    if ((o = Core::HookManager::HookVtableSlot("IEngageable::DoLocTransition", Addr::kVtblEngageableCommitLoc, reinterpret_cast<void*>(&Hook_DoLocationTransition), 0x0058C640))) {
        g_origCommitLocTransition = o;
    }

    Core::Logger::Info("CareerManager hooks installed (Co-op Career auto-enable=%d, InGameSplitScreen.bun & Free Roam Triggers enabled).", g_coopCareerEnabled ? 1 : 0);
}

void CareerManager::OnFrameTick() {
    if (!Core::ConfigurationManager::Get().enabled) return;
    if (Game::MemAt<int>(Addr::kGameFlowState) == static_cast<int>(Game::FlowState::FrontEnd)) {
        g_separationMeters = 0.0f;
        g_pendingLocFallbackUntilMs = 0;
        ResetTriggerConsentState();
    }
    UpdateFreeRoamSeparationAndRegroup();
    UpdateFreeRoamTriggerConsent();
}

Game::SessionMode CareerManager::CurrentSessionMode() {
    return g_sessionMode;
}

bool CareerManager::IsCoopCareerSplitActive() {
    return g_sessionMode == Game::SessionMode::CoopCareerSplit && Game::MemAt<int>(Addr::kSimUserMode) == 1;
}

bool CareerManager::IsAnySplitScreenActive() {
    return Game::MemAt<int>(Addr::kSimUserMode) == 1;
}

bool CareerManager::IsCoopCareerModeEnabled() {
    return g_coopCareerEnabled;
}

void CareerManager::SetCoopCareerModeEnabled(bool enabled) {
    g_coopCareerEnabled = enabled;
    Core::Logger::Info("Co-op Career mode toggled -> %s", enabled ? "ENABLED" : "SINGLE-PLAYER");
}

bool CareerManager::IsMovieOrNisPlaying() {
    if (Game::MemAt<uint8_t>(0x0091CF68) != 0) return true;      // InGameAnyMovie.fng / PlayInGameMovie active
    if (Game::MemAt<void*>(Addr::kActiveNISPtr) != nullptr) return true; // Active NIS scene
    uint8_t* gm = Game::MemAt<uint8_t*>(Addr::kGManagerPtr);
    if (gm && gm[0x2B4] != 0) return true;
    return false;
}

float CareerManager::CurrentPlayerSeparationMeters() {
    return g_separationMeters;
}

bool CareerManager::IsSeparationNoticeActive() {
    int thresh = Core::ConfigurationManager::Get().distanceNoticeMeters;
    return thresh > 0 && g_separationMeters >= static_cast<float>(thresh);
}

} // namespace Coop::World
