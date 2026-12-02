#pragma once
#include <cstdint>
#include <cstring>

namespace Coop::Game {

// Engine GameFlowState values (*0x00925E90)
enum class FlowState : int32_t {
    None        = 0,
    FrontEnd    = 3,
    Loading1    = 4,
    Loading2    = 5,
    InGame      = 6,
};

// cFrontendDatabase::FEGameMode bitflags (db + 0x12C)
enum FEGameModeFlags : uint32_t {
    kGameModeCareer     = 0x01,
    kGameModeChallenge  = 0x02,
    kGameModeQuickRace  = 0x04,
};

// Active Co-op Session Mode
enum class SessionMode : uint8_t {
    SinglePlayer        = 0,
    QuickRaceSplit      = 1,
    CoopCareerSplit     = 2,
};

// eView offsets (stride 0x70 at 0x009195E0)
namespace EViewOff {
    constexpr int kPlatInfo   = 0x00; // float* matrix/frustum block
    constexpr int kId         = 0x04; // int32_t
    constexpr int kActive     = 0x08; // int8_t
    constexpr int kCamera     = 0x40; // Camera*
    constexpr int kMoverList  = 0x44; // bTList<CameraMover> {next, prev}
    constexpr int kRenderTgt  = 0x60; // eRenderTarget*
    constexpr int kScreenFX   = 0x64;
    constexpr int kRain       = 0x68;
}

// cFrontendDatabase verified offsets (*0x0091CF90)
namespace FEDBOff {
    constexpr int kNumPlayers         = 0x000; // uint8_t (1 or 2)
    constexpr int kJoyPort0           = 0x00C; // int8_t
    constexpr int kJoyPort1           = 0x00D; // int8_t
    constexpr int kUserProfile0       = 0x010; // UserProfile*
    constexpr int kUserProfile1       = 0x014; // UserProfile*
    constexpr int kRaceType           = 0x018; // int32_t
    constexpr int kGameMode           = 0x12C; // uint32_t (FEGameModeFlags)
    constexpr int kSplitCustomization = 0x46C; // FECustomizationRecord* (freed by CreateCars!)
    constexpr int kSplitCarTypeHash   = 0x470; // uint32_t
}

// UserProfile verified offsets (total size 0x9CB8)
namespace ProfileOff {
    constexpr int kName               = 0x000; // char[32]
    constexpr int kUseMetricUnits     = 0x03B; // uint8_t
    constexpr int kPlayerSettings0    = 0x080; // PlayerSettings (0x14 bytes)
    constexpr int kPlayerSettings1    = 0x094; // PlayerSettings (0x14 bytes)
    constexpr int kCurrentCar         = 0x0A8; // uint32_t handle
    constexpr int kSpecialFlags       = 0x0AC; // uint32_t
    constexpr int kCurrentBin         = 0x0B0; // uint8_t (15..1 = Blacklist, 16 = Prologue)
    constexpr int kCurrentCash        = 0x0B4; // int32_t
    constexpr int kCarStable          = 0x414; // FEPlayerCarDB (size 0x8CC8)
    constexpr int kCarStableSize      = 0x8CC8;
}

// FEPlayerCarDB layout inside UserProfile + 0x414 (verified: 0x8CC8 bytes = 36,040 bytes)
// - FECarRecord CarTable[200]            : 200 * 0x14 (20)   = 0x0FA0 (4,000 bytes)
// - FECustomizationRecord Customizations[75] : 75 * 0x198 (408) = 0x7788 (30,600 bytes)
// - FECareerRecord CareerRecords[25]     : 25 * 0x38 (56)    = 0x0578 (1,400 bytes)
// - Header/Counters                      : remaining 0x28 (40 bytes) -> total 0x8CC8
#pragma pack(push, 1)
struct FECarRecord {
    uint32_t handle;          // +0x00 (0xFFFFFFFF = empty slot)
    uint32_t feKey;           // +0x04
    uint32_t vehicleKey;      // +0x08 (car model stringhash32, e.g. stringhash32("bmwm3gtre46"))
    uint32_t filterBits;      // +0x0C (0xF0002 = Career owned car, etc.)
    uint8_t  customization;   // +0x10 (index into Customizations[75], 0xFF = none)
    uint8_t  careerHandle;    // +0x11 (index into CareerRecords[25], 0xFF = none)
    uint16_t pad;             // +0x12
};
static_assert(sizeof(FECarRecord) == 0x14, "FECarRecord must be 0x14 bytes");

struct FECustomizationRecord {
    uint8_t raw[0x198];       // Exact 408-byte native customization record (visual parts, paint, vinyls, decals, physics/perf tuning)
};
static_assert(sizeof(FECustomizationRecord) == 0x198, "FECustomizationRecord must be 0x198 bytes");

struct FECareerRecord {
    uint8_t raw[0x38];        // Exact 56-byte native career vehicle record (heat, bounty, impound strikes, etc.)
};
static_assert(sizeof(FECareerRecord) == 0x38, "FECareerRecord must be 0x38 bytes");

struct FEPlayerCarDBBlob {
    uint8_t raw[0x8CC8];

    FECarRecord* CarRecordAt(int index) {
        return (index >= 0 && index < 200) ? reinterpret_cast<FECarRecord*>(raw + index * sizeof(FECarRecord)) : nullptr;
    }
    const FECarRecord* CarRecordAt(int index) const {
        return (index >= 0 && index < 200) ? reinterpret_cast<const FECarRecord*>(raw + index * sizeof(FECarRecord)) : nullptr;
    }
    FECustomizationRecord* CustomizationAt(int index) {
        return (index >= 0 && index < 75) ? reinterpret_cast<FECustomizationRecord*>(raw + 200 * sizeof(FECarRecord) + index * sizeof(FECustomizationRecord)) : nullptr;
    }
    const FECustomizationRecord* CustomizationAt(int index) const {
        return (index >= 0 && index < 75) ? reinterpret_cast<const FECustomizationRecord*>(raw + 200 * sizeof(FECarRecord) + index * sizeof(FECustomizationRecord)) : nullptr;
    }
    FECareerRecord* CareerRecordAt(int index) {
        return (index >= 0 && index < 25)
            ? reinterpret_cast<FECareerRecord*>(raw + 200 * sizeof(FECarRecord) + 75 * sizeof(FECustomizationRecord) + index * sizeof(FECareerRecord))
            : nullptr;
    }
    const FECareerRecord* CareerRecordAt(int index) const {
        return (index >= 0 && index < 25)
            ? reinterpret_cast<const FECareerRecord*>(raw + 200 * sizeof(FECarRecord) + 75 * sizeof(FECustomizationRecord) + index * sizeof(FECareerRecord))
            : nullptr;
    }
};
static_assert(200 * sizeof(FECarRecord) + 75 * sizeof(FECustomizationRecord) == 0x8728, "Unexpected CareerRecords offset");
static_assert(sizeof(FEPlayerCarDBBlob) == 0x8CC8, "FEPlayerCarDBBlob must be 0x8CC8 bytes");
#pragma pack(pop)

// Safe typed memory access helper for verified addresses
template <typename T>
inline T& MemAt(uintptr_t address) {
    return *reinterpret_cast<T*>(address);
}

template <typename T>
inline T& MemField(void* base, int offsetBytes) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(base) + offsetBytes);
}

} // namespace Coop::Game
