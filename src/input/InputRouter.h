#pragma once
#include <cstddef>
#include <cstdint>

namespace Coop::Input {

enum class ControllerBackend : uint8_t {
    None = 0,
    XInput = 1,
    DirectInput = 2,
};

struct ControllerSlotInfo {
    int               deviceId       = -1; // 0..3 XInput, 10..13 USB Direct
    ControllerBackend backend        = ControllerBackend::None;
    int               slotIndex      = 0;  // 0..3
    bool              connected      = false;
    char              deviceName[64] = {};
    int               assignedPlayer = -1; // -1 none, 0 P1, 1 P2
};

struct ControlsMenuUiState {
    bool open             = false;
    int  activeProfileTab = 0;     // 0=KB P1, 1=KB P2, 2=Pad P1, 3=Pad P2
    bool autoDetectActive = false;
    int  autoDetectPlayer = 0;
    int  assignedDeviceId = -1;
    bool assignedOnline   = false;
};

class InputRouter {
public:
    static void InstallEarlyHooks();
    static void OnIOModuleInitialized();
    static void InstallLateHooks();
    static void OnFrameTick();

    static void LoadControlBindings(const char* controlsIniPath);
    static void SaveControlBindings(const char* controlsIniPath);

    static int GetPlayerIOModulePort(int playerIndex);
    static bool IsControllerConnected(int xinputIndex);
    static bool IsDeviceIdConnected(int deviceId);
    static int GetPlayerControllerSlot(int playerIndex);
    static bool AssignPlayerControllerSlot(int playerIndex, int newDeviceId, bool persistIni = true, bool emitToast = true);
    static int CyclePlayerControllerSlot(int playerIndex, int direction, bool persistIni = true, bool emitToast = true);
    static int GetControllerSlotsSnapshot(ControllerSlotInfo* outSlots, int maxSlots);
    static bool IsControlsMenuOpen();
    static ControlsMenuUiState GetControlsMenuState();

    static int GetPlayerActionVk(int playerIndex, int actionRow, int slot);
    static bool PollPlayerXInputNav(int playerIndex, bool& outLeft, bool& outRight, bool& outAccept, bool& outBack);
    static bool PollPlayerNavFull(
        int playerIndex,
        bool& outUp, bool& outDown, bool& outLeft, bool& outRight,
        bool& outAccept, bool& outBack);
    static bool PollPlayerTriggerConsent(int playerIndex, bool& outAgree, bool& outCancel);
    static void SetActiveShopMenuPlayer(int playerIndex);
    static int ActiveShopMenuPlayer();
    static void SetMenuInputBlocked(bool blocked);
    static bool IsMenuInputBlocked();

    // Pure helpers exposed for host unit tests (narrow ANSI char* matching NFSMW FEng "%s" & bStrNCpy!)
    static bool IsValidControllerDeviceId(int deviceId);
    static void FormatDeviceSlotLabel(int deviceId, char* outBuf, size_t cap);
    static float NormalizeStickAxis(int16_t rawValue, int deadzone, int signDir);
    static float NormalizeTrigger(uint8_t rawValue, int threshold);
    static float NormalizeDirectInputAxis(int32_t rawValue, int32_t axisMin, int32_t axisMax, int deadzone, int signDir);
    static void DecodePovDirection(uint32_t povHundredths, bool& outUp, bool& outDown, bool& outLeft, bool& outRight);
    static void FormatVirtualKeyName(int vk, char* outBuf, size_t cap);
    static void FormatPadCodeName(int padCode, char* outBuf, size_t cap);
};

} // namespace Coop::Input
