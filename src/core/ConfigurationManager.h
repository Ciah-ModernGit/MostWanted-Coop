#pragma once
#include <cstdint>

namespace Coop::Core {

struct ModConfig {
    // [General]
    bool enabled                    = true;
    bool autoEnableCoopCareer       = true;
    bool debugLog                   = true;
    char sessionName[64]            = "DefaultCoop";

    // [SplitScreen]
    bool  borderlessWindowed        = true; // Enables DWM-composited borderless fullscreen so Win+Shift+S, PrintScreen & Alt+Tab work!
    int   screenshotKey             = 123;  // VK_F12 (also captures on VK_SNAPSHOT / PrintScreen)
    int   dividerPixels             = 2;
    float viewWidening              = 0.25f;
    bool  separateMinimaps          = true;
    float minimapScale              = 0.80f;
    bool  allowMotionBlur           = false;
    bool  perPlayerReflections      = false;
    int   carMemoryPoolKB           = 82768;

    // [Input]
    int   player1Device             = 0;   // 0..3 = XInput Slot 0..3, 10..13 = USB Direct Slot 0..3, -1 = Keyboard Only
    int   player2Device             = 1;
    bool  player1KeyboardFallback   = true;
    bool  player2KeyboardFallback   = true;
    bool  sharedMenuControl         = true;
    int   stickDeadzone             = 7849;
    int   triggerThreshold          = 30;
    int   shopSwitchPlayerKey       = 9;   // VK_TAB
    int   manualRegroupKey          = 119; // VK_F8

    // [CoopCareer]
    int   player2StartingCash       = 35000;
    char  player2DefaultCar[32]     = "punto";
    bool  player2CopyP1IfUnowned    = true; // Use P1's car model/tuning in Free Roam/Races until P2 buys their own car
    bool  fullRewardEachPlayer      = true;
    int   maxAIRacers               = 4;
    bool  bossExtraHelperAI         = false;
    int   partnerFinishGraceSeconds = 45;
    int   distanceNoticeMeters      = 450;

    // [Pursuit]
    bool  enableCoopPursuits        = true;
    bool  sharedHeat                = true;
    bool  sharedTeamBust            = true; // 1 = If ONE player gets busted, BOTH players get busted together!
};

class ConfigurationManager {
public:
    static bool LoadFromFile(const char* iniPath);
    static bool SaveDefaultIfMissing(const char* iniPath);
    static bool SaveInputDevices();
    static const ModConfig& Get();
    static ModConfig& Mutable();
    static const char* IniPath();
};

} // namespace Coop::Core
