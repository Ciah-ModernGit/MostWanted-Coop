# Installation Guide — NFSMW Co-op Career Split Screen (`v1.6.0`)

**Target Game:** *Need for Speed: Most Wanted (2005)* PC Version **1.3** (`speed.exe`, `6,029,312` bytes, `EntryPoint = 0x007C4040`)

---

## 1. Prerequisites & Backup

1. **Back up your saves first:** Copy `%USERPROFILE%\Documents\NFS Most Wanted\` to a safe backup location before installing any modification.
2. **Verify Game Binary:** Confirm `speed.exe` is English PC **v1.3** (`6,029,312` bytes). Other versions (`v1.2`, SafeDisc retail encrypted EXEs) are detected by `VersionGuard` at startup and cleanly skipped without patching memory.
3. **ASI Loader:** Install [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) (x86 `dinput8.dll`) in your NFSMW game root folder next to `speed.exe`.

---

## 2. Option A — Install from GitHub Release (`CoopCareerMod.zip`)

> **Important:** `CoopCareerMod.zip` is distributed as a GitHub Release download asset and is **not** committed inside this Git source repository. If you cloned the repository without downloading a release archive, use [Option B](#3-option-b-build-and-install-from-source) below.

1. Open your NFSMW directory (for example `D:\Games\NFSMW\`) and ensure a `scripts\` folder exists.
2. Extract **`CoopCareerMod.zip`** so these files are placed inside `<GameRoot>\scripts\`:
   - `scripts\NFSMWCoopCareer.asi`
   - `scripts\NFSMWCoopCareer.ini`
   - `scripts\NFSMWCoopCareer_Controls.ini`
3. Check `<GameRoot>\` root: make sure there is **no** duplicate `NFSMWCoopCareer.asi` next to `speed.exe` (keep only `scripts\NFSMWCoopCareer.asi`).
4. Launch `speed.exe` and verify `<GameRoot>\scripts\NFSMWCoopCareer.log` reports `Version check PASSED` and `All subsystems initialized cleanly`.

---

## 3. Option B: Build and Install from Source

### Toolchain Requirements
- Visual Studio 2022 or newer with **Desktop development with C++** (MSVC **x86** toolset + Windows 10/11 SDK)
- CMake `3.20+` and Ninja (or NMake)

### Automated Build & Install
From `SOURCE_CODE\`:
```bat
BUILD_AND_INSTALL.bat
```
You can also specify a target game folder explicitly:
```bat
BUILD_AND_INSTALL.bat "D:\Games\NFSMW"
```
What [`../BUILD_AND_INSTALL.bat`](../BUILD_AND_INSTALL.bat) and [`../Install-NFSMWCoopCareer.ps1`](../Install-NFSMWCoopCareer.ps1) execute:
1. Runs [`../build.bat`](../build.bat) to compile Release Win32 x86 `build\NFSMWCoopCareer.asi` and `build\CoopCoreTests.exe`.
2. Runs `build\CoopCoreTests.exe "<GameRoot>\speed.exe"` and aborts installation if any test fails.
3. Removes any duplicate `<GameRoot>\NFSMWCoopCareer.asi` in the root folder.
4. Copies `build\NFSMWCoopCareer.asi` to `<GameRoot>\scripts\`.
5. Copies [`../config/NFSMWCoopCareer.ini`](../config/NFSMWCoopCareer.ini) and [`../config/NFSMWCoopCareer_Controls.ini`](../config/NFSMWCoopCareer_Controls.ini) to `<GameRoot>\scripts\` **only if missing** (existing `.ini` customizations are preserved).
6. Syncs `dist\NFSMWCoopCareer.asi` and `dist\NFSMWCoopCareer.ini` inside the repository folder (`dist\` is gitignored and generated only when installing/packaging locally).

### Creating a Local Distribution Package
Because `dist\` is not committed to Git, if you want to package your own local archive after running `BUILD_AND_INSTALL.bat`, combine:
- `dist\NFSMWCoopCareer.asi` -> `scripts\NFSMWCoopCareer.asi`
- `dist\NFSMWCoopCareer.ini` -> `scripts\NFSMWCoopCareer.ini`
- [`../config/NFSMWCoopCareer_Controls.ini`](../config/NFSMWCoopCareer_Controls.ini) -> `scripts\NFSMWCoopCareer_Controls.ini`
- *(Optional)* A generated starter save via [`../tools/New-BossCoopSave.ps1`](../tools/New-BossCoopSave.ps1)

---

## 4. Initial Controller, Keyboard & Shop Setup

- By default in [`../config/NFSMWCoopCareer.ini`](../config/NFSMWCoopCareer.ini):
  - `Player1Device = 0` (`XInput Slot 0`, keyboard fallback enabled: Arrow keys, `Space`, `Right Ctrl`/`X`, `Left Shift`/`N`, `Left Ctrl`/`Right Alt`, `R`, `Enter`)
  - `Player2Device = 1` (`XInput Slot 1`, keyboard fallback enabled: `W/S/A/D` or `Num 8/5/4/6`, `F`/`Num 0`, `E`/`Num +`, `Q`/`Right Shift`, `Z`/`C`, `G`, `Y`)
  - `10..13` selects **USB Direct (DirectInput8)** controller slots `0..3`; `-1` selects Keyboard Only.
- Configure controls and hot-plug slots anytime in-game via **`Options -> Controls`** (or **`Pause -> Options -> Controls`**) using `< >` / `TAB`, **`[3] Slot`**, and **`[4] Detect Pad`**.
- **Car Select, Car Lot, and Customize Shop** open in **Simultaneous Split Screen** for both players at once (`ShopSwitchPlayerKey = 9` / `[TAB]` remains in `.ini` as legacy fallback only).

Related guides: [`UNINSTALL_GUIDE.md`](UNINSTALL_GUIDE.md) | [`COMPATIBILITY.md`](COMPATIBILITY.md) | [`KNOWN_ISSUES.md`](KNOWN_ISSUES.md) | [`../README.md`](../README.md)
