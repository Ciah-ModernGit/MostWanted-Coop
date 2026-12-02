# Changelog — NFSMW Co-op Career Split Screen

## [1.6.0] — Simultaneous Split-Screen Shops, Free Roam Locations, Pursuit & Blacklist Boss Fixes

### Added
- **Free Roam Location Triggers with Co-op Mutual Consent (`CareerManager`)**:
  - Attached `Engage_Mechanic` (`IEngageable`) to Split-Screen Player 1 HUD (`HUD_Player1.fng` via `Hook_FEngHudCtor @ 0x006E9A7C`), hooked `Script::PlayerIsLocal @ 0x0060A760` + `IEngageable` (`SetLocTrigger`, `SetEventTrigger`, `ClearTrigger`, `DoLocationTransition`), and added live-trigger partner attribution (`ChooseTriggerAnchorPlayer`) so **both Player 1 and Player 2** can discover and enter **Safe Houses, Car Lots, Customize Shops, and Race Events** in Free Roam.
  - Added mutual consent entry (`EvaluateTriggerConsent`) with on-screen prompts: drive both cars into the marker or vote together to enter cleanly.
- **True Simultaneous Split-Screen Car Lot & Customize Shop — No `[TAB]` Switching (`SplitCarSelect`, `SplitCustomizeShop`)**:
  - Upgraded **Car Lot** (`Car_Select.fng`) and built **`SplitCustomizeShop`** (`CustomizeMain` vtable hooks @ `0x008B8088` / `0x008B808C` + `CarPartDatabase @ 0x009B26A8` + `InputRouter::PollPlayerNavFull`).
  - **Player 1 (Top)** and **Player 2 (Bottom)** now browse, buy cars, and customize **Performance** (7 slots + Junkman), **Parts** (5 slots), and **Visuals** (6 slots) **at the same time** using independent cash wallets, independent 3D turntable previews, and dual Exit confirmations — no `[TAB]` toggling required!
- **Co-op Pursuit Both-Must-Evade Rule & Free Roam Wait State (`PursuitCoordinator`, `CareerManager`, `NativeUIManager`)**:
  - If one player evades the police before their partner does, the evaded player drives freely in Rockport while **Safe Houses / Car Lots / Customize Shops stay locked** with clear HUD status (`P1/P2 EVADED! FREE ROAM - WAIT FOR PARTNER` / `GARAGES LOCKED UNTIL BOTH PLAYERS EVADE`) until **both** players evade.

### Fixed
- **Fixed Blacklist Boss Multi-Race Progression Not Advancing After Wins (`RaceCoordinator`)**:
  - Root cause: After Human A finished 1st, `AllHumanPlayersDone` waited for Human B (who must finish 2nd/3rd). When Human B crossed the finish line, `GRaceStatus::CalculateRanking @ 0x006058B0` triggered `ShowPostRace(0) @ 0x0060AC20`, skipping `InGamePhotoMaster.fng` (`InGameRivalChallenge.fng` / `SafeHouseRivalChallenge.fng`) and calling `GRaceStatus::ResetBossProgress @ 0x00603220` when closing `PostRace_Results.fng`.
  - Fix: Detoured `GRaceStatus::CalculateRanking @ 0x006058B0`, `ShowPostRace @ 0x0060AC20`, `GRaceStatus::ResetBossProgress @ 0x00603220`, and hooked `PostRaceResults::Notify @ 0x008A170C` so whenever **Player 1 OR Player 2** finishes 1st, it registers as a **Co-op Team Victory**, prevents false Boss-forfeit dialogs or flag wipes, awards Career/Boss completion, and advances cleanly through multi-race Blacklist Boss challenges to Rival Defeat / Pink Slip!
- **Fixed Endless Police Pursuit Spawning & Evasion Lockout (`PursuitCoordinator`)**:
  - Adjusted pursuit reinforcement/cooldown mediation so heat escapes can complete instead of spawning infinite police units that trapped players in endless chases.
- **Fixed Player 2 Pursuit Evade Crashes (`0x0059019E` & `0x004112DE`) (`PursuitCoordinator`)**:
  - Detoured `CoolDownAllCars1/2/3` (`0x00590160`, `0x005901E0`, `0x00590260`) and `AICopManager::RecordPursuitResult` (`0x00411240`) to safely bypass `NULL` `FEDatabase->UserProfile[1]` when Player 2 evades a pursuit in Co-op Career.

### Tests & Documentation
- **Previously Reported Automated Tests (`2026-12-02`):** **743 passed, 0 failed, 0 skipped** in `CoopCoreTests.exe` against `speed.exe` v1.3 (including Stage 10 Free Roam Consent / Split Customize Shop, Stage 11 Blacklist Boss multi-race progression & Team Victory tests, and static PE binary signature audits). Interactive desktop playtesting covered targeted scenarios; automated GPU/controller/full-campaign matrices remain pending (see [`docs/TEST_REPORT.md`](docs/TEST_REPORT.md)).
- **Documentation Consistency Revision (`2026-12-02`):** Synchronized `README.md`, `docs/*`, `CMakeLists.txt` (`1.6.0`), and `Install-NFSMWCoopCareer.ps1` (`v1.6.0`), added [`docs/RELEASE_v1.6.0.md`](docs/RELEASE_v1.6.0.md), repaired broken doc references, and aligned Controls/Save/Install/Uninstall documentation with the live v1.6.0 codebase.

## [1.5.1] — Native EA Controls UI Polish & Car Skin Compositor Crash Fix

### Changed
- **Native Split-Screen Garage Cleanup & EA Black Box Controls Bar Polish (`NativeUIManager`)**:
  - Removed the redundant top yellow `CO-OP CAREER GARAGE` switcher banner in `NativeUIManager` now that Car Select runs in full native top/bottom Split Screen.
  - Restyled the `Options -> Controls` bottom action buttons (`[3] Slot (...)`, `[4] Detect Pad`, `[TAB] Switch Player`) using custom D3D9 geometry (`RenderNativeEAButton`, `DrawDiagonalStripedRect`, `DrawHollowKeycap`) matching EA Black Box's native `[Esc] Done`, `[1] Defaults`, and `[2] Clear` height (`H * 0.0508f`), spacing (`W * 0.0080f`), diagonal stripes, and hollow keycap outlines.

### Fixed
- **Fixed `0x0073B324` (`Access Violation: WRITE`) Race Entry Crash (`SplitScreenRenderer::Hook_CompositeCarSkin32`)**:
  - Installed MinHook detour `Hook_CompositeCarSkin32` on `CompositeCarSkin32Bit` (`0x0073B010`) with a per-resolution swatch index cache and `SplitScreenRenderer::SanitizeSkinSwatchTable` bounds sanitization so `512x512` Garage skin offsets (`0x009AF288`) never overflow smaller `256x256` AI/LOD car skin buffers during Co-op races.

### Tests
- Verified **644 passed, 0 failed** in `CoopCoreTests.exe` (including `0x0073B010` / `0x0073B061` / `0x0073B324` binary audits and `TestSkinSwatchCacheSanitizer`).

## [1.5.0] — Side-by-Side Free Roam Spawn & 2-Wide Race Starting Grid

### Changed
- **Side-by-Side Free Roam Spawn (`VehicleManager::ApplySideBySideFreeRoamSpawn`)**:
  - Updated `CreateCars` Free Roam spawning so Player 1 and Player 2 spawn neatly **side-by-side** (`3.3m` lateral spacing perpendicular to track forward in Y-up world coordinates) instead of front-and-back tandem.
- **Balanced 2-Wide Race Starting Grid (`RaceCoordinator::Hook_InitRacersFinish`)**:
  - Hooked `InitRacersFinish @ 0x0061E27C` (`0x00602990`) and `SplitWarp @ 0x00611613`, fixed `GRacerInfo+0x00` `HSIMABLE` resolution (`ResolveRacerSimable`), Y-up track vector math, and `IVehicle::SetInitialPosition(pos, dir)` argument ordering.
  - Replaced tandem P1/P2 front-row spawns with an authentic **2-wide starting grid**: AI / Blacklist Boss opponents fill the front rows (`1..N`) and **Player 1 (Left) + Player 2 (Right)** start **side-by-side (`3.5m` spacing) in the back row**, with `SavedStartPosition` updated so `0x00611613` warps match.

### Tests
- Verified **625 passed, 0 failed** in `CoopCoreTests.exe` (including `InitRacersFinish` `0x0061E27C` binary audit and `TestStage9SideBySideFreeRoamAndCoopGridLayout`).

## [1.4.0] — Split-Screen Car Select, XInput + USB Direct Hot-Plug & Crash Fixes

### Added
- **Native Split-Screen Car Select (`Car_Select.fng`)**:
  - Top (Player 1) / Bottom (Player 2) independent 3D garage browsing when opening **Select Car** in Career Safe House (`SplitCarSelect`), complete with `eView::CalcMatrices` aspect scaling, EA-styled `SELECTING` / `READY` headers, dual lock-in confirmation, and deferred post-capture slot mounting.
- **XInput (`Slot 0..3`) + USB DirectInput8 (`Slot 0..3`) Controller Manager & PS5 Hot-Plug Toasts**:
  - Full dual-backend controller support with XInput HID deduplication (`IG_`), zero-collision slot assignment & automatic partner swap (`AssignPlayerControllerSlot`), live **Detected Controllers** radar inside native `Options -> Controls` (`[3]` cycle slot, `[4]` auto-detect pad), and PS5-style slide-in top-right notifications when controllers are plugged or unplugged mid-game without restarting (`NativeUIManager::PushControllerToast`).
- **Per-Profile Isolated Co-op Saves & `COOPALL` Save Generator**:
  - Isolated per-profile storage (`Documents\NFS Most Wanted\CoopCareer\<ProfileName>\coop_career.sav`) and upgraded `tools\New-BossCoopSave.ps1` generating `COOPALL` with 54 Career cars, `$99,999,999` for both players, and 0% Blacklist progress (#15 Sonny).

### Fixed
- **Fixed `0x007A351A` (`READ 0x00000004`) Car Select Crash**:
  - Updated `GarageManager::InitializePlayer2StarterFromProfile0` to copy `FECareerRecord`, added `SanitizeCareerRecords`, and installed null-guard #3 at `0x007A3517` (`UIHeatWidget::Refresh`).
- **Fixed `0x0057F7ED` Free Roam / Autosave Crash**:
  - Fixed `Hook_BuildProfileSaveBuffer` (`0x0058FD10`) calling convention from `__cdecl` to `__thiscall` (`__fastcall`) so `ECX` (`this`) and `ret 8` stack cleanup match `UserProfile::SaveToBuffer`.

## [1.2.0] — Career HUD Bundle Fix, Borderless Screenshots & Native In-Game Controls UI

### Fixed
- **Fixed `0xC0000005` (`READ 0x0000002C`) Crash at `0x0059EB03` When Entering Career Free Roam / Race**:
  - Root cause: `LoadInGamePackages @ 0x00666BEE` checked `test byte ptr [eax+0x12C], 4` (Quick Race only) before loading `Global\InGameSplitScreen.bun` (which contains `HUD_Player1.fng` and `HUD_Player2.fng`). In Career mode (`FEGameMode == 1`), `HUD_Player1.fng` was never loaded, causing `Hud_Tachometer` (`0x0059E9D0`) to receive `NULL` for `'3rdPersonNeedle'` (`[esi+0x40]`).
  - Fix: Widened the split-screen mode mask from `0x04` to `0x05` (`QuickRace | Career`) at `0x00666BEE` (`InGameSplitScreen.bun`), `0x00659575` (`TrackStreamer` 2P init), `0x004D16A7` (2P Audio Listeners), and `0x0064B050` (`IsSplitScreenSession`), plus added a defensive null-guard at `0x0059EB02`.
- **Fixed `Alt+Tab` Accidentally Triggering `[TAB]` Garage Player Switcher**:
  - `GarageManager::OnFrameTick` now ignores `[TAB]` whenever `Alt` (`VK_MENU`) is held.

### Added
- **Borderless Fullscreen Windowed Mode & Built-In Screenshot Capture**:
  - Enabled `BorderlessWindowed = 1` (`g_WindowedMode = 1` + borderless monitor popup `HWND_NOTOPMOST`) so Windows `Win + Shift + S` (Snipping Tool), `PrintScreen`, OBS, and instant `Alt + Tab` work seamlessly without black screens.
  - Added built-in `F12` / `PrintScreen` D3D9 backbuffer capture copying directly to the Windows Clipboard (`CF_DIB`) and saving `.bmp` files to `Documents\NFS Most Wanted\Screenshots\`.
- **100% Native In-Game Vehicle Control Remapping (`Options -> Controls` & `Pause -> Options -> Controls`)**:
  - Reverse engineered `UIOptionsPCController` (`0x00545EB0`, `Options_PC_Controller.fng`, `Pause_PC_Controller.fng`) and wired all 18 vehicle/HUD actions (Primary & Secondary slots) directly into EA's native Controls menu for **`PLAYER 1: KEYBOARD`**, **`PLAYER 2: KEYBOARD`**, **`PLAYER 1: CONTROLLER`**, and **`PLAYER 2: CONTROLLER`** (switchable via the native `< >` header or `[TAB]`).

## [1.1.0] — Total Crash Fix & Complete Co-op Career / Boss / Pursuit Release

### Fixed (Critical Crash Root Causes)
- **Fixed `0xC0000005` (`EAX=00000000`) Crash at `0x006F4CE0` in `CreateCars`**:
  - Root cause #1: `PlayerContext` previously initialized unowned starter cars using `bStringHash("punto")` (`0x005CC240` -> `0x05D79B75`), whereas `CreateCars @ 0x006F4A91` requires **`Attrib::StringHash32`** (`0x00454640`, Vault Jenkins hash). Passing `0x05D79B75` caused `PVehicle::Construct @ 0x0041CB10` to return `NULL`.
  - Root cause #2: Passing a zeroed `FECustomizationRecord` at `FEDatabase + 0x46C` supplied invalid `0x00` part slots instead of `-1` sentinels; stock cars now pass `nullptr` cleanly (`006F4AAD: je 006F4AEF`), or clone Player 1's live `FECarRecord::vehicleKey` + customization until Player 2 buys their own car (`Player2CopyP1IfUnowned = 1`).
  - Added a multi-stage null-guard hook on `0x006F4CC4 -> 0x0041CB10` (`Hook_ConstructP2Vehicle`) that retries stock customization and fallback vehicle keys so `0x006F4CE0` can never dereference `NULL`.
- **Fixed `0xC0000094` / Heap Race Startup Crashes (`0x00464F34` / `0x004650F6`)**:
  - Removed the background `CreateThread` worker in `ModBootstrap` that raced against `speed.exe`'s single-threaded heap (`bMalloc` / `GameNew`) during `IOModule::Initialize`.
  - Switched `ModBootstrap::OnProcessAttach` to deterministic synchronous main-thread initialization, deferred `LoadLibraryA("xinput...")` out of `DllMain` into `OnIOModuleInitialized`, and moved `VirtualInputDevice` + `FEJoyInput` table allocations to `VirtualAlloc`.
  - Removed duplicate root `NFSMWCoopCareer.asi` copy so Ultimate ASI Loader loads only `scripts\NFSMWCoopCareer.asi`.
- **Fixed Career Tollbooth Unsigned Underflow & Career Player-2 Win Null-Profile Crash**:
  - Prevented `(1 - 2 + 0) = 0xFFFFFFFF` unsigned loop underflow at `0x0061DD1F` during 0-opponent Career Tollbooth events.
  - Patched `0x00611B21` (`CoopCareerWinnerProfileSlot`) inside `NotifyRaceFinished` so when Player 2 finishes 1st in Career, Career progression/unlocks route safely to `CurrentUserProfiles[0]` instead of dereferencing `NULL` `CurrentUserProfiles[1]` at `0x00611BAE`.
- **Fixed Cop Despawn Audio Crash (`0x00709DEA`)**:
  - Installed null-pointer guard on `Speech::Manager::FlushSpeechForActor` when police units recycle during split-screen pursuits.

### Added
- **Stage 4 — Dual Independent Garages & Shop Switcher (`GarageManager`)**:
  - Press `[TAB]` in Safe House / Car Lot / Customize Shop to toggle between Player 1 and Player 2 with isolated `FEPlayerCarDB` stables, independent cash wallets, and `BuildProfileSaveBuffer @ 0x0058FD10` vanilla save protection.
- **Stage 5 — Career Races & Blacklist #15 -> #1 Boss Co-op (`RaceCoordinator`)**:
  - Preserves genuine Blacklist Boss AI alongside both players (`P1 + P2 vs. Boss`), collision-free 2-wide starting grid on start and restart, per-player Knockout handling, and Cooperative Team Victory payouts for both players.
- **Stage 6 — Unbiased Co-op Police Pursuits & Shared Team Bust (`PursuitCoordinator`)**:
  - Dual-player `AIPursuit` synchronization, shared heat, proximity cop retargeting (`ShouldRetargetCopToOtherPlayer`), `View(2)` cop spawn positioning, dual-player `UpdateCopPriorities` distance guard, roadblock handoff to trailing partner, split siren/SoundAI patches, and **`SharedTeamBust = 1`** (if either player gets busted, both players get busted together!).
- **Stage 7 — Authentic NFSMW D3D9 UI (`NativeUIManager`)**:
  - Native D3D9 state-block-safe HUD rendering per-player Busted/Evade pursuit meters, partner-in-danger rescue alerts, active Garage/Shop player bar, and Co-op Victory / Team Busted banners.
