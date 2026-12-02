#include "render/CameraManager.h"
#include "core/ConfigurationManager.h"
#include "core/HookManager.h"
#include "core/Logger.h"
#include "game/GameAddresses.h"
#include "game/GameTypes.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cmath>
#include <cstring>

namespace Coop::Render {

namespace {
    int      g_savedP1CameraMode = -1;
    uint8_t* g_lookbackTramp     = nullptr;

    void MultiplyMat4(float* out, const float* a, const float* b) {
        float tmp[16];
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                tmp[r * 4 + c] =
                    a[r * 4 + 0] * b[0 * 4 + c] +
                    a[r * 4 + 1] * b[1 * 4 + c] +
                    a[r * 4 + 2] * b[2 * 4 + c] +
                    a[r * 4 + 3] * b[3 * 4 + c];
            }
        }
        std::memcpy(out, tmp, sizeof(tmp));
    }

    bool ViewHasCameraMover(uint8_t* view) {
        if (!view) return false;
        const auto* head = reinterpret_cast<const EngineListNode*>(view + Game::EViewOff::kMoverList);
        return head->next && head->next != head;
    }

    void InstallHudLookBackRetentionPatch() {
        // FEngHud::DetermineHudFeatures @ 0x0057CAB9:
        //   66 85 C0                test ax, ax
        //   0F 87 D4 02 00 00       ja   0x0057CD96  (hides HUD when looking back)
        // In split-screen, keep HUD & both minimaps visible when either player looks back!
        const uint8_t expected[9] = { 0x66, 0x85, 0xC0, 0x0F, 0x87, 0xD4, 0x02, 0x00, 0x00 };
        const auto* site = reinterpret_cast<const uint8_t*>(Addr::kPatchHudLookBack);
        if (std::memcmp(site, expected, sizeof(expected)) != 0) {
            Core::Logger::Diag("HUD look-back patch @ 0x0057CAB9 skipped (already modified by another mod).");
            return;
        }

        g_lookbackTramp = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!g_lookbackTramp) return;

        int k = 0;
        g_lookbackTramp[k++] = 0x66; g_lookbackTramp[k++] = 0x85; g_lookbackTramp[k++] = 0xC0; // test ax, ax
        g_lookbackTramp[k++] = 0x74; g_lookbackTramp[k++] = 0x0E;                               // jz show_hud (+14)
        g_lookbackTramp[k++] = 0x83; g_lookbackTramp[k++] = 0x3D;                               // cmp dword ptr [kSimUserMode], 1
        uint32_t userModeVA = static_cast<uint32_t>(Addr::kSimUserMode);
        std::memcpy(g_lookbackTramp + k, &userModeVA, 4); k += 4;
        g_lookbackTramp[k++] = 0x01;
        g_lookbackTramp[k++] = 0x74; g_lookbackTramp[k++] = 0x05;                               // je show_hud (+5)
        g_lookbackTramp[k++] = 0xE9;                                                            // jmp 0x0057CD96 (hide)
        int32_t relHide = static_cast<int32_t>(0x0057CD96 - (reinterpret_cast<uintptr_t>(g_lookbackTramp) + k + 4));
        std::memcpy(g_lookbackTramp + k, &relHide, 4); k += 4;
        g_lookbackTramp[k++] = 0xE9;                                                            // show_hud: jmp 0x0057CAC2
        int32_t relShow = static_cast<int32_t>(0x0057CAC2 - (reinterpret_cast<uintptr_t>(g_lookbackTramp) + k + 4));
        std::memcpy(g_lookbackTramp + k, &relShow, 4); k += 4;

        uint8_t jmpPatch[9] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90 };
        int32_t relTramp = static_cast<int32_t>(reinterpret_cast<uintptr_t>(g_lookbackTramp) - (Addr::kPatchHudLookBack + 5));
        std::memcpy(jmpPatch + 1, &relTramp, 4);
        Core::HookManager::PatchBytes("HudLookBackKeepSplit", Addr::kPatchHudLookBack, jmpPatch, expected, 9);
    }
} // namespace

void CameraManager::SwapCircularListHeads(EngineListNode* headA, EngineListNode* headB) {
    if (!headA || !headB || headA == headB) return;
    EngineListNode snapA = *headA;
    EngineListNode snapB = *headB;
    bool emptyA = (snapA.next == headA) || (snapA.next == nullptr);
    bool emptyB = (snapB.next == headB) || (snapB.next == nullptr);

    if (emptyB) {
        headA->next = headA->prev = headA;
    } else {
        headA->next       = snapB.next;
        headA->prev       = snapB.prev;
        snapB.next->prev  = headA;
        snapB.prev->next  = headA;
    }

    if (emptyA) {
        headB->next = headB->prev = headB;
    } else {
        headB->next       = snapA.next;
        headB->prev       = snapA.prev;
        snapA.next->prev  = headB;
        snapA.prev->next  = headB;
    }
}

void CameraManager::ApplyHorizontalSplitToPlatMatrices(float* m, float viewWidening) {
    if (!m) return;
    // Horizontal top/bottom layout: each viewport has full width W and half height H/2 (aspect 2x wider).
    // Scale projection Y by kNarrow = 2^(1 - t) and projection X by kWide = 2^(-t) so cars are never stretched!
    float t = viewWidening < 0.0f ? 0.0f : (viewWidening > 1.0f ? 1.0f : viewWidening);
    float kWide   = std::pow(2.0f, -t);
    float kNarrow = std::pow(2.0f, 1.0f - t);

    const int projBases[2] = { 16, 48 };
    for (int base : projBases) {
        for (int row = 0; row < 4; ++row) {
            m[base + row * 4 + 0] *= kWide;
            m[base + row * 4 + 1] *= kNarrow;
        }
    }

    // Recompute ViewProj (m+32 = View * Proj) and Z-biased ViewProj (m+64 = View * ProjZBias)
    MultiplyMat4(m + 32, m + 0, m + 16);
    MultiplyMat4(m + 64, m + 0, m + 48);

    // Recompute all 6 Gribb-Hartmann frustum clipping planes at m+80..m+103
    const float* vp = m + 32;
    for (int plane = 0; plane < 6; ++plane) {
        float* pl = m + 80 + plane * 4;
        for (int r = 0; r < 4; ++r) {
            float c3 = vp[r * 4 + 3];
            switch (plane) {
                case 0:  pl[r] = c3 + vp[r * 4 + 0]; break; // Left
                case 1:  pl[r] = c3 - vp[r * 4 + 0]; break; // Right
                case 2:  pl[r] = c3 + vp[r * 4 + 1]; break; // Bottom
                case 3:  pl[r] = c3 - vp[r * 4 + 1]; break; // Top
                case 4:  pl[r] = vp[r * 4 + 2];      break; // Near (D3D9 0..1 depth)
                default: pl[r] = c3 - vp[r * 4 + 2]; break; // Far
            }
        }
        float len = std::sqrt(pl[0] * pl[0] + pl[1] * pl[1] + pl[2] * pl[2]);
        if (len > 1e-6f) {
            float inv = 1.0f / len;
            pl[0] *= inv; pl[1] *= inv; pl[2] *= inv; pl[3] *= inv;
        }
    }
}

void CameraManager::InstallLateHooks() {
    InstallHudLookBackRetentionPatch();
}

uint8_t* CameraManager::GetPlayerView(int playerIndex) {
    int id = (playerIndex <= 0) ? 1 : 2;
    return reinterpret_cast<uint8_t*>(Addr::kEViewsBase + id * 0x70);
}

bool CameraManager::AreBothPlayerViewsReady() {
    uint8_t* v1 = GetPlayerView(0);
    uint8_t* v2 = GetPlayerView(1);
    if (!v1 || !v2) return false;
    if (!Game::MemField<int8_t>(v1, Game::EViewOff::kActive)) return false;
    if (!Game::MemField<void*>(v1, Game::EViewOff::kCamera) || !Game::MemField<void*>(v2, Game::EViewOff::kCamera)) return false;
    if (!ViewHasCameraMover(v1) || !ViewHasCameraMover(v2)) return false;
    return true;
}

void CameraManager::SwapView1AndView2() {
    uint8_t* v1 = GetPlayerView(0);
    uint8_t* v2 = GetPlayerView(1);
    void* cam1  = Game::MemField<void*>(v1, Game::EViewOff::kCamera);
    Game::MemField<void*>(v1, Game::EViewOff::kCamera) = Game::MemField<void*>(v2, Game::EViewOff::kCamera);
    Game::MemField<void*>(v2, Game::EViewOff::kCamera) = cam1;

    SwapCircularListHeads(
        reinterpret_cast<EngineListNode*>(v1 + Game::EViewOff::kMoverList),
        reinterpret_cast<EngineListNode*>(v2 + Game::EViewOff::kMoverList));
}

void CameraManager::RecalculateActiveView1Projection() {
    uint8_t* v1 = GetPlayerView(0);
    float* plat = Game::MemField<float*>(v1, Game::EViewOff::kPlatInfo);
    if (!plat || !Game::MemField<void*>(v1, Game::EViewOff::kRenderTgt) || !Game::MemField<void*>(v1, Game::EViewOff::kCamera)) {
        return;
    }

    using CalcMatFn = void(__thiscall*)(void* platSelf, void* view, uint32_t a, uint32_t farZBits, uint32_t b, uint32_t c);
    reinterpret_cast<CalcMatFn>(Addr::kFnViewCalcMatrices)(plat, v1, 0, 0x466A6000u /*15000.0f*/, 0, 1);

    ApplyHorizontalSplitToPlatMatrices(plat, Core::ConfigurationManager::Get().viewWidening);
}

void CameraManager::ApplySplitScreenNearCameras() {
    uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
    uint8_t* prof = db ? Game::MemField<uint8_t*>(db, Game::FEDBOff::kUserProfile0) : nullptr;
    if (!prof) return;
    if (g_savedP1CameraMode < 0) {
        g_savedP1CameraMode = Game::MemField<int>(prof, Game::ProfileOff::kPlayerSettings0 + 0x0C);
    }
    Game::MemField<int>(prof, Game::ProfileOff::kPlayerSettings0 + 0x0C) = 2; // POV_OUTSIDE_CLOSE
    Game::MemField<int>(prof, Game::ProfileOff::kPlayerSettings1 + 0x0C) = 2;
}

void CameraManager::RestoreSinglePlayerCamera() {
    if (g_savedP1CameraMode < 0) return;
    uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
    uint8_t* prof = db ? Game::MemField<uint8_t*>(db, Game::FEDBOff::kUserProfile0) : nullptr;
    if (!prof) return;
    Game::MemField<int>(prof, Game::ProfileOff::kPlayerSettings0 + 0x0C) = g_savedP1CameraMode;
    g_savedP1CameraMode = -1;
}

} // namespace Coop::Render
