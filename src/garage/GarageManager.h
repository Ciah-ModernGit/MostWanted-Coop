#pragma once
#include <cstdint>

namespace Coop::Garage {

class GarageManager {
public:
    static void InstallLateHooks();
    static void OnFrameTick();

    // Active player currently editing in Safe House / Car Lot / Customize Shop (0 = P1, 1 = P2)
    static int ActiveShopPlayerIndex();
    static bool SwitchActiveShopPlayer();

    // Ensures Player 1's Career data is restored to CurrentUserProfiles[0] and Player 2's data is saved
    // to coop_career.sav BEFORE world/race loading or vanilla profile saving occurs!
    static void EnsurePlayer1RestoredBeforeWorldOrSave();
    static void EnsureSyncedWithActiveProfile();

    // Direct slot mounting helpers shared cleanly with SplitCarSelect
    static void CaptureProfile0IntoContext(int playerIdx);
    static void ApplyContextIntoProfile0(int playerIdx);
    static void SetActiveShopPlayerIndex(int playerIdx);

    // Credits Career race / milestone cash reward to Player 2's independent wallet and persists save
    static void AwardPlayer2Cash(int32_t amount, const char* reason);

    static bool IsInCareerGarageOrShopMenu();

    // Pure helper exposed for unit testing catalog initialization without P1 owned cars leaking to P2
    static void BuildCleanPlayer2StableFromTemplate(
        const void* p1StableBytes,
        void* outP2StableBytes);

    // Ensures every Career-owned car has a valid CareerRecords[careerHandle] slot (raw[0] == careerHandle)
    static void SanitizeCareerRecords(void* stableBytes);
};

} // namespace Coop::Garage
