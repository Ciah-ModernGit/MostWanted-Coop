# NFSMW Co-op Career Split Screen (`v1.6.0`)

A native Win32 x86 C++17 ASI modification (`NFSMWCoopCareer.asi`) for **Need for Speed: Most Wanted (2005) — PC Version 1.3 (`speed.exe`)**.

This mod transforms the PC release of *Need for Speed: Most Wanted* (which originally lacks local split-screen and cooperative Career support) into a complete **2-Player Local Horizontal Split-Screen Co-op Career** experience directly inside the original Direct3D 9 engine — complete with **Career Free Roam**, **all Race modes**, **Blacklist #15–#1 Boss Battles**, **Unbiased Dual-Player Police Pursuits with Shared Team Bust**, **Native Split-Screen Car Select Garage**, **Isolated P1/P2 Saves & Cash**, **XInput + USB DirectInput8 Controller Slot Management with PS5-Style Hot-Plug Notifications**, and **Borderless Fullscreen Screenshot Support**.

---

## Table of Contents

1. [Requirements](#1-requirements)
2. [Quick Installation (`CoopCareerMod.zip`)](#2-quick-installation-coopcareermodzip)
3. [How Co-op Gameplay Works](#3-how-co-op-gameplay-works)
4. [Split-Screen Car Select & Dual Garage](#4-split-screen-car-select--dual-garage)
5. [Controls, Two-Controller Setup & Hot-Plug Guide](#5-controls-two-controller-setup--hot-plug-guide)
6. [Optional `COOPALL` All-Cars 0% Blacklist Save](#6-optional-coopall-all-cars-0-blacklist-save)
7. [Screenshots & Borderless Fullscreen](#7-screenshots--borderless-fullscreen)
8. [Save Data Architecture](#8-save-data-architecture)
9. [Complete `NFSMWCoopCareer.ini` Reference](#9-complete-nfsmwcoopcareerini-reference)
10. [Building from Source (`source.zip`)](#10-building-from-source-sourcezip)
11. [Known Issues & Compatibility](#11-known-issues--compatibility)
12. [Screenshots & Capture](#12-screenshots--capture)
13. [Architecture, License & Credits](#13-architecture-license--credits)

---

## 1. Requirements

- **Need for Speed: Most Wanted (2005) — PC v1.3** (`speed.exe`, exact size `6,029,312` bytes, EntryPoint `0x007C4040`).
  > The plugin validates `speed.exe` at boot via `VersionGuard`; unsupported executables are safely skipped without patching memory.
- **ASI Loader (`dinput8.dll`)** in your NFSMW installation root (e.g., ThirteenAG's **Ultimate ASI Loader** x86).
- **Windows 10 / 11** (uses native D3D9, XInput `xinput1_4.dll` / `xinput1_3.dll` / `xinput9_1_0.dll`, and DirectInput8 `dinput8.dll`).

---

## 2. Quick Installation (`CoopCareerMod.zip`)

1. Make sure you have an **ASI Loader (`dinput8.dll`)** in your NFSMW game folder (next to `speed.exe`).
   - Check if `dinput8.dll` and a `scripts\` folder already exist in `D:\Games\NFSMW\` (or your install path).
2. Extract **`CoopCareerMod.zip`** directly into your **Need for Speed: Most Wanted** root folder:
   - `scripts\NFSMWCoopCareer.asi`
   - `scripts\NFSMWCoopCareer.ini`
   - `scripts\NFSMWCoopCareer_Controls.ini`
   - `Optional_Save_COOPALL\` *(optional starter save — see [Section 6](#6-optional-coopall-all-cars-0-blacklist-save))*
3. Launch **`speed.exe`**.
   - Check `scripts\NFSMWCoopCareer.log` to confirm `Version check PASSED` and `All subsystems initialized cleanly`.
4. Load or start a **Career** profile and jump straight into **Free Roam** or any **Career Event** — 2-player top/bottom split screen activates automatically!

---

## 3. How Co-op Gameplay Works

### Two-Camera Top/Bottom Split Screen
- **Player 1** is always on the **Top Half** (`eView[1]`, `HUD_Player1.fng`, P1 minimap).
- **Player 2** is always on the **Bottom Half** (`eView[2]`, `HUD_Player2.fng`, P2 minimap).
- Automatically mounts `Global\InGameSplitScreen.bun`, configures 2-player `TrackStreamer`, dual audio listeners, and renders **independent per-player minimaps** (`SeparateMinimaps = 1`) showing live AI racers and alternating flashing red/blue police blips.

### Career Free Roam, Races & Blacklist #15 -> #1 Bosses
- **Free Roam & Location Triggers**: Both players spawn neatly **side-by-side** (`3.3m` apart) and drive simultaneously anywhere in Rockport without forced tethering. Either player can trigger **Safe Houses, Car Lots, Customize Shops, and Race Events** using Co-op Mutual Consent (drive both cars into the marker or both agree on screen). If players drift far apart (beyond `DistanceNoticeMeters = 450`), a subtle distance banner appears. Player 1 can hold **`[F8]`** for 1 second in Free Roam to regroup Player 2 behind them.
- **Career Events**: Circuit, Sprint, Drag, Speedtrap, Tollbooth, and Lap Knockout events line up AI / Blacklist Boss racers on the front rows while Player 1 and Player 2 start **side-by-side in the back row** of the 2-wide starting grid (`MaxAIRacers = 4`).
- **Blacklist Boss Duels & Multi-Race Progression**: Preserves the genuine Blacklist Boss AI (**Sonny** #15 through **Razor** #1) so **Player 1 + Player 2 race together against the Boss**. Whenever **either Player 1 or Player 2** finishes **1st**, the team wins and advances cleanly through all Boss challenge races to Rival Defeat / Pink Slip.
- **Cooperative Team Victory**: If **either** Player 1 or Player 2 finishes **1st overall**, the team wins the event and both players earn independent Career cash rewards (`FullRewardEachPlayer = 1`).
- **Quick Race Split-Screen**: Also adds a native **Split Screen** entry directly inside Quick Race alongside Quick Race Custom Race.

### Cooperative Police Pursuits, Shared Team Bust & Both-Must-Evade Rule
- Police actively pursue **both** Player 1 and Player 2 fairly without favoring only Player 1 (`EnableCoopPursuits = 1`, unbiased proximity retargeting, dual `AIPursuit` sync, per-player `View(2)` spawn camera, and roadblock handoff), with bounded police reinforcements so escapes can always complete.
- **Shared Heat (`SharedHeat = 1`)**: Escalating heat affects both players together.
- **Both-Must-Evade Garage Lock**: If one player evades the police first, that player roams freely while Safe Houses / Shops stay locked until **both** players have evaded.
- **Shared Team Bust (`SharedTeamBust = 1` default)**: If **either** Player 1 or Player 2 gets busted by Rockport PD, **both** players get busted together! Whenever your partner is close to being busted (`>= 52%`), your HUD flashes `! HELP PLAYER X - ALMOST BUSTED !` so you can ram the police off them.

---

## 4. Split-Screen Car Select, Car Lot & Simultaneous Customize Shop

When entering **Safe House -> Select Car**, **Car Lot**, or **Customize Shop** in Co-op Career:
- The screen automatically runs in **Top (Player 1)** / **Bottom (Player 2)** Split Screen simultaneously — **no `[TAB]` switching required**:
  - **Car Select & Car Lot (`Car_Select.fng`)**: Both players browse, select, or purchase their own independent cars using their own cash wallets and lock in (`READY`) together.
  - **Simultaneous Customize Shop (`SplitCustomizeShop`)**: Both players simultaneously tune **Performance** (7 slots + Junkman), **Parts** (5 slots), and **Visuals** (6 slots) on their own cars with live 3D garage previews and dual Exit confirmation.
- Player 1's vanilla save is automatically protected (`Hook_BuildProfileSaveBuffer` restores P1 cleanly before every vanilla autosave) so P2's cars and cash never leak into P1's vanilla file.

---

## 5. Controls, Two-Controller Setup & Hot-Plug Guide

Vehicle controls, controller backend selection (`XInput` vs `USB Direct`), and per-player keyboard remapping are built directly into NFSMW's native **`Options -> Controls`** menu (and **In-Game `Pause -> Options -> Controls`**).

### Navigating `Options -> Controls`

| Input | Action in Controls Menu |
|---|---|
| **`<` / `>`** arrows or **`[TAB]`** | Cycle profile: `Keyboard - Player 1` -> `Keyboard - Player 2` -> `P1: <Slot>` -> `P2: <Slot>` |
| **`Enter`** or **Mouse Click** | Capture new key, XInput button/stick/trigger, or USB Direct button/POV/axis for the selected row |
| **`[1]`** | Reset currently active profile to defaults |
| **`[2]`** or **`Delete`** | Clear selected binding slot |
| **`[3]`** *(Controller tabs only)* | Cycle controller slot: `XInput Slot 0..3` -> `USB Direct 0..3` -> `Controller OFF` |
| **`[4]`** *(Controller tabs only)* | **Auto-Detect Pad**: press any button on the desired gamepad to bind that exact slot to the player |
| **`Esc` / `Backspace`** | Cancel capture / return to Options |

### Live Controller Radar & Zero-Collision Guarantee
- While inside **Controls**, the top-right **DETECTED CONTROLLERS** panel lists every connected **XInput** and **USB Direct** gamepad live along with its assignment badge:
  - **`[P1]`** *(Gold)* = Owned exclusively by Player 1
  - **`[P2]`** *(Blue)* = Owned exclusively by Player 2
  - **`[FREE]`** *(Green)* = Plugged in and available
- **Anti-Collision Isolation**:
  - Player 1 reads **only** `Player1Device`; Player 2 reads **only** `Player2Device`.
  - Assigning P1 to a slot already used by P2 **automatically swaps** their slots (`AssignPlayerControllerSlot`), making it impossible for one controller button press to drive both cars.
  - XInput devices exposed through both APIs are automatically deduplicated from USB DirectInput8 so they never appear twice.
  - Keyboard fallback is also isolated per player (`Player 1 Keyboard` <-> P1, `Player 2 Keyboard` <-> P2).

### Plug & Play Hot-Plug (PS5-Style Notifications)
- You do **not** need to restart NFSMW when plugging or unplugging a gamepad!
- Plugging in or disconnecting any XInput (`0..3`) or USB Direct (`0..3`) controller mid-game triggers a **PS5-style slide-in toast notification** in the top-right corner displaying:
  - Controller connection/disconnection state
  - Exact slot (`XInput Slot X` or `USB Direct X`) and hardware name
  - Assignment status (**Gold = Player 1**, **Blue = Player 2**, **Green = Free / Ready**, **Red = Disconnected + Keyboard Fallback**)

### Default Control Layout

#### Player 1 Keyboard Defaults *(Customizable in-game)*
| Action | Primary | Secondary |
|---|---|---|
| Accelerate / Brake | `Up Arrow` / `Down Arrow` | — |
| Steer Left / Right | `Left Arrow` / `Right Arrow` | — |
| Handbrake / Nitrous | `Space` / `Left Shift` | `N` (Nitrous) |
| Speedbreaker / Reset | `Right Ctrl` / `R` | `X` (Speedbreaker) |
| Shift Down / Up | `Left Ctrl` / `Right Alt` | — |
| Camera / Look Back | `V` / `L` | — |

#### Player 2 Keyboard Defaults *(Customizable in-game — zero conflict on 1 keyboard)*
| Action | Primary | Secondary |
|---|---|---|
| Accelerate / Brake | `W` / `S` | `Num 8` / `Num 5` |
| Steer Left / Right | `A` / `D` | `Num 4` / `Num 6` |
| Handbrake / Nitrous | `F` / `Q` | `Num 0` / `Right Shift` |
| Speedbreaker / Reset | `E` / `G` | `Num +` |
| Shift Down / Up | `Z` / `C` | — |
| Camera / Look Back | `I` / `K` | — |

#### Controller Defaults (XInput / USB Direct)
| Action | XInput Default | USB Direct Default Mapping |
|---|---|---|
| Accelerate / Brake | `RT` / `LT` | `Button 8` / `Button 7` *(remappable to `Axis Z` / `Button 1..16`)* |
| Steer Left / Right | `LS Left` / `LS Right` (+ `D-Pad`) | `LS X` / `D-Pad` |
| Handbrake / Nitrous | `A Button` / `B Button` | `Button 1` / `Button 2` |
| Speedbreaker / Camera | `X Button` / `Y Button` | `Button 3` / `Button 4` |
| Shift Down / Up | `LB` / `RB` | `Button 5` / `Button 6` |
| Split Car Select Ready | `A Button` (Unlock: `B Button`) | `Button 1` or `Button 3` (Unlock: `Button 2` / `Button 4`) |

#### Global Hotkeys
- **`F12` / `PrintScreen`**: Capture Split-Screen screenshot to Windows Clipboard + `Documents\NFS Most Wanted\Screenshots\`.
- **`TAB`**: Cycle player/device tabs in `Options -> Controls`.
- **`F8`** *(hold 1s in Free Roam)*: Regroup Player 2 near Player 1.

---

## 6. Optional `COOPALL` All-Cars 0% Blacklist Save

`CoopCareerMod.zip` includes `Optional_Save_COOPALL\` if you want to jump straight into Free Roam / Sonny #15 with every car unlocked for both players:

- **Blacklist Progress**: **0%** (Blacklist #15 **Sonny**, past the D-Day prologue).
- **Cash**: **`$99,999,999`** for **Player 1** AND **`$99,999,999`** for **Player 2**.
- **Cars**: **54 Career-owned vehicles** for **BOTH Player 1 and Player 2** (BMW M3 GTR + all 14 Blacklist Boss pink-slip cars + 32 dealership Stock cars + 7 Bonus/Collector's Edition cars).

### To Install `COOPALL`
1. Copy both folders inside `Optional_Save_COOPALL\NFS Most Wanted\`:
   - `COOPALL\` -> `Documents\NFS Most Wanted\COOPALL\`
   - `CoopCareer\COOPALL\` -> `Documents\NFS Most Wanted\CoopCareer\COOPALL\`
2. Launch the game and load alias **`COOPALL`**.

*(Advanced)* You can also generate a fresh all-car save from any existing profile save using `New-BossCoopSave.ps1`:
```powershell
powershell -ExecutionPolicy Bypass -File New-BossCoopSave.ps1 -Template "$env:USERPROFILE\Documents\NFS Most Wanted\YOURSAVE\YOURSAVE" -Name MYCOOP -Cash 99999999 -Force
```

---

## 7. Screenshots & Borderless Fullscreen

By default, `[SplitScreen] BorderlessWindowed = 1` enables DWM-composited borderless fullscreen so standard capture tools (`Win + Shift + S`, `PrintScreen`, Xbox Game Bar, OBS) capture cleanly without black screens. Pressing **`F12`** or **`PrintScreen`** also writes a lossless `.bmp` directly to `Documents\NFS Most Wanted\Screenshots\` and copies the image to your Windows Clipboard.

---

## 8. Save Data Architecture

Your original NFSMW profiles are never overwritten or polluted by Player 2's state:

| File | Purpose |
|---|---|
| `Documents\NFS Most Wanted\<Profile>\<Profile>` | Standard NFSMW v1.3 vanilla save (tracks Blacklist progress + Player 1) |
| `Documents\NFS Most Wanted\CoopCareer\<Profile>\coop_career.sav` | Isolated Co-op save storing Player 1 & Player 2 garages, cash wallets, car customizations, and co-op stats (CRC32-verified with automatic `.bak` backup) |
| `scripts\NFSMWCoopCareer.ini` | Global mod settings, split-screen tuning, and controller slot assignments (`Player1Device`, `Player2Device`) |
| `scripts\NFSMWCoopCareer_Controls.ini` | Persisted per-player button & key bindings (`[Player1Controller]`, `[Player2Controller]`, `[Player1Keyboard]`, `[Player2Keyboard]`) |

---

## 9. Complete `NFSMWCoopCareer.ini` Reference

| Section | Key | Default | Description |
|---|---|---|---|
| `[General]` | `Enabled` | `1` | Master mod enable (`1` / `0`) |
| `[General]` | `AutoEnableCoopCareer` | `1` | Auto-start 2P split screen in Career mode |
| `[General]` | `DebugLog` | `1` | Write diagnostic log to `scripts\NFSMWCoopCareer.log` |
| `[General]` | `SessionName` | `DefaultCoop` | Legacy fallback profile folder name |
| `[SplitScreen]` | `BorderlessWindowed` | `1` | DWM borderless fullscreen (`1` enables screenshots & Alt+Tab) |
| `[SplitScreen]` | `ScreenshotKey` | `123` | Virtual-Key decimal (`123 = F12`) |
| `[SplitScreen]` | `DividerPixels` | `2` | Horizontal center divider height (`0..16`) |
| `[SplitScreen]` | `ViewWidening` | `0.25` | Half-height projection width ratio (`0.0..1.0`) |
| `[SplitScreen]` | `SeparateMinimaps` | `1` | Independent P1 & P2 minimaps with live racer/cop blips |
| `[SplitScreen]` | `MinimapScale` | `0.80` | Minimap scale in each viewport (`0.35..1.35`) |
| `[SplitScreen]` | `AllowMotionBlur` | `0` | Disable motion blur in 2-pass rendering (`0` prevents ghosting) |
| `[SplitScreen]` | `PerPlayerReflections` | `0` | Refresh cube env-maps per player (`0` recommended for FPS) |
| `[SplitScreen]` | `CarMemoryPoolKB` | `82768` | Dual car loader pool size in KB (`50000..131072`) |
| `[Input]` | `Player1Device` | `0` | `0..3` = XInput Slot, `10..13` = USB Direct Slot, `-1` = Keyboard Only |
| `[Input]` | `Player2Device` | `1` | `0..3` = XInput Slot, `10..13` = USB Direct Slot, `-1` = Keyboard Only |
| `[Input]` | `Player1KeyboardFallback` | `1` | Keep P1 Keyboard active when P1 controller is disconnected |
| `[Input]` | `Player2KeyboardFallback` | `1` | Keep P2 Keyboard active when P2 controller is disconnected |
| `[Input]` | `SharedMenuControl` | `1` | Allow both players' inputs to navigate menus |
| `[Input]` | `StickDeadzone` | `7849` | Analog thumbstick deadzone (`0..30000`) |
| `[Input]` | `TriggerThreshold` | `30` | XInput trigger threshold (`0..250`) |
| `[Input]` | `ShopSwitchPlayerKey` | `9` | Legacy fallback shop toggle key (`9 = TAB`; Car Select/Car Lot/Customize Shop are simultaneous) |
| `[Input]` | `ManualRegroupKey` | `119` | Hold 1s in Free Roam to regroup P2 (`119 = F8`, `0` = Off) |
| `[CoopCareer]` | `Player2StartingCash` | `35000` | Initial P2 cash for brand-new profiles |
| `[CoopCareer]` | `Player2DefaultCar` | `punto` | Fallback P2 model if `Player2CopyP1IfUnowned = 0` |
| `[CoopCareer]` | `Player2CopyP1IfUnowned` | `1` | Spawn P2 driving a copy of P1's car if P2 owns none |
| `[CoopCareer]` | `FullRewardEachPlayer` | `1` | Pay full Career event cash reward to both players |
| `[CoopCareer]` | `MaxAIRacers` | `4` | Max AI racers alongside P1 & P2 (`0..6`) |
| `[CoopCareer]` | `BossExtraHelperAI` | `0` | `0` = Pure P1+P2 vs Boss, `1` = Boss + 1 helper AI |
| `[CoopCareer]` | `PartnerFinishGraceSeconds` | `45` | Grace window for partner to cross finish line |
| `[CoopCareer]` | `DistanceNoticeMeters` | `450` | Separation threshold for Free Roam HUD distance notice |
| `[Pursuit]` | `EnableCoopPursuits` | `1` | Enable unbiased 2-player Career pursuits |
| `[Pursuit]` | `SharedHeat` | `1` | Sync Heat level between P1 & P2 |
| `[Pursuit]` | `SharedTeamBust` | `1` | `1` = If ONE player is busted, BOTH get busted together |

---

## 10. Building from Source (`source.zip`)

### Prerequisites
- **Visual Studio 2022 / 2026** with **Desktop development with C++** (MSVC **v14x x86** 32-bit toolset + Windows 10/11 SDK)
- **CMake 3.20+** & **Ninja** (included with Visual Studio)

### Build & Run Unit Tests
From a standard command prompt or PowerShell:
```bat
cd SOURCE_CODE
BUILD_AND_INSTALL.bat
```
Or manually with CMake:
```bat
call "C:\Program Files\Microsoft Visual Studio\...\VC\Auxiliary\Build\vcvars32.bat"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\CoopCoreTests.exe "D:\Games\NFSMW\speed.exe"
```
`CoopCoreTests.exe` executes **743 automated unit checks + binary signature audits** against `speed.exe` v1.3 (`VersionGuard`, hook chaining, config & save round-trips, Split Car Select & Simultaneous Customize Shop state machines, Free Roam trigger consent, Blacklist Boss multi-race Team Victory progression, `SanitizeCareerRecords`, Stage 8 XInput/DirectInput/zero-collision logic, Stage 9 side-by-side Free Roam + 2-wide grid layout, and `0x0073B010` car skin compositor swatch bounds guard).

---

## 11. Known Issues & Compatibility

### Known Issues & Engine Constraints
1. **32-Bit 2 GB Virtual Address Space (`LARGE_ADDRESS_AWARE = False`)**: Stock `speed.exe` v1.3 has a 2 GB virtual memory limit. If using heavy HD texture mods alongside 2-player rendering, keep `CarMemoryPoolKB = 82768` (or `65536`) or apply a 4GB/LAA patch to `speed.exe`.
2. **Prologue Story Sequence (Blacklist Bin 16 Intro)**: By design, the Razor M3 GTR sabotage prologue and Mia's initial Car Lot tutorial remain in 1-player mode so scripted NIS/FMV story triggers run natively. Co-op Split Screen activates automatically once your Career profile owns its first car.
3. **Motion Blur Disabled During Active Split Screen**: Full-screen motion blur (`0x009017DC`) blends consecutive frames across Player 1 and Player 2 passes, so `SplitScreenRenderer` temporarily disables motion blur during 2P gameplay and restores it when returning to menus/1P.

See [`docs/KNOWN_ISSUES.md`](docs/KNOWN_ISSUES.md) and [`docs/ENGINE_COMPATIBILITY.md`](docs/ENGINE_COMPATIBILITY.md) for deep technical details.

### Mod Compatibility & Troubleshooting
- **Compatible**: **Ultimate ASI Loader (`dinput8.dll`)**, **NFSMW Extra Options**, and standard resolution/widescreen mods (tested alongside `NFSMWExtraOptions.asi`). If another mod overrides exclusive fullscreen behavior, set `BorderlessWindowed = 0` in `NFSMWCoopCareer.ini`.
- **Nothing loads / single-player only**: Verify `dinput8.dll` is next to `speed.exe`, `speed.exe` is v1.3 (`6,029,312` bytes), and inspect `scripts\NFSMWCoopCareer.log`.
- **Two controllers moving one car / wrong slot**: Open `Options -> Controls`, switch to `Controller - Player 1` or `Controller - Player 2` with `[TAB]`, press **`[4]`** (Auto-Detect) and tap a button on the desired gamepad, or press **`[3]`** to switch between `XInput Slot 0..3` and `USB Direct 0..3`.
- **Crash diagnostic logs**: Unhandled exceptions automatically capture CPU registers, VA memory headroom, frame/pass counters, and stack trace inside `scripts\NFSMWCoopCareer.log`.

### Uninstalling
Delete `scripts\NFSMWCoopCareer.asi`, `scripts\NFSMWCoopCareer.ini`, `scripts\NFSMWCoopCareer_Controls.ini`, and `scripts\NFSMWCoopCareer.log`. Optionally delete `Documents\NFS Most Wanted\CoopCareer\`. Your vanilla NFSMW saves remain completely untouched.

---

## 12. Screenshots & Capture

> Capture your own Split-Screen screenshots anytime using **`F12`**, **`PrintScreen`**, or **`Win + Shift + S`** (files save automatically to `Documents\NFS Most Wanted\Screenshots\`). Once published on GitHub, you can attach showcase images directly here:

- **Career Free Roam & Co-op Police Pursuits**: Top (Player 1) / Bottom (Player 2) split viewports with separate minimaps, live racer & flashing red/blue police blips, shared Heat HUD, and Partner Rescue alerts.
- **Native Split-Screen Car Select Garage**: Dual top/bottom independent 3D garage preview (`Player 1 | SELECTING` & `Player 2 | SELECTING`) with individual cash balances and live key hints.
- **Native `Options -> Controls` & Hot-Plug Radar**: Integrated `< ... >` device header (`P1: XInput Slot 0 [ON]`), live top-right **DETECTED CONTROLLERS** slot panel, `[3] Slot` / `[4] Detect Pad` bar, and PS5-style slide-in connection toast.

---

## 13. Architecture, License & Credits

- **License**: Released under the **MIT License** — see [`LICENSE`](LICENSE) and [`THIRD-PARTY-NOTICES.txt`](THIRD-PARTY-NOTICES.txt).
- **Core Architecture**: Modular Win32 x86 C++17 codebase (`src/core`, `src/player`, `src/input`, `src/render`, `src/world`, `src/garage`, `src/gameplay`, `src/ui`, `src/save`) — see [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) and [`CHANGELOG.md`](CHANGELOG.md).
- **Third-Party Credits** *(see [`THIRD-PARTY-NOTICES.txt`](THIRD-PARTY-NOTICES.txt))*:
  - **MinHook** (`BSD 2-Clause`) — API hooking engine
  - **NFS_MW_SplitScreenMOD** (`MIT`) — foundational NFSMW PC split-screen hook research
  - **nfs-most-wanted-together** (`MIT`) — co-op engine & gameplay synchronization insights
  - **nfsmw-2005-re / nfsmw-2005-sdk** (`BSD 3-Clause`) — reverse-engineered NFSMW v1.3 data structures & addresses
