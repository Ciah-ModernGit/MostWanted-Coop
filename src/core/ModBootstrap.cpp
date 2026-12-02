#include "core/ModBootstrap.h"
#include "core/ConfigurationManager.h"
#include "core/CrashDiagnostics.h"
#include "core/HookManager.h"
#include "core/Logger.h"
#include "core/VersionGuard.h"
#include "game/GameAddresses.h"
#include "game/GameTypes.h"
#include "garage/GarageManager.h"
#include "gameplay/PursuitCoordinator.h"
#include "gameplay/RaceCoordinator.h"
#include "input/InputRouter.h"
#include "player/PlayerContext.h"
#include "render/SplitScreenRenderer.h"
#include "ui/NativeUIManager.h"
#include "world/CareerManager.h"
#include "world/VehicleManager.h"
#include <cstdio>
#include <cstring>

namespace Coop::Core {

namespace {
    char      g_gameDir[MAX_PATH]    = {};
    char      g_scriptsDir[MAX_PATH] = {};
    char      g_asiPath[MAX_PATH]    = {};
    HANDLE    g_instanceMutex        = nullptr;
    bool      g_active               = false;
    uintptr_t g_origIOModuleInit     = Addr::kFnIOModuleInit;

    bool AcquireProcessSingleton() {
        char mutexName[96] = {};
        std::snprintf(mutexName, sizeof(mutexName),
                      "Local\\NFSMWCoopCareer_%lu", GetCurrentProcessId());
        HANDLE mutex = CreateMutexA(nullptr, FALSE, mutexName);
        if (!mutex) {
            OutputDebugStringA("[NFSMWCoopCareer] Could not create process singleton mutex; refusing initialization.\n");
            return false;
        }
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            CloseHandle(mutex);
            OutputDebugStringA("[NFSMWCoopCareer] Duplicate NFSMWCoopCareer instance detected; skipping second copy.\n");
            return false;
        }
        g_instanceMutex = mutex;
        return true;
    }

    void ResolveDirectories(HINSTANCE hMod) {
        char exePath[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, exePath, sizeof(exePath));
        strncpy_s(g_gameDir, sizeof(g_gameDir), exePath, _TRUNCATE);
        if (char* slash = std::strrchr(g_gameDir, '\\')) {
            *slash = '\0';
        }

        GetModuleFileNameA(hMod, g_asiPath, sizeof(g_asiPath));
        strncpy_s(g_scriptsDir, sizeof(g_scriptsDir), g_asiPath, _TRUNCATE);
        if (char* slash = std::strrchr(g_scriptsDir, '\\')) {
            *slash = '\0';
        } else {
            std::snprintf(g_scriptsDir, sizeof(g_scriptsDir), "%s\\scripts", g_gameDir);
        }
    }

    // Runs deterministically on the main game thread right after IOModule::Initialize completes!
    void InstallLateSubsystems() {
        static volatile LONG s_lateInstalled = 0;
        if (InterlockedCompareExchange(&s_lateInstalled, 1, 0) != 0) return;

        const int ioDeviceCount = Game::MemAt<int>(Addr::kIOModule + 0x04);
        Logger::Info("Installing post-IOModule subsystems on main thread (IOModule devices=%d)...", ioDeviceCount);
        CrashDiagnostics::LogMemorySnapshot("Post-IOModule VM");

        Input::InputRouter::OnIOModuleInitialized();
        Input::InputRouter::InstallLateHooks();
        Render::SplitScreenRenderer::InstallLateHooks();
        Garage::GarageManager::InstallLateHooks();
        World::CareerManager::InstallLateHooks();
        World::VehicleManager::InstallLateHooks();
        Gameplay::RaceCoordinator::InstallLateHooks();
        Gameplay::PursuitCoordinator::InstallLateHooks();
        UI::NativeUIManager::InstallLateHooks();

        Render::SplitScreenRenderer::RegisterPostHudCallback(&World::CareerManager::OnFrameTick);
        Render::SplitScreenRenderer::RegisterPostHudCallback(&Garage::GarageManager::OnFrameTick);
        Render::SplitScreenRenderer::RegisterPostHudCallback(&Gameplay::RaceCoordinator::OnFrameTick);
        Render::SplitScreenRenderer::RegisterPostHudCallback(&Gameplay::PursuitCoordinator::OnFrameTick);
        Render::SplitScreenRenderer::RegisterPostHudCallback(&Input::InputRouter::OnFrameTick);
        Render::SplitScreenRenderer::RegisterPostHudCallback(&UI::NativeUIManager::OnFrameRender);

        Logger::Info("All subsystems initialized cleanly (%zu active hooks/patches).", HookManager::InstalledCount());
    }

    void __fastcall Hook_IOModuleInitialize(void* ioModule, void* /*edx*/) {
        using IOInitFn = void(__thiscall*)(void*);
        reinterpret_cast<IOInitFn>(g_origIOModuleInit)(ioModule);
        InstallLateSubsystems();
    }
} // namespace

bool ModBootstrap::OnProcessAttach(HINSTANCE hModule) {
    if (!hModule) return false;
    DisableThreadLibraryCalls(hModule);

    // Pin the ASI module in memory so active engine detours can never point to unloaded pages
    HMODULE pinnedModule = nullptr;
    GetModuleHandleExA(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCSTR>(hModule),
        &pinnedModule);

    ResolveDirectories(hModule);
    if (!AcquireProcessSingleton()) {
        return true; // Do not fail LoadLibrary for duplicate copy; simply remain inert
    }

    char iniPath[MAX_PATH] = {};
    std::snprintf(iniPath, sizeof(iniPath), "%s\\NFSMWCoopCareer.ini", g_scriptsDir);
    ConfigurationManager::SaveDefaultIfMissing(iniPath);
    ConfigurationManager::LoadFromFile(iniPath);

    const ModConfig& cfg = ConfigurationManager::Get();
    char logPath[MAX_PATH] = {};
    std::snprintf(logPath, sizeof(logPath), "%s\\NFSMWCoopCareer.log", g_scriptsDir);
    Logger::Initialize(logPath, cfg.debugLog);

    Logger::Info("================================================================");
    Logger::Info("%s v%s initializing (synchronous main-thread boot)", kModName, kModVersion);
    Logger::Info("Game root  : %s", g_gameDir);
    Logger::Info("ASI module : %s", g_asiPath);
    Logger::Info("Scripts dir: %s", g_scriptsDir);
    Logger::Info("Config file: %s", iniPath);

    if (!cfg.enabled) {
        Logger::Info("Mod disabled via NFSMWCoopCareer.ini [General] Enabled = 0.");
        return true;
    }

    VersionReport vr = VersionGuard::VerifyCurrentProcess();
    if (!vr.supported) {
        Logger::Error("Version check FAILED: %s — mod safely aborted without patching.", vr.reason);
        return true;
    }

    Logger::Info(
        "Version check PASSED: %s (Entry=0x%08X, Stamp=0x%08X, LAA=%s)",
        vr.reason, vr.entryPointVA, vr.timeDateStamp, vr.largeAddressAware ? "Yes" : "No (2 GB VA limit)");

    CrashDiagnostics::Install(hModule);
    CrashDiagnostics::LogMemorySnapshot("Startup VM");

    if (!HookManager::Initialize()) {
        Logger::Error("HookManager failed to initialize — aborting.");
        return true;
    }

    Player::PlayerContext::InitializeDefaults();

    char controlsIni[MAX_PATH] = {};
    std::snprintf(controlsIni, sizeof(controlsIni), "%s\\NFSMWCoopCareer_Controls.ini", g_scriptsDir);
    Input::InputRouter::LoadControlBindings(controlsIni);

    // Safe CarLoaderPoolSizes[0..1] setup for 2-player mode (PC ships with 1 KB in slot 1!)
    VirtualMemoryStats vm = CrashDiagnostics::QueryVirtualMemory();
    int targetPoolKB = cfg.carMemoryPoolKB;
    if (!vr.largeAddressAware && vm.availMB < 900 && targetPoolKB > 65536) {
        targetPoolKB = 65536;
        Logger::Warn("Available VA < 900 MB without LAA; clamping CarMemoryPoolKB to %d KB", targetPoolKB);
    }
    int cur1P = *reinterpret_cast<const int*>(Addr::kCarLoaderPool1P);
    int cur2P = *reinterpret_cast<const int*>(Addr::kCarLoaderPool2P);
    if (cur1P < targetPoolKB) {
        HookManager::WriteMemory(Addr::kCarLoaderPool1P, &targetPoolKB, sizeof(int));
    }
    HookManager::WriteMemory(Addr::kCarLoaderPool2P, &targetPoolKB, sizeof(int));
    Logger::Info("CarLoaderPoolSizes updated: {%d KB, %d KB} -> {%d KB, %d KB}",
                 cur1P, cur2P,
                 *reinterpret_cast<const int*>(Addr::kCarLoaderPool1P),
                 *reinterpret_cast<const int*>(Addr::kCarLoaderPool2P));

    // Early boot hooks (no LoadLibrary, no game heap allocations!)
    if (cfg.borderlessWindowed) {
        int windowed = 1;
        HookManager::WriteMemory(0x00982BF0, &windowed, sizeof(int));
        Logger::Info("Enabled Borderless Windowed presentation (g_WindowedMode=1 -> Win+Shift+S / PrintScreen / Alt+Tab enabled).");
    }
    Input::InputRouter::InstallEarlyHooks();
    Render::SplitScreenRenderer::InstallEarlyHooks();

    // Hook IOModule::Initialize so late hooks & XInput loading run cleanly on the main game thread
    uintptr_t prevIO = HookManager::HookCall(
        "IOModule::Initialize",
        Addr::kCallIOModuleInit,
        reinterpret_cast<void*>(&Hook_IOModuleInitialize),
        Addr::kFnIOModuleInit);
    if (prevIO) {
        g_origIOModuleInit = prevIO;
    }

    g_active = true;
    Logger::Info("Early boot hooks installed (%zu entries); awaiting IOModule::Initialize on main thread.", HookManager::InstalledCount());

    // Fallback only if an injector attached after IOModule::Initialize already ran
    const int ioDeviceCount = Game::MemAt<int>(Addr::kIOModule + 0x04);
    if (ioDeviceCount > 0 && ioDeviceCount < 14) {
        Logger::Warn("IOModule already initialized (%d devices); running late subsystem setup now.", ioDeviceCount);
        InstallLateSubsystems();
    }
    return true;
}

void ModBootstrap::OnProcessDetach() {
    OutputDebugStringA("[NFSMWCoopCareer] Process-lifetime ASI detach notification received.\n");
}

const char* ModBootstrap::GameRootDir() {
    return g_gameDir;
}

const char* ModBootstrap::ScriptsDir() {
    return g_scriptsDir;
}

bool ModBootstrap::IsActive() {
    return g_active;
}

} // namespace Coop::Core
