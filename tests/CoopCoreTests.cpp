#include "core/ConfigurationManager.h"
#include "core/CrashDiagnostics.h"
#include "core/HookManager.h"
#include "core/Logger.h"
#include "core/VersionGuard.h"
#include "game/GameAddresses.h"
#include "game/GameTypes.h"
#include "garage/GarageManager.h"
#include "garage/SplitCarSelect.h"
#include "garage/SplitCustomizeShop.h"
#include "gameplay/PursuitCoordinator.h"
#include "gameplay/RaceCoordinator.h"
#include "input/InputRouter.h"
#include "player/PlayerContext.h"
#include "render/CameraManager.h"
#include "render/SplitScreenRenderer.h"
#include "save/SaveManager.h"
#include "world/CareerManager.h"
#include "world/VehicleManager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

int g_passed  = 0;
int g_failed  = 0;
int g_skipped = 0;

void Check(bool cond, const char* expr, const char* file, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::printf("[FAIL] %s:%d: %s\n", file, line, expr);
    }
}

#define TEST_CHECK(expr) Check((expr), #expr, __FILE__, __LINE__)

const uint8_t* VaInExe(const std::vector<uint8_t>& exe, uintptr_t va, size_t len = 5) {
    if (exe.size() < sizeof(IMAGE_DOS_HEADER)) return nullptr;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(exe.data());
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 ||
        static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS32) > exe.size()) return nullptr;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(exe.data() + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386) return nullptr;
    uint32_t rva = static_cast<uint32_t>(va - nt->OptionalHeader.ImageBase);
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        uint32_t sRva = sec[i].VirtualAddress;
        uint32_t sRaw = sec[i].PointerToRawData;
        uint32_t sSz  = sec[i].SizeOfRawData;
        if (rva >= sRva && rva + len <= sRva + sSz && sRaw + (rva - sRva) + len <= exe.size()) {
            return exe.data() + sRaw + (rva - sRva);
        }
    }
    return nullptr;
}

void TestVersionGuardAndBinaryAddresses(const char* gameExePath) {
    std::printf("[TEST] VersionGuard & Complete speed.exe v1.3 Binary Hook Audit (Stages 1..7)...\n");
    if (!gameExePath || !gameExePath[0]) {
        ++g_skipped;
        std::printf("[SKIP] No speed.exe path supplied. Pass it as argv[1] or set NFSMW_GAME_EXE.\n");
        return;
    }

    FILE* f = nullptr;
    int openResult = fopen_s(&f, gameExePath, "rb");
    if (openResult != 0 || !f) {
        ++g_failed;
        std::printf("[FAIL] Could not open supplied game executable: %s\n", gameExePath);
        return;
    }
    std::printf("[INFO] Auditing game executable: %s\n", gameExePath);

    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    TEST_CHECK(sz == 6029312);

    std::vector<uint8_t> exe(static_cast<size_t>(sz));
    size_t rd = std::fread(exe.data(), 1, exe.size(), f);
    std::fclose(f);
    TEST_CHECK(rd == exe.size());

    auto vr = Coop::Core::VersionGuard::VerifyFileBytes(exe.data(), exe.size());
    TEST_CHECK(vr.supported);
    TEST_CHECK(vr.imageBase == 0x00400000);
    TEST_CHECK(vr.entryPointVA == 0x007C4040);
    TEST_CHECK(vr.largeAddressAware == false);

    std::vector<uint8_t> fake(8192, 0xCC);
    auto bad = Coop::Core::VersionGuard::VerifyFileBytes(fake.data(), fake.size());
    TEST_CHECK(!bad.supported);
    if (!vr.supported) return;

    struct ExpectedCall {
        const char* name;
        uintptr_t   site;
        uintptr_t   target;
    };
    const ExpectedCall calls[] = {
        // Boot, Input, FrameMalloc & Rendering
        { "IOModuleInit",        Coop::Addr::kCallIOModuleInit,       Coop::Addr::kFnIOModuleInit       },
        { "FEInitInput",         Coop::Addr::kCallFEInitInput,        Coop::Addr::kFnFEInitInput        },
        { "SwapFrameMalloc",     Coop::Addr::kCallSwapFrameMalloc,    Coop::Addr::kFnSwapFrameMalloc    },
        { "GetCtrlAttribs",      Coop::Addr::kCallGetCtrlAttribs,     Coop::Addr::kFnGetCtrlAttribs     },
        { "SimInit",             Coop::Addr::kCallSimInit,            Coop::Addr::kFnSimInit            },
        { "CreatePlayers",       Coop::Addr::kCallCreatePlayers,      Coop::Addr::kFnCreatePlayers      },
        { "CreateCars",          Coop::Addr::kCallCreateCars,         Coop::Addr::kFnCreateCars         },
        { "CreateCarsP2Hash",    0x006F4A91,                          0x00454640                        },
        { "CreateCarsP2Spawn",   0x006F4CC4,                          0x0041CB10                        },
        { "UpdateCamMovers",     Coop::Addr::kCallUpdateCamMovers,    Coop::Addr::kFnUpdateCamMovers    },
        { "CreateMPProfile",     Coop::Addr::kCallCreateMPProfile,    Coop::Addr::kFnCreateMPProfile    },
        { "DisplayFrameInner",   Coop::Addr::kCallDisplayFrameInner,  Coop::Addr::kFnDisplayFrameInner  },
        { "FEManagerRender",     Coop::Addr::kCallFEManagerRender,    Coop::Addr::kFnFEManagerRender    },
        { "PolyRender3",         Coop::Addr::kCallPolyRender3,        0x006D1260                        },
        { "PolyRender4",         Coop::Addr::kCallPolyRender4,        0x006D1930                        },
        { "UncompressMaps",      Coop::Addr::kCallUncompressMaps,     0x005672F0                        },
        { "GatherVisIcons",      Coop::Addr::kCallGatherVisIcons,     0x005E4940                        },
        { "QRMenuAddOption2",    Coop::Addr::kCallQRMenuAddOption2,   Coop::Addr::kFnIconScrollerAddOpt },
        { "PausePush",           Coop::Addr::kCallPausePush,          0x005257F0                        },

        // Career-Aware Sim::GetUserMode Sites
        { "UserModeGManager",    Coop::Addr::kCallUserModeGManager,   Coop::Addr::kFnSimGetUserMode     },
        { "UserModeIsSplit",     Coop::Addr::kCallUserModeIsSplit,    Coop::Addr::kFnSimGetUserMode     },
        { "UserModeCalcRank",    Coop::Addr::kCallUserModeCalcRank,   Coop::Addr::kFnSimGetUserMode     },
        { "UserModePostRace",    Coop::Addr::kCallUserModePostRace,   Coop::Addr::kFnSimGetUserMode     },
        { "UserModeHandoff",     Coop::Addr::kCallUserModeHandoff,    Coop::Addr::kFnSimGetUserMode     },
        { "UserModeInitRacers",  Coop::Addr::kCallUserModeInitRacers, Coop::Addr::kFnSimGetUserMode     },
        { "UserModePostClean",   Coop::Addr::kCallUserModePostClean,  Coop::Addr::kFnSimGetUserMode     },
        { "UserModeFE1",         0x0054277D,                          Coop::Addr::kFnSimGetUserMode     },
        { "UserModeFE2",         0x0054FE03,                          Coop::Addr::kFnSimGetUserMode     },

        // Stage 5 Co-op Racing & Blacklist Boss Sites
        { "GetNumOpponents",     0x0061DCB7,                          0x005FACD0                        },
        { "GetOpponentChar",     0x0061DCC8,                          0x005FD2D0                        },
        { "RaceStartSplitWarp",  0x00611613,                          0x0060D820                        },
        { "InitRacersFinish",    0x0061E27C,                          0x00602990                        },
        { "CareerWinCash",       0x00611BA5,                          0x005FB920                        },
        { "KnockOutRacer",       0x0061146A,                          0x00600210                        },

        // Stage 6 Co-op Police Pursuit Sites
        { "SpawnBehindTarget",   0x00426989,                          0x00426850                        },
        { "SpawnAheadReinforce", 0x0042EB18,                          0x0041EED0                        },
        { "SpawnAheadPursuit",   0x00431438,                          0x0041EED0                        },
        { "SpawnAheadRhinos",    0x0041F34F,                          0x0041EED0                        },
        { "UpdateSupportCops",   0x0043EB7F,                          0x0043E770                        },
        { "UpdateCopPriorities", 0x0042E721,                          0x00426D50                        },
        { "UpdateRoadBlocks",    0x0043EF4A,                          0x00439EE0                        },
    };

    for (const auto& c : calls) {
        const uint8_t* p = VaInExe(exe, c.site, 5);
        TEST_CHECK(p != nullptr);
        if (!p) continue;
        TEST_CHECK(p[0] == 0xE8);
        int32_t rel = 0;
        std::memcpy(&rel, p + 1, 4);
        uintptr_t actualTarget = static_cast<uintptr_t>(c.site + 5 + rel);
        if (actualTarget != c.target) {
            std::printf("[DETAIL] Call '%s' @ 0x%08X -> 0x%08X (expected 0x%08X)\n",
                        c.name, static_cast<unsigned>(c.site), static_cast<unsigned>(actualTarget), static_cast<unsigned>(c.target));
        }
        TEST_CHECK(actualTarget == c.target);
    }

    struct ExpectedVtbl {
        const char* name;
        uintptr_t   slot;
        uint32_t    fn;
    };
    const ExpectedVtbl vtbls[] = {
        { "GIRenderObject",   Coop::Addr::kVtblGIRenderObject,   0x00516630 },
        { "MinimapDtor",      Coop::Addr::kVtblMinimapDtor,      0x005A6520 },
        { "MinimapUpdate",    Coop::Addr::kVtblMinimapUpdate,    0x0059DB50 },
        { "RaceInfoUpdate",   Coop::Addr::kVtblRaceInfoUpdate,   0x0057A900 },
        { "PressStartNotify", Coop::Addr::kVtblPressStartNotify, 0x007A3F20 },
    };
    for (const auto& v : vtbls) {
        const uint8_t* p = VaInExe(exe, v.slot, 4);
        TEST_CHECK(p != nullptr);
        if (!p) continue;
        uint32_t val = 0;
        std::memcpy(&val, p, 4);
        TEST_CHECK(val == v.fn);
    }

    // Verify all inline byte-patch sites against speed.exe v1.3
    const uint8_t* pViewMode = VaInExe(exe, Coop::Addr::kJneViewModeSwitch, 2);
    TEST_CHECK(pViewMode && pViewMode[0] == 0x75 && pViewMode[1] == 0x7D);

    const uint8_t* pHeadlights = VaInExe(exe, Coop::Addr::kRenderTexHeadlights, 5);
    TEST_CHECK(pHeadlights && pHeadlights[0] == 0xA1);

    const uint8_t* pLookBack = VaInExe(exe, Coop::Addr::kPatchHudLookBack, 9);
    const uint8_t expLookBack[9] = { 0x66, 0x85, 0xC0, 0x0F, 0x87, 0xD4, 0x02, 0x00, 0x00 };
    TEST_CHECK(pLookBack && std::memcmp(pLookBack, expLookBack, 9) == 0);

    const uint8_t* pWorldModel = VaInExe(exe, 0x0075390B, 4);
    const uint8_t expWorldModel[4] = { 0x84, 0xDB, 0x74, 0x0B };
    TEST_CHECK(pWorldModel && std::memcmp(pWorldModel, expWorldModel, 4) == 0);

    const uint8_t* pWinnerSlot = VaInExe(exe, 0x00611B21, 7);
    const uint8_t expWinnerSlot[7] = { 0x8B, 0x10, 0x8B, 0xC8, 0xFF, 0x52, 0x1C };
    TEST_CHECK(pWinnerSlot && std::memcmp(pWinnerSlot, expWinnerSlot, 7) == 0);

    const uint8_t* pSpeechGuard = VaInExe(exe, 0x00709DEA, 12);
    const uint8_t expSpeech[12] = { 0x8B, 0x0D, 0x30, 0x22, 0x99, 0x00, 0x8B, 0x91, 0x88, 0x00, 0x00, 0x00 };
    TEST_CHECK(pSpeechGuard && std::memcmp(pSpeechGuard, expSpeech, 12) == 0);

    const uint8_t* pCopSnd = VaInExe(exe, Coop::Addr::kPatchCopCarSoundJe, 2);
    TEST_CHECK(pCopSnd && pCopSnd[0] == 0x74 && pCopSnd[1] == 0x08);

    const uint8_t* pSoundAI = VaInExe(exe, Coop::Addr::kPatchSoundAIJe, 2);
    TEST_CHECK(pSoundAI && pSoundAI[0] == 0x74 && pSoundAI[1] == 0x4C);

    const uint8_t* pSkin1a = VaInExe(exe, 0x00747F20, 3);
    const uint8_t* pSkin1b = VaInExe(exe, 0x00747F2B, 3);
    const uint8_t* pSkin2a = VaInExe(exe, 0x0075D2B4, 3);
    const uint8_t* pSkin2b = VaInExe(exe, 0x0075D2BB, 5);
    const uint8_t expSkin1a[3] = { 0x83, 0xFF, 0x04 };
    const uint8_t expSkin1b[3] = { 0x83, 0xFF, 0x05 };
    const uint8_t expSkin2a[3] = { 0x83, 0xFA, 0x04 };

    // Car_Select CareerRecord null-guard patch sites (UIQRCarSelect + UIHeatWidget)
    const uint8_t* pCsGuard1 = VaInExe(exe, 0x007C1B65, 7);
    const uint8_t* pCsGuard2 = VaInExe(exe, 0x007C1E0B, 7);
    const uint8_t* pCsGuard3 = VaInExe(exe, 0x007A3517, 8);
    const uint8_t expCsGuard1[7] = { 0x8A, 0x48, 0x04, 0x84, 0xC9, 0x75, 0x0B };
    const uint8_t expCsGuard2[7] = { 0x8A, 0x48, 0x04, 0x84, 0xC9, 0x74, 0x7B };
    const uint8_t expCsGuard3[8] = { 0x8B, 0x4E, 0x04, 0x8A, 0x41, 0x04, 0x84, 0xC0 };
    TEST_CHECK(pCsGuard1 && std::memcmp(pCsGuard1, expCsGuard1, 7) == 0);
    TEST_CHECK(pCsGuard2 && std::memcmp(pCsGuard2, expCsGuard2, 7) == 0);
    TEST_CHECK(pCsGuard3 && std::memcmp(pCsGuard3, expCsGuard3, 8) == 0);

    // UserProfile::SaveToBuffer @ 0x0058FD10 must match __thiscall (mov ebp,ecx ... ret 8)
    const uint8_t* pSaveBufEntry = VaInExe(exe, 0x0058FD10, 8);
    const uint8_t* pSaveBufRet   = VaInExe(exe, 0x0058FE6C, 3);
    const uint8_t expSaveBufEntry[8] = { 0x8B, 0x54, 0x24, 0x04, 0x53, 0x55, 0x8B, 0xE9 };
    const uint8_t expSaveBufRet[3]   = { 0xC2, 0x08, 0x00 };
    TEST_CHECK(pSaveBufEntry && std::memcmp(pSaveBufEntry, expSaveBufEntry, 8) == 0);
    TEST_CHECK(pSaveBufRet && std::memcmp(pSaveBufRet, expSaveBufRet, 3) == 0);
    const uint8_t expSkin2b[5] = { 0xBA, 0x05, 0x00, 0x00, 0x00 };
    TEST_CHECK(pSkin1a && std::memcmp(pSkin1a, expSkin1a, 3) == 0);
    TEST_CHECK(pSkin1b && std::memcmp(pSkin1b, expSkin1b, 3) == 0);
    TEST_CHECK(pSkin2a && std::memcmp(pSkin2a, expSkin2a, 3) == 0);
    TEST_CHECK(pSkin2b && std::memcmp(pSkin2b, expSkin2b, 5) == 0);

    // Verify v1.3.0 Career Region Loading, InGameSplitScreen.bun, GRaceStatus, FEObject & Native Controls UI sites
    const uint8_t expMode4[7] = { 0xF6, 0x80, 0x2C, 0x01, 0x00, 0x00, 0x04 };
    const uintptr_t mode4Sites[] = { 0x00666BEE, 0x00659575, 0x004D16A7, 0x0064B050, 0x005592C2, 0x0055945C };
    for (uintptr_t ms : mode4Sites) {
        const uint8_t* pm = VaInExe(exe, ms, 7);
        TEST_CHECK(pm && std::memcmp(pm, expMode4, 7) == 0);
    }

    const uint8_t expEcxMode4[7] = { 0xF6, 0x81, 0x2C, 0x01, 0x00, 0x00, 0x04 };
    const uint8_t* pEcxMode4 = VaInExe(exe, 0x00469120, 7);
    TEST_CHECK(pEcxMode4 && std::memcmp(pEcxMode4, expEcxMode4, 7) == 0);

    const uint8_t expEdiMode4[7] = { 0xF6, 0x87, 0x2C, 0x01, 0x00, 0x00, 0x04 };
    const uint8_t* pEdiMode4 = VaInExe(exe, 0x00590069, 7);
    TEST_CHECK(pEdiMode4 && std::memcmp(pEdiMode4, expEdiMode4, 7) == 0);

    const uint8_t expRegSplit[11] = { 0xA1, 0x90, 0xCF, 0x91, 0x00, 0x84, 0x98, 0x2C, 0x01, 0x00, 0x00 };
    const uint8_t* pRegSplit = VaInExe(exe, 0x00666EA3, 11);
    TEST_CHECK(pRegSplit && std::memcmp(pRegSplit, expRegSplit, 11) == 0);

    const uint8_t expRacerCount[7] = { 0x8B, 0x81, 0x58, 0x19, 0x00, 0x00, 0xC3 };
    const uint8_t* pRacerCount = VaInExe(exe, 0x005DBEF0, 7);
    TEST_CHECK(pRacerCount && std::memcmp(pRacerCount, expRacerCount, 7) == 0);

    const uint8_t expRacerInfo[10] = { 0x8B, 0x44, 0x24, 0x04, 0x69, 0xC0, 0x94, 0x01, 0x00, 0x00 };
    const uint8_t* pRacerInfo = VaInExe(exe, 0x005DBED0, 10);
    TEST_CHECK(pRacerInfo && std::memcmp(pRacerInfo, expRacerInfo, 10) == 0);

    const uint8_t* pTach = VaInExe(exe, 0x0059EB03, 6);
    const uint8_t expTach[6] = { 0x8B, 0x48, 0x2C, 0x8B, 0x51, 0x38 };
    TEST_CHECK(pTach && std::memcmp(pTach, expTach, 6) == 0);

    const uintptr_t nativeDetourFns[] = {
        0x00666DE0, 0x006595E0, 0x005B7EE0, 0x005B7DE0, 0x006CF400,
        0x00628C50, 0x0052AF20, 0x00628C60, 0x00628230, 0x00628C00,
        0x00628CA0, 0x00628560, 0x006284D0, 0x0051D4B0, 0x0051D590, 0x00545F70
    };
    for (uintptr_t fn : nativeDetourFns) {
        const uint8_t* pf = VaInExe(exe, fn, 7);
        TEST_CHECK(pf != nullptr && pf[0] != 0xCC);
    }

    // Verify Split-Screen Car Select (UIQRCarSelect) vtable & CareerRecord null-guard sites
    const ExpectedVtbl carSelectVtbls[] = {
        { "UIQRCarSelectDtor",   0x008B7E38, 0x007BF460 },
        { "UIQRCarSelectNotify", 0x008B7E40, 0x007C1770 },
    };
    for (const auto& v : carSelectVtbls) {
        const uint8_t* p = VaInExe(exe, v.slot, 4);
        TEST_CHECK(p != nullptr);
        if (!p) continue;
        uint32_t val = 0;
        std::memcpy(&val, p, 4);
        TEST_CHECK(val == v.fn);
    }

    const uint8_t* pCSGuard1 = VaInExe(exe, 0x007C1B65, 7);
    const uint8_t expCSGuard1[7] = { 0x8A, 0x48, 0x04, 0x84, 0xC9, 0x75, 0x0B };
    TEST_CHECK(pCSGuard1 && std::memcmp(pCSGuard1, expCSGuard1, 7) == 0);

    const uint8_t* pCSGuard2 = VaInExe(exe, 0x007C1E0B, 7);
    const uint8_t expCSGuard2[7] = { 0x8A, 0x48, 0x04, 0x84, 0xC9, 0x74, 0x7B };
    TEST_CHECK(pCSGuard2 && std::memcmp(pCSGuard2, expCSGuard2, 7) == 0);

    // Verify 0x0073B010 CompositeCarSkin32Bit prologue, 0x0073B061 swatch cache flag, and 0x0073B324 write instruction
    const uint8_t* pCompEntry = VaInExe(exe, Coop::Addr::kFnCompositeCarSkin32, 7);
    const uint8_t expCompEntry[7] = { 0x83, 0xEC, 0x44, 0x8B, 0x44, 0x24, 0x48 };
    TEST_CHECK(pCompEntry && std::memcmp(pCompEntry, expCompEntry, 7) == 0);

    const uint8_t* pSwatchFlag = VaInExe(exe, 0x0073B061, 5);
    const uint8_t expSwatchFlag[5] = { 0xA1, 0x18, 0x0A, 0x9B, 0x00 };
    TEST_CHECK(pSwatchFlag && std::memcmp(pSwatchFlag, expSwatchFlag, 5) == 0);

    const uint8_t* pSwatchWrite = VaInExe(exe, 0x0073B324, 4);
    const uint8_t expSwatchWrite[4] = { 0x89, 0x5C, 0x95, 0x00 };
    TEST_CHECK(pSwatchWrite && std::memcmp(pSwatchWrite, expSwatchWrite, 4) == 0);

    // Verify Free Roam IEngageable vtable slots & CustomizeSession Init/Shutdown signatures
    const ExpectedVtbl engageableVtbls[] = {
        { "IEngageableCanEngage", Coop::Addr::kVtblEngageableCanEngage, 0x00569030 },
        { "IEngageableSetLoc",    Coop::Addr::kVtblEngageableSetLoc,    0x0057BDE0 },
        { "IEngageableSetEvent",  Coop::Addr::kVtblEngageableSetEvent,  0x0057BD10 },
        { "IEngageableClear",     Coop::Addr::kVtblEngageableClear,     0x0057BEA0 },
        { "IEngageableCommitLoc", Coop::Addr::kVtblEngageableCommitLoc, 0x0058C640 },
    };
    for (const auto& v : engageableVtbls) {
        const uint8_t* p = VaInExe(exe, v.slot, 4);
        TEST_CHECK(p != nullptr);
        if (!p) continue;
        uint32_t val = 0;
        std::memcpy(&val, p, 4);
        TEST_CHECK(val == v.fn);
    }

    const uint8_t* pCallHudCtor = VaInExe(exe, Coop::Addr::kCallFEngHudCtor, 5);
    const uint8_t expCallHudCtor[5] = { 0xE8, 0x7F, 0xCB, 0xEB, 0xFF };
    TEST_CHECK(pCallHudCtor && std::memcmp(pCallHudCtor, expCallHudCtor, 5) == 0);

    const uint8_t* pHudSpGate = VaInExe(exe, 0x005A69C0, 4);
    const uint8_t expHudSpGate[4] = { 0x83, 0x7E, 0x20, 0x01 };
    TEST_CHECK(pHudSpGate && std::memcmp(pHudSpGate, expHudSpGate, 4) == 0);

    const uint8_t* pEngMechCtor = VaInExe(exe, Coop::Addr::kFnEngageMechanicCtor, 6);
    const uint8_t expEngMechCtor[6] = { 0x6A, 0xFF, 0x68, 0x33, 0x34, 0x87 };
    TEST_CHECK(pEngMechCtor && std::memcmp(pEngMechCtor, expEngMechCtor, 6) == 0);

    const uint8_t* pGameAlloc = VaInExe(exe, Coop::Addr::kFnGameAlloc, 6);
    const uint8_t expGameAlloc[6] = { 0xE9, 0xFB, 0x3B, 0x17, 0x00, 0xCC };
    TEST_CHECK(pGameAlloc && std::memcmp(pGameAlloc, expGameAlloc, 6) == 0);

    const uint8_t* pPlayerIsLocal = VaInExe(exe, Coop::Addr::kFnScriptPlayerIsLocal, 6);
    const uint8_t expPlayerIsLocal[6] = { 0xA1, 0x84, 0xD8, 0x92, 0x00, 0x56 };
    TEST_CHECK(pPlayerIsLocal && std::memcmp(pPlayerIsLocal, expPlayerIsLocal, 6) == 0);

    const uint8_t* pCustInit = VaInExe(exe, Coop::Addr::kFnCustomizeInit, 7);
    const uint8_t expCustInit[7] = { 0x64, 0xA1, 0x00, 0x00, 0x00, 0x00, 0x6A };
    TEST_CHECK(pCustInit && std::memcmp(pCustInit, expCustInit, 7) == 0);

    const uint8_t* pCustShut = VaInExe(exe, Coop::Addr::kFnCustomizeShutdown, 8);
    const uint8_t expCustShut[8] = { 0xA1, 0x90, 0xCF, 0x91, 0x00, 0x53, 0x56, 0x57 };
    TEST_CHECK(pCustShut && std::memcmp(pCustShut, expCustShut, 8) == 0);

    // Verify P2 pursuit evade crash-fix sites & CarPartDatabase / CustomizeMain vtable addresses
    const uint8_t expCoolDown[8] = { 0x8B, 0x44, 0x24, 0x04, 0x85, 0xC0, 0x53, 0x56 };
    const uintptr_t coolSites[3] = {
        Coop::Addr::kFnCoolDownAllCars1,
        Coop::Addr::kFnCoolDownAllCars2,
        Coop::Addr::kFnCoolDownAllCars3,
    };
    for (uintptr_t cs : coolSites) {
        const uint8_t* p = VaInExe(exe, cs, 8);
        TEST_CHECK(p && std::memcmp(p, expCoolDown, 8) == 0);
    }

    const uint8_t* pRecPur = VaInExe(exe, Coop::Addr::kFnRecordPursuitResult, 8);
    const uint8_t expRecPur[8] = { 0xA1, 0x00, 0xE0, 0x91, 0x00, 0x83, 0xEC, 0x2C };
    TEST_CHECK(pRecPur && std::memcmp(pRecPur, expRecPur, 8) == 0);

    const uint8_t* pDbFirst = VaInExe(exe, Coop::Addr::kFnCarPartDbFirst, 8);
    const uint8_t expDbFirst[8] = { 0x8B, 0x44, 0x24, 0x10, 0x8B, 0x54, 0x24, 0x0C };
    TEST_CHECK(pDbFirst && std::memcmp(pDbFirst, expDbFirst, 8) == 0);

    const uint8_t* pDbNext = VaInExe(exe, Coop::Addr::kFnCarPartDbNext, 8);
    const uint8_t expDbNext[8] = { 0x8B, 0x44, 0x24, 0x14, 0x8B, 0x54, 0x24, 0x04 };
    TEST_CHECK(pDbNext && std::memcmp(pDbNext, expDbNext, 8) == 0);

    const uint8_t* pDbIdx = VaInExe(exe, Coop::Addr::kFnCarPartDbGetIndex, 8);
    const uint8_t expDbIdx[8] = { 0x53, 0x55, 0x56, 0x57, 0x8B, 0x39, 0x33, 0xDB };
    TEST_CHECK(pDbIdx && std::memcmp(pDbIdx, expDbIdx, 8) == 0);

    const uint8_t* pAttrU = VaInExe(exe, Coop::Addr::kFnDBCarPartGetAttrU, 8);
    const uint8_t expAttrU[8] = { 0x8B, 0x44, 0x24, 0x04, 0x6A, 0x00, 0x50, 0xE8 };
    TEST_CHECK(pAttrU && std::memcmp(pAttrU, expAttrU, 8) == 0);

    const uint8_t* pCarType = VaInExe(exe, Coop::Addr::kFnFECarRecGetType, 8);
    const uint8_t expCarType[8] = { 0x6A, 0xFF, 0x68, 0x88, 0x20, 0x87, 0x00, 0x64 };
    TEST_CHECK(pCarType && std::memcmp(pCarType, expCarType, 8) == 0);

    const ExpectedVtbl custMainVtbls[] = {
        { "CustomizeMainDtor",   Coop::Addr::kVtblCustomizeMainDtor,   0x007C3A10 },
        { "CustomizeMainNotify", Coop::Addr::kVtblCustomizeMainNotify, 0x007BFD30 },
    };
    for (const auto& v : custMainVtbls) {
        const uint8_t* p = VaInExe(exe, v.slot, 4);
        TEST_CHECK(p != nullptr);
        if (!p) continue;
        uint32_t val = 0;
        std::memcpy(&val, p, 4);
        TEST_CHECK(val == v.fn);
    }

    // Verify Blacklist Boss progression & Co-op Team Victory sites
    const uint8_t* pShowPostRace = VaInExe(exe, Coop::Addr::kFnShowPostRace, 6);
    const uint8_t expShowPostRace[6] = { 0x64, 0xA1, 0x00, 0x00, 0x00, 0x00 };
    TEST_CHECK(pShowPostRace && std::memcmp(pShowPostRace, expShowPostRace, 6) == 0);

    const uint8_t* pCalcRank = VaInExe(exe, Coop::Addr::kFnCalculateRanking, 5);
    const uint8_t expCalcRank[5] = { 0xE8, 0x3B, 0x35, 0x0E, 0x00 };
    TEST_CHECK(pCalcRank && std::memcmp(pCalcRank, expCalcRank, 5) == 0);

    const uint8_t* pResetBoss = VaInExe(exe, Coop::Addr::kFnGRaceStatusResetBossProg, 10);
    const uint8_t expResetBoss[10] = { 0x57, 0x8B, 0xF9, 0x83, 0xBF, 0x64, 0x19, 0x00, 0x00, 0x02 };
    TEST_CHECK(pResetBoss && std::memcmp(pResetBoss, expResetBoss, 10) == 0);

    const uint8_t* pPostRaceResNotify = VaInExe(exe, Coop::Addr::kVtblPostRaceResultsNotify, 4);
    uint32_t postRaceResFn = 0;
    if (pPostRaceResNotify) std::memcpy(&postRaceResFn, pPostRaceResNotify, 4);
    TEST_CHECK(pPostRaceResNotify && postRaceResFn == 0x005A7120u);
}

int __cdecl DummyTarget(int x) { return x + 10; }
int __cdecl DummyOtherMod(int x) { return x + 20; }
int __cdecl DummyOurHook(int x) { return x + 30; }

using IntFn = int(__cdecl*)(int);
IntFn g_origDetourTarget = nullptr;
__declspec(noinline) int __cdecl RealFunctionToDetour(int a) {
    volatile int y = a * 3;
    return y + 7;
}
int __cdecl DetouredFunction(int a) {
    return g_origDetourTarget(a) + 1000;
}

void TestHookManagerChainingAndRollback() {
    std::printf("[TEST] HookManager Call Chaining, Duplicate Guard, MinHook Detour & Rollback...\n");
    TEST_CHECK(Coop::Core::HookManager::Initialize());

    auto* code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    TEST_CHECK(code != nullptr);
    uintptr_t callSite = reinterpret_cast<uintptr_t>(code);
    code[0] = 0xE8;
    int32_t rel0 = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&DummyTarget) - (callSite + 5));
    std::memcpy(code + 1, &rel0, 4);
    code[5] = 0xC3;

    int32_t relOther = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&DummyOtherMod) - (callSite + 5));
    std::memcpy(code + 1, &relOther, 4);

    uintptr_t prev = Coop::Core::HookManager::HookCall(
        "TestChainCall", callSite, reinterpret_cast<void*>(&DummyOurHook), reinterpret_cast<uintptr_t>(&DummyTarget));
    TEST_CHECK(prev == reinterpret_cast<uintptr_t>(&DummyOtherMod));

    uintptr_t dup = Coop::Core::HookManager::HookCall(
        "TestChainCallDup", callSite, reinterpret_cast<void*>(&DummyOurHook), reinterpret_cast<uintptr_t>(&DummyTarget));
    TEST_CHECK(dup == prev);

    TEST_CHECK(RealFunctionToDetour(5) == 22);
    bool detOk = Coop::Core::HookManager::CreateDetour(
        "TestMinHookDetour",
        reinterpret_cast<uintptr_t>(&RealFunctionToDetour),
        reinterpret_cast<void*>(&DetouredFunction),
        reinterpret_cast<void**>(&g_origDetourTarget));
    TEST_CHECK(detOk);
    TEST_CHECK(RealFunctionToDetour(5) == 1022);

    Coop::Core::HookManager::Shutdown();
    TEST_CHECK(RealFunctionToDetour(5) == 22);

    int32_t restoredRel = 0;
    std::memcpy(&restoredRel, code + 1, 4);
    TEST_CHECK(restoredRel == relOther);

    VirtualFree(code, 0, MEM_RELEASE);
}

void TestConfigurationAndDiagnostics() {
    std::printf("[TEST] ConfigurationManager (SharedTeamBust,Minimaps,Boss) & CrashDiagnostics...\n");
    const char* tmpIni = "build\\test_coop_config.ini";
    DeleteFileA(tmpIni);
    TEST_CHECK(Coop::Core::ConfigurationManager::SaveDefaultIfMissing(tmpIni));
    TEST_CHECK(Coop::Core::ConfigurationManager::LoadFromFile(tmpIni));
    const auto& cfg = Coop::Core::ConfigurationManager::Get();
    TEST_CHECK(cfg.enabled == true);
    TEST_CHECK(cfg.borderlessWindowed == true);
    TEST_CHECK(cfg.screenshotKey == 123);
    TEST_CHECK(cfg.separateMinimaps == true);
    TEST_CHECK(cfg.player2CopyP1IfUnowned == true);
    TEST_CHECK(cfg.sharedTeamBust == true);
    TEST_CHECK(cfg.carMemoryPoolKB == 82768);
    TEST_CHECK(cfg.player1Device == 0);
    TEST_CHECK(cfg.player2Device == 1);
    DeleteFileA(tmpIni);

    auto vm = Coop::Core::CrashDiagnostics::QueryVirtualMemory();
    TEST_CHECK(vm.totalMB >= 2000);
    TEST_CHECK(vm.availMB > 100);
    TEST_CHECK(vm.largestFreeMB > 50);
}

void TestSaveManagerVersionedPersistence() {
    std::printf("[TEST] SaveManager Versioned Storage, Player Isolation, Backup Rotation & Recovery...\n");
    const char* savePath   = "build\\test_coop_career.sav";
    const char* backupPath = "build\\test_coop_career.sav.bak";
    const char* tempPath   = "build\\test_coop_career.sav.tmp";
    DeleteFileA(savePath);
    DeleteFileA(backupPath);
    DeleteFileA(tempPath);

    Coop::Player::PlayerContext::InitializeDefaults();
    auto& p1 = Coop::Player::PlayerContext::Get(0);
    auto& p2 = Coop::Player::PlayerContext::Get(1);

    p1.SetAlias("COOP_PLAYER_ONE");
    p2.SetAlias("COOP_PLAYER_TWO");
    p1.SetCash(111111);
    p2.SetCash(222222);
    p1.SetCurrentCarHandle(101);
    p2.SetCurrentCarHandle(202);
    p1.SetActiveCarModelHash(0x11223344u);
    p2.SetActiveCarModelHash(0x55667788u);
    p1.CarStable().CarRecordAt(0)->handle     = 101;
    p1.CarStable().CarRecordAt(0)->vehicleKey = 0xAABBCCDDu;
    p2.CarStable().CarRecordAt(0)->handle     = 202;
    p2.CarStable().CarRecordAt(0)->vehicleKey = 0xDDCCBBAAu;
    p1.FallbackCustomization().raw[7] = 0x71;
    p2.FallbackCustomization().raw[7] = 0x72;
    p1.Stats().racesWon     = 3;
    p2.Stats().racesWon     = 8;
    p1.Stats().totalCashWon = 9000;
    p2.Stats().totalCashWon = 18000;

    TEST_CHECK(Coop::Save::SaveManager::SaveToPath(savePath));
    TEST_CHECK(GetFileAttributesA(savePath) != INVALID_FILE_ATTRIBUTES);

    p1.SetAlias("DIRTY_P1");
    p2.SetAlias("DIRTY_P2");
    p1.SetCash(1);
    p2.SetCash(2);
    p1.CarStable().CarRecordAt(0)->vehicleKey = 0;
    p2.CarStable().CarRecordAt(0)->vehicleKey = 0;

    TEST_CHECK(Coop::Save::SaveManager::LoadFromPath(savePath));
    TEST_CHECK(std::strcmp(p1.Alias(), "COOP_PLAYER_ONE") == 0);
    TEST_CHECK(std::strcmp(p2.Alias(), "COOP_PLAYER_TWO") == 0);
    TEST_CHECK(p1.Cash() == 111111 && p2.Cash() == 222222);
    TEST_CHECK(p1.CurrentCarHandle() == 101 && p2.CurrentCarHandle() == 202);
    TEST_CHECK(p1.CarStable().CarRecordAt(0)->vehicleKey == 0xAABBCCDDu);
    TEST_CHECK(p2.CarStable().CarRecordAt(0)->vehicleKey == 0xDDCCBBAAu);

    p1.SetCash(333333);
    p2.SetCash(444444);
    TEST_CHECK(Coop::Save::SaveManager::SaveToPath(savePath));
    TEST_CHECK(GetFileAttributesA(backupPath) != INVALID_FILE_ATTRIBUTES);

    HANDLE corrupt = CreateFileA(savePath, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    TEST_CHECK(corrupt != INVALID_HANDLE_VALUE);
    if (corrupt != INVALID_HANDLE_VALUE) {
        const char badMagic = 'X';
        DWORD written = 0;
        TEST_CHECK(WriteFile(corrupt, &badMagic, 1, &written, nullptr) != FALSE && written == 1);
        FlushFileBuffers(corrupt);
        CloseHandle(corrupt);
    }

    p1.SetCash(7);
    p2.SetCash(9);
    TEST_CHECK(Coop::Save::SaveManager::LoadFromPath(savePath));
    TEST_CHECK(p1.Cash() == 111111 && p2.Cash() == 222222);

    DeleteFileA(savePath);
    DeleteFileA(backupPath);
    DeleteFileA(tempPath);
}

void TestStage2TwoPlayerFoundation() {
    std::printf("[TEST] Stage 2 PlayerContext Isolation (No bStringHash Leak!), InputRouter & CameraManager...\n");

    Coop::Player::PlayerContext::InitializeDefaults();
    auto& p1 = Coop::Player::PlayerContext::Get(0);
    auto& p2 = Coop::Player::PlayerContext::Get(1);

    // Unowned P2 car MUST report modelHash == 0 (never bStringHash("punto")!) so VehicleManager resolves via Attrib::StringHash32
    uint32_t unownedHash = 0xDEADBEEFu;
    Coop::Game::FECustomizationRecord unownedCust{};
    TEST_CHECK(!p2.ResolveActiveVehicleConfig(unownedHash, unownedCust));
    TEST_CHECK(unownedHash == 0u);

    p1.SetCash(125000);
    p2.SetCash(48000);

    auto* r1 = p1.CarStable().CarRecordAt(0);
    r1->handle = 1; r1->vehicleKey = 0x11223344u; r1->filterBits = 0xF0002u; r1->customization = 0;
    p1.CarStable().CustomizationAt(0)->raw[10] = 0xAA;
    p1.SetCurrentCarHandle(1);

    auto* r2 = p2.CarStable().CarRecordAt(0);
    r2->handle = 1; r2->vehicleKey = 0x55667788u; r2->filterBits = 0xF0002u; r2->customization = 0;
    p2.CarStable().CustomizationAt(0)->raw[10] = 0xBB;
    p2.SetCurrentCarHandle(1);

    uint32_t h1 = 0, h2 = 0;
    Coop::Game::FECustomizationRecord c1{}, c2{};
    TEST_CHECK(p1.ResolveActiveVehicleConfig(h1, c1));
    TEST_CHECK(p2.ResolveActiveVehicleConfig(h2, c2));
    TEST_CHECK(h1 == 0x11223344u && h2 == 0x55667788u);
    TEST_CHECK(c1.raw[10] == 0xAA && c2.raw[10] == 0xBB);

    TEST_CHECK(Coop::Input::InputRouter::NormalizeStickAxis(5000, 7849, +1) == 0.0f);
    TEST_CHECK(std::fabs(Coop::Input::InputRouter::NormalizeStickAxis(32767, 7849, +1) - 1.0f) < 1e-4f);
    TEST_CHECK(Coop::Input::InputRouter::NormalizeTrigger(20, 30) == 0.0f);
    TEST_CHECK(std::fabs(Coop::Input::InputRouter::NormalizeTrigger(255, 30) - 1.0f) < 1e-4f);

    char keyName[64] = {};
    Coop::Input::InputRouter::FormatVirtualKeyName(VK_UP, keyName, sizeof(keyName));
    TEST_CHECK(std::strcmp(keyName, "Up Arrow") == 0);
    Coop::Input::InputRouter::FormatVirtualKeyName('W', keyName, sizeof(keyName));
    TEST_CHECK(std::strcmp(keyName, "W") == 0);
    Coop::Input::InputRouter::FormatVirtualKeyName(VK_NUMPAD8, keyName, sizeof(keyName));
    TEST_CHECK(std::strcmp(keyName, "Num 8") == 0);
    Coop::Input::InputRouter::FormatVirtualKeyName(0, keyName, sizeof(keyName));
    TEST_CHECK(std::strcmp(keyName, "---") == 0);
    Coop::Input::InputRouter::FormatPadCodeName(16 /*PI_RT*/, keyName, sizeof(keyName));
    TEST_CHECK(std::strcmp(keyName, "RT") == 0);

    float plat[104] = {};
    plat[0] = plat[5] = plat[10] = plat[15] = 1.0f;
    plat[16 + 0] = 1.0f; plat[16 + 5] = 1.5f; plat[16 + 10] = 1.001f; plat[16 + 11] = 1.0f; plat[16 + 14] = -0.1f;
    std::memcpy(plat + 48, plat + 16, 16 * sizeof(float));

    Coop::Render::CameraManager::ApplyHorizontalSplitToPlatMatrices(plat, 0.25f);
    TEST_CHECK(plat[16 + 5] > 1.5f * 1.6f);
    TEST_CHECK(plat[16 + 0] < 1.0f);
    for (int plane = 0; plane < 6; ++plane) {
        float* pl = plat + 80 + plane * 4;
        float nrm = std::sqrt(pl[0] * pl[0] + pl[1] * pl[1] + pl[2] * pl[2]);
        TEST_CHECK(std::fabs(nrm - 1.0f) < 1e-3f);
    }
}

void TestStage4To6GarageRaceBossAndPursuitLogic() {
    std::printf("[TEST] Stages 4..6 Garage Isolation, Blacklist Boss AI Count, Team Victory & Shared Team Bust...\n");

    // 1. GarageManager: Stock Car Lot catalog survives while P1 Career-owned cars are stripped from P2 template
    Coop::Game::FEPlayerCarDBBlob p1Template{};
    Coop::Game::FEPlayerCarDBBlob p2Out{};
    std::memset(&p1Template, 0xFF, sizeof(p1Template));
    // Slot 0 = Stock Car Lot catalog entry (filterBits = 0x10000)
    p1Template.CarRecordAt(0)->handle     = 10;
    p1Template.CarRecordAt(0)->vehicleKey = 0xCAFEBABEu;
    p1Template.CarRecordAt(0)->filterBits = 0x10000u;
    // Slot 1 = Player 1's Career-owned car (filterBits = 0x20002)
    p1Template.CarRecordAt(1)->handle     = 20;
    p1Template.CarRecordAt(1)->vehicleKey = 0xDEADC0DEu;
    p1Template.CarRecordAt(1)->filterBits = 0x20002u;

    Coop::Garage::GarageManager::BuildCleanPlayer2StableFromTemplate(&p1Template, &p2Out);
    TEST_CHECK(p2Out.CarRecordAt(0)->handle == 10 && p2Out.CarRecordAt(0)->vehicleKey == 0xCAFEBABEu);
    TEST_CHECK(p2Out.CarRecordAt(1)->handle == 0xFFFFFFFFu && p2Out.CarRecordAt(1)->filterBits == 0u);

    // 2. RaceCoordinator: AI & Blacklist Boss opponent counts (engine computes aiToSpawn = 1 - 2 + returnValue)
    // Career Tollbooth (orig=0) -> must return 1 so aiToSpawn = 0 (no unsigned -1 infinite loop!)
    TEST_CHECK(Coop::Gameplay::RaceCoordinator::ComputeInitRacersNumOpponentsReturn(0, true, true, false, 4, false) == 1);
    // Blacklist Boss Race (orig=1, Boss=true) -> must return 2 so aiToSpawn = 1 (Genuine Boss spawns alongside P1 & P2!)
    TEST_CHECK(Coop::Gameplay::RaceCoordinator::ComputeInitRacersNumOpponentsReturn(1, true, true, true, 4, false) == 2);
    // Blacklist Boss Race with optional helper AI -> returns 3 (Boss + 1 helper = 2 AI + 2 humans)
    TEST_CHECK(Coop::Gameplay::RaceCoordinator::ComputeInitRacersNumOpponentsReturn(1, true, true, true, 4, true) == 3);
    // Normal Career 4-car race (orig=3) -> returns 4 (3 AI + 2 humans = 5 total <= 6 skin pool)
    TEST_CHECK(Coop::Gameplay::RaceCoordinator::ComputeInitRacersNumOpponentsReturn(3, true, true, false, 4, false) == 4);
    // Single-player untouched
    TEST_CHECK(Coop::Gameplay::RaceCoordinator::ComputeInitRacersNumOpponentsReturn(1, false, true, true, 4, false) == 1);

    // 3. RaceCoordinator: Cooperative Team Victory
    TEST_CHECK(Coop::Gameplay::RaceCoordinator::EvaluateCoopTeamRaceVictory(1, 3, false) == true);
    TEST_CHECK(Coop::Gameplay::RaceCoordinator::EvaluateCoopTeamRaceVictory(2, 1, false) == true);
    TEST_CHECK(Coop::Gameplay::RaceCoordinator::EvaluateCoopTeamRaceVictory(2, 3, false) == false);
    TEST_CHECK(Coop::Gameplay::RaceCoordinator::EvaluateCoopTeamRaceVictory(1, 2, true) == false);

    // 4. PursuitCoordinator: Shared Team Bust (if ONE player gets busted, BOTH get busted!)
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluateSharedTeamBust(false, false, true) == false);
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluateSharedTeamBust(true,  false, true) == true);
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluateSharedTeamBust(false, true,  true) == true);
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluateSharedTeamBust(true,  true,  true) == true);
    // Optional non-shared bust fallback
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluateSharedTeamBust(true,  false, false) == false);
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluateSharedTeamBust(true,  true,  false) == true);

    // 5. PursuitCoordinator: Fair Dual-Player Police Retargeting
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::ShouldRetargetCopToOtherPlayer(85.0f, 30.0f, 3) == true);
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::ShouldRetargetCopToOtherPlayer(85.0f, 30.0f, 1) == false); // keep at least 1 cop on current player!
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::ShouldRetargetCopToOtherPlayer(200.0f, 120.0f, 4) == false);

    // 6. PursuitCoordinator: Once-per-episode Partner Pursuit Sync (No Ping-Pong Evasion Loop!)
    Coop::Gameplay::CoopPursuitEpisodeState ep{};
    // Must not sync while active player is only in Cooldown or has 0 cops
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluatePartnerPursuitSync(ep, true, false, 2, false, false, 0, 1000u) == -1);
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluatePartnerPursuitSync(ep, true, true,  0, false, false, 0, 1100u) == -1);
    // Fresh active chase on P1 with >=1 cop syncs P2 ONCE
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluatePartnerPursuitSync(ep, true, true,  2, false, false, 0, 1200u) == 1);
    TEST_CHECK(ep.partnerSynced == true);
    // Both actively chased -> returns -1
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluatePartnerPursuitSync(ep, true, true,  2, true,  true,  1, 1500u) == -1);
    // P1 finishes Cooldown and evades while P2 is still pursued/in cooldown -> MUST NOT re-trigger P1!
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluatePartnerPursuitSync(ep, false, false, 0, true,  true,  2, 2000u) == -1);
    TEST_CHECK(ep.playerEvaded[0] == true);
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluatePartnerPursuitSync(ep, false, false, 0, true,  false, 0, 2300u) == -1);
    // P2 also evades: stays latched before 2500ms settle window, resets cleanly after >= 2500ms
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluatePartnerPursuitSync(ep, false, false, 0, false, false, 0, 3000u) == -1);
    TEST_CHECK(ep.episodeActive == true);
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluatePartnerPursuitSync(ep, false, false, 0, false, false, 0, 5000u) == -1);
    TEST_CHECK(ep.episodeActive == true); // only 2000ms elapsed since first clear at 3000ms
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluatePartnerPursuitSync(ep, false, false, 0, false, false, 0, 5600u) == -1);
    TEST_CHECK(ep.episodeActive == false && ep.partnerSynced == false);
    // Brand-new pursuit episode later on P2 syncs P1 cleanly once again
    TEST_CHECK(Coop::Gameplay::PursuitCoordinator::EvaluatePartnerPursuitSync(ep, false, false, 0, true,  true,  1, 6000u) == 0);
}

void TestSplitCarSelectAndPerProfileSaves() {
    std::printf("[TEST] Stage 7 SplitCarSelect State Machine & Per-Profile Co-op Save Paths...\n");

    Coop::Garage::SplitCarSelectState cs{};
    cs.Reset(81u, 88u);
    TEST_CHECK(cs.active && cs.liveSlot == 1);
    TEST_CHECK(cs.warmup == Coop::Garage::SplitCarSelectState::WarmupPhase::WarmupP2);
    TEST_CHECK(!cs.CanCaptureLiveSlot());

    // Initial P2 warmup uses minFrames=12 so Car_Select intro fade completes cleanly
    for (int f = 0; f < 11; ++f) {
        cs.AdvanceSwitchFrame(true, 12, 26);
        TEST_CHECK(cs.slotSwitching && !cs.CanCaptureLiveSlot());
    }
    cs.AdvanceSwitchFrame(true, 12, 26);
    TEST_CHECK(!cs.slotSwitching && cs.CanCaptureLiveSlot());

    // Capture P2 warmup -> automatically advances to WarmupP1 (liveSlot=0)
    TEST_CHECK(cs.OnCaptured(1) == true);
    TEST_CHECK(cs.liveSlot == 0 && cs.slotCaptured[1] && !cs.slotCaptured[0]);
    TEST_CHECK(cs.warmup == Coop::Garage::SplitCarSelectState::WarmupPhase::WarmupP1);

    cs.AdvanceSwitchFrame(true, 1, 20);
    TEST_CHECK(cs.CanCaptureLiveSlot());
    TEST_CHECK(cs.OnCaptured(0) == false);
    TEST_CHECK(cs.warmup == Coop::Garage::SplitCarSelectState::WarmupPhase::Live);

    // Independent browsing & Ready lock behavior
    cs.EnqueueScroll(0, +1);
    cs.EnqueueScroll(1, -1);
    TEST_CHECK(cs.pendingDelta[0] == 1 && cs.pendingDelta[1] == -1);
    TEST_CHECK(!cs.ToggleReady(0)); // P1 READY alone -> wait for P2
    TEST_CHECK(cs.slotReady[0] && !cs.BothReady());
    cs.pendingDelta[0] = 0;
    cs.EnqueueScroll(0, +1); // Ignored while locked READY!
    TEST_CHECK(cs.pendingDelta[0] == 0);

    // P1 Back unlocks READY instead of exiting Car Select
    TEST_CHECK(cs.HandleBack(0) == false);
    TEST_CHECK(!cs.slotReady[0]);
    TEST_CHECK(cs.HandleBack(0) == true); // Second Back exits

    TEST_CHECK(!cs.ToggleReady(0));
    TEST_CHECK(cs.ToggleReady(1) == true); // Both READY -> confirm!
    TEST_CHECK(cs.BothReady());

    // SanitizeCareerRecords repairs cleared/overflow CareerRecords while leaving non-career stock cars untouched
    Coop::Game::FEPlayerCarDBBlob sanBlob{};
    std::memset(sanBlob.raw, 0xFF, sizeof(sanBlob.raw));
    // Slot 81: Career-owned with careerHandle=0 but cleared CareerRecords[0]
    sanBlob.CarRecordAt(81)->handle       = 81u;
    sanBlob.CarRecordAt(81)->feKey        = 0x11111111u;
    sanBlob.CarRecordAt(81)->vehicleKey   = 0x22222222u;
    sanBlob.CarRecordAt(81)->filterBits   = 0x00000002u;
    sanBlob.CarRecordAt(81)->careerHandle = 0;
    // Slot 82: Career-owned with careerHandle=0xFF (unassigned) -> clamped to slot 24
    sanBlob.CarRecordAt(82)->handle       = 82u;
    sanBlob.CarRecordAt(82)->feKey        = 0x33333333u;
    sanBlob.CarRecordAt(82)->vehicleKey   = 0x44444444u;
    sanBlob.CarRecordAt(82)->filterBits   = 0x000F0042u;
    sanBlob.CarRecordAt(82)->careerHandle = 0xFF;
    // Slot 31: Stock dealership car (not Career-owned) -> careerHandle must remain 0xFF
    sanBlob.CarRecordAt(31)->handle       = 31u;
    sanBlob.CarRecordAt(31)->feKey        = 0x55555555u;
    sanBlob.CarRecordAt(31)->vehicleKey   = 0x66666666u;
    sanBlob.CarRecordAt(31)->filterBits   = 0x00000001u;
    sanBlob.CarRecordAt(31)->careerHandle = 0xFF;

    Coop::Garage::GarageManager::SanitizeCareerRecords(&sanBlob);
    TEST_CHECK(sanBlob.CarRecordAt(81)->careerHandle == 0);
    TEST_CHECK(sanBlob.CareerRecordAt(0)->raw[0] == 0);
    TEST_CHECK(sanBlob.CareerRecordAt(0)->raw[2] == 3);
    TEST_CHECK(sanBlob.CarRecordAt(82)->careerHandle == 24);
    TEST_CHECK(sanBlob.CareerRecordAt(24)->raw[0] == 24);
    TEST_CHECK(sanBlob.CareerRecordAt(24)->raw[2] == 3);
    TEST_CHECK(sanBlob.CarRecordAt(31)->careerHandle == 0xFF);

    // Per-profile save path sanitization
    char outPath[MAX_PATH] = {};
    Coop::Save::SaveManager::BuildProfileSavePath("C:\\Docs\\CoopCareer", "COOP:ALL/1", outPath, sizeof(outPath));
    TEST_CHECK(std::strcmp(outPath, "C:\\Docs\\CoopCareer\\COOP_ALL_1\\coop_career.sav") == 0);
    Coop::Save::SaveManager::BuildProfileSavePath("C:\\Docs\\CoopCareer\\", "", outPath, sizeof(outPath));
    TEST_CHECK(std::strcmp(outPath, "C:\\Docs\\CoopCareer\\DefaultCoop\\coop_career.sav") == 0);

    // If COOPALL coop_career.sav is present on host, verify binary CRC32 integrity + non-negative cash & owned CareerRecords
    const char* coopAllSav = "C:\\Users\\PC\\Documents\\NFS Most Wanted\\CoopCareer\\COOPALL\\coop_career.sav";
    if (GetFileAttributesA(coopAllSav) != INVALID_FILE_ATTRIBUTES) {
        Coop::Player::PlayerContext::InitializeDefaults();
        TEST_CHECK(Coop::Save::SaveManager::LoadFromPath(coopAllSav));
        for (int pl = 0; pl < 2; ++pl) {
            const auto& ctx = Coop::Player::PlayerContext::Get(pl);
            TEST_CHECK(ctx.Cash() >= 0);
            int owned = 0;
            for (int i = 0; i < 200; ++i) {
                const auto* rec = ctx.CarStable().CarRecordAt(i);
                if (rec && rec->handle != 0xFFFFFFFFu && (rec->filterBits & 0x00000002u) != 0) {
                    ++owned;
                    TEST_CHECK(rec->careerHandle < 25);
                    TEST_CHECK(rec->customization < 75 || rec->customization == 0xFF);
                }
            }
            TEST_CHECK(owned > 0);
        }
    }
}

void TestStage8ControllerSlotsDirectInputAndCollisionGuard() {
    std::printf("[TEST] Stage 8 XInput + USB Direct Slots, Zero-Collision & DirectInput Math...\n");

    // 1. Valid device IDs (-2, -1, 0..3 XInput, 10..13 USB Direct)
    TEST_CHECK(Coop::Input::InputRouter::IsValidControllerDeviceId(-1));
    TEST_CHECK(Coop::Input::InputRouter::IsValidControllerDeviceId(-2));
    TEST_CHECK(Coop::Input::InputRouter::IsValidControllerDeviceId(0));
    TEST_CHECK(Coop::Input::InputRouter::IsValidControllerDeviceId(3));
    TEST_CHECK(Coop::Input::InputRouter::IsValidControllerDeviceId(10));
    TEST_CHECK(Coop::Input::InputRouter::IsValidControllerDeviceId(13));
    TEST_CHECK(!Coop::Input::InputRouter::IsValidControllerDeviceId(4));
    TEST_CHECK(!Coop::Input::InputRouter::IsValidControllerDeviceId(9));
    TEST_CHECK(!Coop::Input::InputRouter::IsValidControllerDeviceId(14));
    TEST_CHECK(!Coop::Input::InputRouter::IsValidControllerDeviceId(-3));

    // 2. AssignPlayerControllerSlot zero-collision swap & CyclePlayerControllerSlot order
    Coop::Core::ConfigurationManager::Mutable() = Coop::Core::ModConfig{};
    TEST_CHECK(Coop::Input::InputRouter::AssignPlayerControllerSlot(0, 0, false, false));
    TEST_CHECK(Coop::Input::InputRouter::AssignPlayerControllerSlot(1, 10, false, false));
    TEST_CHECK(Coop::Input::InputRouter::GetPlayerControllerSlot(0) == 0);
    TEST_CHECK(Coop::Input::InputRouter::GetPlayerControllerSlot(1) == 10);

    // Assigning P1 to USB Direct 0 (10) while P2 owns 10 must swap P2 cleanly to 0!
    TEST_CHECK(Coop::Input::InputRouter::AssignPlayerControllerSlot(0, 10, false, false));
    TEST_CHECK(Coop::Input::InputRouter::GetPlayerControllerSlot(0) == 10);
    TEST_CHECK(Coop::Input::InputRouter::GetPlayerControllerSlot(1) == 0);
    TEST_CHECK(Coop::Input::InputRouter::GetPlayerControllerSlot(0) != Coop::Input::InputRouter::GetPlayerControllerSlot(1));

    // Cycling P1 forward from 0 -> 1 -> 2 -> 3 -> 10 -> 11 -> 12 -> 13 -> -1 -> 0
    Coop::Input::InputRouter::AssignPlayerControllerSlot(0, 0, false, false);
    Coop::Input::InputRouter::AssignPlayerControllerSlot(1, -1, false, false);
    const int expectedFwd[9] = { 1, 2, 3, 10, 11, 12, 13, -1, 0 };
    for (int s = 0; s < 9; ++s) {
        TEST_CHECK(Coop::Input::InputRouter::CyclePlayerControllerSlot(0, +1, false, false) == expectedFwd[s]);
    }
    // Backward from 0 wraps cleanly to -1, then 13
    TEST_CHECK(Coop::Input::InputRouter::CyclePlayerControllerSlot(0, -1, false, false) == -1);
    TEST_CHECK(Coop::Input::InputRouter::CyclePlayerControllerSlot(0, -1, false, false) == 13);

    // 3. Snapshot returns 8 slots (XInput 0..3 + USB Direct 0..3) with accurate assignment flags
    Coop::Input::InputRouter::AssignPlayerControllerSlot(0, 2, false, false);
    Coop::Input::InputRouter::AssignPlayerControllerSlot(1, 11, false, false);
    Coop::Input::ControllerSlotInfo snap[8]{};
    TEST_CHECK(Coop::Input::InputRouter::GetControllerSlotsSnapshot(snap, 8) == 8);
    TEST_CHECK(snap[2].deviceId == 2 && snap[2].backend == Coop::Input::ControllerBackend::XInput && snap[2].assignedPlayer == 0);
    TEST_CHECK(snap[5].deviceId == 11 && snap[5].backend == Coop::Input::ControllerBackend::DirectInput && snap[5].assignedPlayer == 1);

    // 4. Labels & DirectInput pad code names
    char lbl[64] = {};
    Coop::Input::InputRouter::FormatDeviceSlotLabel(0, lbl, sizeof(lbl));
    TEST_CHECK(std::strcmp(lbl, "XInput Slot 0") == 0);
    Coop::Input::InputRouter::FormatDeviceSlotLabel(10, lbl, sizeof(lbl));
    TEST_CHECK(std::strcmp(lbl, "USB Direct 0") == 0);
    Coop::Input::InputRouter::FormatDeviceSlotLabel(-1, lbl, sizeof(lbl));
    TEST_CHECK(std::strcmp(lbl, "Controller OFF") == 0);

    Coop::Input::InputRouter::FormatPadCodeName(25, lbl, sizeof(lbl));
    TEST_CHECK(std::strcmp(lbl, "Button 1") == 0);
    Coop::Input::InputRouter::FormatPadCodeName(40, lbl, sizeof(lbl));
    TEST_CHECK(std::strcmp(lbl, "Button 16") == 0);
    Coop::Input::InputRouter::FormatPadCodeName(42, lbl, sizeof(lbl));
    TEST_CHECK(std::strcmp(lbl, "Axis Z+") == 0);
    Coop::Input::InputRouter::FormatPadCodeName(47, lbl, sizeof(lbl));
    TEST_CHECK(std::strcmp(lbl, "Axis RZ-") == 0);

    // 5. POV D-Pad decoding
    bool u = false, d = false, l = false, r = false;
    Coop::Input::InputRouter::DecodePovDirection(0u, u, d, l, r);
    TEST_CHECK(u && !d && !l && !r);
    Coop::Input::InputRouter::DecodePovDirection(4500u, u, d, l, r);
    TEST_CHECK(u && !d && !l && r);
    Coop::Input::InputRouter::DecodePovDirection(9000u, u, d, l, r);
    TEST_CHECK(!u && !d && !l && r);
    Coop::Input::InputRouter::DecodePovDirection(18000u, u, d, l, r);
    TEST_CHECK(!u && d && !l && !r);
    Coop::Input::InputRouter::DecodePovDirection(27000u, u, d, l, r);
    TEST_CHECK(!u && !d && l && !r);
    Coop::Input::InputRouter::DecodePovDirection(0xFFFFFFFFu, u, d, l, r);
    TEST_CHECK(!u && !d && !l && !r);

    // 6. DirectInput axis normalization for both 0..65535 and -32768..+32767
    TEST_CHECK(std::fabs(Coop::Input::InputRouter::NormalizeDirectInputAxis(32768, 0, 65535, 7849, +1)) < 0.01f);
    TEST_CHECK(Coop::Input::InputRouter::NormalizeDirectInputAxis(65535, 0, 65535, 7849, +1) > 0.99f);
    TEST_CHECK(Coop::Input::InputRouter::NormalizeDirectInputAxis(0, 0, 65535, 7849, -1) > 0.99f);
    TEST_CHECK(std::fabs(Coop::Input::InputRouter::NormalizeDirectInputAxis(0, -32768, 32767, 7849, +1)) < 0.01f);
    TEST_CHECK(Coop::Input::InputRouter::NormalizeDirectInputAxis(-32768, -32768, 32767, 7849, -1) > 0.99f);
    TEST_CHECK(Coop::Input::InputRouter::NormalizeDirectInputAxis(32767, -32768, 32767, 7849, +1) > 0.99f);

    // 7. INI parsing & auto-collision guard on LoadFromFile
    char tmpDir[MAX_PATH] = {};
    char tmpIni[MAX_PATH] = {};
    GetTempPathA(MAX_PATH, tmpDir);
    std::snprintf(tmpIni, sizeof(tmpIni), "%s\\nfsmw_coop_stage8_test.ini", tmpDir);
    DeleteFileA(tmpIni);
    WritePrivateProfileStringA("Input", "Player1Device", "10", tmpIni);
    WritePrivateProfileStringA("Input", "Player2Device", "10", tmpIni);
    TEST_CHECK(Coop::Core::ConfigurationManager::LoadFromFile(tmpIni));
    TEST_CHECK(Coop::Core::ConfigurationManager::Get().player1Device == 10);
    TEST_CHECK(Coop::Core::ConfigurationManager::Get().player2Device == 11);
    WritePrivateProfileStringA("Input", "Player2Device", "12", tmpIni);
    TEST_CHECK(Coop::Core::ConfigurationManager::LoadFromFile(tmpIni));
    TEST_CHECK(Coop::Core::ConfigurationManager::Get().player2Device == 12);
    DeleteFileA(tmpIni);
    Coop::Core::ConfigurationManager::Mutable() = Coop::Core::ModConfig{};
}

void TestStage9SideBySideFreeRoamAndCoopGridLayout() {
    std::printf("[TEST] Stage 9 Side-by-Side Free Roam Spawn & 2-Wide Race Starting Grid...\n");

    // 1. Free Roam side-by-side placement (3.3m apart laterally in XZ, equal forward proj)
    const float anchor[3] = { 100.0f, 15.0f, 200.0f };
    const float fwdZ[3]   = { 0.0f, 0.0f, 1.0f };
    float p1Out[3]{}, p2Out[3]{};
    Coop::World::VehicleManager::ComputeSideBySideFreeRoamSpawn(anchor, fwdZ, 1.65f, p1Out, p2Out);
    TEST_CHECK(std::fabs((p1Out[0] - p2Out[0])) > 3.29f && std::fabs((p1Out[0] - p2Out[0])) < 3.31f);
    TEST_CHECK(std::fabs(p1Out[2] - 200.0f) < 1e-4f);
    TEST_CHECK(std::fabs(p2Out[2] - 200.0f) < 1e-4f);
    TEST_CHECK(std::fabs(p1Out[1] - 15.10f) < 1e-4f);
    TEST_CHECK(std::fabs(p2Out[1] - 15.10f) < 1e-4f);

    // 2. Race Grid with 3 AI + 2 Humans (diagonal road dir): all AI strictly ahead, P1 & P2 side-by-side in back row
    const float startPos[3] = { 500.0f, 20.0f, 800.0f };
    const float startDir[3] = { 0.6f, 0.0f, 0.8f };
    Coop::Gameplay::RaceCoordinator::GridSlotPlacement ai3[4]{}, hum2[2]{};
    Coop::Gameplay::RaceCoordinator::ComputeCoopGridLayout(3, 2, startPos, startDir, ai3, hum2);

    auto fwdProj = [&](const float p[3]) {
        return (p[0] - startPos[0]) * startDir[0] + (p[2] - startPos[2]) * startDir[2];
    };
    const float p1Fwd = fwdProj(hum2[0].pos);
    const float p2Fwd = fwdProj(hum2[1].pos);
    TEST_CHECK(std::fabs(p1Fwd - p2Fwd) < 1e-3f); // Side-by-side on exact same back row!
    TEST_CHECK(p1Fwd < -14.9f && p1Fwd > -15.1f); // Row 2 = -15.0m behind pole
    for (int i = 0; i < 3; ++i) {
        TEST_CHECK(fwdProj(ai3[i].pos) > p1Fwd + 5.0f); // Every AI car strictly ahead of both humans
    }
    const float p12Dist = std::sqrt(
        (hum2[0].pos[0] - hum2[1].pos[0]) * (hum2[0].pos[0] - hum2[1].pos[0]) +
        (hum2[0].pos[2] - hum2[1].pos[2]) * (hum2[0].pos[2] - hum2[1].pos[2]));
    TEST_CHECK(std::fabs(p12Dist - 3.50f) < 1e-3f);

    // Check minimum pairwise spacing >= 3.4m across all 5 cars
    const float* allCars[5] = { ai3[0].pos, ai3[1].pos, ai3[2].pos, hum2[0].pos, hum2[1].pos };
    for (int a = 0; a < 5; ++a) {
        for (int b = a + 1; b < 5; ++b) {
            const float d = std::sqrt(
                (allCars[a][0] - allCars[b][0]) * (allCars[a][0] - allCars[b][0]) +
                (allCars[a][2] - allCars[b][2]) * (allCars[a][2] - allCars[b][2]));
            TEST_CHECK(d >= 3.40f);
        }
    }

    // 3. Blacklist Boss duel (1 AI + 2 Humans): Boss dead center ahead at 0m, Humans side-by-side at -7.5m
    Coop::Gameplay::RaceCoordinator::GridSlotPlacement boss1[1]{}, humBoss[2]{};
    Coop::Gameplay::RaceCoordinator::ComputeCoopGridLayout(1, 2, startPos, startDir, boss1, humBoss);
    TEST_CHECK(std::fabs(boss1[0].pos[0] - startPos[0]) < 1e-3f);
    TEST_CHECK(std::fabs(boss1[0].pos[2] - startPos[2]) < 1e-3f);
    TEST_CHECK(std::fabs(fwdProj(humBoss[0].pos) + 7.50f) < 1e-3f);
    TEST_CHECK(std::fabs(fwdProj(humBoss[1].pos) + 7.50f) < 1e-3f);

    // 4. Tollbooth / 0 AI + 2 Humans: side-by-side at Row 0 (0m back)
    Coop::Gameplay::RaceCoordinator::GridSlotPlacement humSolo[2]{};
    Coop::Gameplay::RaceCoordinator::ComputeCoopGridLayout(0, 2, startPos, startDir, nullptr, humSolo);
    TEST_CHECK(std::fabs(fwdProj(humSolo[0].pos)) < 1e-3f);
    TEST_CHECK(std::fabs(fwdProj(humSolo[1].pos)) < 1e-3f);
    const float soloLat = std::sqrt(
        (humSolo[0].pos[0] - humSolo[1].pos[0]) * (humSolo[0].pos[0] - humSolo[1].pos[0]) +
        (humSolo[0].pos[2] - humSolo[1].pos[2]) * (humSolo[0].pos[2] - humSolo[1].pos[2]));
    TEST_CHECK(std::fabs(soloLat - 3.50f) < 1e-3f);
}

void TestSkinSwatchCacheSanitizer() {
    std::printf("[TEST] Stage 9 Skin Swatch Cache Bounds Sanitization (0x0073B324 Crash Guard)...\n");
    int32_t counts[4] = { 3, 22, -4, 2 };
    uint32_t indices[4][16]{};

    // Simulate 512x512 leaked index 0x0003FBF5 inside a 256x256 (65536 px) skin pass
    indices[0][0] = 0u;
    indices[0][1] = 0x0003FBF5u; // >= 65536, caused 0x1CDACFF4 AV in race!
    indices[0][2] = 65535u;      // valid boundary pixel

    for (int i = 0; i < 16; ++i) {
        indices[1][i] = (i % 2 == 0) ? static_cast<uint32_t>(i * 100) : static_cast<uint32_t>(70000 + i);
    }
    indices[2][0] = 42u;
    indices[3][0] = 1024u;
    indices[3][1] = 65536u;      // exactly out-of-bounds

    Coop::Render::SplitScreenRenderer::SanitizeSkinSwatchTable(256u * 256u, counts, indices);

    TEST_CHECK(counts[0] == 2);
    TEST_CHECK(indices[0][0] == 0u);
    TEST_CHECK(indices[0][1] == 65535u);
    TEST_CHECK(indices[0][2] == 0u);

    TEST_CHECK(counts[1] == 8);  // clamped 22 -> 16, then 8 even indices kept
    for (int i = 0; i < 8; ++i) {
        TEST_CHECK(indices[1][i] == static_cast<uint32_t>(i * 2 * 100));
    }

    TEST_CHECK(counts[2] == 0);  // negative count clamped to 0
    TEST_CHECK(counts[3] == 1);
    TEST_CHECK(indices[3][0] == 1024u);
}

void TestStage10FreeRoamConsentCarLotAndCustomizeShop() {
    std::printf("[TEST] Stage 10 Co-op Free Roam Trigger Consent, Split Car Lot & Split Customize Shop...\n");

    // 1. Trigger Consent State Machine
    Coop::World::CoopTriggerConsentState st{};
    st.kind = Coop::World::FreeRoamTriggerKind::CustomShop;
    // Single car at marker pressing Agree does NOT enter until partner agrees or drives into marker
    TEST_CHECK(!Coop::World::CareerManager::EvaluateTriggerConsent(st, true, false, true, false, false, false));
    TEST_CHECK(st.playerAgreed[0] && !st.playerAgreed[1] && !st.committed);
    // Cancel clears P1's vote
    TEST_CHECK(!Coop::World::CareerManager::EvaluateTriggerConsent(st, true, false, false, false, true, false));
    TEST_CHECK(!st.playerAgreed[0]);
    // Both agree remotely while P1 is at marker -> COMMIT!
    TEST_CHECK(!Coop::World::CareerManager::EvaluateTriggerConsent(st, true, false, true, false, false, false));
    TEST_CHECK(Coop::World::CareerManager::EvaluateTriggerConsent(st, true, false, false, true, false, false));
    TEST_CHECK(st.committed);

    // Both cars inside + either player presses Agree -> COMMIT!
    Coop::World::CoopTriggerConsentState st2{};
    st2.kind = Coop::World::FreeRoamTriggerKind::CarLot;
    TEST_CHECK(Coop::World::CareerManager::EvaluateTriggerConsent(st2, true, true, false, true, false, false));
    TEST_CHECK(st2.committed);

    // Leaving marker clears votes cleanly
    TEST_CHECK(!Coop::World::CareerManager::EvaluateTriggerConsent(st2, false, false, false, false, false, false));
    TEST_CHECK(!st2.committed && !st2.playerAgreed[0] && !st2.playerAgreed[1]);

    // 2. Simultaneous SplitCustomizeShopState Warmup, Round-Robin Preview & Dual Exit
    Coop::Garage::SplitCustomizeShopState cust{};
    cust.Reset();
    TEST_CHECK(cust.active && cust.liveSlot == 1);
    TEST_CHECK(cust.warmup == Coop::Garage::SplitCustomizeShopState::WarmupPhase::WarmupP2);
    TEST_CHECK(cust.PickNextDirtyPreviewSlot() == -1);

    cust.AdvanceSwitchFrame(true, 2, 18);
    cust.AdvanceSwitchFrame(true, 2, 18);
    TEST_CHECK(cust.CanCaptureLiveSlot());
    TEST_CHECK(cust.OnCaptured(1) == true); // P2 preview captured -> switches back to P1
    TEST_CHECK(cust.liveSlot == 0 && cust.warmup == Coop::Garage::SplitCustomizeShopState::WarmupPhase::WarmupP1);

    cust.AdvanceSwitchFrame(true, 1, 18);
    TEST_CHECK(cust.OnCaptured(0) == false);
    TEST_CHECK(cust.warmup == Coop::Garage::SplitCustomizeShopState::WarmupPhase::Live);

    // Round-robin preview fairness when BOTH P1 & P2 edit parts simultaneously
    cust.lastPreviewSlot = 0;
    cust.dirtyPreview[0] = true;
    cust.dirtyPreview[1] = true;
    TEST_CHECK(cust.PickNextDirtyPreviewSlot() == 1);
    cust.lastPreviewSlot = 1;
    TEST_CHECK(cust.PickNextDirtyPreviewSlot() == 0);
    cust.lastPreviewSlot = 0;
    TEST_CHECK(cust.PickNextDirtyPreviewSlot() == 1);

    // Mutual exit confirmation required
    TEST_CHECK(!cust.BothExitReady());
    cust.exitReady[0] = true;
    TEST_CHECK(!cust.BothExitReady());
    cust.exitReady[1] = true;
    TEST_CHECK(cust.BothExitReady());

    // 3. Free Roam Trigger World Anchor attribution (P1 vs P2 entering trigger first)
    TEST_CHECK(Coop::World::CareerManager::ChooseTriggerAnchorPlayer(1, 50, true, true) == 1);
    TEST_CHECK(Coop::World::CareerManager::ChooseTriggerAnchorPlayer(0, 50, true, true) == 0);
    TEST_CHECK(Coop::World::CareerManager::ChooseTriggerAnchorPlayer(1, 400, true, true) == 0);
    TEST_CHECK(Coop::World::CareerManager::ChooseTriggerAnchorPlayer(-1, 0, false, true) == 1);
    TEST_CHECK(Coop::World::CareerManager::ChooseTriggerAnchorPlayer(-1, 0, false, false) == -1);
}

void TestStage11BlacklistBossTeamProgression() {
    std::printf("[TEST] Stage 11 Blacklist Boss Multi-Race Progression & Co-op Team Victory...\n");
    using RC = Coop::Gameplay::RaceCoordinator;

    // Case 1: P1 finishes 1st, P2 finishes 2nd -> Team Win; P2's finish script check MUST see rank 1, ShowPostRace(1), block wipe
    TEST_CHECK(RC::ResolveCoopTeamRanking(true, true, 1, true, false, false) == 1);
    TEST_CHECK(RC::ResolveCoopTeamRanking(true, true, 2, true, false, false) == 1);
    TEST_CHECK(RC::ResolveCoopPostRaceWinFlag(false, true, true, false, false) == true);
    TEST_CHECK(RC::ResolveCoopPostRaceWinFlag(true,  true, true, false, false) == true);
    TEST_CHECK(RC::ShouldBlockBossProgressReset(true, true, false, false) == true);

    // Case 2: P2 finishes 1st, P1 finishes 3rd -> Team Win; P1's finish script check & ShowPostRace MUST see rank 1, block wipe
    TEST_CHECK(RC::ResolveCoopTeamRanking(true, true, 3, false, true, false) == 1);
    TEST_CHECK(RC::ResolveCoopTeamRanking(true, true, 1, false, true, false) == 1);
    TEST_CHECK(RC::ResolveCoopPostRaceWinFlag(false, true, false, true, false) == true);
    TEST_CHECK(RC::ShouldBlockBossProgressReset(true, false, true, false) == true);

    // Case 3: Boss finishes 1st (P1=2nd, P2=3rd) -> Genuine Loss; preserve ranks, keep ShowPostRace(0), allow ResetBossProgress
    TEST_CHECK(RC::ResolveCoopTeamRanking(true, true, 2, false, false, false) == 2);
    TEST_CHECK(RC::ResolveCoopTeamRanking(true, true, 3, false, false, false) == 3);
    TEST_CHECK(RC::ResolveCoopPostRaceWinFlag(false, true, false, false, false) == false);
    TEST_CHECK(RC::ShouldBlockBossProgressReset(true, false, false, false) == false);

    // Case 4: Scripted Prologue Loss -> never upgraded or blocked
    TEST_CHECK(RC::ResolveCoopTeamRanking(true, true, 2, true, false, true) == 2);
    TEST_CHECK(RC::ResolveCoopPostRaceWinFlag(false, true, true, false, true) == false);
    TEST_CHECK(RC::ShouldBlockBossProgressReset(true, true, false, true) == false);

    // Case 5: Non-Co-op mode & AI racers -> never modified
    TEST_CHECK(RC::ResolveCoopTeamRanking(false, true, 2, true, false, false) == 2);
    TEST_CHECK(RC::ResolveCoopTeamRanking(true, false, 3, true, false, false) == 3);
    TEST_CHECK(RC::ResolveCoopPostRaceWinFlag(false, false, true, false, false) == false);
    TEST_CHECK(RC::ShouldBlockBossProgressReset(false, true, false, false) == false);
}

} // namespace

int main(int argc, char** argv) {
    const char* gameExePath = (argc > 1 && argv[1] && argv[1][0]) ? argv[1] : std::getenv("NFSMW_GAME_EXE");
    if (!gameExePath || !gameExePath[0]) {
        if (GetFileAttributesA("..\\speed.exe") != INVALID_FILE_ATTRIBUTES) {
            gameExePath = "..\\speed.exe";
        } else if (GetFileAttributesA("d:\\Games\\NFSMW\\speed.exe") != INVALID_FILE_ATTRIBUTES) {
            gameExePath = "d:\\Games\\NFSMW\\speed.exe";
        }
    }

    std::printf("================================================================\n");
    std::printf("NFSMW Co-op Career Split Screen v1.1.0 — Verification Test Suite\n");
    std::printf("sizeof(void*) = %zu\n", sizeof(void*));
    std::printf("================================================================\n");

    TEST_CHECK(sizeof(void*) == 4);
    TestVersionGuardAndBinaryAddresses(gameExePath);
    TestHookManagerChainingAndRollback();
    TestConfigurationAndDiagnostics();
    TestStage2TwoPlayerFoundation();
    TestSaveManagerVersionedPersistence();

    std::printf("[TEST] Stage 3 CareerManager GetUserMode Mediation & Staggered Road Spawn...\n");
    TEST_CHECK(Coop::World::CareerManager::EvaluateCareerAwareUserMode(Coop::Game::SessionMode::CoopCareerSplit, 1, false) == 0);
    TEST_CHECK(Coop::World::CareerManager::EvaluateCareerAwareUserMode(Coop::Game::SessionMode::QuickRaceSplit, 1, false) == 1);
    TEST_CHECK(Coop::World::CareerManager::EvaluateCareerAwareUserMode(Coop::Game::SessionMode::QuickRaceSplit, 1, true) == 0);
    TEST_CHECK(Coop::World::CareerManager::EvaluateCareerAwareUserMode(Coop::Game::SessionMode::SinglePlayer, 0, false) == 0);

    const float leaderPos[3] = { 100.0f, 12.0f, 200.0f };
    const float leaderFwd[3] = { 0.0f, 0.0f, 1.0f };
    float followerPos[3] = {};
    Coop::World::VehicleManager::ComputeStaggeredSpawnBehind(leaderPos, leaderFwd, 6.5f, 2.0f, followerPos);
    TEST_CHECK(std::fabs(followerPos[0] - 102.0f) < 1e-3f);
    TEST_CHECK(std::fabs(followerPos[1] - 12.15f) < 1e-3f);
    TEST_CHECK(std::fabs(followerPos[2] - 193.5f) < 1e-3f);

    TestStage4To6GarageRaceBossAndPursuitLogic();
    TestSplitCarSelectAndPerProfileSaves();
    TestStage8ControllerSlotsDirectInputAndCollisionGuard();
    TestStage9SideBySideFreeRoamAndCoopGridLayout();
    TestSkinSwatchCacheSanitizer();
    TestStage10FreeRoamConsentCarLotAndCustomizeShop();
    TestStage11BlacklistBossTeamProgression();

    std::printf("================================================================\n");
    std::printf("Results: %d passed, %d failed, %d skipped\n", g_passed, g_failed, g_skipped);
    std::printf("================================================================\n");
    return g_failed == 0 ? 0 : 1;
}
