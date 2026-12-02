#pragma once
#include <cstdint>

namespace Coop::Render {

// Engine doubly-linked list node (`bTNode` / `bTList`)
struct EngineListNode {
    EngineListNode* next;
    EngineListNode* prev;
};

class CameraManager {
public:
    static void InstallLateHooks();

    static uint8_t* GetPlayerView(int playerIndex); // 0 -> View(1), 1 -> View(2)
    static bool AreBothPlayerViewsReady();

    // Swaps Camera* (+0x40) and CameraMover bTList (+0x44) between View(1) and View(2)
    static void SwapView1AndView2();

    // Calls eViewPlatInterface::CalcMatrices on View(1), scales for top/bottom half-height viewport,
    // updates ViewProj matrices, and recomputes all 6 Gribb-Hartmann frustum planes.
    static void RecalculateActiveView1Projection();

    static void ApplySplitScreenNearCameras();
    static void RestoreSinglePlayerCamera();

    // Exposed pure helpers for deterministic unit testing
    static void SwapCircularListHeads(EngineListNode* headA, EngineListNode* headB);
    static void ApplyHorizontalSplitToPlatMatrices(float* platFloats, float viewWidening);
};

} // namespace Coop::Render
