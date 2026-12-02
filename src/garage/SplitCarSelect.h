#pragma once
#include <cstdint>

namespace Coop::Garage {

// Pure state machine for two-player independent Car Select navigation & capture coordination.
// Kept decoupled from Win32/D3D9/NFSMW memory so host unit tests can verify every transition.
struct SplitCarSelectState {
    enum class WarmupPhase : uint8_t {
        Inactive = 0,
        WarmupP2,
        WarmupP1,
        Live,
    };

    bool        active             = false;
    bool        isCarLot           = false;
    WarmupPhase warmup             = WarmupPhase::Inactive;
    int         liveSlot           = 0;        // 0 = Top (P1) mounted in Profile0, 1 = Bottom (P2) mounted in Profile0
    bool        slotSwitching      = false;    // True while waiting for newly mounted car + HUD to settle before capture
    int         switchFrames       = 0;
    int         pendingDelta[2]    = { 0, 0 }; // Queued scroll steps per player (-1 / +1)
    uint32_t    entryCarHandle[2]  = { 0xFFFFFFFFu, 0xFFFFFFFFu };
    uint32_t    slotCarHandle[2]   = { 0xFFFFFFFFu, 0xFFFFFFFFu };
    bool        slotReady[2]       = { false, false };
    bool        slotCaptured[2]    = { false, false };

    void Reset(uint32_t p1Handle, uint32_t p2Handle, bool carLotMode = false) {
        active             = true;
        isCarLot           = carLotMode;
        warmup             = WarmupPhase::WarmupP2;
        liveSlot           = 1; // Mount P2 first so initial warmup ends with P1 live!
        slotSwitching      = true;
        switchFrames       = 0;
        pendingDelta[0]    = 0;
        pendingDelta[1]    = 0;
        entryCarHandle[0]  = p1Handle;
        entryCarHandle[1]  = p2Handle;
        slotCarHandle[0]   = p1Handle;
        slotCarHandle[1]   = p2Handle;
        slotReady[0]       = false;
        slotReady[1]       = false;
        slotCaptured[0]    = false;
        slotCaptured[1]    = false;
    }

    void Clear() {
        active         = false;
        isCarLot       = false;
        warmup         = WarmupPhase::Inactive;
        liveSlot       = 0;
        slotSwitching  = false;
        switchFrames   = 0;
        pendingDelta[0] = pendingDelta[1] = 0;
        slotReady[0]   = slotReady[1]     = false;
        slotCaptured[0] = slotCaptured[1] = false;
    }

    void EnqueueScroll(int playerIdx, int delta) {
        if (!active || playerIdx < 0 || playerIdx > 1 || delta == 0) return;
        if (slotReady[playerIdx]) return; // Locked players do not accidentally scroll away
        pendingDelta[playerIdx] += (delta > 0) ? 1 : -1;
    }

    bool ToggleReady(int playerIdx) {
        if (!active || warmup != WarmupPhase::Live) return false;
        if (playerIdx < 0 || playerIdx > 1) return false;
        slotReady[playerIdx] = !slotReady[playerIdx];
        return BothReady();
    }

    // Returns true if P1/global Back should exit Car Select; otherwise only unlocks P1's Ready state.
    bool HandleBack(int playerIdx) {
        if (!active) return true;
        if (playerIdx == 0) {
            if (slotReady[0]) {
                slotReady[0] = false;
                return false;
            }
            return true;
        }
        if (playerIdx == 1) {
            slotReady[1] = false;
        }
        return false;
    }

    bool BothReady() const {
        return active && warmup == WarmupPhase::Live && slotReady[0] && slotReady[1];
    }

    bool CanCaptureLiveSlot() const {
        return active && !slotSwitching && (liveSlot == 0 || liveSlot == 1);
    }

    void AdvanceSwitchFrame(bool garageCarLoaded, int minFrames = 2, int maxFrames = 20) {
        if (!active || !slotSwitching) return;
        ++switchFrames;
        if ((switchFrames >= minFrames && garageCarLoaded) || switchFrames >= maxFrames) {
            slotSwitching = false;
        }
    }

    // Returns true if the renderer just captured WarmupP2 and should now mount P1 for WarmupP1.
    bool OnCaptured(int slot) {
        if (slot < 0 || slot > 1) return false;
        slotCaptured[slot] = true;
        if (warmup == WarmupPhase::WarmupP2 && slot == 1) {
            warmup        = WarmupPhase::WarmupP1;
            liveSlot      = 0;
            slotSwitching = true;
            switchFrames  = 0;
            return true;
        }
        if (warmup == WarmupPhase::WarmupP1 && slot == 0) {
            warmup = WarmupPhase::Live;
        }
        return false;
    }
};

class SplitCarSelect {
public:
    static void InstallLateHooks();
    static void OnFrameTick();

    static bool IsActive();
    static bool IsInSubDialog();
    static bool IsCarLotMode();
    static int  ActiveCarLotBuyerSlot();
    static int  GetLiveRenderSlot();
    static bool ShouldCaptureLiveSlot();
    static void OnSlotCaptured(int slot);

    static bool IsPlayerReady(int playerIdx);
    static bool IsSlotCaptured(int playerIdx);
    static uint32_t GetSlotCarHandle(int playerIdx);
};

} // namespace Coop::Garage
