#include "garage/SplitCarSelect.h"
#include "garage/GarageManager.h"
#include "core/ConfigurationManager.h"
#include "core/HookManager.h"
#include "core/Logger.h"
#include "game/GameAddresses.h"
#include "game/GameTypes.h"
#include "input/InputRouter.h"
#include "player/PlayerContext.h"
#include "save/SaveManager.h"
#include "world/CareerManager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstring>

namespace Coop::Garage {

namespace {
    // UIQRCarSelect (Car_Select.fng) verified addresses in speed.exe v1.3
    constexpr uintptr_t kVtblCarSelectDtor      = 0x008B7E38; // orig 0x007BF460
    constexpr uintptr_t kVtblCarSelectNotify    = 0x008B7E40; // orig 0x007C1770
    constexpr uintptr_t kFnRebuildCarList       = 0x007BF7B0; // void __thiscall(UIQRCarSelect*)
    constexpr uintptr_t kFnSelectNode           = 0x007AE350; // void __thiscall(UIQRCarSelect*, CarNode*, int playerIdx)
    constexpr uintptr_t kFnRefreshUI            = 0x007ADA50; // void __thiscall(UIQRCarSelect*)
    constexpr uintptr_t kFnRideInfoCtor         = 0x0050DE20; // void __thiscall(void* rideInfo)
    constexpr uintptr_t kFnGetUserProfile       = 0x004061B0; // void* __thiscall(void* feDb, int playerIdx)
    constexpr uintptr_t kFnBuildRideInfo        = 0x005910E0; // void __thiscall(void* prof, uint32_t carHandle, int playerIdx, void* rideInfo)
    constexpr uintptr_t kFnShowRideInfo         = 0x007A9DB0; // void __cdecl(void* rideInfo, int a1, int a2)
    constexpr uintptr_t kFnIsPackageLoaded      = 0x00516B50; // bool __thiscall(void* fEng, const char* pkg)
    constexpr uintptr_t kFnFindScreenByPkg      = 0x00591E90; // void* __cdecl(const char* pkg)
    constexpr uintptr_t kFnGarageIsCarLoaded    = 0x007A1FF0; // bool __thiscall(void* garageMain)

    // UIQRCarSelect::NotificationMessage message IDs (Career SafeHouse Car_Select.fng)
    constexpr uint32_t kMsgTick                 = 0xC98356BAu;
    constexpr uint32_t kMsgPadLeft              = 0x9120409Eu;
    constexpr uint32_t kMsgPadRight             = 0xB5971BF1u;
    constexpr uint32_t kMsgPadAccept            = 0x406415E3u; // Career SafeHouse Accept -> outro & return
    constexpr uint32_t kMsgPadBack              = 0x911AB364u; // Career SafeHouse Back -> restore entry car & return
    constexpr uint32_t kMsgOutroAnimDone        = 0xE1FDE1D1u; // Must pass through cleanly so outro pops screen
    constexpr uint32_t kMsgButtonPressed        = 0x0C407210u;
    constexpr uint32_t kCarSelectStateMain      = 0x406415E3u;

    uint8_t* g_careerRecGuardStub1 = nullptr;
    uint8_t* g_careerRecGuardStub2 = nullptr;
    uint8_t* g_careerRecGuardStub3 = nullptr;

    void InstallCareerRecordNullGuards() {
        // Guard 1 @ 0x007C1B65: `8A 48 04 84 C9 75 0B` (`mov cl,[eax+4]; test cl,cl; jne 0x007C1B77`)
        {
            const uint8_t exp[7] = { 0x8A, 0x48, 0x04, 0x84, 0xC9, 0x75, 0x0B };
            if (std::memcmp(reinterpret_cast<const void*>(0x007C1B65), exp, 7) == 0) {
                g_careerRecGuardStub1 = static_cast<uint8_t*>(
                    VirtualAlloc(nullptr, 48, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
                if (g_careerRecGuardStub1) {
                    int k = 0;
                    g_careerRecGuardStub1[k++] = 0x31; g_careerRecGuardStub1[k++] = 0xC9; // xor ecx, ecx
                    g_careerRecGuardStub1[k++] = 0x85; g_careerRecGuardStub1[k++] = 0xC0; // test eax, eax
                    g_careerRecGuardStub1[k++] = 0x74; g_careerRecGuardStub1[k++] = 0x0B; // jz -> jmp 0x007C1B6C (+11)
                    g_careerRecGuardStub1[k++] = 0x8A; g_careerRecGuardStub1[k++] = 0x48; g_careerRecGuardStub1[k++] = 0x04;
                    g_careerRecGuardStub1[k++] = 0x84; g_careerRecGuardStub1[k++] = 0xC9;
                    g_careerRecGuardStub1[k++] = 0x0F; g_careerRecGuardStub1[k++] = 0x85; // jne 0x007C1B77
                    int32_t relImpound = static_cast<int32_t>(0x007C1B77 - (reinterpret_cast<uintptr_t>(g_careerRecGuardStub1) + k + 4));
                    std::memcpy(g_careerRecGuardStub1 + k, &relImpound, 4); k += 4;
                    g_careerRecGuardStub1[k++] = 0xE9;                                    // jmp 0x007C1B6C
                    int32_t relOk = static_cast<int32_t>(0x007C1B6C - (reinterpret_cast<uintptr_t>(g_careerRecGuardStub1) + k + 4));
                    std::memcpy(g_careerRecGuardStub1 + k, &relOk, 4); k += 4;

                    uint8_t patch[7] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90 };
                    int32_t relStub = static_cast<int32_t>(reinterpret_cast<uintptr_t>(g_careerRecGuardStub1) - (0x007C1B65 + 5));
                    std::memcpy(patch + 1, &relStub, 4);
                    Core::HookManager::PatchBytes("CarSelectCareerGuard1", 0x007C1B65, patch, exp, 7);
                }
            }
        }

        // Guard 2 @ 0x007C1E0B: `8A 48 04 84 C9 74 7B` (`mov cl,[eax+4]; test cl,cl; je 0x007C1E8D`)
        {
            const uint8_t exp[7] = { 0x8A, 0x48, 0x04, 0x84, 0xC9, 0x74, 0x7B };
            if (std::memcmp(reinterpret_cast<const void*>(0x007C1E0B), exp, 7) == 0) {
                g_careerRecGuardStub2 = static_cast<uint8_t*>(
                    VirtualAlloc(nullptr, 48, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
                if (g_careerRecGuardStub2) {
                    int k = 0;
                    g_careerRecGuardStub2[k++] = 0x85; g_careerRecGuardStub2[k++] = 0xC0; // test eax, eax
                    g_careerRecGuardStub2[k++] = 0x0F; g_careerRecGuardStub2[k++] = 0x84; // je 0x007C1E8D
                    int32_t relOk1 = static_cast<int32_t>(0x007C1E8D - (reinterpret_cast<uintptr_t>(g_careerRecGuardStub2) + k + 4));
                    std::memcpy(g_careerRecGuardStub2 + k, &relOk1, 4); k += 4;
                    g_careerRecGuardStub2[k++] = 0x8A; g_careerRecGuardStub2[k++] = 0x48; g_careerRecGuardStub2[k++] = 0x04;
                    g_careerRecGuardStub2[k++] = 0x84; g_careerRecGuardStub2[k++] = 0xC9;
                    g_careerRecGuardStub2[k++] = 0x0F; g_careerRecGuardStub2[k++] = 0x84; // je 0x007C1E8D
                    int32_t relOk2 = static_cast<int32_t>(0x007C1E8D - (reinterpret_cast<uintptr_t>(g_careerRecGuardStub2) + k + 4));
                    std::memcpy(g_careerRecGuardStub2 + k, &relOk2, 4); k += 4;
                    g_careerRecGuardStub2[k++] = 0xE9;                                    // jmp 0x007C1E12
                    int32_t relImp = static_cast<int32_t>(0x007C1E12 - (reinterpret_cast<uintptr_t>(g_careerRecGuardStub2) + k + 4));
                    std::memcpy(g_careerRecGuardStub2 + k, &relImp, 4); k += 4;

                    uint8_t patch[7] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90 };
                    int32_t relStub = static_cast<int32_t>(reinterpret_cast<uintptr_t>(g_careerRecGuardStub2) - (0x007C1E0B + 5));
                    std::memcpy(patch + 1, &relStub, 4);
                    Core::HookManager::PatchBytes("CarSelectCareerGuard2", 0x007C1E0B, patch, exp, 7);
                }
            }
        }

        // Guard 3 @ 0x007A3517: `8B 4E 04 8A 41 04 84 C0` (`mov ecx,[esi+4]; mov al,[ecx+4]; test al,al`)
        // If ecx == NULL, return cleanly via epilogue 0x007A37E9 (pop esi; pop ecx; ret) before ebx/edi are pushed.
        {
            const uint8_t exp[8] = { 0x8B, 0x4E, 0x04, 0x8A, 0x41, 0x04, 0x84, 0xC0 };
            if (std::memcmp(reinterpret_cast<const void*>(0x007A3517), exp, 8) == 0) {
                g_careerRecGuardStub3 = static_cast<uint8_t*>(
                    VirtualAlloc(nullptr, 48, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
                if (g_careerRecGuardStub3) {
                    int k = 0;
                    g_careerRecGuardStub3[k++] = 0x8B; g_careerRecGuardStub3[k++] = 0x4E; g_careerRecGuardStub3[k++] = 0x04; // mov ecx,[esi+4]
                    g_careerRecGuardStub3[k++] = 0x85; g_careerRecGuardStub3[k++] = 0xC9; // test ecx, ecx
                    g_careerRecGuardStub3[k++] = 0x0F; g_careerRecGuardStub3[k++] = 0x84; // je 0x007A37E9
                    int32_t relRet = static_cast<int32_t>(0x007A37E9 - (reinterpret_cast<uintptr_t>(g_careerRecGuardStub3) + k + 4));
                    std::memcpy(g_careerRecGuardStub3 + k, &relRet, 4); k += 4;
                    g_careerRecGuardStub3[k++] = 0x8A; g_careerRecGuardStub3[k++] = 0x41; g_careerRecGuardStub3[k++] = 0x04; // mov al,[ecx+4]
                    g_careerRecGuardStub3[k++] = 0x84; g_careerRecGuardStub3[k++] = 0xC0; // test al, al
                    g_careerRecGuardStub3[k++] = 0xE9;                                    // jmp 0x007A351F
                    int32_t relCont = static_cast<int32_t>(0x007A351F - (reinterpret_cast<uintptr_t>(g_careerRecGuardStub3) + k + 4));
                    std::memcpy(g_careerRecGuardStub3 + k, &relCont, 4); k += 4;

                    uint8_t patch[8] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90 };
                    int32_t relStub = static_cast<int32_t>(reinterpret_cast<uintptr_t>(g_careerRecGuardStub3) - (0x007A3517 + 5));
                    std::memcpy(patch + 1, &relStub, 4);
                    Core::HookManager::PatchBytes("CarSelectHeatWidgetGuard3", 0x007A3517, patch, exp, 8);
                }
            }
        }
    }

    struct KeyRepeatTracker {
        bool  prevLeft   = false;
        bool  prevRight  = false;
        bool  prevAccept = false;
        bool  prevBack   = false;
        DWORD holdStartL = 0;
        DWORD holdStartR = 0;
        DWORD lastFireL  = 0;
        DWORD lastFireR  = 0;

        void Reset() {
            prevLeft = prevRight = prevAccept = prevBack = false;
            holdStartL = holdStartR = lastFireL = lastFireR = 0;
        }
    };

    uintptr_t           g_origCarSelectDtor   = 0x007BF460;
    uintptr_t           g_origCarSelectNotify = 0x007C1770;
    uint8_t*            g_activeScreen        = nullptr;
    SplitCarSelectState g_state               = {};
    KeyRepeatTracker    g_inputTracker[2]     = {};
    bool                g_forwardingVanilla    = false;
    bool                g_committingExit       = false;
    int                 g_pendingMountSlot     = -1;
    int                 g_carLotBuyerSlot      = -1;
    bool                g_wasInCarLotSubDialog = false;

    bool IsVkDown(int vk) {
        return vk > 0 && vk < 256 && (GetAsyncKeyState(vk) & 0x8000) != 0;
    }

    bool IsActionKeyDown(int playerIdx, int actionRow) {
        int vk0 = Input::InputRouter::GetPlayerActionVk(playerIdx, actionRow, 0);
        int vk1 = Input::InputRouter::GetPlayerActionVk(playerIdx, actionRow, 1);
        return IsVkDown(vk0) || IsVkDown(vk1);
    }

    bool HasWindowFocus() {
        HWND fg = GetForegroundWindow();
        if (!fg) return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        return pid == GetCurrentProcessId();
    }

    bool IsPackageLoaded(const char* pkgName) {
        void* cFEng = Game::MemAt<void*>(Addr::kFEngInstancePtr);
        if (!cFEng || !pkgName) return false;
        return reinterpret_cast<bool(__thiscall*)(void*, const char*)>(kFnIsPackageLoaded)(cFEng, pkgName);
    }

    uint8_t* GetLiveCarSelectScreen() {
        if (!IsPackageLoaded("Car_Select.fng")) return nullptr;
        void* ptr = reinterpret_cast<void*(__cdecl*)(const char*)>(kFnFindScreenByPkg)("Car_Select.fng");
        return static_cast<uint8_t*>(ptr);
    }

    bool IsEligibleCareerCarSelectScreen(uint8_t* screen) {
        if (!screen || !Core::ConfigurationManager::Get().enabled) return false;
        if (Game::MemAt<int>(Addr::kGameFlowState) != static_cast<int>(Game::FlowState::FrontEnd)) return false;

        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        if (!db) return false;
        const uint32_t gm = Game::MemField<uint32_t>(db, Game::FEDBOff::kGameMode);
        // Must be Career mode (bit 0) AND NOT Challenge / My Cars / Quick Race (Car Lot bit 15 = 0x8000 is allowed!)
        if ((gm & Game::kGameModeCareer) == 0) return false;
        if ((gm & 0x006Cu) != 0) return false;

        // Verify Car_Select.fng still owns this exact pointer before dereferencing any member!
        if (GetLiveCarSelectScreen() != screen) return false;

        const char* pkg = Game::MemField<const char*>(screen, 0x10);
        if (!pkg || _stricmp(pkg, "Car_Select.fng") != 0) return false;
        return true;
    }

    void CleanupIfScreenGone() {
        if (!g_activeScreen) return;
        uint8_t* live = GetLiveCarSelectScreen();
        if (live != g_activeScreen) {
            if (g_state.active && !g_committingExit) {
                GarageManager::EnsurePlayer1RestoredBeforeWorldOrSave();
            }
            g_pendingMountSlot     = -1;
            g_carLotBuyerSlot      = -1;
            g_wasInCarLotSubDialog = false;
            Input::InputRouter::SetActiveShopMenuPlayer(0);
            g_state.Clear();
            g_activeScreen = nullptr;
        }
    }

    bool CheckIsInSubDialog(uint8_t* screen) {
        if (!screen) return true;
        if (IsPackageLoaded("Showcase.fng")) return true;
        if (IsPackageLoaded("Dialog.fng") || IsPackageLoaded("UI_Dialog.fng") ||
            IsPackageLoaded("UI_Dialog_Small.fng") || IsPackageLoaded("DialogInterface.fng")) {
            return true;
        }
        // [screen + 0x1B0] is 0 while actively browsing Car_Select.fng, and becomes
        // 0x406415E3 / 0x911AB364 only after Accept/Back initiates the exit outro!
        return Game::MemField<uint32_t>(screen, 0x1B0) != 0u;
    }

    bool IsGarageCarLoaded() {
        if (!IsPackageLoaded("GarageMain.fng")) return false;
        void* garage = reinterpret_cast<void*(__cdecl*)(const char*)>(kFnFindScreenByPkg)("GarageMain.fng");
        if (!garage) return false;
        return reinterpret_cast<bool(__thiscall*)(void*)>(kFnGarageIsCarLoaded)(garage);
    }

    void* FindNodeForHandle(uint8_t* screen, uint32_t targetHandle) {
        uint8_t* head = screen + 0x2C;
        uint8_t* first = Game::MemField<uint8_t*>(head, 0x00);
        if (!first || first == head) return nullptr;
        uint8_t* cur = first;
        for (int guard = 0; cur && cur != head && guard < 256; ++guard) {
            if (Game::MemField<uint32_t>(cur, 0x08) == targetHandle) {
                return cur;
            }
            cur = Game::MemField<uint8_t*>(cur, 0x00);
        }
        return first;
    }

    void* StepNode(uint8_t* screen, void* fromNode, int delta) {
        uint8_t* head = screen + 0x2C;
        if (!fromNode || fromNode == head) {
            fromNode = Game::MemField<uint8_t*>(head, 0x00);
            if (!fromNode || fromNode == head) return nullptr;
        }
        uint8_t* cur = static_cast<uint8_t*>(fromNode);
        const int steps = delta >= 0 ? delta : -delta;
        const int linkOff = delta >= 0 ? 0x00 : 0x04;
        for (int i = 0; i < steps; ++i) {
            uint8_t* nxt = Game::MemField<uint8_t*>(cur, linkOff);
            if (nxt == head) {
                nxt = Game::MemField<uint8_t*>(head, linkOff);
            }
            if (!nxt || nxt == head) break;
            cur = nxt;
        }
        return cur;
    }

    void TriggerImmediate3DCarLoad(uint8_t* screen, uint32_t carHandle) {
        if (!screen || carHandle == 0xFFFFFFFFu) return;
        void* db = Game::MemAt<void*>(Addr::kFEDatabasePtr);
        if (!db) return;
        void* prof0 = reinterpret_cast<void*(__thiscall*)(void*, int)>(kFnGetUserProfile)(db, 0);
        if (!prof0) return;

        alignas(16) uint8_t rideInfo[0x340] = {};
        reinterpret_cast<void(__thiscall*)(void*)>(kFnRideInfoCtor)(rideInfo);
        reinterpret_cast<void(__thiscall*)(void*, uint32_t, int, void*)>(kFnBuildRideInfo)(prof0, carHandle, 0, rideInfo);
        reinterpret_cast<void(__cdecl*)(void*, int, int)>(kFnShowRideInfo)(rideInfo, 1, 0);
        // Zero debounce timestamp so vanilla TICK does not re-queue the exact same car 150ms later
        Game::MemField<uint32_t>(screen, 0x38) = 0;
    }

    bool MountSlotAndSelectCar(uint8_t* screen, int slot, uint32_t desiredHandle, int delta) {
        if (!screen || slot < 0 || slot > 1) return false;

        // Keep UIQRCarSelect bound to Profile slot 0 while GarageManager swaps P1/P2 cleanly into Profile0
        Game::MemField<int>(screen, 0x1A8) = 0;

        GarageManager::SetActiveShopPlayerIndex(slot);
        GarageManager::ApplyContextIntoProfile0(slot);

        // Clear currentNode before rebuilding [screen+0x2C] so InitSelect walks the new list cleanly
        Game::MemField<void*>(screen, 0x34) = nullptr;
        reinterpret_cast<void(__thiscall*)(void*)>(kFnRebuildCarList)(screen);

        void* targetNode = FindNodeForHandle(screen, desiredHandle);
        if (!targetNode) return false;
        if (delta != 0) {
            targetNode = StepNode(screen, targetNode, delta);
        }
        if (!targetNode) return false;

        const uint32_t chosenHandle = Game::MemField<uint32_t>(targetNode, 0x08);
        g_state.slotCarHandle[slot] = chosenHandle;
        Game::MemField<uint32_t>(screen, 0x68) = chosenHandle;

        reinterpret_cast<void(__thiscall*)(void*, void*, int)>(kFnSelectNode)(screen, targetNode, 0);
        reinterpret_cast<void(__thiscall*)(void*)>(kFnRefreshUI)(screen);
        TriggerImmediate3DCarLoad(screen, chosenHandle);
        return true;
    }

    void ScrollCurrentLiveSlot(uint8_t* screen, int slot, int delta) {
        if (!screen || slot < 0 || slot > 1 || delta == 0) return;

        if (g_state.liveSlot != slot) {
            // Save old live slot's Profile0 edits first (if initialized), then mount target slot
            GarageManager::CaptureProfile0IntoContext(g_state.liveSlot);
            g_state.liveSlot = slot;
            if (MountSlotAndSelectCar(screen, slot, g_state.slotCarHandle[slot], delta)) {
                g_state.slotSwitching = true;
                g_state.switchFrames  = 0;
            }
            return;
        }

        void* curNode = Game::MemField<void*>(screen, 0x34);
        void* nxtNode = StepNode(screen, curNode, delta);
        if (!nxtNode || nxtNode == curNode) return;

        const uint32_t newHandle = Game::MemField<uint32_t>(nxtNode, 0x08);
        g_state.slotCarHandle[slot] = newHandle;
        Game::MemField<uint32_t>(screen, 0x68) = newHandle;

        reinterpret_cast<void(__thiscall*)(void*, void*, int)>(kFnSelectNode)(screen, nxtNode, 0);
        reinterpret_cast<void(__thiscall*)(void*)>(kFnRefreshUI)(screen);
        TriggerImmediate3DCarLoad(screen, newHandle);

        g_state.slotSwitching = true;
        g_state.switchFrames  = 0;
    }

    void CommitAndAcceptBoth(uint8_t* screen) {
        if (!screen || g_committingExit) return;
        g_committingExit = true;

        GarageManager::CaptureProfile0IntoContext(g_state.liveSlot);

        Player::PlayerContext::Get(0).SetCurrentCarHandle(g_state.slotCarHandle[0]);
        Player::PlayerContext::Get(1).SetCurrentCarHandle(g_state.slotCarHandle[1]);

        if (g_state.liveSlot != 0) {
            g_state.liveSlot = 0;
            MountSlotAndSelectCar(screen, 0, g_state.slotCarHandle[0], 0);
        } else {
            GarageManager::ApplyContextIntoProfile0(0);
        }
        GarageManager::SetActiveShopPlayerIndex(0);
        Save::SaveManager::Save();

        Core::Logger::Info(
            "SplitCarSelect confirmed BOTH players -> P1 car=0x%08X, P2 car=0x%08X",
            g_state.slotCarHandle[0], g_state.slotCarHandle[1]);

        Game::MemField<uint32_t>(screen, 0x38) = 0; // Ensure 0x007C199A debounce check passes immediately
        g_forwardingVanilla = true;
        using NotifyFn = void(__thiscall*)(void*, uint32_t, void*, uint32_t, uint32_t);
        reinterpret_cast<NotifyFn>(g_origCarSelectNotify)(screen, kMsgPadAccept, nullptr, 0, 0);
        g_forwardingVanilla = false;

        g_pendingMountSlot = -1;
        g_state.Clear();
        g_activeScreen = nullptr;
        g_committingExit = false;
    }

    void CancelAndExitToSafeHouse(uint8_t* screen) {
        if (!screen || g_committingExit) return;
        g_committingExit = true;

        const bool keepPurchases = g_state.isCarLot;
        GarageManager::CaptureProfile0IntoContext(g_state.liveSlot);
        if (!keepPurchases) {
            Player::PlayerContext::Get(0).SetCurrentCarHandle(g_state.entryCarHandle[0]);
            Player::PlayerContext::Get(1).SetCurrentCarHandle(g_state.entryCarHandle[1]);
        }

        const uint32_t p1RestoreHandle = keepPurchases
            ? Player::PlayerContext::Get(0).CurrentCarHandle()
            : g_state.entryCarHandle[0];

        if (g_state.liveSlot != 0) {
            g_state.liveSlot = 0;
            MountSlotAndSelectCar(screen, 0, p1RestoreHandle, 0);
        } else {
            GarageManager::ApplyContextIntoProfile0(0);
        }
        Game::MemField<uint32_t>(screen, 0x68) = p1RestoreHandle;
        GarageManager::SetActiveShopPlayerIndex(0);
        Save::SaveManager::Save();

        g_forwardingVanilla = true;
        using NotifyFn = void(__thiscall*)(void*, uint32_t, void*, uint32_t, uint32_t);
        reinterpret_cast<NotifyFn>(g_origCarSelectNotify)(screen, kMsgPadBack, nullptr, 0, 0);
        g_forwardingVanilla = false;

        g_pendingMountSlot     = -1;
        g_carLotBuyerSlot      = -1;
        g_wasInCarLotSubDialog = false;
        Input::InputRouter::SetActiveShopMenuPlayer(0);
        g_state.Clear();
        g_activeScreen = nullptr;
        g_committingExit = false;
    }

    void PollDualPlayerControls(uint8_t* screen) {
        if (!HasWindowFocus() || g_state.warmup != SplitCarSelectState::WarmupPhase::Live) return;
        if (CheckIsInSubDialog(screen)) return;

        const DWORD now = GetTickCount();

        for (int pl = 0; pl < 2; ++pl) {
            bool padL = false, padR = false, padA = false, padB = false;
            Input::InputRouter::PollPlayerXInputNav(pl, padL, padR, padA, padB);

            bool kbL = IsActionKeyDown(pl, 2 /*SteerLeft*/);
            bool kbR = IsActionKeyDown(pl, 3 /*SteerRight*/);
            bool kbAccept = false;
            bool kbBack   = false;
            if (pl == 0) {
                kbL      = kbL || IsVkDown(VK_LEFT);
                kbR      = kbR || IsVkDown(VK_RIGHT);
                kbAccept = IsVkDown(VK_RETURN);
                kbBack   = IsVkDown(VK_ESCAPE) || IsVkDown(VK_BACK);
            } else {
                // P2 Accept: Gas (W/Num8), Handbrake (F/Num0), or EngageEvent (Y)
                kbAccept = IsActionKeyDown(1, 0 /*Gas*/) ||
                           IsActionKeyDown(1, 4 /*Handbrake*/) ||
                           IsActionKeyDown(1, 10 /*EngageEvent*/);
                kbBack   = IsActionKeyDown(1, 1 /*Brake*/);
            }

            const bool curL = kbL || padL;
            const bool curR = kbR || padR;
            const bool curA = kbAccept || padA;
            const bool curB = kbBack   || padB;

            auto& tr = g_inputTracker[pl];

            // Left scroll with clean initial press + 210ms hold delay + 115ms repeat
            if (curL && !curR) {
                if (!tr.prevLeft) {
                    g_state.EnqueueScroll(pl, -1);
                    tr.holdStartL = now;
                    tr.lastFireL  = now;
                } else if (now - tr.holdStartL >= 210u && now - tr.lastFireL >= 115u) {
                    g_state.EnqueueScroll(pl, -1);
                    tr.lastFireL = now;
                }
            }
            tr.prevLeft = curL;

            // Right scroll
            if (curR && !curL) {
                if (!tr.prevRight) {
                    g_state.EnqueueScroll(pl, +1);
                    tr.holdStartR = now;
                    tr.lastFireR  = now;
                } else if (now - tr.holdStartR >= 210u && now - tr.lastFireR >= 115u) {
                    g_state.EnqueueScroll(pl, +1);
                    tr.lastFireR = now;
                }
            }
            tr.prevRight = curR;

            if (curA && !tr.prevAccept) {
                if (g_state.isCarLot) {
                    tr.prevAccept = curA;
                    if (g_state.liveSlot != pl) {
                        GarageManager::CaptureProfile0IntoContext(g_state.liveSlot);
                        g_state.liveSlot = pl;
                        MountSlotAndSelectCar(screen, pl, g_state.slotCarHandle[pl], 0);
                    }
                    g_carLotBuyerSlot      = pl;
                    g_wasInCarLotSubDialog = false;
                    Input::InputRouter::SetActiveShopMenuPlayer(pl);

                    Game::MemField<uint32_t>(screen, 0x38) = 0;
                    g_forwardingVanilla = true;
                    using NotifyFn = void(__thiscall*)(void*, uint32_t, void*, uint32_t, uint32_t);
                    reinterpret_cast<NotifyFn>(g_origCarSelectNotify)(screen, kMsgPadAccept, nullptr, 0, 0);
                    g_forwardingVanilla = false;
                    Core::Logger::Info("SplitCarSelect Car Lot: Player %d initiated car purchase dialog.", pl + 1);
                    return;
                }
                g_state.ToggleReady(pl);
            }
            tr.prevAccept = curA;

            if (curB && !tr.prevBack) {
                if (g_state.HandleBack(pl)) {
                    tr.prevBack = curB;
                    CancelAndExitToSafeHouse(screen);
                    return;
                }
            }
            tr.prevBack = curB;
        }

        if (g_state.BothReady()) {
            CommitAndAcceptBoth(screen);
            return;
        }

        // Dispatch queued scrolls prioritizing the currently live slot first (0ms switch),
        // then switching to the partner player cleanly once idle!
        if (!g_state.slotSwitching) {
            const int cur = g_state.liveSlot;
            const int alt = 1 - cur;
            if (g_state.pendingDelta[cur] != 0) {
                int d = g_state.pendingDelta[cur];
                g_state.pendingDelta[cur] = 0;
                ScrollCurrentLiveSlot(screen, cur, d);
            } else if (g_state.pendingDelta[alt] != 0) {
                int d = g_state.pendingDelta[alt];
                g_state.pendingDelta[alt] = 0;
                ScrollCurrentLiveSlot(screen, alt, d);
            }
        }
    }

    void BeginSplitCarSelectSession(uint8_t* screen) {
        GarageManager::EnsureSyncedWithActiveProfile();
        g_activeScreen         = screen;
        g_pendingMountSlot     = -1;
        g_carLotBuyerSlot      = -1;
        g_wasInCarLotSubDialog = false;
        Input::InputRouter::SetActiveShopMenuPlayer(0);
        g_inputTracker[0].Reset();
        g_inputTracker[1].Reset();

        // Prime initial input edges so Enter/click used to open Select Car doesn't toggle P1 Ready on frame 1!
        g_inputTracker[0].prevAccept = IsVkDown(VK_RETURN);
        g_inputTracker[0].prevBack   = IsVkDown(VK_ESCAPE);

        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        const uint32_t gm = db ? Game::MemField<uint32_t>(db, Game::FEDBOff::kGameMode) : 0u;
        const bool isCarLot = ((gm & 0x8000u) != 0) ||
                              (World::CareerManager::LastCommittedTriggerKind() == World::FreeRoamTriggerKind::CarLot);

        const uint32_t p1Handle = Player::PlayerContext::Get(0).CurrentCarHandle();
        const uint32_t p2Handle = Player::PlayerContext::Get(1).CurrentCarHandle();
        g_state.Reset(p1Handle, p2Handle, isCarLot);

        // Warmup step 1: mount Player 2 (slot 1) first so warmup concludes with Player 1 live!
        if (!MountSlotAndSelectCar(screen, 1, p2Handle, 0)) {
            g_pendingMountSlot     = -1;
            g_carLotBuyerSlot      = -1;
            g_wasInCarLotSubDialog = false;
            Input::InputRouter::SetActiveShopMenuPlayer(0);
            g_state.Clear();
            g_activeScreen = nullptr;
            return;
        }
        Core::Logger::Info(
            "SplitCarSelect ACTIVE (%s): P1 handle=0x%08X, P2 handle=0x%08X (warmup mounting P2 first).",
            isCarLot ? "CAR LOT" : "GARAGE", p1Handle, p2Handle);
    }

    void* __fastcall Hook_CarSelectDtor(uint8_t* screen, void*, uint32_t flags) {
        if (screen == g_activeScreen) {
            if (!g_committingExit && g_state.active) {
                const int captureSlot = (g_carLotBuyerSlot >= 0) ? g_carLotBuyerSlot : g_state.liveSlot;
                GarageManager::CaptureProfile0IntoContext(captureSlot);
                GarageManager::SanitizeCareerRecords(&Player::PlayerContext::Get(captureSlot).CarStable());
                GarageManager::ApplyContextIntoProfile0(0);
                GarageManager::SetActiveShopPlayerIndex(0);
                Save::SaveManager::Save();
            }
            g_pendingMountSlot     = -1;
            g_carLotBuyerSlot      = -1;
            g_wasInCarLotSubDialog = false;
            Input::InputRouter::SetActiveShopMenuPlayer(0);
            g_state.Clear();
            g_activeScreen = nullptr;
        }
        using DtorFn = void*(__thiscall*)(void*, uint32_t);
        return reinterpret_cast<DtorFn>(g_origCarSelectDtor)(screen, flags);
    }

    void __fastcall Hook_CarSelectNotify(uint8_t* screen, void*, uint32_t msg, void* feObj, uint32_t d1, uint32_t d2) {
        using NotifyFn = void(__thiscall*)(void*, uint32_t, void*, uint32_t, uint32_t);

        if (g_forwardingVanilla) {
            reinterpret_cast<NotifyFn>(g_origCarSelectNotify)(screen, msg, feObj, d1, d2);
            return;
        }

        if (!IsEligibleCareerCarSelectScreen(screen)) {
            if (screen == g_activeScreen && g_state.active) {
                GarageManager::EnsurePlayer1RestoredBeforeWorldOrSave();
                g_pendingMountSlot = -1;
                g_state.Clear();
                g_activeScreen = nullptr;
            }
            reinterpret_cast<NotifyFn>(g_origCarSelectNotify)(screen, msg, feObj, d1, d2);
            return;
        }

        // Wait for the first kMsgTick so UIQRCarSelect completes its own constructor/init first.
        if (msg == kMsgTick && !CheckIsInSubDialog(screen) && (g_activeScreen != screen || !g_state.active)) {
            BeginSplitCarSelectSession(screen);
        }

        if (g_state.active && g_state.isCarLot && g_carLotBuyerSlot >= 0) {
            if (CheckIsInSubDialog(screen)) {
                g_wasInCarLotSubDialog = true;
            } else if (msg == kMsgTick && g_wasInCarLotSubDialog) {
                const int buyer = g_carLotBuyerSlot;
                GarageManager::CaptureProfile0IntoContext(buyer);
                auto& buyerCtx = Player::PlayerContext::Get(buyer);
                GarageManager::SanitizeCareerRecords(&buyerCtx.CarStable());
                g_state.slotCarHandle[buyer] = buyerCtx.CurrentCarHandle();
                Save::SaveManager::Save();
                Core::Logger::Info(
                    "SplitCarSelect Car Lot purchase dialog closed for Player %d -> cash=$%d, car=0x%08X",
                    buyer + 1, buyerCtx.Cash(), g_state.slotCarHandle[buyer]);
                g_carLotBuyerSlot      = -1;
                g_wasInCarLotSubDialog = false;
                Input::InputRouter::SetActiveShopMenuPlayer(0);
                g_state.slotSwitching  = true;
                g_state.switchFrames   = 0;
            }
        }

        if (g_state.active && !CheckIsInSubDialog(screen)) {
            if (msg == kMsgPadLeft || msg == kMsgPadRight || msg == kMsgPadAccept ||
                msg == kMsgPadBack || msg == kMsgButtonPressed) {
                // Swallow vanilla single-player nav/accept/back/button-press so neither player bypasses dual ready!
                return;
            }
        }

        if (msg == kMsgTick && g_state.active && !CheckIsInSubDialog(screen)) {
            if (g_pendingMountSlot >= 0) {
                const int slot = g_pendingMountSlot;
                g_pendingMountSlot = -1;
                MountSlotAndSelectCar(screen, slot, g_state.slotCarHandle[slot], 0);
                g_state.slotSwitching = true;
                g_state.switchFrames  = 0;
            } else {
                if (g_state.slotSwitching) {
                    const bool isFirstP2Warmup = (g_state.warmup == SplitCarSelectState::WarmupPhase::WarmupP2);
                    const int minFrames = isFirstP2Warmup ? 24 : 2;
                    const int maxFrames = isFirstP2Warmup ? 36 : 20;
                    g_state.AdvanceSwitchFrame(IsGarageCarLoaded(), minFrames, maxFrames);
                }
                PollDualPlayerControls(screen);
                if (!g_state.active) {
                    return;
                }
            }
        }

        reinterpret_cast<NotifyFn>(g_origCarSelectNotify)(screen, msg, feObj, d1, d2);
    }
} // namespace

void SplitCarSelect::InstallLateHooks() {
    InstallCareerRecordNullGuards();

    uintptr_t prevDtor = Core::HookManager::HookVtableSlot(
        "UIQRCarSelect::Dtor", kVtblCarSelectDtor, reinterpret_cast<void*>(&Hook_CarSelectDtor), 0x007BF460);
    if (prevDtor) g_origCarSelectDtor = prevDtor;

    uintptr_t prevNotify = Core::HookManager::HookVtableSlot(
        "UIQRCarSelect::NotificationMessage", kVtblCarSelectNotify, reinterpret_cast<void*>(&Hook_CarSelectNotify), 0x007C1770);
    if (prevNotify) g_origCarSelectNotify = prevNotify;

    Core::Logger::Info("SplitCarSelect hooked UIQRCarSelect (dual independent split-screen Career Garage enabled).");
}

void SplitCarSelect::OnFrameTick() {
    CleanupIfScreenGone();
    if (g_activeScreen && !IsEligibleCareerCarSelectScreen(g_activeScreen)) {
        GarageManager::EnsurePlayer1RestoredBeforeWorldOrSave();
        g_state.Clear();
        g_activeScreen = nullptr;
    }
}

bool SplitCarSelect::IsActive() {
    CleanupIfScreenGone();
    return g_state.active && g_activeScreen != nullptr && IsEligibleCareerCarSelectScreen(g_activeScreen);
}

bool SplitCarSelect::IsInSubDialog() {
    CleanupIfScreenGone();
    return !IsActive() || CheckIsInSubDialog(g_activeScreen);
}

bool SplitCarSelect::IsCarLotMode() {
    return IsActive() && g_state.isCarLot;
}

int SplitCarSelect::ActiveCarLotBuyerSlot() {
    return g_carLotBuyerSlot;
}

int SplitCarSelect::GetLiveRenderSlot() {
    return g_state.liveSlot;
}

bool SplitCarSelect::ShouldCaptureLiveSlot() {
    return IsActive() && !CheckIsInSubDialog(g_activeScreen) && g_pendingMountSlot < 0 && g_state.CanCaptureLiveSlot();
}

void SplitCarSelect::OnSlotCaptured(int slot) {
    CleanupIfScreenGone();
    if (!g_state.active || !g_activeScreen) return;
    const auto prevPhase = g_state.warmup;
    if (g_state.OnCaptured(slot)) {
        g_pendingMountSlot = 0;
        Core::Logger::Info("SplitCarSelect warmup P2 captured -> queued P1 live mount (WarmupP1).");
    } else if (prevPhase == SplitCarSelectState::WarmupPhase::WarmupP1 &&
               g_state.warmup == SplitCarSelectState::WarmupPhase::Live) {
        Core::Logger::Info("SplitCarSelect warmup complete -> BOTH P1 & P2 halves LIVE & independent!");
    }
}

bool SplitCarSelect::IsPlayerReady(int playerIdx) {
    return (playerIdx >= 0 && playerIdx <= 1) ? g_state.slotReady[playerIdx] : false;
}

bool SplitCarSelect::IsSlotCaptured(int playerIdx) {
    return (playerIdx >= 0 && playerIdx <= 1) ? g_state.slotCaptured[playerIdx] : false;
}

uint32_t SplitCarSelect::GetSlotCarHandle(int playerIdx) {
    return (playerIdx >= 0 && playerIdx <= 1) ? g_state.slotCarHandle[playerIdx] : 0xFFFFFFFFu;
}

} // namespace Coop::Garage
