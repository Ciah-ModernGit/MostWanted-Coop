# Installation Guide — NFSMW Co-op Career Split Screen

## Prerequisites

1. **Game Version**: *Need for Speed: Most Wanted (2005)* PC Version **1.3** (`speed.exe` size `6,029,312` bytes, EntryPoint `0x007C4040`).
   - Other versions (`v1.2`, encrypted SafeDisc retail EXEs) are automatically detected by `VersionGuard` and cleanly skipped without crashing.
2. **ASI Loader**: [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) (`dinput8.dll` placed in the game root next to `speed.exe`).

## Step-by-Step Installation

1. Open your Need for Speed: Most Wanted game directory (e.g. `D:\Games\NFSMW\`).
2. Ensure `dinput8.dll` (Ultimate ASI Loader) is in the root folder next to `speed.exe`, and ensure a `scripts` subfolder exists (`D:\Games\NFSMW\scripts\`).
3. Copy the following files from `dist\` into `scripts\`:
   - `scripts\NFSMWCoopCareer.asi`
   - `scripts\NFSMWCoopCareer.ini`
4. **Important**: Make sure there is **no** second copy of `NFSMWCoopCareer.asi` in the game root folder (`D:\Games\NFSMW\NFSMWCoopCareer.asi`). Keep only the single copy inside `scripts\`.

## Controller & Keyboard Setup

- By default (`scripts\NFSMWCoopCareer.ini`):
  - `Player1Device = 0` (XInput Controller 1, with automatic fallback to **Keyboard Set A**: Arrow Keys / `W`/`S`, `Space`, `Shift`, `N`, `C`, `B`).
  - `Player2Device = 1` (XInput Controller 2, with automatic fallback to **Keyboard Set B**: `I`/`J`/`K`/`L` or Numpad, `RShift`, `RAlt`, `Enter`, `U`, `O`).
- On first launch, `scripts\NFSMWCoopCareer_Controls.ini` is auto-generated so you can customize every Virtual-Key binding for Keyboard Set A and Keyboard Set B.
- Inside Career Safe House / Car Lot / Customize Shop menus, press **`[TAB]`** (`ShopSwitchPlayerKey = 9`) to toggle between **Player 1** and **Player 2** to buy and customize each player's own cars independently.

## Building from Source (Developers)

Requirements: Visual Studio 2022 (MSVC v143 x86 toolset) + CMake 3.20+.

```bat
build.bat
build\CoopCoreTests.exe "D:\Games\NFSMW\speed.exe"
```
