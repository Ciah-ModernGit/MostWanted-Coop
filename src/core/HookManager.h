#pragma once
#include <cstddef>
#include <cstdint>

namespace Coop::Core {

class HookManager {
public:
    static bool Initialize();
    static void Shutdown();

    // Safely writes bytes to executable or read-only memory and flushes instruction cache.
    static bool WriteMemory(uintptr_t address, const void* data, size_t length);

    // Patches bytes only if current memory matches `expected` (or is already equal to `replacement`).
    static bool PatchBytes(
        const char* label,
        uintptr_t address,
        const void* replacement,
        const void* expected,
        size_t length);

    // Hooks a 5-byte relative E8 call instruction, chaining to any prior mod's target if already hooked!
    // Prevents duplicate installation at the same call site.
    static uintptr_t HookCall(
        const char* label,
        uintptr_t callSiteVA,
        void* detourFn,
        uintptr_t expectedOriginalTarget);

    // Hooks a 4-byte virtual method table slot, chaining to any prior mod's slot pointer!
    static uintptr_t HookVtableSlot(
        const char* label,
        uintptr_t vtableSlotVA,
        void* detourFn,
        uintptr_t expectedOriginalFn);

    // Installs a function prologue detour via vendored MinHook and activates it immediately.
    static bool CreateDetour(
        const char* label,
        uintptr_t targetFnVA,
        void* detourFn,
        void** outOriginalTrampoline);

    static size_t InstalledCount();
};

} // namespace Coop::Core
