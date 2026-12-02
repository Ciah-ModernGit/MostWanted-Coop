#pragma once
#include <cstdint>

namespace Coop::Core {

enum class LogLevel : uint8_t {
    Info  = 0,
    Warn  = 1,
    Error = 2,
    Diag  = 3,
};

class Logger {
public:
    static bool Initialize(const char* logFilePath, bool enableDebugDiag);
    static void Shutdown();
    static void SetDebugEnabled(bool enabled);
    static bool IsInitialized();

    static void Write(LogLevel level, const char* fmt, ...);
    static void Info(const char* fmt, ...);
    static void Warn(const char* fmt, ...);
    static void Error(const char* fmt, ...);
    static void Diag(const char* fmt, ...);
};

} // namespace Coop::Core
