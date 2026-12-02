# Implementation Roadmap — NFSMW Co-op Career Split Screen (`v1.6.0`)

- **Original Baseline Date:** `2026-11-28`
**Current Revision Status (`v1.6.0 — 2026-12-02`):** Code for **Stages 0 through 11** (`src/core` through `src/ui`, `src/garage`, `src/gameplay`, `src/save`) is implemented in the `v1.6.0` source tree, including `v1.4.0`–`v1.6.0` upgrades beyond the original Stage 8 plan (Simultaneous Split-Screen Shops superseding `[TAB]` toggling, USB DirectInput8 + hot-plug radar, side-by-side spawning + 2-wide grid, skin compositor guard, bounded pursuits, Both-Must-Evade garage lock, and Blacklist Boss Team Victory progression). Automated unit logic and static PE signatures were previously reported passing (`743 passed` prior to this documentation pass), while **broad multi-machine, full-campaign `#15 -> #1`, and multi-GPU runtime verification remain pending**. See [`FEATURE_MATRIX.md`](FEATURE_MATRIX.md) and [`TEST_REPORT.md`](TEST_REPORT.md).

---

## Historical Stage Plan & Evolution Notes

### STAGE 0 — Repository & Engine Audit *(Completed — Historical Baseline `2026-11-28`)*
- **Deliverables:** [`PROJECT_AUDIT.md`](PROJECT_AUDIT.md), [`FEATURE_MATRIX.md`](FEATURE_MATRIX.md), [`ENGINE_COMPATIBILITY.md`](ENGINE_COMPATIBILITY.md), [`ARCHITECTURE.md`](ARCHITECTURE.md), `IMPLEMENTATION_ROADMAP.md`.
- **Verification:** Direct PE/disassembly inspection of `speed.exe` v1.3 (`MD5 c0516b485065fabdd69579816b5df763`) and 45 `Sim::GetUserMode` call sites.

---

### STAGE 1 — Native Mod Foundation *(Implemented; updated to synchronous boot in `v1.1.0`)*
- CMake + MSVC x86 build pipeline ([`../CMakeLists.txt`](../CMakeLists.txt), [`../build.bat`](../build.bat), [`../BUILD_AND_INSTALL.bat`](../BUILD_AND_INSTALL.bat)) with vendored MinHook (`extern/minhook`) and [`../THIRD-PARTY-NOTICES.txt`](../THIRD-PARTY-NOTICES.txt).
- **Note on Evolution:** The original Stage 1 worker-thread startup was replaced in `v1.1.0` with **deterministic synchronous main-thread boot** inside `ModBootstrap` + deferred `OnIOModuleInitialized` loading to prevent heap races.
- `VersionGuard`, `Logger`, `ConfigurationManager`, `HookManager`, and `CrashDiagnostics` implemented.

---

### STAGE 2 — Local Two-Player Foundation *(Implemented in code; extended in `v1.4.0`)*
- `PlayerContext`, `InputRouter` (expanded in `v1.4.0` with USB DirectInput8 `10..13`, hot-plug detection, and native `Options -> Controls` integration), `CameraManager`, and `SplitScreenRenderer` (`2 x 4 MB` `FrameMalloc`, `IDirect3DDevice9::Reset`, dual minimaps, DWM borderless fullscreen + `F12`/`PrintScreen`).

---

### STAGE 3 — Free Roam Co-op *(Implemented in code; extended in `v1.5.0`–`v1.6.0`)*
- `CareerManager` (`CareerAwareGetUserMode` mediation across Career `Sim::GetUserMode` call sites), `VehicleManager` (upgraded in `v1.5.0` from staggered tandem to side-by-side Free Roam spawn and in `v1.6.0` with mutual-consent Free Roam triggers + `F8` regroup), dual `TrackStreamer` + `.vp6` quiet guard.

---

### STAGE 4 — Garage & Customization *(Implemented & Superseded by Simultaneous Split-Screen in `v1.6.0`)*
- Isolated `FEPlayerCarDB` stables, independent cash wallets, and `Hook_BuildProfileSaveBuffer @ 0x0058FD10` vanilla save protection implemented.
- **Note on Evolution:** The initial `v1.1.0` `[TAB]` active-player shop switcher was superseded in `v1.4.0` (`SplitCarSelect`) and `v1.6.0` (`SplitCustomizeShop`) by **Simultaneous Top/Bottom Split-Screen Car Select, Car Lot, and Customize Shop** (`[TAB]` retained only as legacy config fallback).

---

### STAGE 5 — Racing & Blacklist Co-op Career *(Implemented in code; Boss progression fixed in `v1.6.0`; full campaign pending systematic verification)*
- `RaceCoordinator`: 2-wide starting grid (`v1.5.0`), Cooperative Team Victory, per-player rewards (`FullRewardEachPlayer = 1`), and `v1.6.0` Blacklist Boss multi-race progression detours (`0x006058B0`, `0x0060AC20`, `0x00603220`, `0x008A170C`).

---

### STAGE 6 — Co-op Police Pursuits *(Implemented in code; evasion/bust design updated in `v1.6.0`)*
- `PursuitCoordinator`: dual `AIPursuit` sync, proximity retargeting, cop siren/speech fixes (`0x004E643C`, `0x007207E7`, `0x00709DEA`), bounded reinforcements, `SharedHeat`, **`SharedTeamBust = 1`** default (either player busted busts team together; configurable to `0`), **Both-Must-Evade** garage lock, and P2 evade crash fixes (`0x00590160`, `0x00411240`).

---

### STAGE 7 — Final Integration, Native UI & Co-op Save Polish *(Implemented in code)*
- `NativeUIManager` (EA Black Box styled HUD overlays, native `Options -> Controls` buttons & radar, PS5 hot-plug toasts).
- `SaveManager`: per-profile isolated `Documents\NFS Most Wanted\CoopCareer\<ProfileName>\coop_career.sav` + `.tmp`/`.bak` atomic rotation, plus [`../tools/New-BossCoopSave.ps1`](../tools/New-BossCoopSave.ps1). Future schema v2 migration remains planned if save fields change.

---

### STAGE 8+ — Documentation, Release Packaging & Ongoing Verification *(In Progress)*
- Documentation aligned with repository scripts and file layout ([`INSTALL_GUIDE.md`](INSTALL_GUIDE.md), [`UNINSTALL_GUIDE.md`](UNINSTALL_GUIDE.md), [`../CHANGELOG.md`](../CHANGELOG.md), [`KNOWN_ISSUES.md`](KNOWN_ISSUES.md), [`COMPATIBILITY.md`](COMPATIBILITY.md), [`../THIRD-PARTY-NOTICES.txt`](../THIRD-PARTY-NOTICES.txt), [`TEST_REPORT.md`](TEST_REPORT.md), [`RELEASE_v1.6.0.md`](RELEASE_v1.6.0.md)).
- **Planned:** Automated GPU/UI runtime test harness, systematic verification across all 6 race modes / Blacklist `#15 -> #1` campaign / multi-GPU & controller matrix, and saving/version-migration v2 if schema changes.
