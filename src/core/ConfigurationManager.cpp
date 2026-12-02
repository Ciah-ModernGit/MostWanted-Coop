#include "core/ConfigurationManager.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace Coop::Core {

namespace {
    ModConfig g_cfg{};
    char      g_iniPath[MAX_PATH] = {};

    int ClampInt(int v, int lo, int hi) {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    int SanitizeDeviceId(int v, int fallback) {
        if (v == -2 || v == -1 || (v >= 0 && v <= 3) || (v >= 10 && v <= 13)) {
            return v;
        }
        return fallback;
    }

    float ClampFloat(float v, float lo, float hi) {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    float ReadFloat(const char* section, const char* key, float defVal, const char* path) {
        char defBuf[32];
        char outBuf[64];
        std::snprintf(defBuf, sizeof(defBuf), "%.4f", defVal);
        GetPrivateProfileStringA(section, key, defBuf, outBuf, sizeof(outBuf), path);
        char* endPtr = nullptr;
        float parsed = std::strtof(outBuf, &endPtr);
        return (endPtr == outBuf) ? defVal : parsed;
    }

    void SanitizeSessionName(char* name, size_t cap) {
        if (!name || cap == 0) return;
        for (size_t i = 0; name[i] != '\0' && i < cap; ++i) {
            char c = name[i];
            bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
            if (!safe) name[i] = '_';
        }
        if (name[0] == '\0') {
            strncpy_s(name, cap, "DefaultCoop", _TRUNCATE);
        }
    }
} // namespace

bool ConfigurationManager::SaveDefaultIfMissing(const char* iniPath) {
    if (!iniPath || iniPath[0] == '\0') return false;
    DWORD attrs = GetFileAttributesA(iniPath);
    if (attrs != INVALID_FILE_ATTRIBUTES) return true;

    FILE* f = nullptr;
    fopen_s(&f, iniPath, "w");
    if (!f) return false;

    std::fputs(
        "; ============================================================================\n"
        "; NFSMW Co-op Career Split Screen — Configuration File\n"
        "; ============================================================================\n"
        "[General]\n"
        "Enabled = 1\n"
        "AutoEnableCoopCareer = 1\n"
        "DebugLog = 1\n"
        "SessionName = DefaultCoop\n\n"
        "[SplitScreen]\n"
        "BorderlessWindowed = 1\n"
        "ScreenshotKey = 123\n"
        "DividerPixels = 2\n"
        "ViewWidening = 0.25\n"
        "SeparateMinimaps = 1\n"
        "MinimapScale = 0.80\n"
        "AllowMotionBlur = 0\n"
        "PerPlayerReflections = 0\n"
        "CarMemoryPoolKB = 82768\n\n"
        "[Input]\n"
        "; 0..3 = XInput Slot 0..3 | 10..13 = USB Direct Slot 0..3 | -1 = Keyboard Only\n"
        "Player1Device = 0\n"
        "Player2Device = 1\n"
        "Player1KeyboardFallback = 1\n"
        "Player2KeyboardFallback = 1\n"
        "SharedMenuControl = 1\n"
        "StickDeadzone = 7849\n"
        "TriggerThreshold = 30\n"
        "ShopSwitchPlayerKey = 9\n"
        "ManualRegroupKey = 119\n\n"
        "[CoopCareer]\n"
        "Player2StartingCash = 35000\n"
        "Player2DefaultCar = punto\n"
        "Player2CopyP1IfUnowned = 1\n"
        "FullRewardEachPlayer = 1\n"
        "MaxAIRacers = 4\n"
        "BossExtraHelperAI = 0\n"
        "PartnerFinishGraceSeconds = 45\n"
        "DistanceNoticeMeters = 450\n\n"
        "[Pursuit]\n"
        "EnableCoopPursuits = 1\n"
        "SharedHeat = 1\n"
        "SharedTeamBust = 1\n",
        f);
    std::fclose(f);
    return true;
}

bool ConfigurationManager::LoadFromFile(const char* iniPath) {
    g_cfg = ModConfig{};
    if (!iniPath || iniPath[0] == '\0') return false;
    strncpy_s(g_iniPath, sizeof(g_iniPath), iniPath, _TRUNCATE);

    g_cfg.enabled              = GetPrivateProfileIntA("General", "Enabled", 1, iniPath) != 0;
    g_cfg.autoEnableCoopCareer = GetPrivateProfileIntA("General", "AutoEnableCoopCareer", 1, iniPath) != 0;
    g_cfg.debugLog             = GetPrivateProfileIntA("General", "DebugLog", 1, iniPath) != 0;
    GetPrivateProfileStringA("General", "SessionName", "DefaultCoop", g_cfg.sessionName, sizeof(g_cfg.sessionName), iniPath);
    SanitizeSessionName(g_cfg.sessionName, sizeof(g_cfg.sessionName));

    g_cfg.borderlessWindowed   = GetPrivateProfileIntA("SplitScreen", "BorderlessWindowed", 1, iniPath) != 0;
    g_cfg.screenshotKey        = ClampInt(GetPrivateProfileIntA("SplitScreen", "ScreenshotKey", 123, iniPath), 0, 255);
    g_cfg.dividerPixels        = ClampInt(GetPrivateProfileIntA("SplitScreen", "DividerPixels", 2, iniPath), 0, 16);
    g_cfg.viewWidening         = ClampFloat(ReadFloat("SplitScreen", "ViewWidening", 0.25f, iniPath), 0.0f, 1.0f);
    g_cfg.separateMinimaps     = GetPrivateProfileIntA("SplitScreen", "SeparateMinimaps", 1, iniPath) != 0;
    g_cfg.minimapScale         = ClampFloat(ReadFloat("SplitScreen", "MinimapScale", 0.80f, iniPath), 0.35f, 1.35f);
    g_cfg.allowMotionBlur      = GetPrivateProfileIntA("SplitScreen", "AllowMotionBlur", 0, iniPath) != 0;
    g_cfg.perPlayerReflections = GetPrivateProfileIntA("SplitScreen", "PerPlayerReflections", 0, iniPath) != 0;
    g_cfg.carMemoryPoolKB      = ClampInt(GetPrivateProfileIntA("SplitScreen", "CarMemoryPoolKB", 82768, iniPath), 50000, 131072);

    g_cfg.player1Device           = SanitizeDeviceId(GetPrivateProfileIntA("Input", "Player1Device", 0, iniPath), 0);
    g_cfg.player2Device           = SanitizeDeviceId(GetPrivateProfileIntA("Input", "Player2Device", 1, iniPath), 1);
    if (g_cfg.player1Device >= 0 && g_cfg.player1Device == g_cfg.player2Device) {
        const int p1 = g_cfg.player1Device;
        g_cfg.player2Device = (p1 >= 10) ? (10 + ((p1 - 10 + 1) % 4)) : ((p1 + 1) % 4);
    }
    g_cfg.player1KeyboardFallback = GetPrivateProfileIntA("Input", "Player1KeyboardFallback", 1, iniPath) != 0;
    g_cfg.player2KeyboardFallback = GetPrivateProfileIntA("Input", "Player2KeyboardFallback", 1, iniPath) != 0;
    g_cfg.sharedMenuControl       = GetPrivateProfileIntA("Input", "SharedMenuControl", 1, iniPath) != 0;
    g_cfg.stickDeadzone           = ClampInt(GetPrivateProfileIntA("Input", "StickDeadzone", 7849, iniPath), 0, 30000);
    g_cfg.triggerThreshold        = ClampInt(GetPrivateProfileIntA("Input", "TriggerThreshold", 30, iniPath), 0, 250);
    g_cfg.shopSwitchPlayerKey     = ClampInt(GetPrivateProfileIntA("Input", "ShopSwitchPlayerKey", 9, iniPath), 0, 255);
    g_cfg.manualRegroupKey        = ClampInt(GetPrivateProfileIntA("Input", "ManualRegroupKey", 119, iniPath), 0, 255);

    g_cfg.player2StartingCash       = ClampInt(GetPrivateProfileIntA("CoopCareer", "Player2StartingCash", 35000, iniPath), 0, 10000000);
    GetPrivateProfileStringA("CoopCareer", "Player2DefaultCar", "punto", g_cfg.player2DefaultCar, sizeof(g_cfg.player2DefaultCar), iniPath);
    g_cfg.player2CopyP1IfUnowned    = GetPrivateProfileIntA("CoopCareer", "Player2CopyP1IfUnowned", 1, iniPath) != 0;
    g_cfg.fullRewardEachPlayer      = GetPrivateProfileIntA("CoopCareer", "FullRewardEachPlayer", 1, iniPath) != 0;
    g_cfg.maxAIRacers               = ClampInt(GetPrivateProfileIntA("CoopCareer", "MaxAIRacers", 4, iniPath), 0, 6);
    g_cfg.bossExtraHelperAI         = GetPrivateProfileIntA("CoopCareer", "BossExtraHelperAI", 0, iniPath) != 0;
    g_cfg.partnerFinishGraceSeconds = ClampInt(GetPrivateProfileIntA("CoopCareer", "PartnerFinishGraceSeconds", 45, iniPath), 0, 600);
    g_cfg.distanceNoticeMeters      = ClampInt(GetPrivateProfileIntA("CoopCareer", "DistanceNoticeMeters", 450, iniPath), 100, 5000);

    g_cfg.enableCoopPursuits = GetPrivateProfileIntA("Pursuit", "EnableCoopPursuits", 1, iniPath) != 0;
    g_cfg.sharedHeat         = GetPrivateProfileIntA("Pursuit", "SharedHeat", 1, iniPath) != 0;
    g_cfg.sharedTeamBust     = GetPrivateProfileIntA("Pursuit", "SharedTeamBust", 1, iniPath) != 0;

    return GetFileAttributesA(iniPath) != INVALID_FILE_ATTRIBUTES;
}

const ModConfig& ConfigurationManager::Get() {
    return g_cfg;
}

ModConfig& ConfigurationManager::Mutable() {
    return g_cfg;
}

const char* ConfigurationManager::IniPath() {
    return g_iniPath;
}

bool ConfigurationManager::SaveInputDevices() {
    if (g_iniPath[0] == '\0') return false;
    char buf1[16] = {};
    char buf2[16] = {};
    std::snprintf(buf1, sizeof(buf1), "%d", g_cfg.player1Device);
    std::snprintf(buf2, sizeof(buf2), "%d", g_cfg.player2Device);
    const BOOL ok1 = WritePrivateProfileStringA("Input", "Player1Device", buf1, g_iniPath);
    const BOOL ok2 = WritePrivateProfileStringA("Input", "Player2Device", buf2, g_iniPath);
    return ok1 != FALSE && ok2 != FALSE;
}

} // namespace Coop::Core
