#pragma once
#include <cstdint>

namespace Coop::Render {

class SplitScreenRenderer {
public:
    static void InstallEarlyHooks();
    static void InstallLateHooks();
    static void Shutdown();

    static bool IsSplitRenderingActive();
    static int CurrentFrameIndex();

    // Callback hook point so UI / Career / Pursuit overlays can draw cleanly inside Hook_FERender
    using OverlayRenderCallback = void(*)();
    using DeviceResetCallback   = void(*)();
    static void RegisterPostHudCallback(OverlayRenderCallback cb);
    static void RegisterDeviceResetCallback(DeviceResetCallback cb);
};

} // namespace Coop::Render
