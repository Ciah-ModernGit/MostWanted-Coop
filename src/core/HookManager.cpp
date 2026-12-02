#include "core/HookManager.h"
#include "core/Logger.h"
#include "MinHook.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstring>

namespace Coop::Core {

namespace {
    enum class RecordKind : uint8_t {
        CallSite = 0,
        Vtable   = 1,
        Detour   = 2,
        Patch    = 3,
    };

    struct HookRecord {
        RecordKind kind;
        uintptr_t  address;
        uintptr_t  originalTarget;
        uint8_t    originalBytes[16];
        uint8_t    byteLen;
        const char* label;
    };

    constexpr size_t kMaxHooks = 256;
    HookRecord g_records[kMaxHooks]{};
    size_t     g_recordCount = 0;
    bool       g_mhInit      = false;

    const HookRecord* FindRecord(uintptr_t address, RecordKind kind) {
        for (size_t i = 0; i < g_recordCount; ++i) {
            if (g_records[i].address == address && g_records[i].kind == kind) {
                return &g_records[i];
            }
        }
        return nullptr;
    }

    HookRecord* AllocRecord(RecordKind kind, uintptr_t address, const char* label) {
        if (g_recordCount >= kMaxHooks) {
            Logger::Error("HookManager capacity (%zu) exhausted at %s (0x%08X)", kMaxHooks, label ? label : "?", (unsigned)address);
            return nullptr;
        }
        HookRecord& rec = g_records[g_recordCount++];
        std::memset(&rec, 0, sizeof(rec));
        rec.kind    = kind;
        rec.address = address;
        rec.label   = label;
        return &rec;
    }

    void LogTargetModule(const char* hookKind, const char* label, uintptr_t target) {
        HMODULE owner = nullptr;
        char path[MAX_PATH] = "<module unavailable>";
        if (target && GetModuleHandleExA(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCSTR>(target), &owner) && owner) {
            GetModuleFileNameA(owner, path, sizeof(path));
        }
        Logger::Info("%s [%s] existing target 0x%08X belongs to: %s",
                     hookKind, label ? label : "?", (unsigned)target, path);
    }
} // namespace

bool HookManager::Initialize() {
    if (g_mhInit) return true;
    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) {
        Logger::Error("MinHook initialization failed: %s (%d)", MH_StatusToString(st), (int)st);
        return false;
    }
    g_mhInit = true;
    Logger::Info("HookManager initialized (MinHook ready)");
    return true;
}

void HookManager::Shutdown() {
    // Restore call-site, vtable, and byte patches in reverse order
    for (size_t i = g_recordCount; i > 0; --i) {
        const HookRecord& rec = g_records[i - 1];
        if (rec.kind == RecordKind::Detour) {
            MH_DisableHook(reinterpret_cast<LPVOID>(rec.address));
            MH_RemoveHook(reinterpret_cast<LPVOID>(rec.address));
        } else if (rec.byteLen > 0) {
            WriteMemory(rec.address, rec.originalBytes, rec.byteLen);
        }
    }
    g_recordCount = 0;
    if (g_mhInit) {
        MH_Uninitialize();
        g_mhInit = false;
    }
}

bool HookManager::WriteMemory(uintptr_t address, const void* data, size_t length) {
    if (!address || !data || length == 0) return false;
    DWORD oldProt = 0;
    if (!VirtualProtect(reinterpret_cast<void*>(address), length, PAGE_EXECUTE_READWRITE, &oldProt)) {
        Logger::Error("VirtualProtect failed at 0x%08X (len=%zu, err=%lu)", (unsigned)address, length, GetLastError());
        return false;
    }
    std::memcpy(reinterpret_cast<void*>(address), data, length);
    DWORD dummy = 0;
    VirtualProtect(reinterpret_cast<void*>(address), length, oldProt, &dummy);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<const void*>(address), length);
    return true;
}

bool HookManager::PatchBytes(
    const char* label,
    uintptr_t address,
    const void* replacement,
    const void* expected,
    size_t length) {
    if (!address || !replacement || length == 0 || length > 16) return false;
    if (FindRecord(address, RecordKind::Patch)) {
        Logger::Diag("PatchBytes [%s] @ 0x%08X already applied — skipping duplicate", label, (unsigned)address);
        return true;
    }

    const auto* cur = reinterpret_cast<const uint8_t*>(address);
    if (std::memcmp(cur, replacement, length) == 0) {
        Logger::Diag("PatchBytes [%s] @ 0x%08X already has replacement bytes", label, (unsigned)address);
        return true;
    }
    if (expected && std::memcmp(cur, expected, length) != 0) {
        Logger::Warn(
            "PatchBytes [%s] @ 0x%08X skipped: unexpected bytes (%02X %02X ...)",
            label, (unsigned)address, cur[0], length > 1 ? cur[1] : 0);
        return false;
    }

    HookRecord* rec = AllocRecord(RecordKind::Patch, address, label);
    if (!rec) return false;
    std::memcpy(rec->originalBytes, cur, length);
    rec->byteLen = static_cast<uint8_t>(length);

    if (!WriteMemory(address, replacement, length)) {
        --g_recordCount;
        return false;
    }
    Logger::Diag("Patched [%s] @ 0x%08X (%zu bytes)", label, (unsigned)address, length);
    return true;
}

uintptr_t HookManager::HookCall(
    const char* label,
    uintptr_t callSiteVA,
    void* detourFn,
    uintptr_t expectedOriginalTarget) {
    if (!callSiteVA || !detourFn) return 0;
    if (const HookRecord* existing = FindRecord(callSiteVA, RecordKind::CallSite)) {
        Logger::Warn("HookCall [%s] @ 0x%08X duplicate prevented", label, (unsigned)callSiteVA);
        return existing->originalTarget;
    }

    const auto* p = reinterpret_cast<const uint8_t*>(callSiteVA);
    if (p[0] != 0xE8) {
        Logger::Warn("HookCall [%s] @ 0x%08X failed: opcode is 0x%02X (expected E8)", label, (unsigned)callSiteVA, p[0]);
        return 0;
    }

    int32_t rel = 0;
    std::memcpy(&rel, p + 1, 4);
    uintptr_t prevTarget = static_cast<uintptr_t>(callSiteVA + 5 + rel);
    if (prevTarget == reinterpret_cast<uintptr_t>(detourFn)) {
        return expectedOriginalTarget;
    }

    if (expectedOriginalTarget && prevTarget != expectedOriginalTarget) {
        Logger::Info(
            "HookCall [%s] @ 0x%08X chaining to existing mod hook 0x%08X (vanilla was 0x%08X)",
            label, (unsigned)callSiteVA, (unsigned)prevTarget, (unsigned)expectedOriginalTarget);
        LogTargetModule("HookCall", label, prevTarget);
    }

    HookRecord* rec = AllocRecord(RecordKind::CallSite, callSiteVA, label);
    if (!rec) return 0;
    std::memcpy(rec->originalBytes, p, 5);
    rec->byteLen        = 5;
    rec->originalTarget = prevTarget;

    uint8_t patch[5];
    patch[0] = 0xE8;
    int32_t newRel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(detourFn) - (callSiteVA + 5));
    std::memcpy(patch + 1, &newRel, 4);

    if (!WriteMemory(callSiteVA, patch, 5)) {
        --g_recordCount;
        return 0;
    }
    Logger::Diag("Hooked call [%s] @ 0x%08X -> 0x%08X (prev 0x%08X)", label, (unsigned)callSiteVA, (unsigned)(uintptr_t)detourFn, (unsigned)prevTarget);
    return prevTarget;
}

uintptr_t HookManager::HookVtableSlot(
    const char* label,
    uintptr_t vtableSlotVA,
    void* detourFn,
    uintptr_t expectedOriginalFn) {
    if (!vtableSlotVA || !detourFn) return 0;
    if (const HookRecord* existing = FindRecord(vtableSlotVA, RecordKind::Vtable)) {
        Logger::Warn("HookVtableSlot [%s] @ 0x%08X duplicate prevented", label, (unsigned)vtableSlotVA);
        return existing->originalTarget;
    }

    uintptr_t prevFn = *reinterpret_cast<const uintptr_t*>(vtableSlotVA);
    if (prevFn == reinterpret_cast<uintptr_t>(detourFn)) {
        return expectedOriginalFn;
    }
    if (expectedOriginalFn && prevFn != expectedOriginalFn) {
        Logger::Info(
            "HookVtableSlot [%s] @ 0x%08X chaining to existing mod vtable 0x%08X (vanilla was 0x%08X)",
            label, (unsigned)vtableSlotVA, (unsigned)prevFn, (unsigned)expectedOriginalFn);
        LogTargetModule("HookVtableSlot", label, prevFn);
    }

    HookRecord* rec = AllocRecord(RecordKind::Vtable, vtableSlotVA, label);
    if (!rec) return 0;
    std::memcpy(rec->originalBytes, &prevFn, sizeof(uintptr_t));
    rec->byteLen        = sizeof(uintptr_t);
    rec->originalTarget = prevFn;

    uintptr_t nextFn = reinterpret_cast<uintptr_t>(detourFn);
    if (!WriteMemory(vtableSlotVA, &nextFn, sizeof(uintptr_t))) {
        --g_recordCount;
        return 0;
    }
    Logger::Diag("Hooked vtable [%s] @ 0x%08X -> 0x%08X (prev 0x%08X)", label, (unsigned)vtableSlotVA, (unsigned)nextFn, (unsigned)prevFn);
    return prevFn;
}

bool HookManager::CreateDetour(
    const char* label,
    uintptr_t targetFnVA,
    void* detourFn,
    void** outOriginalTrampoline) {
    if (!targetFnVA || !detourFn || !outOriginalTrampoline) return false;
    if (!g_mhInit && !Initialize()) return false;

    if (const HookRecord* existing = FindRecord(targetFnVA, RecordKind::Detour)) {
        *outOriginalTrampoline = reinterpret_cast<void*>(existing->originalTarget);
        Logger::Warn("CreateDetour [%s] @ 0x%08X duplicate prevented", label, (unsigned)targetFnVA);
        return true;
    }

    void* orig = nullptr;
    MH_STATUS st = MH_CreateHook(reinterpret_cast<LPVOID>(targetFnVA), detourFn, &orig);
    if (st != MH_OK) {
        Logger::Error("MH_CreateHook [%s] @ 0x%08X failed: %s", label, (unsigned)targetFnVA, MH_StatusToString(st));
        return false;
    }

    st = MH_EnableHook(reinterpret_cast<LPVOID>(targetFnVA));
    if (st != MH_OK) {
        MH_RemoveHook(reinterpret_cast<LPVOID>(targetFnVA));
        Logger::Error("MH_EnableHook [%s] @ 0x%08X failed: %s", label, (unsigned)targetFnVA, MH_StatusToString(st));
        return false;
    }

    HookRecord* rec = AllocRecord(RecordKind::Detour, targetFnVA, label);
    if (rec) {
        rec->originalTarget = reinterpret_cast<uintptr_t>(orig);
    }
    *outOriginalTrampoline = orig;
    Logger::Diag("Installed MinHook detour [%s] @ 0x%08X (trampoline 0x%08X)", label, (unsigned)targetFnVA, (unsigned)(uintptr_t)orig);
    return true;
}

size_t HookManager::InstalledCount() {
    return g_recordCount;
}

} // namespace Coop::Core
