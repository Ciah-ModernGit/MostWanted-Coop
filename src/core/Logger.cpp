#include "core/Logger.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <share.h>

namespace Coop::Core {

namespace {
    CRITICAL_SECTION g_logLock{};
    bool             g_lockReady = false;
    FILE*            g_file      = nullptr;
    bool             g_debug     = true;

    const char* LevelTag(LogLevel lv) {
        switch (lv) {
            case LogLevel::Info:  return "INFO ";
            case LogLevel::Warn:  return "WARN ";
            case LogLevel::Error: return "ERROR";
            case LogLevel::Diag:  return "DIAG ";
        }
        return "LOG  ";
    }

    void WriteVa(LogLevel lv, const char* fmt, va_list args) {
        if (lv == LogLevel::Diag && !g_debug) return;
        if (!g_lockReady || !g_file) return;

        SYSTEMTIME st{};
        GetLocalTime(&st);

        EnterCriticalSection(&g_logLock);
        if (g_file) {
            std::fprintf(
                g_file,
                "[%04u-%02u-%02u %02u:%02u:%02u.%03u] [%s] ",
                st.wYear, st.wMonth, st.wDay,
                st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                LevelTag(lv));
            std::vfprintf(g_file, fmt, args);
            std::fputc('\n', g_file);
            std::fflush(g_file);
        }
        LeaveCriticalSection(&g_logLock);
    }
} // namespace

bool Logger::Initialize(const char* logFilePath, bool enableDebugDiag) {
    if (!g_lockReady) {
        InitializeCriticalSection(&g_logLock);
        g_lockReady = true;
    }
    g_debug = enableDebugDiag;
    EnterCriticalSection(&g_logLock);
    if (g_file) {
        std::fclose(g_file);
        g_file = nullptr;
    }
    if (logFilePath && logFilePath[0] != '\0') {
        if (GetFileAttributesA(logFilePath) != INVALID_FILE_ATTRIBUTES) {
            char prevPath[MAX_PATH] = {};
            strncpy_s(prevPath, sizeof(prevPath), logFilePath, _TRUNCATE);
            char* dot = std::strrchr(prevPath, '.');
            if (dot) {
                *dot = '\0';
                strncat_s(prevPath, sizeof(prevPath), ".prev.log", _TRUNCATE);
            } else {
                strncat_s(prevPath, sizeof(prevPath), ".prev", _TRUNCATE);
            }
            CopyFileA(logFilePath, prevPath, FALSE);
        }
        g_file = _fsopen(logFilePath, "w", _SH_DENYNO);
    }
    bool ok = (g_file != nullptr);
    LeaveCriticalSection(&g_logLock);
    return ok;
}

void Logger::Shutdown() {
    if (!g_lockReady) return;
    EnterCriticalSection(&g_logLock);
    if (g_file) {
        std::fflush(g_file);
        std::fclose(g_file);
        g_file = nullptr;
    }
    LeaveCriticalSection(&g_logLock);
}

void Logger::SetDebugEnabled(bool enabled) {
    g_debug = enabled;
}

bool Logger::IsInitialized() {
    return g_file != nullptr;
}

void Logger::Write(LogLevel level, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    WriteVa(level, fmt, args);
    va_end(args);
}

void Logger::Info(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    WriteVa(LogLevel::Info, fmt, args);
    va_end(args);
}

void Logger::Warn(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    WriteVa(LogLevel::Warn, fmt, args);
    va_end(args);
}

void Logger::Error(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    WriteVa(LogLevel::Error, fmt, args);
    va_end(args);
}

void Logger::Diag(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    WriteVa(LogLevel::Diag, fmt, args);
    va_end(args);
}

} // namespace Coop::Core
