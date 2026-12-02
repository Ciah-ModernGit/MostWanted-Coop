> **CURRENT SOURCE SNAPSHOT (2026-11-29):** The repository now contains substantial Stage 1/2 source, a partial Stage 3 prototype, and a standalone versioned `SaveManager` storage backend. The save backend is not yet integrated with Career lifecycle events. None of those stages are runtime-verified. Garage/customization, race/Blacklist, pursuit, and native UI subsystems remain unimplemented. See `PROJECT_STATUS.md` before continuing.

# IMPLEMENTATION ROADMAP — NFSMW Co-op Career Split Screen

**Date:** 2026-11-28  
**Target:** *Need for Speed: Most Wanted (2005)* PC v1.3 (`speed.exe`)

---

## Staged Execution Plan

Each stage produces a compiling, verifiable milestone before advancing to the next stage. No untested feature will be marked `PASS`.

---

### STAGE 0 — Repository & Engine Audit *(Completed)*
- **Deliverables:**
  - `PROJECT_AUDIT.md`
  - `FEATURE_MATRIX.md`
  - `ENGINE_COMPATIBILITY.md`
  - `ARCHITECTURE.md`
  - `IMPLEMENTATION_ROADMAP.md`
- **Verification:** Direct PE/disassembly verification of `d:/Games/NFSMW/speed.exe` (`MD5 c0516b485065fabdd69579816b5df763`), all 45 `Sim::GetUserMode` call sites, installed `NFSMWExtraOptions.asi`, and all 4 reference codebases.

---

### STAGE 1 — Native Mod Foundation
- **Goals:**
  - Set up CMake + MSVC x86 (`Win32`) build pipeline (`CMakeLists.txt`, `build.bat`) and vendor BSD-2-Clause `MinHook` + `THIRD-PARTY-NOTICES.txt`.
  - Keep `DllMain` minimal and perform module loading / file I/O / hook installation on a worker thread; provide a late-IOModule fallback and a guided build/install script.
  - Implement `ModBootstrap`, `VersionGuard`, `Logger`, `ConfigurationManager` (`NFSMWCoopCareer.ini`), `HookManager` (MinHook + call/vtable chaining + byte patch guard), and `CrashDiagnostics` (VEH crash logger + virtual memory monitor).
- **Verification Criteria:**
  - Clean 32-bit x86 Release build producing `NFSMWCoopCareer.asi` with zero errors.
  - PE header verification (`dumpbin /headers` confirming `machine (x86)`, DLL entry point, clean Win32/D3D9 imports).
  - Automated host unit tests (`CoopCoreTests.exe`) compiling and passing initial core checks.

---

### STAGE 2 — Local Two-Player Foundation
- **Goals:**
  - Implement `PlayerContext` (`Player 1` upper, `Player 2` lower).
  - Implement `InputRouter`: virtual `IOModule` devices (`0x00920DE0`) for XInput pads 0–3 and configurable keyboard bindings, hotplug detection without main-thread stalls, `GetControllerAttribs` default channel mapping (`0x006A8959`), `cFEngJoyInput` 4-port `ActionQueue` expansion (`*0x0091CAD0`), and dual-controller menu/pause control.
  - Implement `CameraManager`: `eView(1)` & `eView(2)` camera/mover swapping, horizontal top/bottom projection + 6-frustum-plane recalculation (`0x006CF400`), widescreen compatibility, near chase camera defaults, and look-back HUD retention (`0x0057CAB9`).
  - Implement `SplitScreenRenderer`: `2 x 4 MB` `FrameMalloc` upgrade (`0x006E7641`) + headlight null guard (`0x007381A0`), `CarLoaderPoolSizes` expansion (`0x008F7EF0/4`), two-pass D3D9 `eDisplayFrameInner` capture + top/bottom `Compose` with divider, `IDirect3DDevice9::Reset` safety, per-player `HUD_Player1.fng` / `HUD_Player2.fng`, and dual independent minimaps (8-tile decompression + AI/cop blips).
  - Enable Quick Race Split-Screen menu entry (`UIQRMainMenu`) and PressStart/CarSelect 2P flow as the baseline local 2-player harness.
- **Verification Criteria:**
  - Clean compilation of `NFSMWCoopCareer.asi` and installation to `d:/Games/NFSMW/scripts/`.
  - Verify all hook target signatures against `speed.exe` v1.3 via static patch verifier + runtime test execution where display/GPU environment permits.

---

### STAGE 3 — Free Roam Co-op
- **Goals:**
  - Implement `CareerManager` and `VehicleManager`:
    - Add native `"CO-OP CAREER"` mode activation in Front-End menus.
    - Hook `StateBeginGameFlowLoadTrack -> Sim::Init` (`0x00662ACF`) so Career Free Roam (`FEGameMode & 1`) enters 2-player mode (`Sim::mUserMode = 1`, `iNumPlayers = 2`) while routing Career-critical `Sim::GetUserMode()` sites (`0x005FF317`, `0x006058B0`, `0x0060AD7B`, `0x006120D6`, `0x0061DC86`, `0x006258C1`) to Career semantics (`0`).
    - Hook `CreateCars @ 0x006F4EE5` to spawn Player 1's Career vehicle and Player 2's independent Career vehicle (raising `DUMMY_SKIN` slots `0x00747F20` & `0x0075D2B4` from `4` to `6`), placing Player 2 cleanly on the road beside/behind Player 1 in Rockport Free Roam.
    - Enable dual world streaming (`UpdateCameraMovers @ 0x00480C16`) with `.vp6` FMV movie quiet guard so players can drive kilometers apart across Rockport with traffic, collisions, player-to-player physics, separate minimaps, and optional soft distance/regroup helper (no forced teleports).
- **Verification Criteria:**
  - Clean build + verification of Free Roam spawn coordinates, dual streaming hooks, and Career trigger availability.

---

### STAGE 4 — Garage & Customization
- **Goals:**
  - Implement `GarageManager`, `CustomizationManager`, and initial `SaveManager` integration:
    - Maintain completely separate `FEPlayerCarDB` stables (`200` car records, `75` `0x198`-byte customization records, `25` career records), `CurrentCar` handles, `CurrentCash` balances, and starter car selection for Player 1 and Player 2.
    - Implement native **Active Garage/Shop Player Switcher (P1 <-> P2)** inside Safe House, Car Lot, and Customize Shop so both players can buy cars, manage garages, and apply body kits, spoilers, hoods, rims, paint, vinyls, decals, and all 7 performance upgrade categories using NFSMW's native menus and 3D vehicle preview without ever overwriting each other.
- **Verification Criteria:**
  - Unit tests verifying complete byte-level isolation between P1 and P2 stables, cash transactions, customization serialization, and round-trip save/reload persistence.

---

### STAGE 5 — Racing & Blacklist Co-op Career
- **Goals:**
  - Implement `CooperativeEventManager`, `RaceCoordinator`, and `BlacklistCoordinator`:
    - Support Circuit, Sprint, Drag, Knockout, Tollbooth, Speedtrap, Milestones, and Blacklist Rival / Boss events in Career Co-op.
    - Spawn P1 + P2 + Career AI opponents / Blacklist Boss AI (never deleting the Boss!) on valid 2-wide starting-grid positions, including clean Race Restart restoration.
    - Measure AI rubber-band catch-up against the leading human player.
    - Implement finish-line waiting / spectating when one player finishes first, per-player Knockout elimination, and per-player Speedtrap HUD score + camera icons.
    - Implement **Cooperative Team Victory**: when the team satisfies event/Boss victory conditions, award shared Blacklist/event progression, pay event rewards to both players independently, and preserve Rival Marker selection, unlocks, and Blacklist FMVs/cutscenes.
- **Verification Criteria:**
  - Unit tests for cooperative victory evaluation across all 6 race modes + Boss duels, reward split/payout math, and restart state transitions; binary hook verification.

---

### STAGE 6 — Co-op Police Pursuits
- **Goals:**
  - Implement `PursuitCoordinator` and `PoliceAIManager`:
    - Enable simultaneous police pursuits on both P1 and P2 in Career Free Roam and Career Races (`AICopManager`), restoring cop sirens (`0x004E643C`) and `SoundAI` (`0x007207E7`) with the `FlushSpeechForActor @ 0x00709DEA` crash guard.
    - Dynamic cop target retargeting toward the closer active player, dual-camera `AISpawnManager` visibility checks so cops/Rhinos/roadblocks never pop or vanish in P2's view, roadblock/spike-strip handoff until both players pass, helicopter support, and out-of-view cop recycling.
    - Shared pursuit heat, Bounty, Cost-to-State, and Pursuit Milestone synchronization.
    - **Single-Player Bust Continuation:** When one player is busted, keep the session alive so the surviving player continues driving/evading; resolve busted penalties only if **both** players are busted, or award shared escape when the survivor evades!
- **Verification Criteria:**
  - Unit tests for single-bust vs. dual-bust vs. evade state machine + heat/bounty synchronization; binary hook verification.

---

### STAGE 7 — Final Integration, Native UI & Co-op Save Polish
- **Goals:**
  - Complete `NativeUIManager` polish: native NFSMW FNG menu entries (`CO-OP CAREER`, `2P CONTROLS`, Garage Player Switcher, Pause menu integration, native HUD status chyrons/banners — zero generic ImGui windows).
  - Finalize `SaveManager` versioned `.sav` + `.bak` atomic persistence, interrupted-session recovery, version migration, and read-only optional import from existing single-player profiles without touching vanilla saves.
  - Finalize controller hotplug/rebinding UX, memory budget telemetry, and `CrashDiagnostics`.
- **Verification Criteria:**
  - Comprehensive unit & integration test suite (`CoopCoreTests.exe`) + runtime verification of `speed.exe` with `NFSMWCoopCareer.asi` loaded (verifying vanilla saves in `Documents/NFS Most Wanted` have identical SHA-256 hashes before and after!).

---

### STAGE 8 — Release Preparation & Honest 20-Point Test Report
- **Goals:**
  - Assemble clean `dist/` release package containing compiled `NFSMWCoopCareer.asi`, `NFSMWCoopCareer.ini`, `README.md`, `INSTALL.md`, `UNINSTALL.md`, `CHANGELOG.md`, `KNOWN_ISSUES.md`, `COMPATIBILITY.md`, `THIRD-PARTY-NOTICES.txt`, and `TEST_REPORT.md` (with **zero** copyrighted EA binaries or assets).
  - Execute all feasible automated, static, and live runtime tests and record all 20 required test scenarios in `TEST_REPORT.md` with exact Expected, Actual, Build Version, Environment, Logs, Errors, and honest `PASS` / `FAIL` / `BLOCKED` / `NOT TESTED` status.
