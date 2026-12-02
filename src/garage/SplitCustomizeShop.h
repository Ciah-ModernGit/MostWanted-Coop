#pragma once
#include <cstdint>

namespace Coop::Garage {

enum class CustomizeMenuDepth : uint8_t {
    MainCategory = 0,
    SubCategory  = 1,
    ItemBrowser  = 2,
};

enum class CustomizeMainCat : uint8_t {
    Performance = 0,
    Parts       = 1,
    Visuals     = 2,
    ExitShop    = 3,
};

struct CustomizeItemEntry {
    int16_t partIndex = -1;
    int     perfLevel = 0;   // 0=Stock, 1=Street, 2=Super, 3=Pro, 4=Junkman
    int     price     = 0;
    bool    installed = false;
    char    label[48] = {};
};

struct PlayerCustomizePanelState {
    bool               customizable  = true;
    CustomizeMenuDepth depth         = CustomizeMenuDepth::MainCategory;
    int                mainCursor    = 0;  // 0..3 (Performance, Parts, Visuals, Done/Exit)
    int                subCursor     = 0;
    int                itemCursor    = 0;
    int                itemCount     = 0;
    int                activeSlotId  = -1; // CAR_SLOT_ID (Parts/Visuals) or 0..6 (Performance)
    bool               isPerformance = false;
    bool               dirtyPreview  = false;
    bool               exitReady     = false;
    int                cash          = 0;
    char               statusMsg[64] = {};
    uint32_t           statusUntilMs = 0;
    CustomizeItemEntry items[128]{};
};

// Pure state machine for true simultaneous two-player Customization Shop coordination.
struct SplitCustomizeShopState {
    enum class WarmupPhase : uint8_t {
        Inactive = 0,
        WarmupP2,
        WarmupP1,
        Live,
    };

    bool        active          = false;
    WarmupPhase warmup          = WarmupPhase::Inactive;
    int         liveSlot        = 0;
    int         lastPreviewSlot = 0;
    bool        slotCaptured[2] = { false, false };
    bool        slotSwitching   = false;
    int         switchFrames    = 0;
    bool        dirtyPreview[2] = { false, false };
    bool        exitReady[2]    = { false, false };

    void Reset() {
        active          = true;
        warmup          = WarmupPhase::WarmupP2;
        liveSlot        = 1; // Render & capture P2 car preview first so warmup ends with P1 live!
        lastPreviewSlot = 1;
        slotCaptured[0] = false;
        slotCaptured[1] = false;
        slotSwitching   = true;
        switchFrames    = 0;
        dirtyPreview[0] = false;
        dirtyPreview[1] = false;
        exitReady[0]    = false;
        exitReady[1]    = false;
    }

    void Clear() {
        active          = false;
        warmup          = WarmupPhase::Inactive;
        liveSlot        = 0;
        lastPreviewSlot = 0;
        slotCaptured[0] = false;
        slotCaptured[1] = false;
        slotSwitching   = false;
        switchFrames    = 0;
        dirtyPreview[0] = false;
        dirtyPreview[1] = false;
        exitReady[0]    = false;
        exitReady[1]    = false;
    }

    bool CanCaptureLiveSlot() const {
        return active && !slotSwitching && (liveSlot == 0 || liveSlot == 1);
    }

    void AdvanceSwitchFrame(bool garageCarLoaded, int minFrames = 2, int maxFrames = 18) {
        if (!active || !slotSwitching) return;
        ++switchFrames;
        if ((switchFrames >= minFrames && garageCarLoaded) || switchFrames >= maxFrames) {
            slotSwitching = false;
        }
    }

    bool OnCaptured(int slot) {
        if (slot < 0 || slot > 1) return false;
        slotCaptured[slot] = true;
        if (warmup == WarmupPhase::WarmupP2 && slot == 1) {
            warmup          = WarmupPhase::WarmupP1;
            liveSlot        = 0;
            lastPreviewSlot = 0;
            slotSwitching   = true;
            switchFrames    = 0;
            return true;
        }
        if (warmup == WarmupPhase::WarmupP1 && slot == 0) {
            warmup          = WarmupPhase::Live;
            lastPreviewSlot = 0;
        }
        return false;
    }

    int PickNextDirtyPreviewSlot() const {
        if (!active || warmup != WarmupPhase::Live || slotSwitching) return -1;
        if (dirtyPreview[0] && dirtyPreview[1]) {
            return (lastPreviewSlot == 0) ? 1 : 0;
        }
        if (dirtyPreview[0]) return 0;
        if (dirtyPreview[1]) return 1;
        return -1;
    }

    bool BothExitReady() const {
        return active && warmup == WarmupPhase::Live && exitReady[0] && exitReady[1];
    }
};

class SplitCustomizeShop {
public:
    static void InstallLateHooks();
    static void OnFrameTick();
    static bool IsActive();
    static bool IsInSubDialog();

    static int  GetLiveRenderSlot();
    static bool ShouldCaptureLiveSlot();
    static void OnSlotCaptured(int slot);
    static bool IsSlotCaptured(int playerIdx);

    static const PlayerCustomizePanelState& GetPlayerPanel(int playerIdx);
    static const char* GetSubCategoryName(CustomizeMainCat cat, int subIdx);
    static int GetSubCategoryCount(CustomizeMainCat cat);
};

} // namespace Coop::Garage
