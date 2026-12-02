#include "input/InputRouter.h"
#include "core/ConfigurationManager.h"
#include "core/HookManager.h"
#include "core/Logger.h"
#include "game/GameAddresses.h"
#include "game/GameTypes.h"
#include "player/PlayerContext.h"
#include "ui/NativeUIManager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <windows.h>
#include <xinput.h>
#include <dinput.h>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

namespace Coop::Input {

namespace {
    constexpr int kNumGameActions   = 76;
    constexpr int kNumNativeUiRows  = 18; // Exact 18 rows in Options_PC_Controller.fng & Pause_PC_Controller.fng!
    constexpr int kNumBindingSlots  = 2;  // 0 = Primary, 1 = Secondary

    enum PadInput : int {
        PI_NONE = 0, PI_A, PI_B, PI_X, PI_Y, PI_LB, PI_RB, PI_BACK, PI_START, PI_LS, PI_RS,
        PI_DUP, PI_DDOWN, PI_DLEFT, PI_DRIGHT, PI_LT, PI_RT,
        PI_LSL, PI_LSR, PI_LSU, PI_LSD, PI_RSL, PI_RSR, PI_RSU, PI_RSD,
        PI_BTN1, PI_BTN2, PI_BTN3, PI_BTN4, PI_BTN5, PI_BTN6, PI_BTN7, PI_BTN8,
        PI_BTN9, PI_BTN10, PI_BTN11, PI_BTN12, PI_BTN13, PI_BTN14, PI_BTN15, PI_BTN16,
        PI_AXIS_Z_NEG, PI_AXIS_Z_POS,
        PI_AXIS_RX_NEG, PI_AXIS_RX_POS,
        PI_AXIS_RY_NEG, PI_AXIS_RY_POS,
        PI_AXIS_RZ_NEG, PI_AXIS_RZ_POS,
        PI_COUNT
    };

    const char* const kPadIds[PI_COUNT] = {
        "NONE", "A", "B", "X", "Y", "LB", "RB", "BACK", "START", "LS", "RS",
        "DUP", "DDOWN", "DLEFT", "DRIGHT", "LT", "RT",
        "LSLEFT", "LSRIGHT", "LSUP", "LSDOWN", "RSLEFT", "RSRIGHT", "RSUP", "RSDOWN",
        "BTN1", "BTN2", "BTN3", "BTN4", "BTN5", "BTN6", "BTN7", "BTN8",
        "BTN9", "BTN10", "BTN11", "BTN12", "BTN13", "BTN14", "BTN15", "BTN16",
        "ZNEG", "ZPOS", "RXNEG", "RXPOS", "RYNEG", "RYPOS", "RZNEG", "RZPOS"
    };

    const char* const kPadDisplayNames[PI_COUNT] = {
        "---", "A Button", "B Button", "X Button", "Y Button",
        "LB", "RB", "Back", "Start", "LS Click", "RS Click",
        "D-Pad Up", "D-Pad Down", "D-Pad Left", "D-Pad Right",
        "LT", "RT",
        "LS Left", "LS Right", "LS Up", "LS Down",
        "RS Left", "RS Right", "RS Up", "RS Down",
        "Button 1", "Button 2", "Button 3", "Button 4",
        "Button 5", "Button 6", "Button 7", "Button 8",
        "Button 9", "Button 10", "Button 11", "Button 12",
        "Button 13", "Button 14", "Button 15", "Button 16",
        "Axis Z-", "Axis Z+",
        "Axis RX-", "Axis RX+",
        "Axis RY-", "Axis RY+",
        "Axis RZ-", "Axis RZ+"
    };

    const WORD kPadButtonMask[PI_DRIGHT + 1] = {
        0, XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
        XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_START,
        XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB,
        XINPUT_GAMEPAD_DPAD_UP, XINPUT_GAMEPAD_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_RIGHT
    };

    struct ActionDef {
        const char* id;
        const char* secId;
        int         channel;      // Exact index into 0x008F6D80 / 0x0091F418 (0..17)
        int         defPad1;
        int         defPad2;
        int         defKeyP1_1;   // Player 1 Keyboard Primary
        int         defKeyP1_2;   // Player 1 Keyboard Secondary
        int         defKeyP2_1;   // Player 2 Keyboard Primary
        int         defKeyP2_2;   // Player 2 Keyboard Secondary
        bool        isSteer;
    };

    // Exact 1-to-1 match with rows 0..17 of NFSMW's native Options_PC_Controller.fng & Pause_PC_Controller.fng!
    const ActionDef kActionDefs[kNumNativeUiRows] = {
        { "Gas",          "Gas2",          0,  PI_RT,    PI_NONE, VK_UP,       0,      'W',    VK_NUMPAD8, false },
        { "Brake",        "Brake2",        1,  PI_LT,    PI_NONE, VK_DOWN,     0,      'S',    VK_NUMPAD5, false },
        { "SteerLeft",    "SteerLeft2",    2,  PI_LSL,   PI_DLEFT,VK_LEFT,     0,      'A',    VK_NUMPAD4, true  },
        { "SteerRight",   "SteerRight2",   3,  PI_LSR,   PI_DRIGHT,VK_RIGHT,   0,      'D',    VK_NUMPAD6, true  },
        { "Handbrake",    "Handbrake2",    4,  PI_A,     PI_NONE, VK_SPACE,    0,      'F',    VK_NUMPAD0, false },
        { "Speedbreaker", "Speedbreaker2", 5,  PI_X,     PI_NONE, VK_RCONTROL, 'X',    'E',    VK_ADD,     false },
        { "Nitrous",      "Nitrous2",      6,  PI_B,     PI_NONE, VK_LSHIFT,   'N',    'Q',    VK_RSHIFT,  false },
        { "ShiftDown",    "ShiftDown2",    7,  PI_LB,    PI_NONE, VK_LCONTROL, 0,      'Z',    0,          false },
        { "ShiftUp",      "ShiftUp2",      8,  PI_RB,    PI_NONE, VK_RMENU,    0,      'C',    0,          false },
        { "Reset",        "Reset2",        9,  PI_BACK,  PI_NONE, 'R',         0,      'G',    0,          false },
        { "EngageEvent",  "EngageEvent2",  10, PI_DUP,   PI_NONE, VK_RETURN,   0,      'Y',    0,          false },
        { "BlacklistSMS", "BlacklistSMS2", 11, PI_DDOWN, PI_NONE, 'B',         0,      'U',    0,          false },
        { "PadLeft",      "PadLeft2",      12, PI_NONE,  PI_NONE, 'M',         0,      0,      0,          false },
        { "WorldMap",     "WorldMap2",     13, PI_NONE,  PI_NONE, '9',         0,      0,      0,          false },
        { "SkipMusic",    "SkipMusic2",    14, PI_NONE,  PI_NONE, 'T',         0,      0,      0,          false },
        { "Camera",       "Camera2",       15, PI_Y,     PI_NONE, 'V',         0,      'I',    0,          false },
        { "LookBack",     "LookBack2",     16, PI_RS,    PI_NONE, 'L',         0,      'K',    0,          false },
        { "PullBackCam",  "PullBackCam2",  17, PI_NONE,  PI_NONE, 'P',         0,      'O',    0,          false },
    };

    struct DeviceChannel {
        int      type;
        uint32_t hash;
        float*   prev;
        float*   cur;
    };

    struct VirtualInputDevice {
        void**         vtbl;
        uint8_t        pad0[0x14];
        DeviceChannel* channels;    // +0x18
        float*         prev;        // +0x1C
        float*         cur;         // +0x20
        int            port;        // +0x24
        int            playerIndex; // 0 = Player 1, 1 = Player 2
        uint8_t        pad1[0x40];
    };

    static_assert(sizeof(DeviceChannel) == 0x10, "NFSMW DeviceChannel layout mismatch");
    static_assert(offsetof(VirtualInputDevice, channels) == 0x18, "NFSMW InputDevice.channels offset mismatch");
    static_assert(offsetof(VirtualInputDevice, prev) == 0x1C, "NFSMW InputDevice.prev offset mismatch");
    static_assert(offsetof(VirtualInputDevice, cur) == 0x20, "NFSMW InputDevice.cur offset mismatch");
    static_assert(offsetof(VirtualInputDevice, port) == 0x24, "NFSMW InputDevice.port offset mismatch");
    static_assert(sizeof(VirtualInputDevice) == 0x6C, "NFSMW InputDevice size mismatch");

    using XInputGetStateFn   = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
    using DirectInput8CreateFn = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);

    struct DirectInputSlot {
        bool                 connected    = false;
        GUID                 guidInstance = {};
        IDirectInputDevice8A* device      = nullptr;
        char                 name[64]     = {};
        DIJOYSTATE2          state        = {};
        bool                 hasState     = false;
        int32_t              axisMin[6]   = { 0, 0, 0, 0, 0, 0 };
        int32_t              axisMax[6]   = { 65535, 65535, 65535, 65535, 65535, 65535 };
    };

    XInputGetStateFn    g_pXInputGetState = nullptr;
    bool                g_xinputSearched  = false;
    IDirectInput8A*     g_dinput8         = nullptr;
    bool                g_dinputSearched  = false;
    DirectInputSlot     g_diSlots[4]      = {};
    XINPUT_STATE        g_xiState[4]      = {};
    bool                g_xiConnected[4]  = {};
    DWORD               g_nextXiProbeMs[4]= {};
    DWORD               g_nextRawProbeMs  = 0;
    UINT                g_lastRawCount    = 0;
    bool                g_diForceRefresh  = false;
    bool                g_hotplugSeeded   = false;

    VirtualInputDevice* g_devices[2]      = { nullptr, nullptr };
    void*               g_deviceVtbl[24]  = {};

    char  g_controlsIniPath[MAX_PATH]                     = {};
    int   g_padBind[2][kNumNativeUiRows][kNumBindingSlots] = {};
    int   g_keyBind[2][kNumNativeUiRows][kNumBindingSlots] = {};
    float g_kbSteer[2][2]                                 = {};
    DWORD g_lastPollMs[2]                                 = {};
    int   g_loggedConnState[2]                            = { -1, -1 };
    bool  g_menuBlocked                                   = false;

    // Native UIOptionsPCController (Options_PC_Controller.fng & Pause_PC_Controller.fng) state
    // 0 = Keyboard - Player 1, 1 = Keyboard - Player 2, 2 = Controller - Player 1, 3 = Controller - Player 2
    int      g_activeUiProfile            = 0;
    int      g_lastSwitchDir              = 0;
    bool     g_captureActive              = false;
    bool     g_captureWaitAllRelease      = false;
    int      g_captureRow                 = 0;
    int      g_captureSlot                = 0;
    DWORD    g_captureStartMs             = 0;
    DWORD    g_suppressPostCaptureUntilMs = 0;

    uint8_t* g_controlsUiPtr              = nullptr;
    DWORD    g_controlsMenuLastTickMs     = 0;
    bool     g_padAutoDetectActive        = false;
    bool     g_padAutoDetectWaitRelease   = false;
    int      g_padAutoDetectPlayer        = 0;
    DWORD    g_padAutoDetectStartMs       = 0;
    bool     g_prevSlotCycleKey           = false;
    bool     g_prevSlotDetectKey          = false;
    char     g_deviceHeaderBuf[64]        = {};

    uintptr_t g_origFEInitInput        = Addr::kFnFEInitInput;
    uintptr_t g_origCreatePlayers      = Addr::kFnCreatePlayers;
    uintptr_t g_origGetCtrlAttribs     = Addr::kFnGetCtrlAttribs;
    uintptr_t g_origPausePush          = 0x005257F0;
    void*     g_origQueuePackageSwitch = nullptr;

    void*     g_origHasMultipleConfigs = nullptr;
    void*     g_origUISwitchDevice     = nullptr;
    void*     g_origGetDeviceHeader    = nullptr;
    void*     g_origGetBindingText     = nullptr;
    void*     g_origBeginCapture       = nullptr;
    void*     g_origIsCapturing        = nullptr;
    void*     g_origUnbindSlot         = nullptr;
    void*     g_origResetDefaults      = nullptr;
    void*     g_origHasNoDirtyChanges  = nullptr;
    void*     g_origRevertBackup       = nullptr;
    void*     g_origUIControlsNotify   = nullptr;
    bool      g_prevUiTabSwitch        = false;

    int       g_activeCarSelectPlayer  = -1;
    int       g_activeShopMenuPlayer   = 0;

    void* OsAllocZeroed(size_t bytes) {
        return VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    }

    void EnsureXInputLoaded() {
        if (g_xinputSearched) return;
        g_xinputSearched = true;
        const char* const dllNames[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
        for (const char* name : dllNames) {
            HMODULE h = LoadLibraryA(name);
            if (h) {
                g_pXInputGetState = reinterpret_cast<XInputGetStateFn>(GetProcAddress(h, "XInputGetState"));
                if (g_pXInputGetState) {
                    Core::Logger::Info("InputRouter loaded %s for simultaneous controller polling.", name);
                    return;
                }
            }
        }
        Core::Logger::Warn("InputRouter could not find XInput DLL; keyboard controls remain active.");
    }

    bool WindowHasFocus() {
        HWND fg = GetForegroundWindow();
        if (!fg) return false;
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        return pid == GetCurrentProcessId();
    }

    bool IsVkDown(int vk) {
        return vk > 0 && vk < 256 && (GetAsyncKeyState(vk) & 0x8000) != 0;
    }

    // Converts Win32 Virtual-Key to DirectInput DIK scancode so P1's bindings also sync to 1-Player mode (0x0091F418)!
    uint32_t VirtualKeyToDIK(int vk) {
        if (vk <= 0) return 0;
        switch (vk) {
            case VK_UP:       return 0xC8;
            case VK_DOWN:     return 0xD0;
            case VK_LEFT:     return 0xCB;
            case VK_RIGHT:    return 0xCD;
            case VK_PRIOR:    return 0xC9;
            case VK_NEXT:     return 0xD1;
            case VK_HOME:     return 0xC7;
            case VK_END:      return 0xCF;
            case VK_INSERT:   return 0xD2;
            case VK_DELETE:   return 0xD3;
            case VK_RCONTROL: return 0x9D;
            case VK_RMENU:    return 0xB8;
            case VK_DIVIDE:   return 0xB5;
            default: {
                UINT sc = MapVirtualKeyA(static_cast<UINT>(vk), MAPVK_VK_TO_VSC);
                return sc & 0xFFu;
            }
        }
    }

    void SyncPlayer1KeyboardToVanilla1PTable() {
        // 0x0091F418 is initialized from 0x008F6D80 during IOModule setup; only write if already initialized
        if (Game::MemAt<uint32_t>(0x0091F418) == 0) return;
        for (int row = 0; row < kNumNativeUiRows; ++row) {
            uintptr_t entry = 0x0091F418u + static_cast<uintptr_t>(row) * 0x34u;
            for (int slot = 0; slot < 2; ++slot) {
                int vk = g_keyBind[0][row][slot];
                uint32_t dik = VirtualKeyToDIK(vk);
                uintptr_t cell = entry + (slot == 0 ? 0x04u : 0x10u);
                if (dik != 0) {
                    Game::MemAt<uint32_t>(cell + 0x00) = 1u; // Keyboard device type
                    Game::MemAt<uint32_t>(cell + 0x04) = dik;
                    Game::MemAt<uint32_t>(cell + 0x08) = 0u;
                } else {
                    Game::MemAt<uint32_t>(cell + 0x00) = 0u;
                    Game::MemAt<uint32_t>(cell + 0x04) = 0u;
                    Game::MemAt<uint32_t>(cell + 0x08) = 0u;
                }
            }
        }
    }

    bool EnsureDirectInputLoaded() {
        if (g_dinput8) return true;
        if (g_dinputSearched) return false;
        g_dinputSearched = true;
        HMODULE h = LoadLibraryA("dinput8.dll");
        if (!h) {
            Core::Logger::Warn("InputRouter could not load dinput8.dll; USB Direct controllers unavailable.");
            return false;
        }
        auto fnCreate = reinterpret_cast<DirectInput8CreateFn>(GetProcAddress(h, "DirectInput8Create"));
        if (!fnCreate) {
            Core::Logger::Warn("InputRouter: DirectInput8Create not exported in dinput8.dll.");
            return false;
        }
        HRESULT hr = fnCreate(GetModuleHandleA(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8A,
                              reinterpret_cast<void**>(&g_dinput8), nullptr);
        if (FAILED(hr) || !g_dinput8) {
            g_dinput8 = nullptr;
            Core::Logger::Warn("InputRouter: DirectInput8Create failed (hr=0x%08X).", static_cast<unsigned>(hr));
            return false;
        }
        Core::Logger::Info("InputRouter loaded dinput8.dll for USB DirectInput8 hot-plug controllers.");
        return true;
    }

    bool ContainsCaseInsensitive(const char* haystack, const char* needle) {
        if (!haystack || !needle || !*needle) return false;
        const size_t nlen = std::strlen(needle);
        for (const char* p = haystack; *p; ++p) {
            if (_strnicmp(p, needle, nlen) == 0) return true;
        }
        return false;
    }

    bool ParseHexField(const char* str, const char* prefix, uint16_t& outVal) {
        if (!str || !prefix) return false;
        const size_t plen = std::strlen(prefix);
        for (const char* p = str; *p; ++p) {
            if (_strnicmp(p, prefix, plen) == 0) {
                char* endp = nullptr;
                unsigned long v = std::strtoul(p + plen, &endp, 16);
                if (endp != p + plen) {
                    outVal = static_cast<uint16_t>(v & 0xFFFFu);
                    return true;
                }
            }
        }
        return false;
    }

    int CollectXInputVidPids(uint32_t* outList, int maxCount) {
        if (!outList || maxCount <= 0) return 0;
        UINT numDev = 0;
        if (GetRawInputDeviceList(nullptr, &numDev, sizeof(RAWINPUTDEVICELIST)) != 0 || numDev == 0) {
            return 0;
        }
        if (numDev > 128) numDev = 128;
        RAWINPUTDEVICELIST devs[128]{};
        if (GetRawInputDeviceList(devs, &numDev, sizeof(RAWINPUTDEVICELIST)) == static_cast<UINT>(-1)) {
            return 0;
        }
        int found = 0;
        for (UINT i = 0; i < numDev && found < maxCount; ++i) {
            if (devs[i].dwType != RIM_TYPEHID) continue;
            char name[512] = {};
            UINT sz = sizeof(name);
            if (GetRawInputDeviceInfoA(devs[i].hDevice, RIDI_DEVICENAME, name, &sz) == static_cast<UINT>(-1)) continue;
            if (!ContainsCaseInsensitive(name, "IG_")) continue;
            uint16_t vid = 0, pid = 0;
            if (ParseHexField(name, "VID_", vid) && ParseHexField(name, "PID_", pid)) {
                const uint32_t key = (static_cast<uint32_t>(vid)) | (static_cast<uint32_t>(pid) << 16);
                bool dup = false;
                for (int j = 0; j < found; ++j) {
                    if (outList[j] == key) { dup = true; break; }
                }
                if (!dup) outList[found++] = key;
            }
        }
        return found;
    }

    void EmitSlotConnectionToast(int deviceId, bool connected, const char* overrideName = nullptr) {
        if (deviceId < 0) return;
        const auto& cfg = Core::ConfigurationManager::Get();
        const int assignedPl = (cfg.player1Device == deviceId) ? 0 : ((cfg.player2Device == deviceId) ? 1 : -1);

        char slotLbl[32] = {};
        InputRouter::FormatDeviceSlotLabel(deviceId, slotLbl, sizeof(slotLbl));

        const char* hwName = overrideName;
        if (!hwName || !hwName[0]) {
            if (deviceId <= 3) {
                hwName = "Xbox / XInput Controller";
            } else {
                const int di = deviceId - 10;
                hwName = (di >= 0 && di < 4 && g_diSlots[di].name[0]) ? g_diSlots[di].name : "USB Direct Controller";
            }
        }

        char devLine[96] = {};
        std::snprintf(devLine, sizeof(devLine), "%s  |  %s", slotLbl, hwName);

        char statusLine[96] = {};
        uint32_t accent = 0xFF42E868u;
        if (connected) {
            if (assignedPl == 0) {
                std::snprintf(statusLine, sizeof(statusLine), "ASSIGNED: PLAYER 1 ACTIVE");
                accent = 0xFFFFB830u;
            } else if (assignedPl == 1) {
                std::snprintf(statusLine, sizeof(statusLine), "ASSIGNED: PLAYER 2 ACTIVE");
                accent = 0xFF388CFFu;
            } else {
                std::snprintf(statusLine, sizeof(statusLine), "READY - ASSIGN IN OPTIONS > CONTROLS");
                accent = 0xFF42E868u;
            }
        } else {
            accent = 0xFFFF3A3Au;
            if (assignedPl >= 0) {
                std::snprintf(statusLine, sizeof(statusLine), "PLAYER %d FALLBACK: KEYBOARD ACTIVE", assignedPl + 1);
            } else {
                std::snprintf(statusLine, sizeof(statusLine), "%s UNPLUGGED", slotLbl);
            }
        }

        UI::NativeUIManager::PushControllerToast(
            connected ? "CONTROLLER CONNECTED" : "CONTROLLER DISCONNECTED",
            devLine, statusLine, accent, connected, 4000);
    }

    struct EnumDiCtx {
        uint32_t            xinputIds[16]{};
        int                 numXInput = 0;
        DIDEVICEINSTANCEA   found[8]{};
        int                 numFound  = 0;
    };

    BOOL CALLBACK EnumDiDevicesCb(const DIDEVICEINSTANCEA* inst, void* ctxVoid) {
        if (!inst || !ctxVoid) return DIENUM_CONTINUE;
        auto* ctx = static_cast<EnumDiCtx*>(ctxVoid);
        if (ctx->numFound >= 8) return DIENUM_STOP;
        const uint32_t vp = static_cast<uint32_t>(inst->guidProduct.Data1);
        for (int i = 0; i < ctx->numXInput; ++i) {
            if (ctx->xinputIds[i] == vp) {
                return DIENUM_CONTINUE; // Skip XInput device exposed also via DirectInput!
            }
        }
        ctx->found[ctx->numFound++] = *inst;
        return DIENUM_CONTINUE;
    }

    void QueryDiAxisRanges(DirectInputSlot& slot) {
        const DWORD offsets[6] = {
            DIJOFS_X, DIJOFS_Y, DIJOFS_Z, DIJOFS_RX, DIJOFS_RY, DIJOFS_RZ
        };
        for (int a = 0; a < 6; ++a) {
            slot.axisMin[a] = 0;
            slot.axisMax[a] = 65535;
            DIPROPRANGE pr{};
            pr.diph.dwSize       = sizeof(DIPROPRANGE);
            pr.diph.dwHeaderSize = sizeof(DIPROPHEADER);
            pr.diph.dwObj        = offsets[a];
            pr.diph.dwHow        = DIPH_BYOFFSET;
            if (SUCCEEDED(slot.device->GetProperty(DIPROP_RANGE, &pr.diph)) && pr.lMax > pr.lMin) {
                slot.axisMin[a] = pr.lMin;
                slot.axisMax[a] = pr.lMax;
            }
        }
    }

    void RefreshDirectInputDevices(bool emitToasts) {
        g_diForceRefresh = false;
        if (!EnsureDirectInputLoaded()) return;

        EnumDiCtx ctx{};
        ctx.numXInput = CollectXInputVidPids(ctx.xinputIds, 16);
        g_dinput8->EnumDevices(DI8DEVCLASS_GAMECTRL, &EnumDiDevicesCb, &ctx, DIEDFL_ATTACHEDONLY);

        // 1. Keep existing GUIDs in their current slots; disconnect removed ones
        bool kept[8]{};
        for (int s = 0; s < 4; ++s) {
            if (!g_diSlots[s].connected) continue;
            int match = -1;
            for (int f = 0; f < ctx.numFound; ++f) {
                if (std::memcmp(&g_diSlots[s].guidInstance, &ctx.found[f].guidInstance, sizeof(GUID)) == 0) {
                    match = f;
                    break;
                }
            }
            if (match >= 0) {
                kept[match] = true;
            } else {
                char oldName[64] = {};
                strncpy_s(oldName, sizeof(oldName), g_diSlots[s].name, _TRUNCATE);
                if (g_diSlots[s].device) {
                    g_diSlots[s].device->Unacquire();
                    g_diSlots[s].device->Release();
                }
                g_diSlots[s] = {};
                Core::Logger::Info("USB Direct Slot %d disconnected (%s).", s, oldName[0] ? oldName : "USB Gamepad");
                if (emitToasts) {
                    EmitSlotConnectionToast(10 + s, false, oldName);
                }
            }
        }

        // 2. Assign newly discovered devices to lowest free slot 0..3
        HWND hwnd = Game::MemAt<HWND>(0x00982BF4);
        if (!hwnd || !IsWindow(hwnd)) hwnd = GetForegroundWindow();

        for (int f = 0; f < ctx.numFound; ++f) {
            if (kept[f]) continue;
            int freeSlot = -1;
            for (int s = 0; s < 4; ++s) {
                if (!g_diSlots[s].connected) { freeSlot = s; break; }
            }
            if (freeSlot < 0) break;

            IDirectInputDevice8A* dev = nullptr;
            if (FAILED(g_dinput8->CreateDevice(ctx.found[f].guidInstance, &dev, nullptr)) || !dev) continue;
            if (FAILED(dev->SetDataFormat(&c_dfDIJoystick2))) {
                dev->Release();
                continue;
            }
            if (hwnd) {
                dev->SetCooperativeLevel(hwnd, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE);
            }

            DirectInputSlot& dst = g_diSlots[freeSlot];
            dst = {};
            dst.connected    = true;
            dst.guidInstance = ctx.found[f].guidInstance;
            dst.device       = dev;
            strncpy_s(dst.name, sizeof(dst.name),
                      ctx.found[f].tszProductName[0] ? ctx.found[f].tszProductName : "USB Gamepad",
                      _TRUNCATE);
            QueryDiAxisRanges(dst);
            dev->Acquire();

            Core::Logger::Info("USB Direct Slot %d connected: %s", freeSlot, dst.name);
            if (emitToasts) {
                EmitSlotConnectionToast(10 + freeSlot, true, dst.name);
            }
        }
    }

    void PollAllDirectInputSlots() {
        for (int s = 0; s < 4; ++s) {
            DirectInputSlot& slot = g_diSlots[s];
            if (!slot.connected || !slot.device) continue;

            HRESULT hr = slot.device->Poll();
            if (FAILED(hr)) {
                hr = slot.device->Acquire();
                if (hr == DIERR_UNPLUGGED || hr == DIERR_INPUTLOST) {
                    g_diForceRefresh = true;
                    slot.hasState    = false;
                    continue;
                }
                if (SUCCEEDED(hr)) slot.device->Poll();
            }

            DIJOYSTATE2 js{};
            hr = slot.device->GetDeviceState(sizeof(DIJOYSTATE2), &js);
            if (hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED) {
                if (SUCCEEDED(slot.device->Acquire())) {
                    slot.device->Poll();
                    hr = slot.device->GetDeviceState(sizeof(DIJOYSTATE2), &js);
                }
            }
            if (SUCCEEDED(hr)) {
                slot.state    = js;
                slot.hasState = true;
            } else {
                slot.hasState = false;
                if (hr == DIERR_UNPLUGGED || hr == DIERR_OTHERAPPHASPRIO) {
                    g_diForceRefresh = true;
                }
            }
        }
    }

    void UpdateControllerHotplug(bool emitToasts) {
        const DWORD now = GetTickCount();

        // 1. Poll all 4 XInput slots (immediate on connected slots, 500ms probe on empty slots)
        if (g_pXInputGetState) {
            for (int s = 0; s < 4; ++s) {
                if (!g_xiConnected[s] && now < g_nextXiProbeMs[s]) continue;
                XINPUT_STATE st{};
                const DWORD res = g_pXInputGetState(static_cast<DWORD>(s), &st);
                const bool prevConn = g_xiConnected[s];
                if (res == ERROR_SUCCESS) {
                    g_xiConnected[s] = true;
                    g_xiState[s]     = st;
                    if (!prevConn) {
                        Core::Logger::Info("XInput Slot %d connected.", s);
                        if (emitToasts) EmitSlotConnectionToast(s, true);
                    }
                } else {
                    g_xiConnected[s]   = false;
                    g_nextXiProbeMs[s] = now + 500;
                    if (prevConn) {
                        std::memset(&g_xiState[s], 0, sizeof(XINPUT_STATE));
                        Core::Logger::Info("XInput Slot %d disconnected.", s);
                        if (emitToasts) EmitSlotConnectionToast(s, false);
                    }
                }
            }
        }

        // 2. Check USB HID count every 350ms for DirectInput hot-plug without heavy EnumDevices per frame
        if (g_diForceRefresh || now >= g_nextRawProbeMs) {
            g_nextRawProbeMs = now + 350;
            UINT rawCount = 0;
            GetRawInputDeviceList(nullptr, &rawCount, sizeof(RAWINPUTDEVICELIST));
            if (g_diForceRefresh || rawCount != g_lastRawCount) {
                g_lastRawCount = rawCount;
                RefreshDirectInputDevices(emitToasts);
            }
        }

        // 3. Read current state of all connected DirectInput devices
        PollAllDirectInputSlots();
    }

    float EvalPadBinding(const XINPUT_GAMEPAD& gp, int code, int dz, int trigThresh) {
        if (code <= PI_NONE || code >= PI_COUNT) return 0.0f;
        if (code <= PI_DRIGHT) {
            return (gp.wButtons & kPadButtonMask[code]) ? 1.0f : 0.0f;
        }
        switch (code) {
            case PI_LT:  return InputRouter::NormalizeTrigger(gp.bLeftTrigger, trigThresh);
            case PI_RT:  return InputRouter::NormalizeTrigger(gp.bRightTrigger, trigThresh);
            case PI_LSL: return InputRouter::NormalizeStickAxis(gp.sThumbLX, dz, -1);
            case PI_LSR: return InputRouter::NormalizeStickAxis(gp.sThumbLX, dz, +1);
            case PI_LSU: return InputRouter::NormalizeStickAxis(gp.sThumbLY, dz, +1);
            case PI_LSD: return InputRouter::NormalizeStickAxis(gp.sThumbLY, dz, -1);
            case PI_RSL: return InputRouter::NormalizeStickAxis(gp.sThumbRX, dz, -1);
            case PI_RSR: return InputRouter::NormalizeStickAxis(gp.sThumbRX, dz, +1);
            case PI_RSU: return InputRouter::NormalizeStickAxis(gp.sThumbRY, dz, +1);
            case PI_RSD: return InputRouter::NormalizeStickAxis(gp.sThumbRY, dz, -1);
            default:     return 0.0f;
        }
    }

    float EvalDirectInputBinding(const DirectInputSlot& slot, int code, int dz) {
        if (!slot.connected || !slot.hasState || code <= PI_NONE || code >= PI_COUNT) return 0.0f;
        const DIJOYSTATE2& js = slot.state;
        auto diBtn = [&](int idx) -> float {
            return (idx >= 0 && idx < 32 && (js.rgbButtons[idx] & 0x80) != 0) ? 1.0f : 0.0f;
        };
        if (code >= PI_BTN1 && code <= PI_BTN16) {
            return diBtn(code - PI_BTN1);
        }

        bool pU = false, pD = false, pL = false, pR = false;
        InputRouter::DecodePovDirection(js.rgdwPOV[0], pU, pD, pL, pR);

        switch (code) {
            // Sensible default mapping when DirectInput uses shared Xbox default action bindings
            case PI_A:          return diBtn(0);
            case PI_B:          return diBtn(1);
            case PI_X:          return diBtn(2);
            case PI_Y:          return diBtn(3);
            case PI_LB:         return diBtn(4);
            case PI_RB:         return diBtn(5);
            case PI_LT:         return diBtn(6);
            case PI_RT:         return diBtn(7);
            case PI_BACK:       return diBtn(8);
            case PI_START:      return diBtn(9);
            case PI_LS:         return diBtn(10);
            case PI_RS:         return diBtn(11);
            case PI_DUP:        return pU ? 1.0f : 0.0f;
            case PI_DDOWN:      return pD ? 1.0f : 0.0f;
            case PI_DLEFT:      return pL ? 1.0f : 0.0f;
            case PI_DRIGHT:     return pR ? 1.0f : 0.0f;
            case PI_LSL:        return InputRouter::NormalizeDirectInputAxis(js.lX,  slot.axisMin[0], slot.axisMax[0], dz, -1);
            case PI_LSR:        return InputRouter::NormalizeDirectInputAxis(js.lX,  slot.axisMin[0], slot.axisMax[0], dz, +1);
            case PI_LSU:        return InputRouter::NormalizeDirectInputAxis(js.lY,  slot.axisMin[1], slot.axisMax[1], dz, -1);
            case PI_LSD:        return InputRouter::NormalizeDirectInputAxis(js.lY,  slot.axisMin[1], slot.axisMax[1], dz, +1);
            case PI_RSL:        return InputRouter::NormalizeDirectInputAxis(js.lZ,  slot.axisMin[2], slot.axisMax[2], dz, -1);
            case PI_RSR:        return InputRouter::NormalizeDirectInputAxis(js.lZ,  slot.axisMin[2], slot.axisMax[2], dz, +1);
            case PI_RSU:        return InputRouter::NormalizeDirectInputAxis(js.lRz, slot.axisMin[5], slot.axisMax[5], dz, -1);
            case PI_RSD:        return InputRouter::NormalizeDirectInputAxis(js.lRz, slot.axisMin[5], slot.axisMax[5], dz, +1);
            case PI_AXIS_Z_NEG: return InputRouter::NormalizeDirectInputAxis(js.lZ,  slot.axisMin[2], slot.axisMax[2], dz, -1);
            case PI_AXIS_Z_POS: return InputRouter::NormalizeDirectInputAxis(js.lZ,  slot.axisMin[2], slot.axisMax[2], dz, +1);
            case PI_AXIS_RX_NEG:return InputRouter::NormalizeDirectInputAxis(js.lRx, slot.axisMin[3], slot.axisMax[3], dz, -1);
            case PI_AXIS_RX_POS:return InputRouter::NormalizeDirectInputAxis(js.lRx, slot.axisMin[3], slot.axisMax[3], dz, +1);
            case PI_AXIS_RY_NEG:return InputRouter::NormalizeDirectInputAxis(js.lRy, slot.axisMin[4], slot.axisMax[4], dz, -1);
            case PI_AXIS_RY_POS:return InputRouter::NormalizeDirectInputAxis(js.lRy, slot.axisMin[4], slot.axisMax[4], dz, +1);
            case PI_AXIS_RZ_NEG:return InputRouter::NormalizeDirectInputAxis(js.lRz, slot.axisMin[5], slot.axisMax[5], dz, -1);
            case PI_AXIS_RZ_POS:return InputRouter::NormalizeDirectInputAxis(js.lRz, slot.axisMin[5], slot.axisMax[5], dz, +1);
            default:            return 0.0f;
        }
    }

    bool PollXInputSlot(int slot, XINPUT_STATE& outState, DWORD nowMs) {
        if (!g_pXInputGetState || slot < 0 || slot > 3) return false;
        if (!g_xiConnected[slot] && nowMs < g_nextXiProbeMs[slot]) {
            if (g_xiConnected[slot]) outState = g_xiState[slot];
            return false;
        }
        std::memset(&outState, 0, sizeof(outState));
        DWORD res = g_pXInputGetState(static_cast<DWORD>(slot), &outState);
        if (res == ERROR_SUCCESS) {
            g_xiConnected[slot] = true;
            g_xiState[slot]     = outState;
            return true;
        }
        g_xiConnected[slot]   = false;
        g_nextXiProbeMs[slot] = nowMs + 500;
        return false;
    }

    void* __fastcall Dev_Dtor(VirtualInputDevice* self, void*, int) { return self; }
    bool  __fastcall Dev_True(VirtualInputDevice*, void*)           { return true; }
    int   __fastcall Dev_Zero(VirtualInputDevice*, void*)           { return 0; }
    void  __fastcall Dev_Nop(VirtualInputDevice*, void*)            {}
    int   __fastcall Dev_NumChannels(VirtualInputDevice*, void*)    { return kNumGameActions; }

    void __fastcall Dev_Init(VirtualInputDevice* self, void*) {
        const auto* actionNames = reinterpret_cast<const char* const*>(Addr::kGameActionNames);
        using HashFn = uint32_t(__cdecl*)(const char*);
        auto hashFn  = reinterpret_cast<HashFn>(Addr::kFnStringHash32);
        for (int i = 0; i < kNumGameActions; ++i) {
            self->channels[i].type = 1;
            self->channels[i].hash = hashFn(actionNames[i * 13]);
            self->channels[i].prev = &self->prev[i];
            self->channels[i].cur  = &self->cur[i];
        }
    }

    void __fastcall Dev_Poll(VirtualInputDevice* self, void*) {
        const int pl = (self->playerIndex <= 0) ? 0 : 1;
        std::memcpy(self->prev, self->cur, sizeof(float) * kNumGameActions);
        std::memset(self->cur, 0, sizeof(float) * kNumGameActions);

        DWORD now = GetTickCount();
        float dt  = g_lastPollMs[pl] ? static_cast<float>(now - g_lastPollMs[pl]) * 0.001f : 0.016f;
        if (dt > 0.1f) dt = 0.1f;
        g_lastPollMs[pl] = now;

        if (g_menuBlocked || g_captureActive || g_padAutoDetectActive) return;

        const auto& cfg = Core::ConfigurationManager::Get();
        const int configuredDev = (pl == 0) ? cfg.player1Device : cfg.player2Device;
        const bool allowKbFallback = (pl == 0) ? cfg.player1KeyboardFallback : cfg.player2KeyboardFallback;
        const int flowState = Game::MemAt<int>(Addr::kGameFlowState);
        const bool p2ShopControl = (flowState == static_cast<int>(Game::FlowState::FrontEnd)) && (g_activeShopMenuPlayer == 1);
        float* c = self->cur;
        auto maxVal = [](float a, float b) { return a > b ? a : b; };

        bool padOnline = false;
        if (configuredDev >= 0 && configuredDev <= 3) {
            padOnline = g_xiConnected[configuredDev];
            if (padOnline) {
                const XINPUT_GAMEPAD& gp = g_xiState[configuredDev].Gamepad;
                for (int i = 0; i < kNumNativeUiRows; ++i) {
                    int ch = kActionDefs[i].channel;
                    for (int s = 0; s < kNumBindingSlots; ++s) {
                        c[ch] = maxVal(c[ch], EvalPadBinding(gp, g_padBind[pl][i][s], cfg.stickDeadzone, cfg.triggerThreshold));
                    }
                }
                auto btn = [&](WORD mask) { return (gp.wButtons & mask) ? 1.0f : 0.0f; };
                c[18] = maxVal(c[18], btn(XINPUT_GAMEPAD_START));
                c[23] = maxVal(c[23], btn(XINPUT_GAMEPAD_A));

                if (pl == 1 || configuredDev != 0) {
                    float sl = InputRouter::NormalizeStickAxis(gp.sThumbLX, cfg.stickDeadzone, -1);
                    float sr = InputRouter::NormalizeStickAxis(gp.sThumbLX, cfg.stickDeadzone, +1);
                    float su = InputRouter::NormalizeStickAxis(gp.sThumbLY, cfg.stickDeadzone, +1);
                    float sd = InputRouter::NormalizeStickAxis(gp.sThumbLY, cfg.stickDeadzone, -1);
                    c[19] = maxVal(btn(XINPUT_GAMEPAD_DPAD_LEFT),  sl > 0.5f ? 1.0f : 0.0f);
                    c[20] = maxVal(btn(XINPUT_GAMEPAD_DPAD_RIGHT), sr > 0.5f ? 1.0f : 0.0f);
                    c[21] = maxVal(btn(XINPUT_GAMEPAD_DPAD_UP),    su > 0.5f ? 1.0f : 0.0f);
                    c[22] = maxVal(btn(XINPUT_GAMEPAD_DPAD_DOWN),  sd > 0.5f ? 1.0f : 0.0f);
                    c[32] = btn(XINPUT_GAMEPAD_A);
                    c[33] = btn(XINPUT_GAMEPAD_B);
                    c[34] = btn(XINPUT_GAMEPAD_START);
                }
            }
        } else if (configuredDev >= 10 && configuredDev <= 13) {
            const DirectInputSlot& slot = g_diSlots[configuredDev - 10];
            padOnline = slot.connected && slot.hasState;
            if (padOnline) {
                for (int i = 0; i < kNumNativeUiRows; ++i) {
                    int ch = kActionDefs[i].channel;
                    for (int s = 0; s < kNumBindingSlots; ++s) {
                        c[ch] = maxVal(c[ch], EvalDirectInputBinding(slot, g_padBind[pl][i][s], cfg.stickDeadzone));
                    }
                }
                bool pU = false, pD = false, pL = false, pR = false;
                InputRouter::DecodePovDirection(slot.state.rgdwPOV[0], pU, pD, pL, pR);
                const float sl = InputRouter::NormalizeDirectInputAxis(slot.state.lX, slot.axisMin[0], slot.axisMax[0], cfg.stickDeadzone, -1);
                const float sr = InputRouter::NormalizeDirectInputAxis(slot.state.lX, slot.axisMin[0], slot.axisMax[0], cfg.stickDeadzone, +1);
                const float su = InputRouter::NormalizeDirectInputAxis(slot.state.lY, slot.axisMin[1], slot.axisMax[1], cfg.stickDeadzone, -1);
                const float sd = InputRouter::NormalizeDirectInputAxis(slot.state.lY, slot.axisMin[1], slot.axisMax[1], cfg.stickDeadzone, +1);
                const bool bA  = ((slot.state.rgbButtons[0] | slot.state.rgbButtons[2]) & 0x80) != 0;
                const bool bB  = ((slot.state.rgbButtons[1] | slot.state.rgbButtons[3]) & 0x80) != 0;
                const bool bSt = (slot.state.rgbButtons[9] & 0x80) != 0;

                c[18] = maxVal(c[18], bSt ? 1.0f : 0.0f);
                c[23] = maxVal(c[23], bA  ? 1.0f : 0.0f);
                c[19] = (pL || sl > 0.5f) ? 1.0f : 0.0f;
                c[20] = (pR || sr > 0.5f) ? 1.0f : 0.0f;
                c[21] = (pU || su > 0.5f) ? 1.0f : 0.0f;
                c[22] = (pD || sd > 0.5f) ? 1.0f : 0.0f;
                c[32] = bA  ? 1.0f : 0.0f;
                c[33] = bB  ? 1.0f : 0.0f;
                c[34] = bSt ? 1.0f : 0.0f;
            }
        }

        if (pl == 0 && p2ShopControl) {
            c[18] = c[19] = c[20] = c[21] = c[22] = c[23] = 0.0f;
            c[32] = c[33] = c[34] = 0.0f;
        }

        Player::PlayerContext::Get(pl).Runtime().padConnected = padOnline;
        const int connInt = (configuredDev >= 0 && padOnline) ? 1 : 0;
        if (connInt != g_loggedConnState[pl]) {
            char slotLbl[32] = {};
            InputRouter::FormatDeviceSlotLabel(configuredDev, slotLbl, sizeof(slotLbl));
            Core::Logger::Info(
                "Player %d controller (%s) %s%s",
                pl + 1, slotLbl,
                padOnline ? "CONNECTED" : "DISCONNECTED",
                (!padOnline && allowKbFallback) ? " (keyboard fallback active)" : "");
            g_loggedConnState[pl] = connInt;
        }

        // Strict per-player keyboard fallback: P1 always uses P1 Keyboard, P2 always uses P2 Keyboard!
        const bool useKeyboard = (configuredDev < 0) || allowKbFallback;
        if (useKeyboard && WindowHasFocus()) {
            const int kbIdx = pl;
            for (int i = 0; i < kNumNativeUiRows; ++i) {
                bool pressed = IsVkDown(g_keyBind[kbIdx][i][0]) || IsVkDown(g_keyBind[kbIdx][i][1]);
                float v = pressed ? 1.0f : 0.0f;
                if (kActionDefs[i].isSteer) {
                    int dirIdx = kActionDefs[i].channel - 2;
                    float& curSteer = g_kbSteer[pl][dirIdx];
                    float rate = (v > curSteer) ? 5.5f : 8.5f;
                    float step = rate * dt;
                    if (step > 1.0f) step = 1.0f;
                    curSteer += (v - curSteer) * step;
                    if (v == 0.0f && curSteer < 0.02f) curSteer = 0.0f;
                    v = curSteer;
                }
                int ch = kActionDefs[i].channel;
                c[ch] = maxVal(c[ch], v);
            }
            if (pl == 0 && !p2ShopControl && IsVkDown(VK_RETURN)) {
                c[23] = 1.0f;
            }
            if (pl == 1 && p2ShopControl) {
                auto isRowDown = [&](int row) {
                    return IsVkDown(g_keyBind[1][row][0]) || IsVkDown(g_keyBind[1][row][1]);
                };
                if (isRowDown(2)) c[19] = 1.0f; // SteerLeft  -> FE Left
                if (isRowDown(3)) c[20] = 1.0f; // SteerRight -> FE Right
                if (isRowDown(0)) c[21] = 1.0f; // Gas        -> FE Up
                if (isRowDown(1)) c[22] = 1.0f; // Brake      -> FE Down
                if (isRowDown(4) || isRowDown(10)) c[32] = 1.0f; // Handbrake / EngageEvent -> FE Accept
                if (isRowDown(7) || isRowDown(6))  c[33] = 1.0f; // ShiftDown / NOS         -> FE Back
            }
        } else if (!WindowHasFocus()) {
            g_kbSteer[pl][0] = g_kbSteer[pl][1] = 0.0f;
        }

        if (pl == 0 && !p2ShopControl && WindowHasFocus() && IsVkDown(VK_ESCAPE)) {
            c[18] = 1.0f;
        }
    }

    VirtualInputDevice* RegisterVirtualDevice(int playerIndex) {
        auto* ioMod = reinterpret_cast<uint8_t*>(Addr::kIOModule);
        int& count  = Game::MemField<int>(ioMod, 0x04);
        if (count <= 0 || count >= 14) {
            Core::Logger::Warn("IOModule device count (%d) out of range; cannot register P%d device.", count, playerIndex + 1);
            return nullptr;
        }

        if (!g_deviceVtbl[0]) {
            for (int i = 0; i < 24; ++i) g_deviceVtbl[i] = reinterpret_cast<void*>(&Dev_Zero);
            g_deviceVtbl[0]  = reinterpret_cast<void*>(&Dev_Dtor);
            g_deviceVtbl[1]  = reinterpret_cast<void*>(&Dev_True);
            g_deviceVtbl[3]  = reinterpret_cast<void*>(&Dev_Init);
            g_deviceVtbl[4]  = reinterpret_cast<void*>(&Dev_Poll);
            g_deviceVtbl[5]  = reinterpret_cast<void*>(&Dev_NumChannels);
            g_deviceVtbl[6]  = reinterpret_cast<void*>(&Dev_Nop);
            g_deviceVtbl[7]  = reinterpret_cast<void*>(&Dev_Nop);
            g_deviceVtbl[10] = reinterpret_cast<void*>(Addr::kInputDevHasChanged);
            g_deviceVtbl[11] = reinterpret_cast<void*>(Addr::kInputDevAnyNonZero);
            g_deviceVtbl[12] = reinterpret_cast<void*>(Addr::kInputDevSnapshot);
            g_deviceVtbl[13] = reinterpret_cast<void*>(Addr::kInputDevRestore);
        }

        auto* block = static_cast<uint8_t*>(OsAllocZeroed(0x2000));
        if (!block) return nullptr;

        auto* dev        = reinterpret_cast<VirtualInputDevice*>(block);
        dev->channels    = reinterpret_cast<DeviceChannel*>(block + 0x100);
        dev->prev        = reinterpret_cast<float*>(block + 0x700);
        dev->cur         = reinterpret_cast<float*>(block + 0xC00);
        dev->vtbl        = g_deviceVtbl;
        dev->port        = count;
        dev->playerIndex = playerIndex;
        Dev_Init(dev, nullptr);

        Game::MemField<VirtualInputDevice*>(ioMod, 0x08 + count * 4) = dev;
        Game::MemField<uint32_t>(ioMod, 0x48) |= (1u << count);
        ++count;

        Player::PlayerContext::Get(playerIndex).Runtime().ioModulePort = dev->port;
        Core::Logger::Info("Registered virtual InputDevice for Player %d at IOModule port %d.", playerIndex + 1, dev->port);
        return dev;
    }

    // ========================================================================
    // Native In-Game Controls Menu (Options_PC_Controller.fng & Pause_PC_Controller.fng)
    // ========================================================================
    bool IsBindableKeyboardVk(int vk) {
        if (vk < 8 || vk >= 254) return false;
        // Skip generic modifier aliases so Left vs Right Shift/Ctrl/Alt bind independently on 1 keyboard!
        if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU) return false;
        if (vk == VK_LWIN || vk == VK_RWIN || vk == VK_APPS || vk == VK_SNAPSHOT) return false;
        if (vk == VK_CAPITAL || vk == VK_NUMLOCK || vk == VK_SCROLL) return false;
        return true;
    }

    bool AnyKeyboardKeyDown() {
        if (IsVkDown(VK_ESCAPE) || IsVkDown(VK_RETURN)) return true;
        for (int vk = 8; vk < 254; ++vk) {
            if (IsBindableKeyboardVk(vk) && IsVkDown(vk)) return true;
        }
        return false;
    }

    void RefreshControlsMenuHeader(uint8_t* uiSelf) {
        if (!uiSelf) return;
        reinterpret_cast<void(__thiscall*)(void*)>(0x0052AB90)(uiSelf + 0x2C);
        void** subVt = *reinterpret_cast<void***>(uiSelf + 0x2C);
        if (subVt && subVt[2]) {
            reinterpret_cast<void(__thiscall*)(void*)>(subVt[2])(uiSelf + 0x2C);
        }
    }

    int PollPressedPadCodeForDevice(int deviceId) {
        if (deviceId >= 0 && deviceId <= 3) {
            if (!g_pXInputGetState) return PI_NONE;
            XINPUT_STATE st{};
            if (g_pXInputGetState(static_cast<DWORD>(deviceId), &st) != ERROR_SUCCESS) return PI_NONE;
            const auto& gp = st.Gamepad;
            for (int c = PI_A; c <= PI_DRIGHT; ++c) {
                if ((gp.wButtons & kPadButtonMask[c]) != 0) return c;
            }
            if (gp.bLeftTrigger > 120)  return PI_LT;
            if (gp.bRightTrigger > 120) return PI_RT;
            if (gp.sThumbLX < -18000)   return PI_LSL;
            if (gp.sThumbLX >  18000)   return PI_LSR;
            if (gp.sThumbLY >  18000)   return PI_LSU;
            if (gp.sThumbLY < -18000)   return PI_LSD;
            if (gp.sThumbRX < -18000)   return PI_RSL;
            if (gp.sThumbRX >  18000)   return PI_RSR;
            if (gp.sThumbRY >  18000)   return PI_RSU;
            if (gp.sThumbRY < -18000)   return PI_RSD;
            return PI_NONE;
        }
        if (deviceId >= 10 && deviceId <= 13) {
            const DirectInputSlot& slot = g_diSlots[deviceId - 10];
            if (!slot.connected || !slot.hasState) return PI_NONE;
            const DIJOYSTATE2& js = slot.state;
            for (int b = 0; b < 16; ++b) {
                if ((js.rgbButtons[b] & 0x80) != 0) return PI_BTN1 + b;
            }
            bool pU = false, pD = false, pL = false, pR = false;
            InputRouter::DecodePovDirection(js.rgdwPOV[0], pU, pD, pL, pR);
            if (pU) return PI_DUP;
            if (pD) return PI_DDOWN;
            if (pL) return PI_DLEFT;
            if (pR) return PI_DRIGHT;

            constexpr float kCaptureThresh = 0.62f;
            if (InputRouter::NormalizeDirectInputAxis(js.lX,  slot.axisMin[0], slot.axisMax[0], 7849, -1) > kCaptureThresh) return PI_LSL;
            if (InputRouter::NormalizeDirectInputAxis(js.lX,  slot.axisMin[0], slot.axisMax[0], 7849, +1) > kCaptureThresh) return PI_LSR;
            if (InputRouter::NormalizeDirectInputAxis(js.lY,  slot.axisMin[1], slot.axisMax[1], 7849, -1) > kCaptureThresh) return PI_LSU;
            if (InputRouter::NormalizeDirectInputAxis(js.lY,  slot.axisMin[1], slot.axisMax[1], 7849, +1) > kCaptureThresh) return PI_LSD;
            if (InputRouter::NormalizeDirectInputAxis(js.lZ,  slot.axisMin[2], slot.axisMax[2], 7849, -1) > kCaptureThresh) return PI_AXIS_Z_NEG;
            if (InputRouter::NormalizeDirectInputAxis(js.lZ,  slot.axisMin[2], slot.axisMax[2], 7849, +1) > kCaptureThresh) return PI_AXIS_Z_POS;
            if (InputRouter::NormalizeDirectInputAxis(js.lRx, slot.axisMin[3], slot.axisMax[3], 7849, -1) > kCaptureThresh) return PI_AXIS_RX_NEG;
            if (InputRouter::NormalizeDirectInputAxis(js.lRx, slot.axisMin[3], slot.axisMax[3], 7849, +1) > kCaptureThresh) return PI_AXIS_RX_POS;
            if (InputRouter::NormalizeDirectInputAxis(js.lRy, slot.axisMin[4], slot.axisMax[4], 7849, -1) > kCaptureThresh) return PI_AXIS_RY_NEG;
            if (InputRouter::NormalizeDirectInputAxis(js.lRy, slot.axisMin[4], slot.axisMax[4], 7849, +1) > kCaptureThresh) return PI_AXIS_RY_POS;
            if (InputRouter::NormalizeDirectInputAxis(js.lRz, slot.axisMin[5], slot.axisMax[5], 7849, -1) > kCaptureThresh) return PI_AXIS_RZ_NEG;
            if (InputRouter::NormalizeDirectInputAxis(js.lRz, slot.axisMin[5], slot.axisMax[5], 7849, +1) > kCaptureThresh) return PI_AXIS_RZ_POS;
        }
        return PI_NONE;
    }

    int ScanAnyControllerButton(int* outPadCode = nullptr) {
        const int order[8] = { 0, 1, 2, 3, 10, 11, 12, 13 };
        for (int devId : order) {
            int code = PollPressedPadCodeForDevice(devId);
            if (code != PI_NONE) {
                if (outPadCode) *outPadCode = code;
                return devId;
            }
        }
        return -1;
    }

    // 0x00628C50: Always return true so `< ... >` device switcher arrows appear in Options -> Controls!
    bool __fastcall Hook_HasMultipleConfigs(void*, void*) {
        return true;
    }

    // 0x0052AF20: Cycles active profile across Keyboard P1, Keyboard P2, Controller P1, Controller P2!
    void __fastcall Hook_UISwitchDevice(uint8_t* uiSelf, void*) {
        bool goLeft = (g_lastSwitchDir < 0) || (g_lastSwitchDir == 0 && IsVkDown(VK_LEFT));
        g_lastSwitchDir = 0;
        g_activeUiProfile = goLeft ? ((g_activeUiProfile + 3) % 4) : ((g_activeUiProfile + 1) % 4);
        g_padAutoDetectActive = false;

        // Keep [uiSelf + 0xE4] == 1 so all 18 rows (Primary & Secondary) populate cleanly in the native FNG!
        Game::MemField<int>(uiSelf, 0xE4) = 1;

        // Rebuild rows (0x0052AC70), refresh header text (0x0052AB90), and refresh list view
        reinterpret_cast<void(__thiscall*)(void*)>(0x0052AC70)(uiSelf);
        RefreshControlsMenuHeader(uiSelf);
    }

    // 0x00628C60: Supplies the narrow ANSI header title for `< ... >` at the top of Controls Options!
    const char* __fastcall Hook_GetDeviceHeaderName(void*, void*, int /*deviceType*/) {
        if (g_activeUiProfile == 0) return "Keyboard - Player 1";
        if (g_activeUiProfile == 1) return "Keyboard - Player 2";
        const int pl = (g_activeUiProfile == 2) ? 0 : 1;
        const int devId = InputRouter::GetPlayerControllerSlot(pl);
        if (devId < 0) {
            std::snprintf(g_deviceHeaderBuf, sizeof(g_deviceHeaderBuf), "P%d: Controller OFF", pl + 1);
            return g_deviceHeaderBuf;
        }
        char slotLbl[32] = {};
        InputRouter::FormatDeviceSlotLabel(devId, slotLbl, sizeof(slotLbl));
        const bool online = InputRouter::IsDeviceIdConnected(devId);
        std::snprintf(g_deviceHeaderBuf, sizeof(g_deviceHeaderBuf), "P%d: %s [%s]",
                      pl + 1, slotLbl, online ? "ON" : "OFF");
        return g_deviceHeaderBuf;
    }

    // 0x00628230: Supplies narrow ANSI Primary & Secondary cell text (max 0x104 bytes inside 0x120-byte item!)
    void __cdecl Hook_GetControlBindingText(char* outAnsiBuf, int /*deviceType*/, int row, bool isPrimary) {
        if (!outAnsiBuf) return;
        outAnsiBuf[0] = '\0';
        if (row < 0 || row >= kNumNativeUiRows) {
            strncpy_s(outAnsiBuf, 0x100, "---", _TRUNCATE);
            return;
        }
        const int slot = isPrimary ? 0 : 1;
        if (g_activeUiProfile <= 1) {
            int vk = g_keyBind[g_activeUiProfile][row][slot];
            InputRouter::FormatVirtualKeyName(vk, outAnsiBuf, 0x100);
        } else {
            int pl = g_activeUiProfile - 2;
            int padCode = g_padBind[pl][row][slot];
            InputRouter::FormatPadCodeName(padCode, outAnsiBuf, 0x100);
        }
    }

    // 0x00628C00: Starts native interactive key/button capture when user clicks or presses Enter on a binding cell!
    void __fastcall Hook_BeginControlCapture(void*, void*, int /*deviceType*/, int row, bool isPrimary) {
        if (row < 0 || row >= kNumNativeUiRows) return;
        g_captureRow            = row;
        g_captureSlot           = isPrimary ? 0 : 1;
        g_captureStartMs        = GetTickCount();
        g_captureWaitAllRelease = true;
        g_captureActive         = true;
        g_menuBlocked           = true;
    }

    // 0x00628CA0: Polled every frame by UIOptionsPCController while native "Press new key..." prompt is shown!
    bool __fastcall Hook_IsControlCaptureStillWaiting(void*, void*) {
        if (!g_captureActive) return false;
        if (!WindowHasFocus()) return true;

        DWORD now = GetTickCount();
        if (now - g_captureStartMs < 70) return true;

        const bool editingPad = (g_activeUiProfile >= 2);
        const int  playerIdx  = editingPad ? (g_activeUiProfile - 2) : g_activeUiProfile;
        const int  prefPad    = (playerIdx == 0)
                                    ? Core::ConfigurationManager::Get().player1Device
                                    : Core::ConfigurationManager::Get().player2Device;

        if (g_captureWaitAllRelease) {
            bool anyHeld = AnyKeyboardKeyDown() || (editingPad && PollPressedPadCodeForDevice(prefPad) != PI_NONE);
            if (!anyHeld) {
                g_captureWaitAllRelease = false;
            }
            return true;
        }

        // Backspace or Escape cancels capture cleanly without exiting the Controls screen
        if (IsVkDown(VK_ESCAPE) || IsVkDown(VK_BACK)) {
            g_captureActive              = false;
            g_menuBlocked                = false;
            g_suppressPostCaptureUntilMs = now + 150;
            return false;
        }

        if (!editingPad) {
            for (int vk = 8; vk < 254; ++vk) {
                if (!IsBindableKeyboardVk(vk) || !IsVkDown(vk)) continue;

                // Clear duplicate key across BOTH Player 1 & Player 2 Keyboard profiles so one physical key
                // never accidentally steers both cars when swapping WASD <-> Arrow Keys!
                for (int pl = 0; pl < 2; ++pl) {
                    for (int r = 0; r < kNumNativeUiRows; ++r) {
                        for (int s = 0; s < kNumBindingSlots; ++s) {
                            if (g_keyBind[pl][r][s] == vk) {
                                g_keyBind[pl][r][s] = 0;
                            }
                        }
                    }
                }
                g_keyBind[playerIdx][g_captureRow][g_captureSlot] = vk;
                SyncPlayer1KeyboardToVanilla1PTable();
                InputRouter::SaveControlBindings(g_controlsIniPath);
                Core::Logger::Info(
                    "In-Game Controls Menu: bound Player %d Keyboard [%s] slot %d -> VK 0x%02X",
                    playerIdx + 1, kActionDefs[g_captureRow].id, g_captureSlot + 1, vk);
                g_captureActive              = false;
                g_menuBlocked                = false;
                g_suppressPostCaptureUntilMs = now + 150;
                return false;
            }
        } else {
            // Strictly listen ONLY to this player's assigned controller slot so P1 & P2 pads never interfere!
            int padCode = PollPressedPadCodeForDevice(prefPad);
            if (padCode != PI_NONE) {
                for (int r = 0; r < kNumNativeUiRows; ++r) {
                    for (int s = 0; s < kNumBindingSlots; ++s) {
                        if (g_padBind[playerIdx][r][s] == padCode) {
                            g_padBind[playerIdx][r][s] = PI_NONE;
                        }
                    }
                }
                g_padBind[playerIdx][g_captureRow][g_captureSlot] = padCode;
                InputRouter::SaveControlBindings(g_controlsIniPath);
                Core::Logger::Info(
                    "In-Game Controls Menu: bound Player %d Controller [%s] slot %d -> %s",
                    playerIdx + 1, kActionDefs[g_captureRow].id, g_captureSlot + 1, kPadIds[padCode]);
                g_captureActive              = false;
                g_menuBlocked                = false;
                g_suppressPostCaptureUntilMs = now + 150;
                return false;
            }
        }
        return true;
    }

    // 0x00628560: Delete key unbinds selected cell
    void __fastcall Hook_UnbindControlSlot(void*, void*, int /*deviceType*/, int row, bool isPrimary) {
        if (row < 0 || row >= kNumNativeUiRows) return;
        int slot = isPrimary ? 0 : 1;
        if (g_activeUiProfile <= 1) {
            g_keyBind[g_activeUiProfile][row][slot] = 0;
            if (g_activeUiProfile == 0) SyncPlayer1KeyboardToVanilla1PTable();
        } else {
            g_padBind[g_activeUiProfile - 2][row][slot] = PI_NONE;
        }
        InputRouter::SaveControlBindings(g_controlsIniPath);
    }

    // 0x006284D0: Reset to Default button resets active profile
    void __fastcall Hook_ResetControlsToDefault(void*, void*) {
        if (g_activeUiProfile == 0) {
            for (int i = 0; i < kNumNativeUiRows; ++i) {
                g_keyBind[0][i][0] = kActionDefs[i].defKeyP1_1;
                g_keyBind[0][i][1] = kActionDefs[i].defKeyP1_2;
            }
            SyncPlayer1KeyboardToVanilla1PTable();
        } else if (g_activeUiProfile == 1) {
            for (int i = 0; i < kNumNativeUiRows; ++i) {
                g_keyBind[1][i][0] = kActionDefs[i].defKeyP2_1;
                g_keyBind[1][i][1] = kActionDefs[i].defKeyP2_2;
            }
        } else {
            int pl = g_activeUiProfile - 2;
            for (int i = 0; i < kNumNativeUiRows; ++i) {
                g_padBind[pl][i][0] = kActionDefs[i].defPad1;
                g_padBind[pl][i][1] = kActionDefs[i].defPad2;
            }
        }
        InputRouter::SaveControlBindings(g_controlsIniPath);
        Core::Logger::Info("In-Game Controls Menu: reset profile %d to defaults.", g_activeUiProfile);
    }

    // 0x0051D4B0 & 0x0051D590: Since bindings save live on remap, treat state as clean & never revert to old 0x0091F418 backup!
    bool __fastcall Hook_HasNoDirtyChanges(void*, void*) { return true; }
    void __fastcall Hook_RevertBackupNoop(void* uiSelf, void*) {
        reinterpret_cast<void(__thiscall*)(void*)>(0x0051D410)(uiSelf);
    }

    // 0x00545F70: UIOptionsPCController::NotificationMessage
    // Handles `<` (0x5073EF13) vs `>` (0xD9FEEC59) header arrows, [TAB] switching, [3] slot cycle,
    // [4] controller auto-detect, and swallows stray FE messages while capturing a binding!
    void __fastcall Hook_UIControlsNotification(uint8_t* uiSelf, void*, uint32_t msg, void* feObj, uint32_t p1, uint32_t p2) {
        const DWORD now = GetTickCount();
        g_controlsUiPtr = uiSelf;
        g_controlsMenuLastTickMs = now;

        const bool isCapturing = g_captureActive || (uiSelf && Game::MemField<uint8_t>(uiSelf, 0xE1) != 0);
        if (msg != 0xC98356BAu /*FE_IDLE*/) {
            if (isCapturing || g_padAutoDetectActive || static_cast<int>(g_suppressPostCaptureUntilMs - now) > 0) {
                return;
            }
            if (msg == 0x5073EF13u /*PAD_LEFT / Left Header Arrow*/) {
                g_lastSwitchDir = -1;
            } else if (msg == 0xD9FEEC59u /*PAD_RIGHT / Right Header Arrow*/) {
                g_lastSwitchDir = +1;
            }
        } else if (!isCapturing && WindowHasFocus()) {
            const bool altHeld = IsVkDown(VK_MENU);

            if (g_padAutoDetectActive) {
                if (IsVkDown(VK_ESCAPE) || IsVkDown(VK_BACK) || (now - g_padAutoDetectStartMs > 6000u)) {
                    g_padAutoDetectActive        = false;
                    g_suppressPostCaptureUntilMs = now + 180;
                } else {
                    const int anyDev = ScanAnyControllerButton();
                    if (g_padAutoDetectWaitRelease) {
                        if (anyDev < 0 && !IsVkDown('4')) {
                            g_padAutoDetectWaitRelease = false;
                        }
                    } else if (anyDev >= 0) {
                        InputRouter::AssignPlayerControllerSlot(g_padAutoDetectPlayer, anyDev, true, true);
                        RefreshControlsMenuHeader(uiSelf);
                        g_padAutoDetectActive        = false;
                        g_suppressPostCaptureUntilMs = now + 220;
                    }
                }
                g_prevUiTabSwitch  = IsVkDown(VK_TAB);
                g_prevSlotCycleKey = IsVkDown('3');
                g_prevSlotDetectKey= IsVkDown('4');
                using NotifyFn = void(__thiscall*)(void*, uint32_t, void*, uint32_t, uint32_t);
                reinterpret_cast<NotifyFn>(g_origUIControlsNotify)(uiSelf, msg, feObj, p1, p2);
                return;
            }

            const bool tabDown = !altHeld && IsVkDown(VK_TAB);
            if (tabDown && !g_prevUiTabSwitch) {
                g_lastSwitchDir = (IsVkDown(VK_LSHIFT) || IsVkDown(VK_RSHIFT)) ? -1 : +1;
                Hook_UISwitchDevice(uiSelf, nullptr);
            }
            g_prevUiTabSwitch = tabDown;

            if (g_activeUiProfile >= 2) {
                const int pl = g_activeUiProfile - 2;
                const bool cycleDown = !altHeld && IsVkDown('3');
                if (cycleDown && !g_prevSlotCycleKey) {
                    const int dir = (IsVkDown(VK_LSHIFT) || IsVkDown(VK_RSHIFT)) ? -1 : +1;
                    InputRouter::CyclePlayerControllerSlot(pl, dir, true, true);
                    RefreshControlsMenuHeader(uiSelf);
                }
                g_prevSlotCycleKey = cycleDown;

                const bool detectDown = !altHeld && IsVkDown('4');
                if (detectDown && !g_prevSlotDetectKey) {
                    g_padAutoDetectActive      = true;
                    g_padAutoDetectWaitRelease = true;
                    g_padAutoDetectPlayer      = pl;
                    g_padAutoDetectStartMs     = now;
                }
                g_prevSlotDetectKey = detectDown;
            } else {
                g_prevSlotCycleKey  = false;
                g_prevSlotDetectKey = false;
            }
        }
        using NotifyFn = void(__thiscall*)(void*, uint32_t, void*, uint32_t, uint32_t);
        reinterpret_cast<NotifyFn>(g_origUIControlsNotify)(uiSelf, msg, feObj, p1, p2);
    }

    // ========================================================================
    // Existing Front-End & Split-Screen Input Hooks
    // ========================================================================
    void Hook_FEInitInput() {
        reinterpret_cast<void(__cdecl*)()>(g_origFEInitInput)();
        void** origQueues = Game::MemAt<void**>(Addr::kFEJoyInputPtr);
        if (!origQueues) return;

        auto** expanded = static_cast<void**>(OsAllocZeroed(8 * sizeof(void*)));
        if (!expanded) return;
        expanded[0] = origQueues[0];

        using GameNewFn  = void*(__cdecl*)(size_t);
        using AQCtorFn   = void*(__thiscall*)(void*, int, uint32_t, const char*, int);
        using AQEnableFn = void(__thiscall*)(void*, int);

        for (int port = 1; port <= 3; ++port) {
            void* q = reinterpret_cast<GameNewFn>(Addr::kFnGameNew)(0x28C);
            if (!q) continue;
            std::memset(q, 0, 0x28C);
            reinterpret_cast<AQCtorFn>(Addr::kFnActionQueueCtor)(q, port, 0x82D21520u, "FEng", 0);
            reinterpret_cast<AQEnableFn>(Addr::kFnActionQueueEnable)(q, 1);
            expanded[port] = q;
        }
        expanded[4] = origQueues[0];
        Game::MemAt<void**>(Addr::kFEJoyInputPtr) = expanded;
        Core::Logger::Info("Expanded cFEngJoyInput ActionQueue array to 4 controller ports.");
    }

    void __fastcall Hook_CreatePlayers(void* gameSelf, void*) {
        uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
        int p1Port  = InputRouter::GetPlayerIOModulePort(0);
        int p2Port  = InputRouter::GetPlayerIOModulePort(1);
        bool split  = (Game::MemAt<int>(Addr::kSimUserMode) == 1) && db && p1Port >= 0 && p2Port >= 0;

        int8_t savedPort0 = 0;
        if (split) {
            savedPort0 = Game::MemField<int8_t>(db, Game::FEDBOff::kJoyPort0);
            Game::MemField<int8_t>(db, Game::FEDBOff::kJoyPort0) = static_cast<int8_t>(p1Port);
            Game::MemField<int8_t>(db, Game::FEDBOff::kJoyPort1) = static_cast<int8_t>(p2Port);
            Core::Logger::Info("CreatePlayers binding split-screen ports: P1=%d, P2=%d", p1Port, p2Port);
        }

        reinterpret_cast<void(__thiscall*)(void*)>(g_origCreatePlayers)(gameSelf);

        if (split) {
            Game::MemField<int8_t>(db, Game::FEDBOff::kJoyPort0) = savedPort0;
        }
    }

    uint32_t __fastcall Hook_GetControllerAttribs(void* playerSettings, void*, int attrib, bool flag) {
        using OrigFn = uint32_t(__thiscall*)(void*, int, bool);
        uint32_t res = reinterpret_cast<OrigFn>(g_origGetCtrlAttribs)(playerSettings, attrib, flag);
        if (attrib == 1 && Game::MemAt<int>(Addr::kSimUserMode) == 1) {
            return Game::MemAt<uint32_t>(Addr::kControllerLayouts + 4);
        }
        return res;
    }

    void __fastcall Hook_PressStartNotify(void* self, void*, uint32_t msg, void* obj, uint32_t p1, uint32_t p2) {
        if (msg == 0xC12E9E27u) msg = 0xEBFCDA65u;
        using NotifyFn = void(__thiscall*)(void*, uint32_t, void*, uint32_t, uint32_t);
        reinterpret_cast<NotifyFn>(0x007A3F20)(self, msg, obj, p1, p2);
    }

    void __fastcall Hook_PausePush(void* fe, void*, const char* pkgName, int arg, uint32_t mask, int flag) {
        if (Core::ConfigurationManager::Get().sharedMenuControl && Game::MemAt<int>(Addr::kSimUserMode) == 1) {
            mask |= 7u;
        }
        using PushFn = void(__thiscall*)(void*, const char*, int, uint32_t, int);
        reinterpret_cast<PushFn>(g_origPausePush)(fe, pkgName, arg, mask, flag);
    }

    void __fastcall Hook_QueuePackageSwitch(void* fe, void*, const char* pkgName, int arg, uint32_t mask, int flag) {
        if (pkgName) {
            if (_stricmp(pkgName, "PressStart.fng") == 0) {
                uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
                if (arg == 0 && mask == 0) {
                    pkgName = "Car_Select.fng";
                    arg     = 0;
                    mask    = 7u;
                } else if (arg == 0) {
                    bool isTrackSel = db &&
                                      (Game::MemField<uint32_t>(db, Game::FEDBOff::kGameMode) & Game::kGameModeQuickRace) &&
                                      Game::MemField<uint8_t>(db, Game::FEDBOff::kNumPlayers) == 2 &&
                                      Game::MemField<int>(db, Game::FEDBOff::kRaceType) == 2;
                    pkgName = isTrackSel ? "Track_Select.fng" : "Track_Options.fng";
                    arg     = 0;
                    mask    = 0;
                } else if (g_activeCarSelectPlayer == 1) {
                    pkgName = "Car_Select.fng";
                    arg     = 0;
                    mask    = 7u;
                } else {
                    pkgName = "Car_Select.fng";
                    arg     = 1;
                    mask    = 7u;
                }
            }
            if (_stricmp(pkgName, "Car_Select.fng") == 0) {
                g_activeCarSelectPlayer = arg;
            }
            if (Core::ConfigurationManager::Get().sharedMenuControl &&
                Game::MemAt<int>(Addr::kSimUserMode) == 1 &&
                Game::MemAt<int>(Addr::kGameFlowState) == static_cast<int>(Game::FlowState::InGame)) {
                mask |= 7u;
            }
            // Allow cFEngJoyInput[1] (Player 2) across Career Customize Shop, Shopping Cart, Car Lot, & Dialogs!
            if (uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr)) {
                if ((Game::MemField<uint32_t>(db, Game::FEDBOff::kGameMode) & Game::kGameModeCareer) != 0) {
                    if (_strnicmp(pkgName, "Customize", 9) == 0 ||
                        _strnicmp(pkgName, "ShoppingCart", 12) == 0 ||
                        _strnicmp(pkgName, "CustomHUD", 9) == 0 ||
                        _stricmp(pkgName, "Car_Select.fng") == 0 ||
                        std::strstr(pkgName, "Dialog") != nullptr) {
                        mask |= 7u;
                    }
                }
            }
        }
        using QPSFn = void(__thiscall*)(void*, const char*, int, uint32_t, int);
        reinterpret_cast<QPSFn>(g_origQueuePackageSwitch)(fe, pkgName, arg, mask, flag);
    }
} // namespace

bool InputRouter::IsValidControllerDeviceId(int deviceId) {
    return deviceId == -2 || deviceId == -1 ||
           (deviceId >= 0 && deviceId <= 3) ||
           (deviceId >= 10 && deviceId <= 13);
}

void InputRouter::FormatDeviceSlotLabel(int deviceId, char* outBuf, size_t cap) {
    if (!outBuf || cap == 0) return;
    if (deviceId >= 0 && deviceId <= 3) {
        std::snprintf(outBuf, cap, "XInput Slot %d", deviceId);
    } else if (deviceId >= 10 && deviceId <= 13) {
        std::snprintf(outBuf, cap, "USB Direct %d", deviceId - 10);
    } else {
        strncpy_s(outBuf, cap, "Controller OFF", _TRUNCATE);
    }
}

float InputRouter::NormalizeDirectInputAxis(int32_t rawValue, int32_t axisMin, int32_t axisMax, int deadzone, int signDir) {
    if (axisMax <= axisMin || signDir == 0) return 0.0f;
    const double mid  = 0.5 * (static_cast<double>(axisMin) + static_cast<double>(axisMax));
    const double half = 0.5 * (static_cast<double>(axisMax) - static_cast<double>(axisMin));
    if (half <= 1.0) return 0.0f;

    // Scale to -32767..+32767 so the same XInput deadzone setting applies uniformly
    double scaled = ((static_cast<double>(rawValue) - mid) / half) * 32767.0;
    scaled *= (signDir > 0) ? 1.0 : -1.0;
    const double dz = static_cast<double>(deadzone > 0 ? deadzone : 0);
    if (scaled <= dz) return 0.0f;
    const double denom = 32767.0 - dz;
    if (denom <= 1.0) return 1.0f;
    float norm = static_cast<float>((scaled - dz) / denom);
    return norm > 1.0f ? 1.0f : norm;
}

void InputRouter::DecodePovDirection(uint32_t povHundredths, bool& outUp, bool& outDown, bool& outLeft, bool& outRight) {
    outUp = outDown = outLeft = outRight = false;
    if (povHundredths == 0xFFFFFFFFu || (povHundredths & 0xFFFFu) == 0xFFFFu) return;
    const uint32_t deg = povHundredths % 36000u;
    outUp    = (deg <= 4500u || deg >= 31500u);
    outRight = (deg >= 4500u && deg <= 13500u);
    outDown  = (deg >= 13500u && deg <= 22500u);
    outLeft  = (deg >= 22500u && deg <= 31500u);
}

float InputRouter::NormalizeStickAxis(int16_t rawValue, int deadzone, int signDir) {
    int val = static_cast<int>(rawValue) * signDir;
    if (val <= deadzone) return 0.0f;
    float denom = 32767.0f - static_cast<float>(deadzone);
    if (denom <= 1.0f) return 1.0f;
    float norm = static_cast<float>(val - deadzone) / denom;
    return norm > 1.0f ? 1.0f : norm;
}

float InputRouter::NormalizeTrigger(uint8_t rawValue, int threshold) {
    int val = static_cast<int>(rawValue);
    if (val <= threshold) return 0.0f;
    float denom = 255.0f - static_cast<float>(threshold);
    if (denom <= 1.0f) return 1.0f;
    float norm = static_cast<float>(val - threshold) / denom;
    return norm > 1.0f ? 1.0f : norm;
}

void InputRouter::FormatVirtualKeyName(int vk, char* outBuf, size_t cap) {
    if (!outBuf || cap == 0) return;
    if (vk <= 0) {
        strncpy_s(outBuf, cap, "---", _TRUNCATE);
        return;
    }
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        char s[2] = { static_cast<char>(vk), '\0' };
        strncpy_s(outBuf, cap, s, _TRUNCATE);
        return;
    }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
        std::snprintf(outBuf, cap, "Num %d", vk - VK_NUMPAD0);
        return;
    }
    if (vk >= VK_F1 && vk <= VK_F12) {
        std::snprintf(outBuf, cap, "F%d", vk - VK_F1 + 1);
        return;
    }
    const char* named = nullptr;
    switch (vk) {
        case VK_UP:         named = "Up Arrow"; break;
        case VK_DOWN:       named = "Down Arrow"; break;
        case VK_LEFT:       named = "Left Arrow"; break;
        case VK_RIGHT:      named = "Right Arrow"; break;
        case VK_SPACE:      named = "Space"; break;
        case VK_RETURN:     named = "Enter"; break;
        case VK_TAB:        named = "Tab"; break;
        case VK_BACK:       named = "Backspace"; break;
        case VK_LSHIFT:     named = "Left Shift"; break;
        case VK_RSHIFT:     named = "Right Shift"; break;
        case VK_LCONTROL:   named = "Left Ctrl"; break;
        case VK_RCONTROL:   named = "Right Ctrl"; break;
        case VK_LMENU:      named = "Left Alt"; break;
        case VK_RMENU:      named = "Right Alt"; break;
        case VK_INSERT:     named = "Insert"; break;
        case VK_DELETE:     named = "Delete"; break;
        case VK_HOME:       named = "Home"; break;
        case VK_END:        named = "End"; break;
        case VK_PRIOR:      named = "Page Up"; break;
        case VK_NEXT:       named = "Page Down"; break;
        case VK_ADD:        named = "Num +"; break;
        case VK_SUBTRACT:   named = "Num -"; break;
        case VK_MULTIPLY:   named = "Num *"; break;
        case VK_DIVIDE:     named = "Num /"; break;
        case VK_DECIMAL:    named = "Num ."; break;
        case VK_OEM_COMMA:  named = ","; break;
        case VK_OEM_PERIOD: named = "."; break;
        case VK_OEM_2:      named = "/"; break;
        case VK_OEM_1:      named = ";"; break;
        case VK_OEM_7:      named = "'"; break;
        case VK_OEM_4:      named = "["; break;
        case VK_OEM_6:      named = "]"; break;
        case VK_OEM_MINUS:  named = "-"; break;
        case VK_OEM_PLUS:   named = "="; break;
        default: break;
    }
    if (named) {
        strncpy_s(outBuf, cap, named, _TRUNCATE);
        return;
    }
    UINT sc = MapVirtualKeyA(static_cast<UINT>(vk), MAPVK_VK_TO_VSC);
    if (sc != 0 && GetKeyNameTextA(static_cast<LONG>(sc << 16), outBuf, static_cast<int>(cap)) > 0) {
        return;
    }
    std::snprintf(outBuf, cap, "Key 0x%02X", vk);
}

void InputRouter::FormatPadCodeName(int padCode, char* outBuf, size_t cap) {
    if (!outBuf || cap == 0) return;
    if (padCode <= PI_NONE || padCode >= PI_COUNT) {
        strncpy_s(outBuf, cap, "---", _TRUNCATE);
        return;
    }
    strncpy_s(outBuf, cap, kPadDisplayNames[padCode], _TRUNCATE);
}

void InputRouter::LoadControlBindings(const char* controlsIniPath) {
    for (int i = 0; i < kNumNativeUiRows; ++i) {
        g_padBind[0][i][0] = kActionDefs[i].defPad1;
        g_padBind[0][i][1] = kActionDefs[i].defPad2;
        g_padBind[1][i][0] = kActionDefs[i].defPad1;
        g_padBind[1][i][1] = kActionDefs[i].defPad2;

        g_keyBind[0][i][0] = kActionDefs[i].defKeyP1_1;
        g_keyBind[0][i][1] = kActionDefs[i].defKeyP1_2;
        g_keyBind[1][i][0] = kActionDefs[i].defKeyP2_1;
        g_keyBind[1][i][1] = kActionDefs[i].defKeyP2_2;
    }
    if (!controlsIniPath || controlsIniPath[0] == '\0') return;
    strncpy_s(g_controlsIniPath, sizeof(g_controlsIniPath), controlsIniPath, _TRUNCATE);

    if (GetFileAttributesA(controlsIniPath) == INVALID_FILE_ATTRIBUTES) {
        SaveControlBindings(controlsIniPath);
        return;
    }

    const char* const padSecs[2] = { "Player1Controller", "Player2Controller" };
    const char* const keySecs[2] = { "Player1Keyboard",   "Player2Keyboard"   };
    char buf[64] = {};
    for (int pl = 0; pl < 2; ++pl) {
        for (int i = 0; i < kNumNativeUiRows; ++i) {
            const char* const padKeys[2] = { kActionDefs[i].id, kActionDefs[i].secId };
            for (int s = 0; s < 2; ++s) {
                GetPrivateProfileStringA(padSecs[pl], padKeys[s], "", buf, sizeof(buf), controlsIniPath);
                if (buf[0]) {
                    for (int c = 0; c < PI_COUNT; ++c) {
                        if (_stricmp(buf, kPadIds[c]) == 0) {
                            g_padBind[pl][i][s] = c;
                            break;
                        }
                    }
                }
                GetPrivateProfileStringA(keySecs[pl], padKeys[s], "", buf, sizeof(buf), controlsIniPath);
                if (buf[0]) {
                    g_keyBind[pl][i][s] = static_cast<int>(std::strtol(buf, nullptr, 0));
                }
            }
            if (g_keyBind[pl][i][0] != 0 && g_keyBind[pl][i][1] == g_keyBind[pl][i][0]) {
                g_keyBind[pl][i][1] = 0;
            }
            if (g_padBind[pl][i][0] != PI_NONE && g_padBind[pl][i][1] == g_padBind[pl][i][0]) {
                g_padBind[pl][i][1] = PI_NONE;
            }
        }
    }
}

void InputRouter::SaveControlBindings(const char* controlsIniPath) {
    const char* path = (controlsIniPath && controlsIniPath[0]) ? controlsIniPath : g_controlsIniPath;
    if (!path || path[0] == '\0') return;
    const char* const padSecs[2] = { "Player1Controller", "Player2Controller" };
    const char* const keySecs[2] = { "Player1Keyboard",   "Player2Keyboard"   };
    char hexBuf[32] = {};
    for (int pl = 0; pl < 2; ++pl) {
        for (int i = 0; i < kNumNativeUiRows; ++i) {
            const char* const keys[2] = { kActionDefs[i].id, kActionDefs[i].secId };
            for (int s = 0; s < 2; ++s) {
                int pc = g_padBind[pl][i][s];
                if (pc < 0 || pc >= PI_COUNT) pc = PI_NONE;
                WritePrivateProfileStringA(padSecs[pl], keys[s], kPadIds[pc], path);
                std::snprintf(hexBuf, sizeof(hexBuf), "0x%02X", g_keyBind[pl][i][s]);
                WritePrivateProfileStringA(keySecs[pl], keys[s], hexBuf, path);
            }
        }
    }
}

void InputRouter::InstallEarlyHooks() {
    if (Core::ConfigurationManager::Get().sharedMenuControl) {
        const uint8_t expPush[2] = { 0x6A, 0x01 };
        const uint8_t repPush[2] = { 0x6A, 0x03 };
        Core::HookManager::PatchBytes("SetNumJoyPads_3", Addr::kPatchSetNumJoyPads, repPush, expPush, 2);
    }

    const auto* je = reinterpret_cast<const uint8_t*>(Addr::kJePressStartSamePort);
    if (je[0] == 0x74) {
        const uint8_t nops[2] = { 0x90, 0x90 };
        Core::HookManager::PatchBytes("PressStartSamePort", Addr::kJePressStartSamePort, nops, nullptr, 2);
    }

    uintptr_t prevFE = Core::HookManager::HookCall(
        "FEInitInput", Addr::kCallFEInitInput, reinterpret_cast<void*>(&Hook_FEInitInput), Addr::kFnFEInitInput);
    if (prevFE) g_origFEInitInput = prevFE;

    Core::HookManager::HookVtableSlot(
        "PressStartNotify", Addr::kVtblPressStartNotify, reinterpret_cast<void*>(&Hook_PressStartNotify), 0x007A3F20);

    Core::HookManager::CreateDetour(
        "cFEng::QueuePackageSwitch",
        Addr::kFnQueuePackageSwitch,
        reinterpret_cast<void*>(&Hook_QueuePackageSwitch),
        &g_origQueuePackageSwitch);
}

void InputRouter::OnIOModuleInitialized() {
    EnsureXInputLoaded();
    EnsureDirectInputLoaded();
    UpdateControllerHotplug(false);
    g_hotplugSeeded = true;
    SyncPlayer1KeyboardToVanilla1PTable();
    if (!g_devices[1]) {
        g_devices[1] = RegisterVirtualDevice(1);
    }
    if (!g_devices[0]) {
        g_devices[0] = RegisterVirtualDevice(0);
    }
}

void InputRouter::OnFrameTick() {
    if (!Core::ConfigurationManager::Get().enabled) return;
    UpdateControllerHotplug(g_hotplugSeeded);
}

void InputRouter::InstallLateHooks() {
    if (Core::ConfigurationManager::Get().sharedMenuControl) {
        const uint8_t expCmp[3] = { 0x83, 0xFD, 0x01 };
        const uint8_t repCmp[3] = { 0x83, 0xFD, 0x03 };
        Core::HookManager::PatchBytes("FEJoyLoopLimit_3", Addr::kPatchFEJoyLoopLimit, repCmp, expCmp, 3);
    }

    uintptr_t prevCP = Core::HookManager::HookCall(
        "QuickGame::CreatePlayers", Addr::kCallCreatePlayers, reinterpret_cast<void*>(&Hook_CreatePlayers), Addr::kFnCreatePlayers);
    if (prevCP) g_origCreatePlayers = prevCP;

    uintptr_t prevAttr = Core::HookManager::HookCall(
        "PlayerSettings::GetControllerAttribs", Addr::kCallGetCtrlAttribs, reinterpret_cast<void*>(&Hook_GetControllerAttribs), Addr::kFnGetCtrlAttribs);
    if (prevAttr) g_origGetCtrlAttribs = prevAttr;

    uintptr_t prevPause = Core::HookManager::HookCall(
        "PauseMenu::Push", Addr::kCallPausePush, reinterpret_cast<void*>(&Hook_PausePush), 0x005257F0);
    if (prevPause) g_origPausePush = prevPause;

    // Install Native In-Game Vehicle Control Remapping hooks into UIOptionsPCController
    // (Both Main Menu Options_PC_Controller.fng AND In-Game Pause_PC_Controller.fng!)
    Core::HookManager::CreateDetour("UIControls::HasMultipleConfigs", 0x00628C50, reinterpret_cast<void*>(&Hook_HasMultipleConfigs), &g_origHasMultipleConfigs);
    Core::HookManager::CreateDetour("UIControls::SwitchDevice",       0x0052AF20, reinterpret_cast<void*>(&Hook_UISwitchDevice),     &g_origUISwitchDevice);
    Core::HookManager::CreateDetour("UIControls::GetDeviceHeader",    0x00628C60, reinterpret_cast<void*>(&Hook_GetDeviceHeaderName),&g_origGetDeviceHeader);
    Core::HookManager::CreateDetour("UIControls::GetBindingText",     0x00628230, reinterpret_cast<void*>(&Hook_GetControlBindingText), &g_origGetBindingText);
    Core::HookManager::CreateDetour("UIControls::BeginCapture",       0x00628C00, reinterpret_cast<void*>(&Hook_BeginControlCapture), &g_origBeginCapture);
    Core::HookManager::CreateDetour("UIControls::IsCapturing",        0x00628CA0, reinterpret_cast<void*>(&Hook_IsControlCaptureStillWaiting), &g_origIsCapturing);
    Core::HookManager::CreateDetour("UIControls::UnbindSlot",         0x00628560, reinterpret_cast<void*>(&Hook_UnbindControlSlot),   &g_origUnbindSlot);
    Core::HookManager::CreateDetour("UIControls::ResetDefaults",      0x006284D0, reinterpret_cast<void*>(&Hook_ResetControlsToDefault), &g_origResetDefaults);
    Core::HookManager::CreateDetour("UIControls::HasNoDirtyChanges",  0x0051D4B0, reinterpret_cast<void*>(&Hook_HasNoDirtyChanges),  &g_origHasNoDirtyChanges);
    Core::HookManager::CreateDetour("UIControls::RevertBackupNoop",   0x0051D590, reinterpret_cast<void*>(&Hook_RevertBackupNoop),   &g_origRevertBackup);
    Core::HookManager::CreateDetour("UIControls::NotificationMessage",0x00545F70, reinterpret_cast<void*>(&Hook_UIControlsNotification), &g_origUIControlsNotify);

    Core::Logger::Info("Native in-game Options -> Controls remapping enabled for P1/P2 Keyboard & P1/P2 Controller.");
}

int InputRouter::GetPlayerIOModulePort(int playerIndex) {
    int idx = (playerIndex <= 0) ? 0 : 1;
    return g_devices[idx] ? g_devices[idx]->port : -1;
}

bool InputRouter::IsControllerConnected(int xinputIndex) {
    if (xinputIndex < 0 || xinputIndex > 3) return false;
    XINPUT_STATE st{};
    return PollXInputSlot(xinputIndex, st, GetTickCount());
}

bool InputRouter::IsDeviceIdConnected(int deviceId) {
    if (deviceId >= 0 && deviceId <= 3) {
        return g_xiConnected[deviceId] || IsControllerConnected(deviceId);
    }
    if (deviceId >= 10 && deviceId <= 13) {
        return g_diSlots[deviceId - 10].connected;
    }
    return false;
}

int InputRouter::GetPlayerControllerSlot(int playerIndex) {
    const auto& cfg = Core::ConfigurationManager::Get();
    int dev = (playerIndex <= 0) ? cfg.player1Device : cfg.player2Device;
    return (dev == -2) ? -1 : dev;
}

bool InputRouter::AssignPlayerControllerSlot(int playerIndex, int newDeviceId, bool persistIni, bool emitToast) {
    if (playerIndex < 0 || playerIndex > 1 || !IsValidControllerDeviceId(newDeviceId)) return false;
    if (newDeviceId == -2) newDeviceId = -1;

    auto& cfg = Core::ConfigurationManager::Mutable();
    int& myDev    = (playerIndex == 0) ? cfg.player1Device : cfg.player2Device;
    int& otherDev = (playerIndex == 0) ? cfg.player2Device : cfg.player1Device;

    const int oldMyDev = (myDev == -2) ? -1 : myDev;
    myDev = newDeviceId;

    // Strict zero-collision isolation: if the other player held newDeviceId, swap cleanly!
    if (newDeviceId >= 0 && otherDev == newDeviceId) {
        otherDev = (oldMyDev != newDeviceId) ? oldMyDev : -1;
    }

    g_loggedConnState[0] = g_loggedConnState[1] = -1;
    if (persistIni) {
        Core::ConfigurationManager::SaveInputDevices();
    }

    char slotLbl[32] = {};
    FormatDeviceSlotLabel(newDeviceId, slotLbl, sizeof(slotLbl));
    Core::Logger::Info("Assigned Player %d controller -> %s (id=%d), Player %d -> id=%d.",
                       playerIndex + 1, slotLbl, newDeviceId, 2 - playerIndex, otherDev);

    if (emitToast) {
        const bool online = IsDeviceIdConnected(newDeviceId);
        char devLine[96] = {};
        if (newDeviceId < 0) {
            std::snprintf(devLine, sizeof(devLine), "Controller OFF  |  Keyboard Only");
        } else if (newDeviceId <= 3) {
            std::snprintf(devLine, sizeof(devLine), "%s  |  Xbox / XInput Pad", slotLbl);
        } else {
            const int di = newDeviceId - 10;
            const char* nm = (di >= 0 && di < 4 && g_diSlots[di].name[0]) ? g_diSlots[di].name : "USB Direct Pad";
            std::snprintf(devLine, sizeof(devLine), "%s  |  %s", slotLbl, nm);
        }
        char stLine[96] = {};
        std::snprintf(stLine, sizeof(stLine), "PLAYER %d SLOT UPDATED (%s)",
                      playerIndex + 1, (newDeviceId < 0 || online) ? "ACTIVE" : "WAITING PLUG-IN");
        const uint32_t col = (playerIndex == 0) ? 0xFFFFB830u : 0xFF388CFFu;
        UI::NativeUIManager::PushControllerToast("PLAYER SLOT ASSIGNED", devLine, stLine, col, true, 3200);
    }
    return true;
}

int InputRouter::CyclePlayerControllerSlot(int playerIndex, int direction, bool persistIni, bool emitToast) {
    if (playerIndex < 0 || playerIndex > 1) return -1;
    static constexpr int kCycleOrder[9] = { 0, 1, 2, 3, 10, 11, 12, 13, -1 };
    const int cur = GetPlayerControllerSlot(playerIndex);
    int idx = 0;
    for (int i = 0; i < 9; ++i) {
        if (kCycleOrder[i] == cur) { idx = i; break; }
    }
    const int step = (direction < 0) ? -1 : 1;
    const int nextId = kCycleOrder[(idx + step + 9) % 9];
    AssignPlayerControllerSlot(playerIndex, nextId, persistIni, emitToast);
    return nextId;
}

int InputRouter::GetControllerSlotsSnapshot(ControllerSlotInfo* outSlots, int maxSlots) {
    if (!outSlots || maxSlots <= 0) return 0;
    const int p1 = GetPlayerControllerSlot(0);
    const int p2 = GetPlayerControllerSlot(1);
    int count = 0;

    for (int i = 0; i < 4 && count < maxSlots; ++i) {
        ControllerSlotInfo& info = outSlots[count++];
        info = {};
        info.deviceId       = i;
        info.backend        = ControllerBackend::XInput;
        info.slotIndex      = i;
        info.connected      = g_xiConnected[i];
        info.assignedPlayer = (p1 == i) ? 0 : ((p2 == i) ? 1 : -1);
        strncpy_s(info.deviceName, sizeof(info.deviceName),
                  info.connected ? "Xbox / XInput Controller" : "Empty XInput Slot", _TRUNCATE);
    }
    for (int i = 0; i < 4 && count < maxSlots; ++i) {
        const int devId = 10 + i;
        ControllerSlotInfo& info = outSlots[count++];
        info = {};
        info.deviceId       = devId;
        info.backend        = ControllerBackend::DirectInput;
        info.slotIndex      = i;
        info.connected      = g_diSlots[i].connected;
        info.assignedPlayer = (p1 == devId) ? 0 : ((p2 == devId) ? 1 : -1);
        strncpy_s(info.deviceName, sizeof(info.deviceName),
                  (info.connected && g_diSlots[i].name[0]) ? g_diSlots[i].name : "Empty USB Direct Slot", _TRUNCATE);
    }
    return count;
}

bool InputRouter::IsControlsMenuOpen() {
    if (g_controlsMenuLastTickMs == 0) return false;
    return (GetTickCount() - g_controlsMenuLastTickMs) <= 250u;
}

ControlsMenuUiState InputRouter::GetControlsMenuState() {
    ControlsMenuUiState st{};
    st.open             = IsControlsMenuOpen();
    st.activeProfileTab = g_activeUiProfile;
    st.autoDetectActive = g_padAutoDetectActive;
    st.autoDetectPlayer = g_padAutoDetectPlayer;
    if (g_activeUiProfile >= 2) {
        st.assignedDeviceId = GetPlayerControllerSlot(g_activeUiProfile - 2);
        st.assignedOnline   = IsDeviceIdConnected(st.assignedDeviceId);
    }
    return st;
}

int InputRouter::GetPlayerActionVk(int playerIndex, int actionRow, int slot) {
    if (playerIndex < 0 || playerIndex > 1) return 0;
    if (actionRow < 0 || actionRow >= kNumNativeUiRows) return 0;
    if (slot < 0 || slot >= kNumBindingSlots) return 0;
    return g_keyBind[playerIndex][actionRow][slot];
}

bool InputRouter::PollPlayerXInputNav(int playerIndex, bool& outLeft, bool& outRight, bool& outAccept, bool& outBack) {
    bool up = false, down = false;
    return PollPlayerNavFull(playerIndex, up, down, outLeft, outRight, outAccept, outBack);
}

bool InputRouter::PollPlayerNavFull(
    int playerIndex,
    bool& outUp, bool& outDown, bool& outLeft, bool& outRight,
    bool& outAccept, bool& outBack) {
    outUp = outDown = outLeft = outRight = outAccept = outBack = false;
    if (playerIndex < 0 || playerIndex > 1) return false;

    const auto& cfg = Core::ConfigurationManager::Get();
    const int padSlot = (playerIndex == 0) ? cfg.player1Device : cfg.player2Device;
    const int dz = cfg.stickDeadzone > 0 ? cfg.stickDeadzone : 7849;

    if (padSlot >= 0 && padSlot <= 3) {
        EnsureXInputLoaded();
        if (!g_pXInputGetState) return false;
        XINPUT_STATE st{};
        if (!PollXInputSlot(padSlot, st, GetTickCount())) return false;

        const WORD btn = st.Gamepad.wButtons;
        outUp     = (btn & XINPUT_GAMEPAD_DPAD_UP)    != 0 || (st.Gamepad.sThumbLY > dz);
        outDown   = (btn & XINPUT_GAMEPAD_DPAD_DOWN)  != 0 || (st.Gamepad.sThumbLY < -dz);
        outLeft   = (btn & XINPUT_GAMEPAD_DPAD_LEFT)  != 0 || (st.Gamepad.sThumbLX < -dz);
        outRight  = (btn & XINPUT_GAMEPAD_DPAD_RIGHT) != 0 || (st.Gamepad.sThumbLX > dz);
        outAccept = (btn & XINPUT_GAMEPAD_A)          != 0;
        outBack   = (btn & XINPUT_GAMEPAD_B)          != 0;
        return true;
    }

    if (padSlot >= 10 && padSlot <= 13) {
        const DirectInputSlot& slot = g_diSlots[padSlot - 10];
        if (!slot.connected || !slot.hasState) return false;
        const DIJOYSTATE2& js = slot.state;
        bool pU = false, pD = false, pL = false, pR = false;
        DecodePovDirection(js.rgdwPOV[0], pU, pD, pL, pR);
        outUp     = pU || (NormalizeDirectInputAxis(js.lY, slot.axisMin[1], slot.axisMax[1], dz, -1) > 0.5f);
        outDown   = pD || (NormalizeDirectInputAxis(js.lY, slot.axisMin[1], slot.axisMax[1], dz, +1) > 0.5f);
        outLeft   = pL || (NormalizeDirectInputAxis(js.lX, slot.axisMin[0], slot.axisMax[0], dz, -1) > 0.5f);
        outRight  = pR || (NormalizeDirectInputAxis(js.lX, slot.axisMin[0], slot.axisMax[0], dz, +1) > 0.5f);
        outAccept = (EvalDirectInputBinding(slot, g_padBind[playerIndex][4][0], dz) > 0.5f) ||
                    (((js.rgbButtons[0] | js.rgbButtons[2]) & 0x80) != 0);
        outBack   = ((js.rgbButtons[1] | js.rgbButtons[3]) & 0x80) != 0;
        return true;
    }

    return false;
}

bool InputRouter::PollPlayerTriggerConsent(int playerIndex, bool& outAgree, bool& outCancel) {
    outAgree = outCancel = false;
    if (playerIndex < 0 || playerIndex > 1) return false;
    if (!WindowHasFocus()) return false;

    bool dummyL = false, dummyR = false, padAgree = false, padCancel = false;
    PollPlayerXInputNav(playerIndex, dummyL, dummyR, padAgree, padCancel);

    bool kbAgree = false, kbCancel = false;
    if (playerIndex == 0) {
        kbAgree = IsVkDown(VK_RETURN) ||
                  IsVkDown(g_keyBind[0][10][0]) || IsVkDown(g_keyBind[0][10][1]);
        kbCancel = IsVkDown(VK_BACK);
    } else {
        kbAgree = IsVkDown(g_keyBind[1][10][0]) || IsVkDown(g_keyBind[1][10][1]) ||
                  IsVkDown(g_keyBind[1][4][0])  || IsVkDown(g_keyBind[1][4][1]);
        kbCancel = IsVkDown(g_keyBind[1][1][0]) || IsVkDown(g_keyBind[1][1][1]);
    }

    outAgree  = padAgree || kbAgree;
    outCancel = padCancel || kbCancel;
    return outAgree || outCancel;
}

void InputRouter::SetActiveShopMenuPlayer(int playerIndex) {
    g_activeShopMenuPlayer = (playerIndex <= 0) ? 0 : 1;
}

int InputRouter::ActiveShopMenuPlayer() {
    return g_activeShopMenuPlayer;
}

void InputRouter::SetMenuInputBlocked(bool blocked) {
    g_menuBlocked = blocked;
}

bool InputRouter::IsMenuInputBlocked() {
    return g_menuBlocked;
}

} // namespace Coop::Input
