#pragma once
#include <cstdint>

namespace Coop::UI {

class NativeUIManager {
public:
    static void InstallLateHooks();
    static void OnFrameRender();
    static void OnDeviceReset();
    static void Shutdown();

    static void ShowBannerNotice(const char* text, uint32_t durationMs = 3500);
    static void PushControllerToast(
        const char* title,
        const char* deviceLine,
        const char* statusLine,
        uint32_t accentArgb,
        bool connected,
        uint32_t durationMs = 4000);
};

} // namespace Coop::UI
