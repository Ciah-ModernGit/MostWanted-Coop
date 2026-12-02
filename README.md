# NFSMW Co-op Career Split Screen (`v1.6.0`)

A native Win32 x86 C++17 ASI modification (`NFSMWCoopCareer.asi`) for **Need for Speed: Most Wanted (2005) — PC Version 1.3 (`speed.exe`)**.

---

## Table of Contents

1. [Project Overview](#1-project-overview)
2. [Features](#2-features)
3. [Screenshots](#3-screenshots)
4. [Compatibility](#4-compatibility)
5. [Requirements](#5-requirements)
6. [Installation](#6-installation)
7. [Configuration](#7-configuration)
8. [Controls](#8-controls)
9. [Save System and Backup Behavior](#9-save-system-and-backup-behavior)
10. [Known Issues](#10-known-issues)
11. [Troubleshooting](#11-troubleshooting)
12. [Uninstallation](#12-uninstallation)
13. [Building from Source](#13-building-from-source)
14. [Testing](#14-testing)
15. [Credits and Third-Party Notices](#15-credits-and-third-party-notices)
16. [License](#16-license)
17. [Contributing](#17-contributing)
18. [Disclaimer](#18-disclaimer)

---

## 1. Project Overview

*Need for Speed: Most Wanted (2005)* on PC shipped with dormant console split-screen subsystems inside `speed.exe`, but disabled 2-player Car Loader pools, second-viewport rendering, dual `TrackStreamer` loading, multi-controller Front-End routing, and Career split-screen support.

**NFSMW Co-op Career Split Screen (`v1.6.0`)** hooks `speed.exe` v1.3 (`6,029,312` bytes) via Ultimate ASI Loader and MinHook to add **2-Player Local Horizontal Split-Screen Co-op** directly inside the Direct3D 9 engine:

- **Player 1 (Top Viewport)** and **Player 2 (Bottom Viewport)** drive simultaneously in Career Free Roam, Career Races, Blacklist Boss battles, Police Pursuits, and Simultaneous Split-Screen Shops.
- Player 1's vanilla profile files are preserved via isolated per-profile storage (`Documents\NFS Most Wanted\CoopCareer\<ProfileName>\coop_career.sav`) and autosave buffer protection.
- Release notes and upgrade details for `v1.6.0` are documented in [`CHANGELOG.md`](CHANGELOG.md) and [`docs/RELEASE_v1.6.0.md`](docs/RELEASE_v1.6.0.md).

> **Project Status Notice:** This is an experimental community engine modification built on reverse-engineered fixed addresses of English PC v1.3 `speed.exe`. Core architecture is documented in [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md); detailed implementation and testing boundaries are tracked honestly below and in [`docs/TEST_REPORT.md`](docs/TEST_REPORT.md).

---

## 2. Features

Status labels used below follow project verification policy:
- **Implemented:** Present in C++ source and covered by previously reported automated unit/signature logic.
- **Experimentally implemented:** Hooked into `speed.exe` v1.3 and exercised in targeted desktop playtesting, but dependent on runtime memory invariants and pending broader campaign/hardware verification.
- **Partially supported:** Works with explicit design or engine constraints noted.
- **Planned:** Not yet built.
- **Not verified:** Not tested across target matrices.

| Area | Feature | Status | Details |
|---|---|---|---|
| **Core Engine** | `speed.exe` v1.3 PE/byte `VersionGuard`, VEH `CrashDiagnostics`, `HookManager` chaining | **Implemented** | Validates executable bytes before patching; aborts safely on mismatch. |
| **Rendering** | Horizontal Top/Bottom D3D9 Split Screen (`eView[1]` / `eView[2]`), `FrameMalloc` 2x4 MB, dual minimaps | **Experimentally implemented** | Includes `IDirect3DDevice9::Reset` safety, dynamic viewport sizing, and `0x0073B010` skin compositor swatch guard. |
| **Window & Capture** | DWM `BorderlessWindowed = 1` + `F12` / `PrintScreen` `.bmp` & clipboard capture | **Experimentally implemented** | Captures full split-screen frame to clipboard and `Documents\NFS Most Wanted\Screenshots\`. |
| **Free Roam** | Side-by-side spawning (`3.3m`), dual `TrackStreamer`, mutual-consent shop/event triggers | **Experimentally implemented** | P1 or P2 can trigger Safe Houses, Car Lots, Customize Shops, and Race Events; `F8` hold regroups P2. |
| **Split-Screen Shops** | Simultaneous Car Select, Car Lot & Customize Shop (no `[TAB]` required) | **Experimentally implemented** | Both players browse, buy, and customize Performance (7+Junkman), Parts (5), Visuals (6) simultaneously. Legacy `ShopSwitchPlayerKey` (`TAB`) retained as fallback. |
| **Career Races** | 2-wide starting grid, Cooperative Team Victory, per-player payouts (`FullRewardEachPlayer = 1`) | **Experimentally implemented** | AI fills front rows (`MaxAIRacers = 4`), humans start in back row. |
| **Blacklist Bosses** | Multi-race Blacklist Boss progression (`#15 Sonny`–`#1 Razor`) with Team Victory | **Experimentally implemented** | `0x006058B0` / `0x0060AC20` / `0x00603220` / `0x008A170C` hooks advance boss challenges when either P1 or P2 wins 1st; full #15 -> #1 end-to-end campaign remains **Not verified**. |
| **Police Pursuits** | Unbiased dual-player chases, `SharedHeat`, `SharedTeamBust = 1`, Both-Must-Evade garage lock | **Experimentally implemented** | Bounded reinforcements allow escapes; garages lock (`Wait for Partner`) until both players evade. |
| **Story Prologue** | Razor sabotage prologue & Mia's Car Lot tutorial (Bin 16) | **Partially supported** | Intentionally stays **1-player** until your Career profile owns its first car so NIS/FMV story triggers run natively. |
| **Motion Blur** | Full-screen backbuffer motion blur | **Partially supported** | Automatically disabled (`0x009017DC`) during 2P rendering to prevent cross-view ghosting; restored on return to 1P/menus. |
| **Memory Headroom** | Heavy HD texture / multi-car packs alongside 2P pools | **Partially supported** | Stock `speed.exe` lacks `LARGE_ADDRESS_AWARE` (2 GB VA limit); keep `CarMemoryPoolKB = 82768` (or `65536`) or apply a 4GB LAA patch. |
| **Input & UI** | Native `Options -> Controls`, XInput (`0..3`) + USB DirectInput8 (`10..13`), dual keyboard, hot-plug radar & toasts | **Experimentally implemented** | Automatic partner slot swap prevents one pad controlling both cars; hot-plug toasts work mid-game. |
| **Save Isolation** | Per-profile `coop_career.sav` + `.bak` + vanilla `BuildProfileSaveBuffer` guard | **Implemented** | Keeps Player 2 cars/cash out of vanilla `Documents\NFS Most Wanted\<Profile>\` files. |
| **Hardware & OS Matrix** | Multi-GPU matrix, all 6 race modes systematically, Wine/Proton/Linux, automated D3D9 test harness | **Not verified / Planned** | Automated unit tests do not drive live D3D9/controllers; Wine/Proton is **Not verified**; UI regression harness is **Planned**. |

See [`docs/FEATURE_MATRIX.md`](docs/FEATURE_MATRIX.md) for the complete subsystem breakdown.

---

## 3. Screenshots

> **[Screenshot Placeholder]** — No screenshot image files are currently committed inside this source repository. Once showcase captures are added under a repository folder (for example `docs/images/`), embed them here:
> - `[Placeholder 1]` Career Free Roam Split Screen (Top P1 / Bottom P2 viewports with dual minimaps & racer/police blips)
> - `[Placeholder 2]` Simultaneous Split-Screen Car Select / Car Lot / Customize Shop
> - `[Placeholder 3]` Co-op Police Pursuit with Shared Heat & Partner Evade / Rescue Banner
> - `[Placeholder 4]` Native `Options -> Controls` with Live `DETECTED CONTROLLERS` Panel & Hot-Plug Toast

While running the mod, press **`F12`** or **`PrintScreen`** (or `Win + Shift + S` with `BorderlessWindowed = 1`) to capture screenshots directly to `Documents\NFS Most Wanted\Screenshots\` and the Windows Clipboard.

---

## 4. Compatibility

| Component / Mod | Status | Notes |
|---|---|---|
| **NFSMW (2005) PC v1.3 (`speed.exe`)** | **Supported** | Exact size `6,029,312` bytes, `EntryPoint = 0x007C4040`. SafeDisc-encrypted or v1.2 EXEs are cleanly skipped by `VersionGuard`. |
| **NFSMW PC v1.3 + 4GB / LAA flag** | **Supported (Recommended for heavy mods)** | `VersionGuard` accepts both `LAA=False` and `LAA=True` v1.3 binaries. |
| **Ultimate ASI Loader (`dinput8.dll`)** | **Required** | Place `dinput8.dll` next to `speed.exe` and keep `NFSMWCoopCareer.asi` inside `scripts\` only. |
| **NFSMW Extra Options (`NFSMWExtraOptions.asi`)** | **Observed Compatible** | `HookManager::HookCall` chains `E8` detours; keep `ExperimentalSplitScreenFix = 0` in ExtraOptions. |
| **ThirteenAG Widescreen Fix** | **Designed Compatible (Not systematically verified)** | `CameraManager` layers split-screen scaling after `eViewPlatInterface::CalcMatrices`. |
| **`XtendedInput.asi`** | **Known Conflict** | Duplicates or overrides native `IOModule` / XInput bindings. Disable `XtendedInput` when using this mod. |
| **Wine / Proton / Steam Deck** | **Not verified** | Built for native Windows 10/11 Win32 + D3D9 + DWM borderless composition. |

Full technical details: [`docs/COMPATIBILITY.md`](docs/COMPATIBILITY.md) and [`docs/ENGINE_COMPATIBILITY.md`](docs/ENGINE_COMPATIBILITY.md).

---

## 5. Requirements

### End Users (Playing the Mod)
- **Game:** *Need for Speed: Most Wanted (2005)* PC **v1.3** (`speed.exe`, `6,029,312` bytes).
- **OS:** Windows 10 or Windows 11 (x86/x64 desktop; runs as a 32-bit Win32 DLL).
- **ASI Loader:** [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) (`dinput8.dll` x86) placed alongside `speed.exe`.
- **Input:** 1–2 gamepads (XInput and/or DirectInput8 USB) and/or 1 shared PC keyboard.

### Developers (Building from Source)
- **Compiler:** Visual Studio 2022 or newer with **Desktop development with C++** (MSVC **x86** 32-bit toolset + Windows 10/11 SDK).
- **Build Tools:** CMake `3.20+` and Ninja (or NMake, bundled with Visual Studio).

---

## 6. Installation

> **Important:** Back up `%USERPROFILE%\Documents\NFS Most Wanted\` before installing any mod or save utility.

### Option A: Prebuilt Release Package (GitHub Releases)
> **Note:** Prebuilt release archives (`CoopCareerMod.zip`) are published on the GitHub **Releases** page and are **not** committed inside this Git source repository.

1. Download **`CoopCareerMod.zip`** from the GitHub Release page for `v1.6.0`.
2. Verify `dinput8.dll` (Ultimate ASI Loader x86) is in your NFSMW game root folder next to `speed.exe`.
3. Extract **`CoopCareerMod.zip`** so these files sit inside `<NFSMW>\scripts\`:
   - `scripts\NFSMWCoopCareer.asi`
   - `scripts\NFSMWCoopCareer.ini`
   - `scripts\NFSMWCoopCareer_Controls.ini`
4. Ensure there is **no** duplicate `NFSMWCoopCareer.asi` in `<NFSMW>\` root.
5. Launch `speed.exe` and verify `scripts\NFSMWCoopCareer.log` shows `Version check PASSED` and `All subsystems initialized cleanly`.

### Option B: Build & Install Directly from This Repository
From `SOURCE_CODE\`:
```bat
BUILD_AND_INSTALL.bat
```
What [`BUILD_AND_INSTALL.bat`](BUILD_AND_INSTALL.bat) and [`Install-NFSMWCoopCareer.ps1`](Install-NFSMWCoopCareer.ps1) actually do:
1. Invoke [`build.bat`](build.bat) to compile `build\NFSMWCoopCareer.asi` and `build\CoopCoreTests.exe` (Win32 x86 Release).
2. Run `build\CoopCoreTests.exe` against your `speed.exe` (aborts installation with zero copied files if any check fails).
3. Remove any stray `<NFSMW>\NFSMWCoopCareer.asi` in the game root.
4. Copy `NFSMWCoopCareer.asi` to `<NFSMW>\scripts\`, and copy `config\NFSMWCoopCareer.ini` and `config\NFSMWCoopCareer_Controls.ini` **only if they do not already exist** in `scripts\` (preserving your custom settings).
5. Populate local `dist\` with `NFSMWCoopCareer.asi` and `NFSMWCoopCareer.ini`.

See [`docs/INSTALL_GUIDE.md`](docs/INSTALL_GUIDE.md) for upgrade, `COOPALL` save, and release-packaging instructions.

---

## 7. Configuration

Settings live in `scripts\NFSMWCoopCareer.ini` (template: [`config/NFSMWCoopCareer.ini`](config/NFSMWCoopCareer.ini)). Defaults below match [`src/core/ConfigurationManager.h`](src/core/ConfigurationManager.h):

| Section | Key | Default | Description |
|---|---|---|---|
| `[General]` | `Enabled` | `1` | Master mod enable (`1` / `0`) |
| `[General]` | `AutoEnableCoopCareer` | `1` | Auto-start 2P split screen in Career mode |
| `[General]` | `DebugLog` | `1` | Detailed diagnostic logging to `scripts\NFSMWCoopCareer.log` |
| `[General]` | `SessionName` | `DefaultCoop` | Fallback Co-op Career folder under `Documents\NFS Most Wanted\CoopCareer\` |
| `[SplitScreen]` | `BorderlessWindowed` | `1` | DWM borderless fullscreen (`1` enables screenshots & Alt+Tab) |
| `[SplitScreen]` | `ScreenshotKey` | `123` | Virtual-Key decimal (`123 = F12`; `PrintScreen` also works) |
| `[SplitScreen]` | `DividerPixels` | `2` | Horizontal center divider height (`0..16`) |
| `[SplitScreen]` | `ViewWidening` | `0.25` | Half-height projection ratio (`0.0..1.0`) |
| `[SplitScreen]` | `SeparateMinimaps` | `1` | Independent P1 & P2 minimaps with live racer/cop blips |
| `[SplitScreen]` | `MinimapScale` | `0.80` | Minimap scale in each viewport (`0.35..1.35`) |
| `[SplitScreen]` | `AllowMotionBlur` | `0` | Motion blur in 2-pass split screen (`0` prevents ghosting) |
| `[SplitScreen]` | `PerPlayerReflections` | `0` | Refresh env-map reflections per player pass (`0` recommended) |
| `[SplitScreen]` | `CarMemoryPoolKB` | `82768` | Dual car loader pool in KB (`50000..131072`) |
| `[Input]` | `Player1Device` | `0` | `0..3` = XInput Slot, `10..13` = USB Direct Slot, `-1` = Keyboard Only |
| `[Input]` | `Player2Device` | `1` | `0..3` = XInput Slot, `10..13` = USB Direct Slot, `-1` = Keyboard Only |
| `[Input]` | `Player1KeyboardFallback` | `1` | Keep P1 keyboard active if P1 controller is unplugged |
| `[Input]` | `Player2KeyboardFallback` | `1` | Keep P2 keyboard active if P2 controller is unplugged |
| `[Input]` | `SharedMenuControl` | `1` | Allow both players' inputs to navigate menus |
| `[Input]` | `StickDeadzone` | `7849` | Analog thumbstick deadzone (`0..30000`) |
| `[Input]` | `TriggerThreshold` | `30` | Analog trigger threshold (`0..250`) |
| `[Input]` | `ShopSwitchPlayerKey` | `9` | Legacy fallback shop toggle key (`9 = TAB`; shops run simultaneously) |
| `[Input]` | `ManualRegroupKey` | `119` | Hold 1s in Free Roam to regroup P2 (`119 = F8`, `0` = Off) |
| `[CoopCareer]` | `Player2StartingCash` | `35000` | Initial P2 cash for brand-new profiles |
| `[CoopCareer]` | `Player2DefaultCar` | `punto` | Fallback P2 model if `Player2CopyP1IfUnowned = 0` |
| `[CoopCareer]` | `Player2CopyP1IfUnowned` | `1` | Spawn P2 driving a copy of P1's car until P2 buys one |
| `[CoopCareer]` | `FullRewardEachPlayer` | `1` | Pay full Career event cash reward to both players |
| `[CoopCareer]` | `MaxAIRacers` | `4` | Max AI racers alongside P1 & P2 (`0..6`) |
| `[CoopCareer]` | `BossExtraHelperAI` | `0` | `0` = Pure P1+P2 vs Boss, `1` = Boss + 1 helper AI |
| `[CoopCareer]` | `PartnerFinishGraceSeconds` | `45` | Grace window for partner to cross finish line |
| `[CoopCareer]` | `DistanceNoticeMeters` | `450` | Separation threshold for Free Roam HUD distance notice |
| `[Pursuit]` | `EnableCoopPursuits` | `1` | Enable dual-player Career pursuits |
| `[Pursuit]` | `SharedHeat` | `1` | Sync Heat level between P1 & P2 |
| `[Pursuit]` | `SharedTeamBust` | `1` | `1` = Either player busted busts both together; `0` = Off |

---

## 8. Controls

Bindings are stored in `scripts\NFSMWCoopCareer_Controls.ini` (template: [`config/NFSMWCoopCareer_Controls.ini`](config/NFSMWCoopCareer_Controls.ini)) and editable in-game via **`Options -> Controls`** (or **`Pause -> Options -> Controls`**).

### In-Game `Options -> Controls` Actions
- **`<` / `>`** or **`TAB`**: Switch profile (`Keyboard - Player 1`, `Keyboard - Player 2`, `Controller - Player 1`, `Controller - Player 2`)
- **`Enter` / Mouse Click**: Rebind selected action
- **`[1]` Defaults** / **`[2]` Clear** / **`[Esc]` Done**
- **`[3]` Slot**: Cycle `XInput Slot 0..3` -> `USB Direct 0..3` -> `Controller OFF`
- **`[4]` Detect Pad**: Press any button on a gamepad to bind that slot cleanly (auto-swaps with partner to guarantee zero collision)

### Default Keyboard & Controller Bindings (from [`config/NFSMWCoopCareer_Controls.ini`](config/NFSMWCoopCareer_Controls.ini))

| Action | P1 Keyboard | P2 Keyboard | P1 & P2 Controller (XInput) |
|---|---|---|---|
| **Gas / Brake** | `Up` / `Down` | `W` / `S` *(Sec: `Num 8` / `Num 5`)* | `RT` / `LT` |
| **Steer Left / Right** | `Left` / `Right` | `A` / `D` *(Sec: `Num 4` / `Num 6`)* | `LS Left` / `LS Right` *(+ D-Pad)* |
| **Handbrake** | `Space` | `F` *(Sec: `Num 0`)* | `A` |
| **Speedbreaker** | `Right Ctrl` *(Sec: `X`)* | `E` *(Sec: `Num +`)* | `X` |
| **Nitrous** | `Left Shift` *(Sec: `N`)* | `Q` *(Sec: `Right Shift`)* | `B` |
| **Shift Down / Up** | `Left Ctrl` / `Right Alt` | `Z` / `C` | `LB` / `RB` |
| **Reset Car** | `R` | `G` | `Back` |
| **Engage Event** | `Enter` | `Y` | `D-Pad Up` |
| **Blacklist / SMS** | `B` | `U` | `D-Pad Down` |
| **Pad Left / World Map / Skip Music** | `M` / `9` / `T` | *(Unbound)* | *(Unbound)* |
| **Camera / Look Back / Pull Back Cam** | `V` / `L` / `P` | `I` / `K` / `O` | `Y` / `RS` / *(Unbound)* |

**Global Mod Hotkeys:** `F12` / `PrintScreen` = Screenshot capture | `F8` *(hold 1s in Free Roam)* = Regroup Player 2 near Player 1.

---

## 9. Save System and Backup Behavior

- **Vanilla Save Isolation:** Your vanilla NFSMW profiles in `Documents\NFS Most Wanted\<Profile>\<Profile>` track Career Blacklist progression and Player 1's vanilla state. `Hook_BuildProfileSaveBuffer` (`0x0058FD10`) restores Player 1 cleanly before every vanilla save write so Player 2's garage and cash do not corrupt vanilla saves.
- **Co-op Save Location:** `Documents\NFS Most Wanted\CoopCareer\<ProfileName>\coop_career.sav` (falls back to `<SessionName>` = `DefaultCoop` if no active profile alias is detected).
- **Atomic Write & `.bak` Backup Rotation:** `SaveManager::SaveToPath` writes to `<primary>.tmp`, rotates an existing valid file to `<primary>.bak`, and replaces the primary atomically via `MoveFileExA`. On load, if the primary is missing or fails size/magic/schema/CRC32 validation, `SaveManager` attempts `<primary>.bak` automatically.
- **Optional `COOPALL` Save Generator:** GitHub Releases may bundle a pre-generated `Optional_Save_COOPALL\` starter save; from this repository you can generate one locally from an existing v1.3 save using [`tools/New-BossCoopSave.ps1`](tools/New-BossCoopSave.ps1):
  ```powershell
  powershell -ExecutionPolicy Bypass -File tools\New-BossCoopSave.ps1 -Template "$env:USERPROFILE\Documents\NFS Most Wanted\YOURSAVE\YOURSAVE" -Name MYCOOP -Cash 99999999 -Force
  ```

See [`docs/SAVE_FORMAT.md`](docs/SAVE_FORMAT.md) for the exact binary header and payload specification.

---

## 10. Known Issues

1. **32-Bit 2 GB Virtual Address Space (`LARGE_ADDRESS_AWARE = False`):** Stock `speed.exe` v1.3 is capped at 2 GB VA. Heavy texture packs combined with 2P rendering can exhaust memory; keep `CarMemoryPoolKB = 82768` (or lower to `65536`) or apply a 4GB LAA patch.
2. **Prologue Remains 1-Player by Design:** Razor's M3 GTR prologue and Mia's first Car Lot tutorial (Blacklist Bin 16) run in 1P so scripted NIS/FMV triggers work properly; Co-op activates once the profile owns a Career car.
3. **Motion Blur Disabled in Split Screen:** Full-screen motion blur (`0x009017DC`) is forced off during 2-pass rendering to prevent cross-player ghosting.
4. **`XtendedInput` Conflict:** Do not load `XtendedInput.asi` alongside `NFSMWCoopCareer.asi`.
5. **Unverified Matrices:** Broad hardware/GPU/driver combinations, full #15 -> #1 end-to-end playthroughs, and Wine/Proton remain pending verification.
6. **Test Runner Banner String:** [`tests/CoopCoreTests.cpp`](tests/CoopCoreTests.cpp#L1174) prints `v1.1.0` in its console header despite testing Stage 1–11 v1.6.0 logic (not modified during documentation-only revision).

See [`docs/KNOWN_ISSUES.md`](docs/KNOWN_ISSUES.md).

---

## 11. Troubleshooting

- **Mod does not load / game stays 1-player:** Confirm `dinput8.dll` is next to `speed.exe`, `speed.exe` is English PC v1.3 (`6,029,312` bytes), and only one copy of `NFSMWCoopCareer.asi` exists in `scripts\`. Check `scripts\NFSMWCoopCareer.log`.
- **One controller moves both cars or binds wrong slot:** Open `Options -> Controls`, switch to `Controller - Player 1` or `Controller - Player 2`, press **`[4]`** (Detect Pad) and tap a button on the desired gamepad, or press **`[3]`** to switch between `XInput Slot 0..3` and `USB Direct 0..3`.
- **Screen flickers / overlay capture fails:** Verify `BorderlessWindowed = 1` in `scripts\NFSMWCoopCareer.ini`. If using another display wrapper mod that forces exclusive fullscreen, set `BorderlessWindowed = 0`.
- **Crash occurs during play:** Inspect `scripts\NFSMWCoopCareer.log` — `CrashDiagnostics` writes exception address, registers, VA headroom, frame/pass counters, and stack dump automatically.

---

## 12. Uninstallation

1. Close *Need for Speed: Most Wanted*.
2. Delete from `<NFSMW>\scripts\`:
   - `NFSMWCoopCareer.asi`
   - `NFSMWCoopCareer.ini`
   - `NFSMWCoopCareer_Controls.ini` *(if present)*
   - `NFSMWCoopCareer.log` *(if present)*
3. If an older manual install placed `NFSMWCoopCareer.asi` in `<NFSMW>\` root, delete it too.
4. **Your saves are NOT deleted automatically:** `Documents\NFS Most Wanted\CoopCareer\` and all vanilla saves in `Documents\NFS Most Wanted\` stay untouched unless you delete them manually.

See [`docs/UNINSTALL_GUIDE.md`](docs/UNINSTALL_GUIDE.md) for complete steps (including cleaning local `build\`/`dist\` directories).

---

## 13. Building from Source

```bat
BUILD_AND_INSTALL.bat
```

Or step-by-step from a Developer Command Prompt for VS (x86):
```bat
call build.bat
build\CoopCoreTests.exe "D:\Games\NFSMW\speed.exe"
```

Manual CMake invocation (x86 / Win32 only — 64-bit builds are rejected by [`CMakeLists.txt`](CMakeLists.txt)):
```bat
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat" x86
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
build\CoopCoreTests.exe "D:\Games\NFSMW\speed.exe"
```

After running `BUILD_AND_INSTALL.bat` (or `Install-NFSMWCoopCareer.ps1`), `dist\` contains `NFSMWCoopCareer.asi` and `NFSMWCoopCareer.ini` if you wish to assemble a local ZIP archive alongside `config\NFSMWCoopCareer_Controls.ini` and docs.

---

## 14. Testing

- **Automated Test Suite Source:** [`tests/CoopCoreTests.cpp`](tests/CoopCoreTests.cpp) (14 check blocks covering unit logic + static `speed.exe` v1.3 PE/byte-signature audits).
- **Important Honesty Note:** No binaries were compiled or executed during the `2026-12-02` documentation revision (`build\CoopCoreTests.exe` is not committed in the repository). The **743 passed, 0 failed, 0 skipped** v1.6.0 result recorded in [`CHANGELOG.md`](CHANGELOG.md) is a **previously reported automated test result** from prior build verification, while live Direct3D 9 rendering, hardware controllers, and full campaign playthroughs require interactive testing on Windows.
- Full breakdown of verified vs. previously reported vs. pending verification items: [`docs/TEST_REPORT.md`](docs/TEST_REPORT.md).

---

## 15. Credits and Third-Party Notices

Full license texts and attributions are in [`THIRD-PARTY-NOTICES.txt`](THIRD-PARTY-NOTICES.txt):
- **MinHook** (`BSD 2-Clause`) — `extern/minhook` API hooking library
- **NFS_MW_SplitScreenMOD** (`MIT`) — foundational NFSMW PC split-screen research
- **nfs-most-wanted-together** (`MIT`) — co-op Career & pursuit synchronization research
- **nfsmw-2005-re / nfsmw-2005-sdk** (`BSD 3-Clause`) — reverse-engineered NFSMW v1.3 structures & addresses

---

## 16. License

Released under the **MIT License** — see [`LICENSE`](LICENSE).

---

## 17. Contributing

1. Fork the repository and create a topic branch for your change.
2. Follow the C++17 Win32 x86 build setup in [Section 13](#13-building-from-source) and run `CoopCoreTests.exe` against unmodified PC v1.3 `speed.exe`.
3. Never commit copyrighted Electronic Arts game files (`speed.exe`, `.bun`, `.fng`, audio/video assets) or personal save files.
4. When filing bug reports, attach `scripts\NFSMWCoopCareer.log`, your `NFSMWCoopCareer.ini`, installed ASI list, GPU/OS details, and exact reproduction steps.

---

## 18. Disclaimer

This project is an **unofficial, fan-made, open-source community modification** and is **not** affiliated with, endorsed by, or supported by Electronic Arts Inc. or EA Black Box. You must own a legitimate copy of *Need for Speed: Most Wanted* (2005) PC v1.3 to use this mod. Provided "AS IS" without warranty of any kind; always back up your save files (`Documents\NFS Most Wanted\`) before installing or testing modifications.
