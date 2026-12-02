#include "garage/SplitCustomizeShop.h"
#include "garage/GarageManager.h"
#include "core/ConfigurationManager.h"
#include "core/HookManager.h"
#include "core/Logger.h"
#include "game/GameAddresses.h"
#include "game/GameTypes.h"
#include "input/InputRouter.h"
#include "player/PlayerContext.h"
#include "save/SaveManager.h"
#include "ui/NativeUIManager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdio>
#include <cstring>

namespace Coop::Garage {

namespace {
    constexpr uintptr_t kFnIsPackageLoaded   = 0x00516B50; // bool __thiscall(void* cFEng, const char* pkg)
    constexpr uintptr_t kFnFindScreenByPkg   = 0x00591E90; // void* __cdecl(const char* pkg)
    constexpr uintptr_t kFnGarageIsCarLoaded = 0x007A1FF0; // bool __thiscall(void* garageMain)
    constexpr uintptr_t kFnRideInfoCtor      = 0x0050DE20; // void __thiscall(void* rideInfo)
    constexpr uintptr_t kFnGetUserProfile    = 0x004061B0; // void* __thiscall(void* feDb, int idx)
    constexpr uintptr_t kFnBuildRideInfo     = 0x005910E0; // void __thiscall(void* prof, uint32_t carHandle, int pl, void* rideInfo)
    constexpr uintptr_t kFnShowRideInfo      = 0x007A9DB0; // void __cdecl(void* rideInfo, int a1, int a2)

    // CustomizeMain NotificationMessage IDs
    constexpr uint32_t kMsgTick          = 0xC98356BAu;
    constexpr uint32_t kMsgPadBack       = 0x911AB364u;
    constexpr uint32_t kMsgOutroAnimDone = 0xE1FDE1D1u;

    // DBCarPart attribute hashes verified in speed.exe v1.3
    constexpr uint32_t kAttrLanguageHash = 0x4732DA07u;
    constexpr uint32_t kAttrSpeechColour = 0xD68A7BABu;
    constexpr uint32_t kAttrBrandName    = 0xEBB03E66u;
    constexpr uint32_t kAttrCost         = 0x0013FFF8u;

    // Paint brand hashes (from 0x007B6542)
    constexpr uint32_t kBrandGloss       = 0x02DAAB07u;
    constexpr uint32_t kBrandMetallic    = 0x03437A52u;
    constexpr uint32_t kBrandPearl       = 0x03797533u;
    constexpr uint32_t kBrandMatte       = 0x0000DA27u;

    struct SubCatDef {
        const char* name;
        int         slotOrPhysId;
        int         basePrice;
    };

    constexpr SubCatDef kPerfSubCats[7] = {
        { "ENGINE",         4, 0 },
        { "TRANSMISSION",   3, 0 },
        { "SUSPENSION",     2, 0 },
        { "NITROUS",        6, 0 },
        { "TIRES",          0, 0 },
        { "BRAKES",         1, 0 },
        { "TURBO / SUPER",  5, 0 },
    };

    constexpr SubCatDef kPartsSubCats[5] = {
        { "BODY KITS",      0x18, 5000 },
        { "SPOILERS",       0x2D, 2500 },
        { "RIMS",           0x43, 3000 },
        { "HOODS",          0x40, 2000 },
        { "ROOF SCOOPS",    0x3F, 1500 },
    };

    constexpr SubCatDef kVisualsSubCats[6] = {
        { "BASE PAINT",     0x4D, 1000 },
        { "RIM PAINT",      0x4F,  500 },
        { "VINYLS",         0x4E, 1500 },
        { "VINYL COLOR 1",  0x50,  500 },
        { "VINYL COLOR 2",  0x51,  500 },
        { "WINDOW TINT",    0x84,  750 },
    };

    struct NavRepeatTracker {
        bool  prev[6]     = {}; // Up, Down, Left, Right, Accept, Back
        DWORD holdStart[4] = {};
        DWORD lastFire[4]  = {};

        void Reset() {
            std::memset(this, 0, sizeof(*this));
        }

        void PollEdges(const bool down[6], DWORD now, bool outEdge[6]) {
            constexpr DWORD kInitDelay = 320u;
            constexpr DWORD kRepeatMs  = 95u;
            for (int i = 0; i < 6; ++i) {
                outEdge[i] = false;
                if (down[i]) {
                    if (!prev[i]) {
                        outEdge[i] = true;
                        if (i < 4) {
                            holdStart[i] = now;
                            lastFire[i]  = now;
                        }
                    } else if (i < 4 && holdStart[i] != 0 &&
                               (now - holdStart[i]) >= kInitDelay &&
                               (now - lastFire[i]) >= kRepeatMs) {
                        outEdge[i]  = true;
                        lastFire[i] = now;
                    }
                } else if (i < 4) {
                    holdStart[i] = 0;
                    lastFire[i]  = 0;
                }
                prev[i] = down[i];
            }
        }
    };

    SplitCustomizeShopState     g_state{};
    PlayerCustomizePanelState   g_panels[2]{};
    Game::FECustomizationRecord g_committedCust[2]{};
    bool                        g_hasCommittedCust[2] = { false, false };
    NavRepeatTracker            g_navTrackers[2]{};

    int       g_pendingRestoreSlot = -1;
    uint8_t*  g_activeMainScreen   = nullptr;
    bool      g_forwardingExit     = false;
    uintptr_t g_origMainDtor       = 0x007C3A10;
    uintptr_t g_origMainNotify     = 0x007BFD30;

    bool HasWindowFocus() {
        HWND fg = GetForegroundWindow();
        if (!fg) return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        return pid == GetCurrentProcessId();
    }

    bool IsVkDown(int vk) {
        return vk > 0 && vk < 256 && (GetAsyncKeyState(vk) & 0x8000) != 0;
    }

    bool IsActionKeyDown(int playerIdx, int row) {
        for (int s = 0; s < 2; ++s) {
            if (IsVkDown(Input::InputRouter::GetPlayerActionVk(playerIdx, row, s))) {
                return true;
            }
        }
        return false;
    }

    bool IsPackageLoaded(const char* pkgName) {
        void* cFEng = Game::MemAt<void*>(Addr::kFEngInstancePtr);
        if (!cFEng || !pkgName) return false;
        return reinterpret_cast<bool(__thiscall*)(void*, const char*)>(kFnIsPackageLoaded)(cFEng, pkgName);
    }

    bool IsInCareerCustomizeMainContext() {
        if (!Core::ConfigurationManager::Get().enabled) return false;
        if (Game::MemAt<int>(Addr::kGameFlowState) != static_cast<int>(Game::FlowState::FrontEnd)) return false;
        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        if (!db) return false;
        const uint32_t gm = Game::MemField<uint32_t>(db, Game::FEDBOff::kGameMode);
        if ((gm & Game::kGameModeCareer) == 0) return false;
        return IsPackageLoaded("GarageMain.fng") && IsPackageLoaded("CustomizeMain.fng");
    }

    bool IsGarageCarLoaded() {
        if (!IsPackageLoaded("GarageMain.fng")) return false;
        void* garage = reinterpret_cast<void*(__cdecl*)(const char*)>(kFnFindScreenByPkg)("GarageMain.fng");
        return garage && reinterpret_cast<bool(__thiscall*)(void*)>(kFnGarageIsCarLoaded)(garage);
    }

    bool IsDialogLoaded() {
        return IsPackageLoaded("Showcase.fng") ||
               IsPackageLoaded("Dialog.fng") ||
               IsPackageLoaded("UI_Dialog.fng") ||
               IsPackageLoaded("UI_Dialog_Small.fng") ||
               IsPackageLoaded("DialogInterface.fng");
    }

    void Trigger3DCarPreviewFromProfile0(uint32_t carHandle) {
        if (carHandle == 0xFFFFFFFFu) return;
        void* db = Game::MemAt<void*>(Addr::kFEDatabasePtr);
        if (!db) return;
        void* prof0 = reinterpret_cast<void*(__thiscall*)(void*, int)>(kFnGetUserProfile)(db, 0);
        if (!prof0) return;

        alignas(16) uint8_t rideInfo[0x340] = {};
        reinterpret_cast<void(__thiscall*)(void*)>(kFnRideInfoCtor)(rideInfo);
        reinterpret_cast<void(__thiscall*)(void*, uint32_t, int, void*)>(kFnBuildRideInfo)(prof0, carHandle, 0, rideInfo);
        reinterpret_cast<void(__cdecl*)(void*, int, int)>(kFnShowRideInfo)(rideInfo, 1, 0);
    }

    Game::FECarRecord* ResolveCarRecord(int pl, Game::FECustomizationRecord*& outCust) {
        outCust = nullptr;
        auto& ctx = Player::PlayerContext::Get(pl);
        const uint32_t h = ctx.CurrentCarHandle();
        if (h == 0xFFFFFFFFu) return nullptr;
        for (int i = 0; i < 200; ++i) {
            Game::FECarRecord* rec = ctx.CarStable().CarRecordAt(i);
            if (rec && rec->handle == h) {
                if (rec->customization < 75) {
                    outCust = ctx.CarStable().CustomizationAt(rec->customization);
                }
                return rec;
            }
        }
        return nullptr;
    }

    void SanitizeAsciiLabel(const char* src, char* dst, size_t cap) {
        if (!dst || cap == 0) return;
        dst[0] = '\0';
        if (!src) return;
        size_t w = 0;
        for (size_t r = 0; src[r] != '\0' && w + 1 < cap; ++r) {
            unsigned char ch = static_cast<unsigned char>(src[r]);
            if (ch < 32 || ch >= 127) continue;
            if (ch >= 'a' && ch <= 'z') ch = static_cast<unsigned char>(ch - 'a' + 'A');
            dst[w++] = static_cast<char>(ch);
        }
        while (w > 0 && dst[w - 1] == ' ') --w;
        dst[w] = '\0';
    }

    const char* LookupLocStr(uint32_t hash) {
        if (hash == 0 || hash == 0xFFFFFFFFu) return nullptr;
        return reinterpret_cast<const char*(__cdecl*)(uint32_t)>(Addr::kFnGetLocalizedString)(hash);
    }

    void FormatPartLabel(void* dbPart, int slotId, int orderIdx, char* outLabel, size_t cap) {
        using GetAttrUFn = uint32_t(__thiscall*)(void*, uint32_t, uint32_t);
        auto getAttrU = reinterpret_cast<GetAttrUFn>(Addr::kFnDBCarPartGetAttrU);

        const uint32_t langHash = getAttrU(dbPart, kAttrLanguageHash, 0);
        const char* langStr = LookupLocStr(langHash);
        if (langStr && langStr[0]) {
            SanitizeAsciiLabel(langStr, outLabel, cap);
            if (outLabel[0]) return;
        }

        const uint32_t colHash = getAttrU(dbPart, kAttrSpeechColour, 0);
        const char* colStr = LookupLocStr(colHash);
        if (colStr && colStr[0]) {
            char cleanCol[32] = {};
            SanitizeAsciiLabel(colStr, cleanCol, sizeof(cleanCol));
            if (cleanCol[0]) {
                if (slotId == 0x4D) {
                    const uint32_t brand = getAttrU(dbPart, kAttrBrandName, 0);
                    const char* prefix = "COLOR";
                    if (brand == kBrandGloss)         prefix = "GLOSS";
                    else if (brand == kBrandMetallic) prefix = "MET";
                    else if (brand == kBrandPearl)    prefix = "PEARL";
                    else if (brand == kBrandMatte)    prefix = "MATTE";
                    else                              prefix = "SPEC";
                    std::snprintf(outLabel, cap, "%s %s", prefix, cleanCol);
                } else {
                    strncpy_s(outLabel, cap, cleanCol, _TRUNCATE);
                }
                return;
            }
        }

        const char* fallbackPrefix = "PART";
        switch (slotId) {
            case 0x18: fallbackPrefix = "BODY KIT"; break;
            case 0x2D: fallbackPrefix = "SPOILER"; break;
            case 0x43: fallbackPrefix = "RIM"; break;
            case 0x40: fallbackPrefix = "HOOD"; break;
            case 0x3F: fallbackPrefix = "ROOF SCOOP"; break;
            case 0x4D: fallbackPrefix = "PAINT"; break;
            case 0x4F: fallbackPrefix = "RIM PAINT"; break;
            case 0x4E: fallbackPrefix = "VINYL"; break;
            case 0x50: fallbackPrefix = "VINYL COL 1"; break;
            case 0x51: fallbackPrefix = "VINYL COL 2"; break;
            case 0x84: fallbackPrefix = "TINT"; break;
            default: break;
        }
        std::snprintf(outLabel, cap, "%s #%d", fallbackPrefix, orderIdx + 1);
    }

    void SetPanelStatus(int pl, const char* msg, DWORD durationMs = 2000u) {
        if (pl < 0 || pl > 1) return;
        strncpy_s(g_panels[pl].statusMsg, sizeof(g_panels[pl].statusMsg), msg ? msg : "", _TRUNCATE);
        g_panels[pl].statusUntilMs = GetTickCount() + durationMs;
    }

    void RevertPreviewIfNeeded(int pl) {
        if (pl < 0 || pl > 1) return;
        PlayerCustomizePanelState& p = g_panels[pl];
        if (p.depth == CustomizeMenuDepth::ItemBrowser && !p.isPerformance && g_hasCommittedCust[pl]) {
            Game::FECustomizationRecord* cust = nullptr;
            if (ResolveCarRecord(pl, cust) && cust) {
                if (std::memcmp(cust, &g_committedCust[pl], sizeof(Game::FECustomizationRecord)) != 0) {
                    *cust = g_committedCust[pl];
                    g_state.dirtyPreview[pl] = true;
                    p.dirtyPreview = true;
                }
            }
        }
        g_hasCommittedCust[pl] = false;
    }

    void PopulatePerformanceItems(int pl, int subIdx) {
        PlayerCustomizePanelState& p = g_panels[pl];
        p.isPerformance = true;
        p.activeSlotId  = kPerfSubCats[subIdx].slotOrPhysId;
        p.itemCount     = 5;

        Game::FECustomizationRecord* cust = nullptr;
        ResolveCarRecord(pl, cust);
        const int physId = p.activeSlotId;
        const uint32_t curLvl = cust ? *reinterpret_cast<const uint32_t*>(cust->raw + 0x118 + physId * 4) : 0u;
        const uint32_t jmBits = cust ? *reinterpret_cast<const uint32_t*>(cust->raw + 0x134) : 0u;
        const bool hasJm = (jmBits & (1u << physId)) != 0;
        const int installedTier = (curLvl >= 3 && hasJm) ? 4 : static_cast<int>(curLvl <= 3 ? curLvl : 3);

        static constexpr const char* kTierNames[5] = {
            "STOCK", "STREET PKG", "SUPER PRO PKG", "PRO / ULTIMATE", "JUNKMAN TUNING"
        };
        static constexpr int kTierPrices[5] = { 0, 2500, 6000, 12000, 20000 };

        for (int i = 0; i < 5; ++i) {
            CustomizeItemEntry& e = p.items[i];
            e = {};
            e.perfLevel = i;
            e.installed = (i == installedTier);
            e.price     = e.installed ? 0 : kTierPrices[i];
            strncpy_s(e.label, sizeof(e.label), kTierNames[i], _TRUNCATE);
        }
        p.itemCursor = installedTier;
        if (cust) {
            g_committedCust[pl] = *cust;
            g_hasCommittedCust[pl] = true;
        }
    }

    void PopulatePartsItems(int pl, const SubCatDef& def) {
        PlayerCustomizePanelState& p = g_panels[pl];
        p.isPerformance = false;
        p.activeSlotId  = def.slotOrPhysId;
        p.itemCount     = 0;

        Game::FECustomizationRecord* cust = nullptr;
        Game::FECarRecord* rec = ResolveCarRecord(pl, cust);
        if (!rec || !cust) {
            p.customizable = false;
            return;
        }
        p.customizable = true;
        g_committedCust[pl] = *cust;
        g_hasCommittedCust[pl] = true;

        void* carPartDb = reinterpret_cast<void*>(Addr::kCarPartDbSingleton);
        const int carType = reinterpret_cast<int(__thiscall*)(void*)>(Addr::kFnFECarRecGetType)(rec);
        const int slotId  = def.slotOrPhysId;
        const int16_t installedIdx = *reinterpret_cast<const int16_t*>(cust->raw + slotId * 2);

        using FirstFn    = void*(__thiscall*)(void*, int, int, int, int);
        using NextFn     = void*(__thiscall*)(void*, void*, int, int, int, int);
        using GetIndexFn = int(__thiscall*)(void*, void*);
        using GetAttrUFn = uint32_t(__thiscall*)(void*, uint32_t, uint32_t);

        void* part = reinterpret_cast<FirstFn>(Addr::kFnCarPartDbFirst)(carPartDb, carType, slotId, 0, -1);
        int matchedCursor = 0;

        for (int iter = 0; part != nullptr && p.itemCount < 128 && iter < 256; ++iter) {
            const int rawIdx = reinterpret_cast<GetIndexFn>(Addr::kFnCarPartDbGetIndex)(carPartDb, part);
            if (rawIdx >= 0 && rawIdx < 32767) {
                const int16_t pIdx = static_cast<int16_t>(rawIdx);
                bool dup = false;
                for (int k = 0; k < p.itemCount; ++k) {
                    if (p.items[k].partIndex == pIdx) { dup = true; break; }
                }
                if (!dup) {
                    CustomizeItemEntry& e = p.items[p.itemCount];
                    e = {};
                    e.partIndex = pIdx;
                    e.installed = (pIdx == installedIdx);
                    if (e.installed) {
                        matchedCursor = p.itemCount;
                        e.price = 0;
                    } else {
                        const uint32_t dbCost = reinterpret_cast<GetAttrUFn>(Addr::kFnDBCarPartGetAttrU)(part, kAttrCost, 0);
                        if (p.itemCount == 0 && installedIdx < 0) {
                            e.price = 0;
                        } else if (dbCost > 0 && dbCost <= 500000u) {
                            e.price = static_cast<int>(dbCost);
                        } else {
                            e.price = (p.itemCount == 0) ? 0 : def.basePrice;
                        }
                    }
                    FormatPartLabel(part, slotId, p.itemCount, e.label, sizeof(e.label));
                    ++p.itemCount;
                }
            }
            part = reinterpret_cast<NextFn>(Addr::kFnCarPartDbNext)(carPartDb, part, carType, slotId, 0, -1);
        }

        if (p.itemCount == 0) {
            SetPanelStatus(pl, "NO PARTS FOR THIS CAR", 2200);
        }
        p.itemCursor = matchedCursor;
    }

    void ApplyPreviewPartToPlayer(int pl) {
        PlayerCustomizePanelState& p = g_panels[pl];
        if (p.isPerformance || p.activeSlotId < 0 || p.itemCursor < 0 || p.itemCursor >= p.itemCount) return;

        Game::FECustomizationRecord* cust = nullptr;
        if (!ResolveCarRecord(pl, cust) || !cust) return;

        const int16_t chosen = p.items[p.itemCursor].partIndex;
        int16_t* slots = reinterpret_cast<int16_t*>(cust->raw);
        if (slots[p.activeSlotId] != chosen) {
            slots[p.activeSlotId] = chosen;
            if (p.activeSlotId == 0x43) {
                // Keep rear wheel matching front wheel cleanly
                slots[0x44] = -1;
            }
            g_state.dirtyPreview[pl] = true;
            p.dirtyPreview = true;
        }
    }

    void PurchaseCurrentItem(int pl) {
        PlayerCustomizePanelState& p = g_panels[pl];
        if (p.itemCursor < 0 || p.itemCursor >= p.itemCount) return;

        auto& ctx = Player::PlayerContext::Get(pl);
        CustomizeItemEntry& sel = p.items[p.itemCursor];
        if (sel.installed) {
            SetPanelStatus(pl, "ALREADY INSTALLED", 1600);
            return;
        }
        if (ctx.Cash() < sel.price) {
            SetPanelStatus(pl, "NOT ENOUGH CASH!", 1800);
            return;
        }

        Game::FECustomizationRecord* cust = nullptr;
        if (!ResolveCarRecord(pl, cust) || !cust) {
            SetPanelStatus(pl, "CAR RECORD ERROR", 1800);
            return;
        }

        ctx.SetCash(ctx.Cash() - sel.price);
        p.cash = ctx.Cash();

        if (p.isPerformance) {
            const int physId = p.activeSlotId;
            uint32_t& lvl = *reinterpret_cast<uint32_t*>(cust->raw + 0x118 + physId * 4);
            uint32_t& jm  = *reinterpret_cast<uint32_t*>(cust->raw + 0x134);
            if (sel.perfLevel == 4) {
                lvl = 3;
                jm |= (1u << physId);
            } else {
                lvl = static_cast<uint32_t>(sel.perfLevel);
                jm &= ~(1u << physId);
            }
        } else {
            int16_t* slots = reinterpret_cast<int16_t*>(cust->raw);
            slots[p.activeSlotId] = sel.partIndex;
            if (p.activeSlotId == 0x43) {
                slots[0x44] = -1;
            }
            g_state.dirtyPreview[pl] = true;
            p.dirtyPreview = true;
        }

        g_committedCust[pl] = *cust;
        for (int i = 0; i < p.itemCount; ++i) {
            p.items[i].installed = (i == p.itemCursor);
            if (p.items[i].installed) p.items[i].price = 0;
        }
        if (pl == 0) {
            GarageManager::ApplyContextIntoProfile0(0);
        }
        GarageManager::SanitizeCareerRecords(&ctx.CarStable());
        Save::SaveManager::Save();
        SetPanelStatus(pl, "PURCHASED & INSTALLED!", 1800);
    }

    void InitializeAllPanels() {
        for (int pl = 0; pl < 2; ++pl) {
            g_panels[pl] = PlayerCustomizePanelState{};
            g_hasCommittedCust[pl] = false;
            g_navTrackers[pl].Reset();

            Game::FECustomizationRecord* cust = nullptr;
            Game::FECarRecord* rec = ResolveCarRecord(pl, cust);
            g_panels[pl].cash         = Player::PlayerContext::Get(pl).Cash();
            g_panels[pl].customizable = (rec != nullptr && cust != nullptr);
            if (!g_panels[pl].customizable) {
                SetPanelStatus(pl, "BONUS / UNCUSTOMIZABLE CAR", 4000);
            }
        }
    }

    void EndSessionCleanly() {
        RevertPreviewIfNeeded(0);
        RevertPreviewIfNeeded(1);
        GarageManager::EnsurePlayer1RestoredBeforeWorldOrSave();
        Input::InputRouter::SetActiveShopMenuPlayer(0);
        g_pendingRestoreSlot = -1;
        g_forwardingExit     = false;
        g_state.Clear();
    }

    void CommitAndExitBoth() {
        if (g_forwardingExit) return;
        RevertPreviewIfNeeded(0);
        RevertPreviewIfNeeded(1);

        GarageManager::SetActiveShopPlayerIndex(0);
        GarageManager::ApplyContextIntoProfile0(0);

        // Ensure native kCurrentCustomizeCarPtr points back to Profile0's live car before vanilla Shutdown!
        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        uint8_t* prof0 = db ? Game::MemField<uint8_t*>(db, Game::FEDBOff::kUserProfile0) : nullptr;
        if (prof0) {
            const uint32_t curCar = Player::PlayerContext::Get(0).CurrentCarHandle();
            void* rec0 = reinterpret_cast<void*(__thiscall*)(void*, uint32_t)>(Addr::kFnGetCarRecordByHandle)(
                prof0 + Game::ProfileOff::kCarStable, curCar);
            if (rec0) {
                Game::MemAt<void*>(Addr::kCurrentCustomizeCarPtr) = rec0;
            }
        }

        GarageManager::SanitizeCareerRecords(&Player::PlayerContext::Get(0).CarStable());
        GarageManager::SanitizeCareerRecords(&Player::PlayerContext::Get(1).CarStable());
        Save::SaveManager::Save();

        void* screen = g_activeMainScreen;
        if (!screen) {
            screen = reinterpret_cast<void*(__cdecl*)(const char*)>(kFnFindScreenByPkg)("CustomizeMain.fng");
        }

        Core::Logger::Info("SplitCustomizeShop BOTH players confirmed exit -> closing shop cleanly.");
        Input::InputRouter::SetActiveShopMenuPlayer(0);
        g_pendingRestoreSlot = -1;
        g_state.Clear();

        if (screen) {
            g_forwardingExit = true;
            using NotifyFn = void(__thiscall*)(void*, uint32_t, void*, uint32_t, uint32_t);
            reinterpret_cast<NotifyFn>(g_origMainNotify)(screen, kMsgPadBack, nullptr, 0, 0);
            g_forwardingExit = false;
        }
    }

    void HandlePlayerInput(int pl, DWORD now) {
        bool padU = false, padD = false, padL = false, padR = false, padA = false, padB = false;
        Input::InputRouter::PollPlayerNavFull(pl, padU, padD, padL, padR, padA, padB);

        bool kbU = false, kbD = false, kbL = false, kbR = false, kbA = false, kbB = false;
        if (pl == 0) {
            kbU = IsVkDown(VK_UP);
            kbD = IsVkDown(VK_DOWN);
            kbL = IsVkDown(VK_LEFT);
            kbR = IsVkDown(VK_RIGHT);
            kbA = IsVkDown(VK_RETURN) || IsVkDown(VK_SPACE);
            kbB = IsVkDown(VK_ESCAPE) || IsVkDown(VK_BACK);
        } else {
            kbU = IsActionKeyDown(1, 0 /*Gas: W / Num8*/);
            kbD = IsActionKeyDown(1, 1 /*Brake: S / Num5*/);
            kbL = IsActionKeyDown(1, 2 /*SteerLeft: A / Num4*/);
            kbR = IsActionKeyDown(1, 3 /*SteerRight: D / Num6*/);
            kbA = IsActionKeyDown(1, 4 /*Handbrake: F / Num0*/) || IsActionKeyDown(1, 10 /*Engage: Y*/);
            kbB = IsActionKeyDown(1, 6 /*Nitrous: Q / RShift*/) || IsActionKeyDown(1, 5 /*Speedbreaker: E*/) || IsActionKeyDown(1, 9 /*Reset: G*/);
        }

        const bool down[6] = {
            padU || kbU, padD || kbD, padL || kbL, padR || kbR, padA || kbA, padB || kbB
        };
        bool edge[6]{};
        g_navTrackers[pl].PollEdges(down, now, edge);

        PlayerCustomizePanelState& p = g_panels[pl];
        p.cash = Player::PlayerContext::Get(pl).Cash();

        const bool anyNavOrAccept = edge[0] || edge[1] || edge[2] || edge[3] || edge[4];
        if (p.exitReady && (anyNavOrAccept || edge[5])) {
            if (edge[5]) {
                p.exitReady = false;
                g_state.exitReady[pl] = false;
                return;
            }
            if (!(p.depth == CustomizeMenuDepth::MainCategory && p.mainCursor == 3 && edge[4])) {
                p.exitReady = false;
                g_state.exitReady[pl] = false;
            }
        }

        if (p.depth == CustomizeMenuDepth::MainCategory) {
            if (edge[0] || edge[2]) {
                p.mainCursor = (p.mainCursor + 3) % 4;
            } else if (edge[1] || edge[3]) {
                p.mainCursor = (p.mainCursor + 1) % 4;
            } else if (edge[4]) {
                if (p.mainCursor == 3) {
                    p.exitReady = !p.exitReady;
                    g_state.exitReady[pl] = p.exitReady;
                } else if (!p.customizable) {
                    SetPanelStatus(pl, "CAR CANNOT BE CUSTOMIZED", 2000);
                } else {
                    p.depth     = CustomizeMenuDepth::SubCategory;
                    p.subCursor = 0;
                }
            } else if (edge[5]) {
                p.exitReady = !p.exitReady;
                g_state.exitReady[pl] = p.exitReady;
            }
            return;
        }

        if (p.depth == CustomizeMenuDepth::SubCategory) {
            const CustomizeMainCat cat = static_cast<CustomizeMainCat>(p.mainCursor);
            const int cnt = SplitCustomizeShop::GetSubCategoryCount(cat);
            if (cnt <= 0) {
                p.depth = CustomizeMenuDepth::MainCategory;
                return;
            }
            if (edge[0] || edge[2]) {
                p.subCursor = (p.subCursor + cnt - 1) % cnt;
            } else if (edge[1] || edge[3]) {
                p.subCursor = (p.subCursor + 1) % cnt;
            } else if (edge[4]) {
                if (cat == CustomizeMainCat::Performance) {
                    PopulatePerformanceItems(pl, p.subCursor);
                    p.depth = CustomizeMenuDepth::ItemBrowser;
                } else if (cat == CustomizeMainCat::Parts) {
                    PopulatePartsItems(pl, kPartsSubCats[p.subCursor]);
                    if (p.itemCount > 0) p.depth = CustomizeMenuDepth::ItemBrowser;
                } else if (cat == CustomizeMainCat::Visuals) {
                    PopulatePartsItems(pl, kVisualsSubCats[p.subCursor]);
                    if (p.itemCount > 0) p.depth = CustomizeMenuDepth::ItemBrowser;
                }
            } else if (edge[5]) {
                p.depth = CustomizeMenuDepth::MainCategory;
            }
            return;
        }

        // CustomizeMenuDepth::ItemBrowser
        if (p.itemCount <= 0) {
            p.depth = CustomizeMenuDepth::SubCategory;
            return;
        }
        if (edge[0] || edge[2]) {
            p.itemCursor = (p.itemCursor + p.itemCount - 1) % p.itemCount;
            ApplyPreviewPartToPlayer(pl);
        } else if (edge[1] || edge[3]) {
            p.itemCursor = (p.itemCursor + 1) % p.itemCount;
            ApplyPreviewPartToPlayer(pl);
        } else if (edge[4]) {
            PurchaseCurrentItem(pl);
        } else if (edge[5]) {
            RevertPreviewIfNeeded(pl);
            p.depth = CustomizeMenuDepth::SubCategory;
        }
    }

    void __fastcall Hook_CustomizeMainDtor(void* screen, void*, uint32_t flags) {
        if (screen == g_activeMainScreen) {
            g_activeMainScreen = nullptr;
        }
        reinterpret_cast<void(__thiscall*)(void*, uint32_t)>(g_origMainDtor)(screen, flags);
    }

    void __fastcall Hook_CustomizeMainNotify(void* screen, void*, uint32_t msg, void* feObj, uint32_t unk1, uint32_t unk2) {
        g_activeMainScreen = static_cast<uint8_t*>(screen);
        if (!g_forwardingExit && Core::ConfigurationManager::Get().enabled && IsInCareerCustomizeMainContext()) {
            // Only let frame ticks and outro anim completion through; simultaneous coop menu owns navigation & exit!
            if (msg != kMsgTick && msg != kMsgOutroAnimDone) {
                return;
            }
        }
        reinterpret_cast<void(__thiscall*)(void*, uint32_t, void*, uint32_t, uint32_t)>(g_origMainNotify)(
            screen, msg, feObj, unk1, unk2);
    }
} // namespace

void SplitCustomizeShop::InstallLateHooks() {
    uintptr_t o = 0;
    if ((o = Core::HookManager::HookVtableSlot("CustomizeMain::Dtor", Addr::kVtblCustomizeMainDtor, reinterpret_cast<void*>(&Hook_CustomizeMainDtor), 0x007C3A10))) {
        g_origMainDtor = o;
    }
    if ((o = Core::HookManager::HookVtableSlot("CustomizeMain::Notify", Addr::kVtblCustomizeMainNotify, reinterpret_cast<void*>(&Hook_CustomizeMainNotify), 0x007BFD30))) {
        g_origMainNotify = o;
    }
}

void SplitCustomizeShop::OnFrameTick() {
    if (!IsInCareerCustomizeMainContext()) {
        if (g_state.active) {
            EndSessionCleanly();
        }
        return;
    }

    if (!g_state.active) {
        GarageManager::EnsureSyncedWithActiveProfile();
        g_state.Reset();
        g_pendingRestoreSlot = -1;
        g_forwardingExit     = false;
        InitializeAllPanels();

        // Warmup step 1: capture Player 2's 3D car preview for Bottom half first
        GarageManager::CaptureProfile0IntoContext(0);
        GarageManager::ApplyContextIntoProfile0(1);
        Trigger3DCarPreviewFromProfile0(Player::PlayerContext::Get(1).CurrentCarHandle());
        Input::InputRouter::SetActiveShopMenuPlayer(0);
        Core::Logger::Info("SplitCustomizeShop SIMULTANEOUS mode ACTIVE: warming up P2 & P1 3D previews.");
        return;
    }

    if (g_pendingRestoreSlot == 0) {
        g_pendingRestoreSlot = -1;
        GarageManager::SetActiveShopPlayerIndex(0);
        GarageManager::ApplyContextIntoProfile0(0);
        Trigger3DCarPreviewFromProfile0(Player::PlayerContext::Get(0).CurrentCarHandle());
        g_state.liveSlot      = 0;
        g_state.slotSwitching = true;
        g_state.switchFrames  = 0;
        return;
    }

    if (g_state.slotSwitching) {
        const bool firstWarmup = (g_state.warmup == SplitCustomizeShopState::WarmupPhase::WarmupP2);
        const int minFrames = firstWarmup ? 14 : 2;
        const int maxFrames = firstWarmup ? 28 : 18;
        g_state.AdvanceSwitchFrame(IsGarageCarLoaded(), minFrames, maxFrames);
        return;
    }

    if (g_state.warmup != SplitCustomizeShopState::WarmupPhase::Live) {
        return;
    }

    if (HasWindowFocus() && !IsDialogLoaded()) {
        const DWORD now = GetTickCount();
        HandlePlayerInput(0, now);
        HandlePlayerInput(1, now);
    }

    if (g_state.BothExitReady()) {
        CommitAndExitBoth();
        return;
    }

    // Round-robin 3D garage turntable refresh whenever P1 or P2 changes parts/paint/wheels!
    const int nextDirty = g_state.PickNextDirtyPreviewSlot();
    if (nextDirty >= 0) {
        g_state.dirtyPreview[nextDirty] = false;
        g_panels[nextDirty].dirtyPreview = false;
        g_state.liveSlot        = nextDirty;
        g_state.lastPreviewSlot = nextDirty;
        g_state.slotSwitching   = true;
        g_state.switchFrames    = 0;

        GarageManager::ApplyContextIntoProfile0(nextDirty);
        Trigger3DCarPreviewFromProfile0(Player::PlayerContext::Get(nextDirty).CurrentCarHandle());
    }
}

bool SplitCustomizeShop::IsActive() {
    return g_state.active && IsInCareerCustomizeMainContext();
}

bool SplitCustomizeShop::IsInSubDialog() {
    return !IsActive() || IsDialogLoaded();
}

int SplitCustomizeShop::GetLiveRenderSlot() {
    return g_state.liveSlot;
}

bool SplitCustomizeShop::ShouldCaptureLiveSlot() {
    return IsActive() && !IsInSubDialog() && g_pendingRestoreSlot < 0 && g_state.CanCaptureLiveSlot();
}

void SplitCustomizeShop::OnSlotCaptured(int slot) {
    if (!g_state.active) return;
    const auto prevPhase = g_state.warmup;
    if (g_state.OnCaptured(slot)) {
        g_pendingRestoreSlot = 0;
        Core::Logger::Info("SplitCustomizeShop warmup P2 captured -> restoring P1 3D view.");
    } else if (prevPhase == SplitCustomizeShopState::WarmupPhase::WarmupP1 &&
               g_state.warmup == SplitCustomizeShopState::WarmupPhase::Live) {
        Core::Logger::Info("SplitCustomizeShop simultaneous dual-player warmup complete!");
    }
}

bool SplitCustomizeShop::IsSlotCaptured(int playerIdx) {
    return (playerIdx >= 0 && playerIdx <= 1) ? g_state.slotCaptured[playerIdx] : false;
}

const PlayerCustomizePanelState& SplitCustomizeShop::GetPlayerPanel(int playerIdx) {
    return g_panels[playerIdx <= 0 ? 0 : 1];
}

int SplitCustomizeShop::GetSubCategoryCount(CustomizeMainCat cat) {
    switch (cat) {
        case CustomizeMainCat::Performance: return 7;
        case CustomizeMainCat::Parts:       return 5;
        case CustomizeMainCat::Visuals:     return 6;
        default:                            return 0;
    }
}

const char* SplitCustomizeShop::GetSubCategoryName(CustomizeMainCat cat, int subIdx) {
    if (subIdx < 0) return "";
    switch (cat) {
        case CustomizeMainCat::Performance:
            return (subIdx < 7) ? kPerfSubCats[subIdx].name : "";
        case CustomizeMainCat::Parts:
            return (subIdx < 5) ? kPartsSubCats[subIdx].name : "";
        case CustomizeMainCat::Visuals:
            return (subIdx < 6) ? kVisualsSubCats[subIdx].name : "";
        default:
            return "";
    }
}

} // namespace Coop::Garage
