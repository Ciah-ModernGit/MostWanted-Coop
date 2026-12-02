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

    // Pure math helper exposed for unit testing road-safe staggered spawn/regroup calculation
    static void ComputeStaggeredSpawnBehind(
        const float leaderPos[3],
        const float leaderForward[3],
        float backMeters,
        float lateralMeters,
        float outFollowerPos[3]);
};

} // namespace Coop::World
