#include "core/CrashDiagnostics.h"
#include "core/Logger.h"
#include "game/GameAddresses.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdio>
#include <cstring>

namespace Coop::Core {

namespace {
    PVOID   g_vehHandle   = nullptr;
    HMODULE g_asiModule   = nullptr;
    int     g_renderPass  = 0;
    int     g_frameIndex  = 0;
    bool    g_splitActive = false;

    bool IsReadableDword(const void* ptr) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQuery(ptr, &mbi, sizeof(mbi))) return false;
        if (mbi.State != MEM_COMMIT) return false;
        constexpr DWORD kReadMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                    PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if ((mbi.Protect & kReadMask) == 0 || (mbi.Protect & PAGE_GUARD) != 0) return false;
        return true;
    }

    LONG WINAPI VectoredCrashHandler(EXCEPTION_POINTERS* ep) {
        static volatile LONG s_inHandler = 0;
        static volatile LONG s_loggedCount = 0;
        if (!ep || !ep->ExceptionRecord || !ep->ContextRecord) return EXCEPTION_CONTINUE_SEARCH;

        DWORD code = ep->ExceptionRecord->ExceptionCode;
        bool isFatal = (code == EXCEPTION_ACCESS_VIOLATION)     ||
                       (code == EXCEPTION_ILLEGAL_INSTRUCTION)  ||
                       (code == EXCEPTION_PRIV_INSTRUCTION)     ||
                       (code == EXCEPTION_INT_DIVIDE_BY_ZERO)   ||
                       (code == EXCEPTION_STACK_OVERFLOW);

        if (!isFatal || s_loggedCount >= 4) return EXCEPTION_CONTINUE_SEARCH;
        if (InterlockedCompareExchange(&s_inHandler, 1, 0) != 0) return EXCEPTION_CONTINUE_SEARCH;
        InterlockedIncrement(&s_loggedCount);

        const CONTEXT* ctx = ep->ContextRecord;
        void* faultAddr = ep->ExceptionRecord->ExceptionAddress;

        char modName[MAX_PATH] = "unknown";
        uintptr_t modOffset = 0;
        HMODULE faultMod = nullptr;
        if (GetModuleHandleExA(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCSTR>(faultAddr),
                &faultMod) && faultMod) {
            char fullPath[MAX_PATH] = {};
            GetModuleFileNameA(faultMod, fullPath, sizeof(fullPath));
            const char* base = std::strrchr(fullPath, '\\');
            strncpy_s(modName, sizeof(modName), base ? base + 1 : fullPath, _TRUNCATE);
            modOffset = reinterpret_cast<uintptr_t>(faultAddr) - reinterpret_cast<uintptr_t>(faultMod);
        }

        Logger::Error(
            "=== FATAL EXCEPTION 0x%08lX at 0x%08lX (%s + 0x%lX) [frame=%d pass=%d split=%d] ===",
            code,
            static_cast<unsigned long>(reinterpret_cast<uintptr_t>(faultAddr)),
            modName,
            static_cast<unsigned long>(modOffset),
            g_frameIndex,
            g_renderPass,
            g_splitActive ? 1 : 0);

        if (code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2) {
            const char* op = ep->ExceptionRecord->ExceptionInformation[0] == 0 ? "READ" :
                             (ep->ExceptionRecord->ExceptionInformation[0] == 1 ? "WRITE" : "EXEC");
            Logger::Error("  Access Violation: %s at address 0x%08lX", op, static_cast<unsigned long>(ep->ExceptionRecord->ExceptionInformation[1]));
        }

#if defined(_M_IX86)
        Logger::Error(
            "  Registers: EAX=%08lX EBX=%08lX ECX=%08lX EDX=%08lX ESI=%08lX EDI=%08lX EBP=%08lX ESP=%08lX EIP=%08lX",
            ctx->Eax, ctx->Ebx, ctx->Ecx, ctx->Edx, ctx->Esi, ctx->Edi, ctx->Ebp, ctx->Esp, ctx->Eip);

        char stackBuf[1024] = {};
        int pos = 0;
        const auto* sp = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ctx->Esp));
        for (int i = 0; i < 64 && pos < 960; ++i) {
            if (!IsReadableDword(sp + i)) break;
            uint32_t val = sp[i];
            if (val >= Addr::kTextStartVA && val < Addr::kTextEndVA) {
                pos += std::snprintf(stackBuf + pos, sizeof(stackBuf) - pos, "0x%08X ", val);
            } else if (g_asiModule) {
                MEMORY_BASIC_INFORMATION mbi{};
                if (VirtualQuery(reinterpret_cast<const void*>(static_cast<uintptr_t>(val)), &mbi, sizeof(mbi)) &&
                    mbi.AllocationBase == static_cast<void*>(g_asiModule)) {
                    pos += std::snprintf(
                        stackBuf + pos, sizeof(stackBuf) - pos,
                        "asi+0x%X ",
                        static_cast<unsigned>(val - reinterpret_cast<uintptr_t>(g_asiModule)));
                }
            }
        }
        Logger::Error("  Stack code walk: %s", stackBuf[0] ? stackBuf : "(none)");
#endif
        CrashDiagnostics::LogMemorySnapshot("Crash VM state");

        InterlockedExchange(&s_inHandler, 0);
        return EXCEPTION_CONTINUE_SEARCH;
    }
} // namespace

void CrashDiagnostics::Install(void* asiModuleHandle) {
    g_asiModule = static_cast<HMODULE>(asiModuleHandle);
    if (!g_vehHandle) {
        g_vehHandle = AddVectoredExceptionHandler(0, VectoredCrashHandler);
        Logger::Info("CrashDiagnostics VEH installed (handle=%p)", g_vehHandle);
    }
}

void CrashDiagnostics::Uninstall() {
    if (g_vehHandle) {
        RemoveVectoredExceptionHandler(g_vehHandle);
        g_vehHandle = nullptr;
    }
}

void CrashDiagnostics::SetRenderContext(int renderPass, int frameIndex, bool splitActive) {
    g_renderPass  = renderPass;
    g_frameIndex  = frameIndex;
    g_splitActive = splitActive;
}

VirtualMemoryStats CrashDiagnostics::QueryVirtualMemory() {
    VirtualMemoryStats out{};
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    if (GlobalMemoryStatusEx(&ms)) {
        out.totalMB = static_cast<uint32_t>(ms.ullTotalVirtual >> 20);
        out.availMB = static_cast<uint32_t>(ms.ullAvailVirtual >> 20);
    }

    SIZE_T largest = 0;
    MEMORY_BASIC_INFORMATION mbi{};
    uintptr_t addr = 0x10000;
    uintptr_t limit = (ms.ullTotalVirtual > 0 && ms.ullTotalVirtual <= 0xFFFFFFFFull)
                        ? static_cast<uintptr_t>(ms.ullTotalVirtual)
                        : 0x7FFF0000u;
    while (addr < limit && VirtualQuery(reinterpret_cast<const void*>(addr), &mbi, sizeof(mbi))) {
        if (mbi.State == MEM_FREE && mbi.RegionSize > largest) {
            largest = mbi.RegionSize;
        }
        uintptr_t next = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (next <= addr) break;
        addr = next;
    }
    out.largestFreeMB = static_cast<uint32_t>(largest >> 20);
    return out;
}

void CrashDiagnostics::LogMemorySnapshot(const char* tag) {
    VirtualMemoryStats vm = QueryVirtualMemory();
    Logger::Info(
        "%s: Virtual Address Space %u MB free of %u MB total (largest contiguous block: %u MB)",
        tag ? tag : "VM", vm.availMB, vm.totalMB, vm.largestFreeMB);
}

} // namespace Coop::Core
