#include "garage/GarageManager.h"
#include "garage/SplitCarSelect.h"
#include "garage/SplitCustomizeShop.h"
#include "garage/SplitCustomizeShop.h"
#include "core/ConfigurationManager.h"
#include "core/HookManager.h"
#include "core/Logger.h"
#include "game/GameAddresses.h"
#include "game/GameTypes.h"
#include "player/PlayerContext.h"
#include "save/SaveManager.h"
#include "ui/NativeUIManager.h"
#include "world/CareerManager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdio>
#include <cstring>

namespace Coop::Garage {

namespace {
    constexpr uintptr_t kFnBuildProfileSaveBuffer = 0x0058FD10;

    int   g_activeShopPlayer     = 0; // 0 = Player 1, 1 = Player 2
    bool  g_p1SyncedOnce         = false;
    bool  g_p2Initialized        = false;
    bool  g_prevSwitchKey        = false;
    char  g_syncedProfileName[33] = {};
    void* g_origBuildSaveBuf     = nullptr;

    uint8_t* GetCareerProfile0() {
        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        if (!db) return nullptr;
        uint32_t gm = Game::MemField<uint32_t>(db, Game::FEDBOff::kGameMode);
        if ((gm & Game::kGameModeCareer) == 0) return nullptr;
        return Game::MemField<uint8_t*>(db, Game::FEDBOff::kUserProfile0);
    }

    bool StableHasAnyStockEntries(const Game::FEPlayerCarDBBlob& blob) {
        for (int i = 0; i < 200; ++i) {
            const auto* rec = blob.CarRecordAt(i);
            if (rec && rec->handle != 0xFFFFFFFFu && rec->vehicleKey != 0xFFFFFFFFu && rec->vehicleKey != 0) {
                return true;
            }
        }
        return false;
    }

    void InitializePlayer2StarterFromProfile0(uint8_t* prof) {
        if (!prof) return;
        auto& p2 = Player::PlayerContext::Get(1);
        if (!StableHasAnyStockEntries(p2.CarStable())) {
            GarageManager::BuildCleanPlayer2StableFromTemplate(prof + Game::ProfileOff::kCarStable, &p2.CarStable());
            const auto& p1 = Player::PlayerContext::Get(0);
            if (p1.CurrentCarHandle() != 0xFFFFFFFFu) {
                for (int i = 0; i < 200; ++i) {
                    const auto* srcRec = p1.CarStable().CarRecordAt(i);
                    if (srcRec && srcRec->handle == p1.CurrentCarHandle()) {
                        auto* dstRec = p2.CarStable().CarRecordAt(i);
                        *dstRec = *srcRec;
                        if (srcRec->customization < 75 && p1.CarStable().CustomizationAt(srcRec->customization)) {
                            *p2.CarStable().CustomizationAt(srcRec->customization) =
                                *p1.CarStable().CustomizationAt(srcRec->customization);
                        }
                        if (srcRec->careerHandle < 25 &&
                            p1.CarStable().CareerRecordAt(srcRec->careerHandle) &&
                            p2.CarStable().CareerRecordAt(srcRec->careerHandle)) {
                            *p2.CarStable().CareerRecordAt(srcRec->careerHandle) =
                                *p1.CarStable().CareerRecordAt(srcRec->careerHandle);
                        }
                        p2.SetCurrentCarHandle(srcRec->handle);
                        break;
                    }
                }
            }
            GarageManager::SanitizeCareerRecords(&p2.CarStable());
        }
        g_p2Initialized = true;
    }

    void CaptureFromProfile0IntoContext(int playerIdx, uint8_t* prof) {
        if (!prof) return;
        auto& ctx = Player::PlayerContext::Get(playerIdx);
        if (playerIdx == 0) {
            char nameBuf[33] = {};
            std::memcpy(nameBuf, prof + Game::ProfileOff::kName, 32);
            if (nameBuf[0]) ctx.SetAlias(nameBuf);
        }
        ctx.SetCurrentCarHandle(Game::MemField<uint32_t>(prof, Game::ProfileOff::kCurrentCar));
        ctx.SetCash(Game::MemField<int32_t>(prof, Game::ProfileOff::kCurrentCash));
        std::memcpy(&ctx.CarStable(), prof + Game::ProfileOff::kCarStable, Game::ProfileOff::kCarStableSize);
    }

    void WriteContextToProfilePtr(int playerIdx, uint8_t* prof) {
        if (!prof) return;
        const auto& ctx = Player::PlayerContext::Get(playerIdx);
        Game::MemField<uint32_t>(prof, Game::ProfileOff::kCurrentCar) = ctx.CurrentCarHandle();
        Game::MemField<int32_t>(prof, Game::ProfileOff::kCurrentCash) = ctx.Cash();
        std::memcpy(prof + Game::ProfileOff::kCarStable, &ctx.CarStable(), Game::ProfileOff::kCarStableSize);
        GarageManager::SanitizeCareerRecords(prof + Game::ProfileOff::kCarStable);
    }

    // Intercept vanilla BuildProfileSaveBuffer @ 0x0058FD10 (__thiscall, 2 args) so Player 2's state NEVER leaks into P1's vanilla save!
    int __fastcall Hook_BuildProfileSaveBuffer(void* self, void*, void* outBuf, uint32_t bufSize) {
        GarageManager::EnsurePlayer1RestoredBeforeWorldOrSave();
        using OrigFn = int(__thiscall*)(void*, void*, uint32_t);
        return reinterpret_cast<OrigFn>(g_origBuildSaveBuf)(self, outBuf, bufSize);
    }
} // namespace

void GarageManager::BuildCleanPlayer2StableFromTemplate(const void* p1StableBytes, void* outP2StableBytes) {
    if (!p1StableBytes || !outP2StableBytes) return;
    std::memcpy(outP2StableBytes, p1StableBytes, sizeof(Game::FEPlayerCarDBBlob));
    auto* p2 = static_cast<Game::FEPlayerCarDBBlob*>(outP2StableBytes);

    // Keep stock Car Lot & preset templates intact (handle 0..80), while clearing Player 1's
    // Career-owned cars (filterBits & 0x00000002 = Career Garage owned!) so Player 2 has an
    // independent Career garage when cloning from a vanilla template without a dedicated coop_career.sav.
    for (int i = 0; i < 200; ++i) {
        Game::FECarRecord* rec = p2->CarRecordAt(i);
        if (!rec || rec->handle == 0xFFFFFFFFu) continue;
        const bool isCareerOwned = (rec->filterBits & 0x00000002u) != 0;
        if (isCareerOwned) {
            if (rec->customization < 75 && rec->customization >= 31) {
                std::memset(p2->CustomizationAt(rec->customization), 0xFF, sizeof(Game::FECustomizationRecord));
            }
            if (rec->careerHandle < 25) {
                std::memset(p2->raw + 200 * sizeof(Game::FECarRecord) + 75 * sizeof(Game::FECustomizationRecord) +
                            rec->careerHandle * sizeof(Game::FECareerRecord), 0xFF, sizeof(Game::FECareerRecord));
            }
            rec->handle        = 0xFFFFFFFFu;
            rec->feKey         = 0xFFFFFFFFu;
            rec->vehicleKey    = 0xFFFFFFFFu;
            rec->filterBits    = 0;
            rec->customization = 0xFF;
            rec->careerHandle  = 0xFF;
        }
    }
}

void GarageManager::SanitizeCareerRecords(void* stableBytes) {
    if (!stableBytes) return;
    auto* blob = static_cast<Game::FEPlayerCarDBBlob*>(stableBytes);
    for (int i = 0; i < 200; ++i) {
        Game::FECarRecord* rec = blob->CarRecordAt(i);
        if (!rec || rec->handle == 0xFFFFFFFFu) continue;
        if ((rec->filterBits & 0x00000002u) == 0) continue;

        if (rec->careerHandle >= 25) {
            rec->careerHandle = 24;
        }
        Game::FECareerRecord* kRec = blob->CareerRecordAt(rec->careerHandle);
        if (kRec && kRec->raw[0] != rec->careerHandle) {
            std::memset(kRec->raw, 0, sizeof(kRec->raw));
            kRec->raw[0] = rec->careerHandle;
            kRec->raw[2] = 3; // 3 impound strikes remaining
        }
    }
}

void GarageManager::InstallLateHooks() {
    Save::SaveManager::Initialize();
    Save::SaveManager::Load();

    Core::HookManager::CreateDetour(
        "BuildProfileSaveBuffer",
        kFnBuildProfileSaveBuffer,
        reinterpret_cast<void*>(&Hook_BuildProfileSaveBuffer),
        &g_origBuildSaveBuf);

    SplitCarSelect::InstallLateHooks();
    SplitCustomizeShop::InstallLateHooks();
    Core::Logger::Info("GarageManager initialized (isolated P1/P2 stables, Split Car Select & Simultaneous Customize Shop ready).");
}

void GarageManager::EnsureSyncedWithActiveProfile() {
    uint8_t* prof = GetCareerProfile0();
    if (!prof) return;

    char nameBuf[33] = {};
    std::memcpy(nameBuf, prof + Game::ProfileOff::kName, 32);
    if (!nameBuf[0]) return;

    if (_stricmp(nameBuf, g_syncedProfileName) == 0 && g_p1SyncedOnce && g_p2Initialized) {
        return;
    }

    strncpy_s(g_syncedProfileName, sizeof(g_syncedProfileName), nameBuf, _TRUNCATE);
    g_activeShopPlayer = 0;

    const bool loadedDedicated = Save::SaveManager::SwitchProfile(nameBuf);
    CaptureFromProfile0IntoContext(0, prof);
    g_p1SyncedOnce = true;

    auto& p2 = Player::PlayerContext::Get(1);
    if (loadedDedicated && StableHasAnyStockEntries(p2.CarStable())) {
        g_p2Initialized = true;
        Core::Logger::Info(
            "GarageManager synced profile '%s': P1($%d, car=0x%08X) P2($%d, car=0x%08X) [from coop_career.sav]",
            nameBuf,
            Player::PlayerContext::Get(0).Cash(), Player::PlayerContext::Get(0).CurrentCarHandle(),
            p2.Cash(), p2.CurrentCarHandle());
    } else {
        InitializePlayer2StarterFromProfile0(prof);
        Save::SaveManager::Save();
        Core::Logger::Info(
            "GarageManager initialized new Co-op profile '%s': P1($%d, car=0x%08X) P2($%d, car=0x%08X)",
            nameBuf,
            Player::PlayerContext::Get(0).Cash(), Player::PlayerContext::Get(0).CurrentCarHandle(),
            p2.Cash(), p2.CurrentCarHandle());
    }
}

void GarageManager::CaptureProfile0IntoContext(int playerIdx) {
    if (uint8_t* prof = GetCareerProfile0()) {
        CaptureFromProfile0IntoContext(playerIdx, prof);
    }
}

void GarageManager::ApplyContextIntoProfile0(int playerIdx) {
    if (uint8_t* prof = GetCareerProfile0()) {
        WriteContextToProfilePtr(playerIdx, prof);
    }
}

void GarageManager::SetActiveShopPlayerIndex(int playerIdx) {
    g_activeShopPlayer = (playerIdx <= 0) ? 0 : 1;
}

bool GarageManager::IsInCareerGarageOrShopMenu() {
    int flow = Game::MemAt<int>(Addr::kGameFlowState);
    if (flow != static_cast<int>(Game::FlowState::FrontEnd) &&
        flow != static_cast<int>(Game::FlowState::InGame)) {
        return false;
    }
    uint8_t* prof = GetCareerProfile0();
    if (!prof) return false;

    // In Career FrontEnd (Safe House / Resume Career) OR in-world CarLot / SafeHouse / Customize overlay!
    if (flow == static_cast<int>(Game::FlowState::FrontEnd)) {
        return true;
    }
    // Check if an interactive FE menu package (SafeHouse, CarLot, Customize) is open on top of InGame
    void* cFEng = Game::MemAt<void*>(Addr::kFEngInstancePtr);
    if (!cFEng) return false;
    // Pause / Shop overlays increment pause/FE active screen state; check top package name if readable
    const char* topPkg = Game::MemField<const char*>(cFEng, 0x0C);
    if (!topPkg) return false;
    return (std::strstr(topPkg, "SafeHouse") != nullptr) ||
           (std::strstr(topPkg, "CarLot") != nullptr)    ||
           (std::strstr(topPkg, "Customize") != nullptr) ||
           (std::strstr(topPkg, "Garage") != nullptr);
}

bool GarageManager::SwitchActiveShopPlayer() {
    uint8_t* prof = GetCareerProfile0();
    if (!prof) return false;

    EnsureSyncedWithActiveProfile();

    // 1. Save current active shop player's edits from Profile0 into their PlayerContext
    CaptureFromProfile0IntoContext(g_activeShopPlayer, prof);

    // 2. Toggle active player (0 <-> 1) and load target player's garage/cash/car into Profile0
    g_activeShopPlayer = 1 - g_activeShopPlayer;
    WriteContextToProfilePtr(g_activeShopPlayer, prof);

    // 3. Persist Co-op save immediately
    Save::SaveManager::Save();

    const auto& nowActive = Player::PlayerContext::Get(g_activeShopPlayer);
    char banner[128] = {};
    std::snprintf(
        banner, sizeof(banner),
        "GARAGE / SHOP ACTIVE: PLAYER %d ($%d)",
        g_activeShopPlayer + 1, nowActive.Cash());
    UI::NativeUIManager::ShowBannerNotice(banner, 3500);

    Core::Logger::Info(
        "Switched active Career Garage/Shop context to Player %d (cash=$%d, carHandle=0x%08X).",
        g_activeShopPlayer + 1, nowActive.Cash(), nowActive.CurrentCarHandle());
    return true;
}

void GarageManager::EnsurePlayer1RestoredBeforeWorldOrSave() {
    uint8_t* prof = GetCareerProfile0();
    if (!prof) return;

    EnsureSyncedWithActiveProfile();

    if (g_activeShopPlayer == 1) {
        // Save Player 2's latest purchases/customizations first, then restore Player 1 to Profile0!
        CaptureFromProfile0IntoContext(1, prof);
        g_activeShopPlayer = 0;
        WriteContextToProfilePtr(0, prof);
        Save::SaveManager::Save();
        Core::Logger::Info("Restored Player 1 context to Profile0 and saved Player 2 garage to coop_career.sav.");
    } else {
        CaptureFromProfile0IntoContext(0, prof);
        g_p1SyncedOnce = true;
        Save::SaveManager::Save();
    }
}

void GarageManager::AwardPlayer2Cash(int32_t amount, const char* reason) {
    if (amount <= 0) return;
    auto& p2 = Player::PlayerContext::Get(1);
    p2.AddCash(amount);
    Save::SaveManager::Save();
    Core::Logger::Info("Awarded $%d to Player 2 (%s) -> new balance $%d.", amount, reason ? reason : "Co-op event", p2.Cash());
}

void GarageManager::OnFrameTick() {
    if (!Core::ConfigurationManager::Get().enabled) return;

    // Auto-restore P1 whenever gameplay transitions out of menus into Driving (flow == 6) and no shop overlay is open
    int flow = Game::MemAt<int>(Addr::kGameFlowState);
    if (flow == static_cast<int>(Game::FlowState::Loading1) ||
        flow == static_cast<int>(Game::FlowState::Loading2)) {
        if (g_activeShopPlayer == 1) {
            EnsurePlayer1RestoredBeforeWorldOrSave();
        }
        return;
    }

    EnsureSyncedWithActiveProfile();
    SplitCarSelect::OnFrameTick();
    SplitCustomizeShop::OnFrameTick();

    // When dual independent Split Car Select or Split Customize Shop is active, they handle switching directly!
    if (SplitCarSelect::IsActive() || SplitCustomizeShop::IsActive()) {
        g_prevSwitchKey = false;
        return;
    }

    int switchVk = Core::ConfigurationManager::Get().shopSwitchPlayerKey;
    if (switchVk <= 0) return;

    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    bool focused = (pid == GetCurrentProcessId());

    bool altHeld = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    bool down = focused && !altHeld && (GetAsyncKeyState(switchVk) & 0x8000) != 0;
    if (down && !g_prevSwitchKey && IsInCareerGarageOrShopMenu()) {
        SwitchActiveShopPlayer();
    }
    g_prevSwitchKey = down;
}

int GarageManager::ActiveShopPlayerIndex() {
    return g_activeShopPlayer;
}

} // namespace Coop::Garage
