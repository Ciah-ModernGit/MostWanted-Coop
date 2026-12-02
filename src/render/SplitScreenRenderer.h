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

    // Clamps and filters global car-skin swatch index tables against buffer pixel count
    static void SanitizeSkinSwatchTable(uint32_t totalPixels, int32_t counts[4], uint32_t indices[4][16]);

    // Callback hook point so UI / Career / Pursuit overlays can draw cleanly inside Hook_FERender
    using OverlayRenderCallback = void(*)();
    using DeviceResetCallback   = void(*)();
    static void RegisterPostHudCallback(OverlayRenderCallback cb);
    static void RegisterDeviceResetCallback(DeviceResetCallback cb);
};

} // namespace Coop::Render
