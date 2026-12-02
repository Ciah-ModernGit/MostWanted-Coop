#include "core/ModBootstrap.h"

BOOL APIENTRY DllMain(HINSTANCE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    switch (ul_reason_for_call) {
        case DLL_PROCESS_ATTACH:
            return Coop::Core::ModBootstrap::OnProcessAttach(hModule) ? TRUE : FALSE;
        case DLL_PROCESS_DETACH:
            // The ASI is pinned for the life of the game process. Do not perform
            // complex teardown under the loader lock during process shutdown.
            if (lpReserved == nullptr) {
                Coop::Core::ModBootstrap::OnProcessDetach();
            }
            return TRUE;
        default:
            return TRUE;
    }
}
