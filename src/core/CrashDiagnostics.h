#pragma once
#include <cstdint>

namespace Coop::Core {

struct VirtualMemoryStats {
    uint32_t totalMB       = 0;
    uint32_t availMB       = 0;
    uint32_t largestFreeMB = 0;
};

class CrashDiagnostics {
public:
    static void Install(void* asiModuleHandle);
    static void Uninstall();
    static void SetRenderContext(int renderPass, int frameIndex, bool splitActive);
    static VirtualMemoryStats QueryVirtualMemory();
    static void LogMemorySnapshot(const char* tag);
};

} // namespace Coop::Core
