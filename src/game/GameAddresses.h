#pragma once
#include <cstdint>

namespace Coop::Addr {

// ============================================================================
// Verified Need for Speed: Most Wanted (2005) PC v1.3 (speed.exe) Addresses
// File Size: 6,029,312 bytes | MD5: c0516b485065fabdd69579816b5df763
// ImageBase: 0x00400000      | EntryPoint: 0x007C4040
// ============================================================================

// PE / Module Constants
constexpr uintptr_t kExpectedImageBase      = 0x00400000;
constexpr uintptr_t kExpectedEntryPointVA   = 0x007C4040;
constexpr uintptr_t kTextStartVA            = 0x00401000;
constexpr uintptr_t kTextEndVA              = 0x00890000;

// Version Verification Signatures
constexpr uintptr_t kSigUIQRMainMenuSetup   = 0x007AA730; // 6A FF 68 3C 2B 88 00
constexpr uintptr_t kSigLoadTrackUserMode   = 0x00662A5D; // A1 90 CF 91 00 F6 80 2C 01 00 00 04

// Global Singletons & Pointers
constexpr uintptr_t kFEDatabasePtr          = 0x0091CF90; // cFrontendDatabase*
constexpr uintptr_t kFEngInstancePtr        = 0x0091CADC; // cFEng*
constexpr uintptr_t kFEJoyInputPtr          = 0x0091CAD0; // ActionQueue** (1 slot on PC -> expand to 4)
constexpr uintptr_t kGameFlowState          = 0x00925E90; // int (3 = FE, 4/5 = Loading, 6 = InGame)
constexpr uintptr_t kSimUserMode            = 0x00988E04; // int (0 = 1P, 1 = 2P SplitScreen)
constexpr uintptr_t kQRMode                 = 0x009B9E68; // int (2 = SplitScreen in QuickRace)
constexpr uintptr_t kD3DDevicePtr           = 0x00982BDC; // IDirect3DDevice9*
constexpr uintptr_t kCurrentViewMode        = 0x00982B3C; // int
constexpr uintptr_t kRenderViewMode         = 0x00982B40; // int
constexpr uintptr_t kMotionBlurEnable       = 0x009017DC; // int
constexpr uintptr_t kEnableEnvMap           = 0x009017B8; // int (0..3)
constexpr uintptr_t kTakeScreenshotFlag     = 0x00982BBC; // int
constexpr uintptr_t kCarLoaderPool1P        = 0x008F7EF0; // int (KB, default 50000)
constexpr uintptr_t kCarLoaderPool2P        = 0x008F7EF4; // int (KB, default 1 on PC!)
constexpr uintptr_t kIOModule               = 0x00920DE0; // IOModule singleton
constexpr uintptr_t kEViewsBase             = 0x009195E0; // eView array, stride 0x70
constexpr uintptr_t kLocalPlayerListPtr     = 0x0092D87C; // IPlayer**
constexpr uintptr_t kLocalPlayerCount       = 0x0092D884; // int
constexpr uintptr_t kGRaceStatusPtr         = 0x0091E000; // GRaceStatus*
constexpr uintptr_t kGManagerPtr            = 0x0091E00C; // GManager*
constexpr uintptr_t kICopMgrPtr             = 0x0092C67C; // ICopMgr* (AICopManager starts at -0x54)
constexpr uintptr_t kCopsDisabledFlag       = 0x0090D5EC; // int
constexpr uintptr_t kActiveNISPtr           = 0x009885C8; // INIS* (non-null during NIS cutscene)
constexpr uintptr_t kTrackStreamer          = 0x009AA9D0; // TrackStreamer singleton
constexpr uintptr_t kVehicleListsBase       = 0x0092CD18; // ListableSet<IVehicle>, stride 0x60
constexpr uintptr_t kAIRacerListPtr         = 0x0092CE3C; // IVehicle** (list 3)
constexpr uintptr_t kAIRacerListCount       = 0x0092CE44; // int
constexpr uintptr_t kAICopListPtr           = 0x0092CE9C; // IVehicle** (list 4)
constexpr uintptr_t kAICopListCount         = 0x0092CEA4; // int
constexpr uintptr_t kGameActionNames        = 0x008F6D80; // const char* table, stride 13 dwords, 76 entries
constexpr uintptr_t kControllerLayouts      = 0x0089F6AC; // Layout table (+4 = default layout hash)

// FrameMalloc Globals & Call Sites
constexpr uintptr_t kCallSwapFrameMalloc    = 0x006E7641; // calls 0x004FAD80
constexpr uintptr_t kFnSwapFrameMalloc      = 0x004FAD80;
constexpr uintptr_t kRenderTexHeadlights    = 0x007381A0; // null-guard jump -> 0x007382F5
constexpr uintptr_t kFnCompositeCarSkin32   = 0x0073B010; // int __cdecl(void* params)
constexpr uintptr_t kSkinSwatchCachedFlag   = 0x009B0A18; // int (1 = global swatch offsets cached)
constexpr uintptr_t kSkinSwatchCounts       = 0x009B0A1C; // int[4]
constexpr uintptr_t kSkinSwatchIndices      = 0x009AF288; // uint32_t[4][16]

// Core Engine Functions
constexpr uintptr_t kFnGameNew              = 0x00652AD0; // void* __cdecl(size_t)
constexpr uintptr_t kFnBFree                = 0x004655F0; // void __cdecl(void*)
constexpr uintptr_t kFnBMalloc              = 0x004654C0; // void* __cdecl(int size, int flags)
constexpr uintptr_t kFnStringHash32         = 0x005CC240; // uint32_t __cdecl(const char*)
constexpr uintptr_t kFnFEHashUpper          = 0x005AF1C0; // uint32_t __cdecl(const char*)
constexpr uintptr_t kFnSimGetUserMode       = 0x006E8DF0; // int __cdecl()
constexpr uintptr_t kFnSimGetTime           = 0x006E8DE0; // float __cdecl()
constexpr uintptr_t kFnSimInit              = 0x006FC3A0; // void __cdecl(uint32_t activityHash, int userMode)
constexpr uintptr_t kFnUCOMFind             = 0x005D59F0; // void* __thiscall(void* obj, uint32_t handle)

// Boot & Input Call Sites
constexpr uintptr_t kCallIOModuleInit       = 0x006660DD; // calls 0x0063CD00
constexpr uintptr_t kFnIOModuleInit         = 0x0063CD00;
constexpr uintptr_t kCallFEInitInput        = 0x006660E2; // calls 0x00516D70
constexpr uintptr_t kFnFEInitInput          = 0x00516D70;
constexpr uintptr_t kFnActionQueueCtor      = 0x00648DB0; // void* __thiscall(void*, int, uint32_t, const char*, int)
constexpr uintptr_t kFnActionQueueEnable    = 0x00644060; // void __thiscall(void*, int)
constexpr uintptr_t kInputDevHasChanged     = 0x00627110;
constexpr uintptr_t kInputDevAnyNonZero     = 0x00627160;
constexpr uintptr_t kInputDevSnapshot       = 0x006271A0;
constexpr uintptr_t kInputDevRestore        = 0x006271E0;
constexpr uintptr_t kCallGetCtrlAttribs     = 0x006A8959; // calls 0x0056D4B0
constexpr uintptr_t kFnGetCtrlAttribs       = 0x0056D4B0;

// World / Player / Car Creation & Streaming
constexpr uintptr_t kCallSimInit            = 0x00662ACF; // calls 0x006FC3A0
constexpr uintptr_t kCallCreatePlayers      = 0x006F4EDA; // calls 0x006F2700
constexpr uintptr_t kFnCreatePlayers        = 0x006F2700;
constexpr uintptr_t kCallCreateCars         = 0x006F4EE5; // calls 0x006F47A0
constexpr uintptr_t kFnCreateCars           = 0x006F47A0;
constexpr uintptr_t kCallUpdateCamMovers    = 0x00480C16; // calls 0x0047C880
constexpr uintptr_t kFnUpdateCamMovers      = 0x0047C880;
constexpr uintptr_t kCallCreateMPProfile    = 0x007C2DC5; // calls 0x005ABA50
constexpr uintptr_t kFnCreateMPProfile      = 0x005ABA50;
constexpr uintptr_t kPatchSkinSlot1         = 0x00747F20; // DUMMY_SKIN limit (4 -> 6)
constexpr uintptr_t kPatchSkinSlot2         = 0x0075D2B4; // DUMMY_SKIN limit (4 -> 6)

// Rendering, Views & HUD
constexpr uintptr_t kJneViewModeSwitch      = 0x006CFC09; // 75 7D -> 75 37
constexpr uintptr_t kCallDisplayFrameInner  = 0x006E759C; // calls 0x006DE300
constexpr uintptr_t kFnDisplayFrameInner    = 0x006DE300;
constexpr uintptr_t kFnPostDisplayFX        = 0x006C3870;
constexpr uintptr_t kFnDisplayComposite     = 0x006E6E40; // void __cdecl(int)
constexpr uintptr_t kFnResetRenderStates    = 0x006CFCE0;
constexpr uintptr_t kFnViewSetupWorldLight  = 0x005029F0; // void __thiscall(void* view)
constexpr uintptr_t kFnViewCalcMatrices     = 0x006CF400; // void __thiscall(void* plat, void* view, ...)
constexpr uintptr_t kFnUpdateEnvMapCameras  = 0x00756060;
constexpr uintptr_t kCallFEManagerRender    = 0x006E71D0; // calls 0x00516F70
constexpr uintptr_t kFnFEManagerRender      = 0x00516F70;
constexpr uintptr_t kVtblGIRenderObject     = 0x0089B46C; // 0x00516630
constexpr uintptr_t kCallPolyRender3        = 0x006BE70F; // calls 0x006D1260
constexpr uintptr_t kCallPolyRender4        = 0x006BE734; // calls 0x006D1930
constexpr uintptr_t kVtblMinimapDtor        = 0x008A2040; // 0x005A6520
constexpr uintptr_t kVtblMinimapUpdate      = 0x008A2044; // 0x0059DB50
constexpr uintptr_t kCallUncompressMaps     = 0x00579A8F; // calls 0x005672F0
constexpr uintptr_t kCallGatherVisIcons     = 0x0057A33F; // calls 0x005E4940
constexpr uintptr_t kPatchHudLookBack       = 0x0057CAB9; // 9-byte test/ja in DetermineHudFeatures
constexpr uintptr_t kVtblRaceInfoUpdate     = 0x008A22F8; // 0x0057A900

// Front-End / UI / Menus
constexpr uintptr_t kFnQueuePackageSwitch   = 0x00525940;
constexpr uintptr_t kCallPausePush          = 0x0062F33E; // calls 0x005257F0
constexpr uintptr_t kFnSearchForString      = 0x0056BB80; // const char* (hash in EDX)
constexpr uintptr_t kFnGetLocalizedString   = 0x0056BC10; // const char* __cdecl(uint32_t)
constexpr uintptr_t kCallQRMenuAddOption2   = 0x007AA81C; // calls 0x00573960
constexpr uintptr_t kFnIconScrollerAddOpt   = 0x00573960;
constexpr uintptr_t kFnIconOptionCtor       = 0x00586FA0;
constexpr uintptr_t kVtblCustomRace         = 0x008B7590;
constexpr uintptr_t kPatchSetNumJoyPads     = 0x00516925; // 6A 01 -> 6A 03
constexpr uintptr_t kPatchFEJoyLoopLimit    = 0x00559627; // 83 FD 01 -> 83 FD 03
constexpr uintptr_t kJePressStartSamePort   = 0x007A3F6C; // 74 xx -> 90 90
constexpr uintptr_t kVtblPressStartNotify   = 0x008B72D0; // 0x007A3F20

// Free Roam World Triggers (IEngageable) & Customize Shop Singleton
constexpr uintptr_t kCallFEngHudCtor          = 0x006E9A7C; // calls 0x005A6600 inside LocalPlayer::CreateHud
constexpr uintptr_t kFnFEngHudCtor            = 0x005A6600; // void* __thiscall(void* hud, int hudType, const char* pkgName, void* player, int port)
constexpr uintptr_t kFnGameAlloc              = 0x00652AD0; // void* __cdecl(size_t size)
constexpr uintptr_t kFnEngageMechanicCtor     = 0x005A0530; // void* __thiscall(void* mem, void* ucomObj, const char* pkgName, int port)
constexpr uintptr_t kFnUcomFind               = 0x005D59F0; // void* __thiscall(void* ucomObj, uint32_t handle)
constexpr uintptr_t kVtblEngageableCanEngage  = 0x008A2500; // orig 0x00569030
constexpr uintptr_t kVtblEngageableSetLoc     = 0x008A2508; // orig 0x0057BDE0
constexpr uintptr_t kVtblEngageableSetEvent   = 0x008A250C; // orig 0x0057BD10
constexpr uintptr_t kVtblEngageableClear      = 0x008A2510; // orig 0x0057BEA0
constexpr uintptr_t kVtblEngageableCommitLoc  = 0x008A2520; // vt[10] = 0x0058C640 (IEngageable::DoLocationTransition)
constexpr uintptr_t kFnScriptPlayerIsLocal    = 0x0060A760; // bool __cdecl(void* simable)
constexpr uintptr_t kCustomizeMgrSingleton   = 0x009B9EC0; // CustomizeSession / FEShoppingCart (+0x1BC = item count)
constexpr uintptr_t kCustomizeInitFlag       = 0x009B9E8C; // uint8_t
constexpr uintptr_t kCurrentCustomizeCarPtr  = 0x0091D3D4; // FECarRecord*
constexpr uintptr_t kFnCustomizeInit         = 0x007C3690; // void __thiscall(void* mgr, int mode, void* carRec)
constexpr uintptr_t kFnCustomizeShutdown     = 0x007AEB10; // void __thiscall(void* mgr)
constexpr uintptr_t kFnGetCarRecordByHandle  = 0x0056ECC0; // void* __thiscall(void* carStable, uint32_t handle)

// Pursuit Evade Cooldown & Stats (P2 NULL UserProfile[1] Crash Fix)
constexpr uintptr_t kFnCoolDownAllCars1      = 0x00590160; // void __cdecl(int playerIdx)
constexpr uintptr_t kFnCoolDownAllCars2      = 0x005901E0; // void __cdecl(int playerIdx)
constexpr uintptr_t kFnCoolDownAllCars3      = 0x00590260; // void __cdecl(int playerIdx)
constexpr uintptr_t kFnCareerRecCoolDown1    = 0x00581FF0; // void __thiscall(void* feCareerRec)
constexpr uintptr_t kFnCareerRecCoolDown3    = 0x00581F70; // void __thiscall(void* feCareerRec)
constexpr uintptr_t kFnRecordPursuitResult   = 0x00411240; // void __thiscall(void* copMgr, void* pursuit)

// CarPartDatabase & CustomizeMain (Simultaneous Dual-Player Customization)
constexpr uintptr_t kCarPartDbSingleton      = 0x009B26A8; // CarPartDatabase
constexpr uintptr_t kFnCarPartDbFirst        = 0x00747E10; // void* __thiscall(void* db, int carType, int slotId, int a3, int a4)
constexpr uintptr_t kFnCarPartDbNext         = 0x00747E30; // void* __thiscall(void* db, void* cur, int carType, int slotId, int a3, int a4)
constexpr uintptr_t kFnCarPartDbGetIndex     = 0x00747BB0; // int __thiscall(void* db, void* part)
constexpr uintptr_t kFnCarPartDbGetByIndex   = 0x00747C00; // void* __thiscall(void* db, int16_t idx)
constexpr uintptr_t kFnDBCarPartGetAttrU     = 0x00747AE0; // uint32_t __thiscall(void* part, uint32_t attrHash, uint32_t defVal)
constexpr uintptr_t kFnFECarRecGetType       = 0x005816B0; // int __thiscall(void* feCarRec)
constexpr uintptr_t kVtblCustomizeMainDtor   = 0x008B8088; // orig 0x007C3A10
constexpr uintptr_t kVtblCustomizeMainNotify = 0x008B808C; // orig 0x007BFD30

// Career-Sensitive Sim::GetUserMode Call Sites
constexpr uintptr_t kCallUserModeGManager   = 0x005FF317; // Site 27: Career world triggers
constexpr uintptr_t kCallUserModeIsSplit    = 0x00605630; // Site 28: GRaceStatus::IsSplitScreen
constexpr uintptr_t kCallUserModeCalcRank   = 0x006058B0; // Site 29: GRaceStatus::CalculateRanking
constexpr uintptr_t kCallUserModePostRace   = 0x0060AD7B; // Site 30: ShowPostRace
constexpr uintptr_t kCallUserModeRaceEnd1   = 0x00611609; // Site 31
constexpr uintptr_t kCallUserModeRaceEnd2   = 0x00611A79; // Site 32
constexpr uintptr_t kCallUserModeRaceEnd3   = 0x00611CC4; // Site 33
constexpr uintptr_t kCallUserModeHandoff    = 0x006120D6; // Site 34: Career pursuit/race handoff
constexpr uintptr_t kCallUserModeInitRacers = 0x0061DC86; // Site 35: Game_InitRacers (AI spawn)
constexpr uintptr_t kCallUserModePostClean  = 0x006258C1; // Site 36: Post-event cleanup
constexpr uintptr_t kPatchCopCarSoundJe     = 0x004E643C; // Site 10 branch: 74 08 -> 90 90
constexpr uintptr_t kPatchSoundAIJe         = 0x007207E7; // Site 45 branch: 74 4C -> 90 90

// Blacklist Boss & Team Victory Post-Race Progression
constexpr uintptr_t kGRaceDatabasePtr         = 0x0091E004; // GRaceDatabase*
constexpr uintptr_t kFnGRaceStatusGetRaceType = 0x00404A70; // int __thiscall(void* rs)
constexpr uintptr_t kFnGRaceStatusFindRacer   = 0x005E8B20; // uint8_t* __thiscall(void* rs, void* simable)
constexpr uintptr_t kFnGRaceStatusGetWinHuman = 0x005EB4E0; // uint8_t* __thiscall(void* rs)
constexpr uintptr_t kFnGRaceStatusSortRacers  = 0x005FDE80; // void __thiscall(void* rs)
constexpr uintptr_t kFnGRaceStatusUpdateStats = 0x006021B0; // void __thiscall(void* rs)
constexpr uintptr_t kFnGRaceStatusResetBossProg = 0x00603220; // void __thiscall(void* rs)
constexpr uintptr_t kFnGRaceParamsGetHash     = 0x005FAB40; // uint32_t __thiscall(void* params)
constexpr uintptr_t kFnGRaceDbIsFlagSet       = 0x005DCA70; // uint8_t __thiscall(void* db, uint32_t hash, uint32_t flag)
constexpr uintptr_t kFnGRaceDbRecordRaceStats = 0x00602320; // void __thiscall(void* db, uint8_t won)
constexpr uintptr_t kFnCalculateRanking       = 0x006058B0; // int __cdecl(void* simable, int currentRanking)
constexpr uintptr_t kFnShowPostRace           = 0x0060AC20; // void __cdecl(uint8_t won)
constexpr uintptr_t kVtblPostRaceResultsNotify = 0x008A170C; // orig 0x005A7120

} // namespace Coop::Addr
