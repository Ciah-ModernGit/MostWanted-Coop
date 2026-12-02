#pragma once
#include <cstddef>
#include <cstdint>

namespace Coop::Core {

struct VersionReport {
    bool     supported          = false;
    bool     largeAddressAware  = false;
    uint32_t imageBase          = 0;
    uint32_t entryPointVA       = 0;
    uint32_t timeDateStamp      = 0;
    uint16_t characteristics    = 0;
    char     reason[256]        = {};
};

class VersionGuard {
public:
    // Verifies the currently running main executable module in memory (speed.exe v1.3)
    static VersionReport VerifyCurrentProcess();

    // Verifies a raw PE file buffer on disk (used by host unit tests and offline checks)
    static VersionReport VerifyFileBytes(const uint8_t* fileBytes, size_t fileSize);
};

} // namespace Coop::Core
