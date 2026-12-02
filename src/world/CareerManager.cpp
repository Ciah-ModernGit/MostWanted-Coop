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
#include "world/VehicleManager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cmath>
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
    const uintptr_t careerSites[] = {
        Addr::kCallUserModeGManager,
        Addr::kCallUserModeIsSplit,
        Addr::kCallUserModeCalcRank,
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

    Core::Logger::Info("CareerManager hooks installed (Co-op Career auto-enable=%d, InGameSplitScreen.bun enabled).", g_coopCareerEnabled ? 1 : 0);
}

void CareerManager::OnFrameTick() {
    if (!Core::ConfigurationManager::Get().enabled) return;
    if (Game::MemAt<int>(Addr::kGameFlowState) == static_cast<int>(Game::FlowState::FrontEnd)) {
        g_separationMeters = 0.0f;
    }
    UpdateFreeRoamSeparationAndRegroup();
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
