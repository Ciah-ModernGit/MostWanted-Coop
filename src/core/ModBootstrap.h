#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace Coop::Core {

class ModBootstrap {
public:
    static constexpr const char* kModName    = "NFSMW Co-op Career Split Screen";
    static constexpr const char* kModVersion = "1.6.0";

    static bool OnProcessAttach(HINSTANCE hModule);
    static void OnProcessDetach();

    static const char* GameRootDir();
    static const char* ScriptsDir();
    static bool IsActive();
};

} // namespace Coop::Core
