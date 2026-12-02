#pragma once
#include <cstdint>

namespace Coop::World {

class VehicleManager {
public:
    static void InstallLateHooks();

    // Queries verified IRigidBody interface on an IVehicle*
    static void* FindRigidBody(void* iVehicle);
    static void* FindRBVehicle(void* iVehicle);
    static bool GetVehiclePosition(void* iVehicle, float outXYZ[3]);
    static void EnableFullCollisions(void* iVehicle, bool enabled);

    // Smooth manual regroup helper (never triggered automatically; only on explicit user hold)
    static bool RegroupVehicleBehindLeader(void* followerVehicle, void* leaderVehicle);

    // Pure math helpers exposed for unit testing road-safe staggered & side-by-side spawn calculation
    static void ComputeStaggeredSpawnBehind(
        const float leaderPos[3],
        const float leaderForward[3],
        float backMeters,
        float lateralMeters,
        float outFollowerPos[3]);

    static void ComputeSideBySideFreeRoamSpawn(
        const float anchorPos[3],
        const float forwardDir[3],
        float halfLateralMeters,
        float outP1Pos[3],
        float outP2Pos[3]);
};

} // namespace Coop::World
