> **HISTORICAL STAGE-0 SNAPSHOT:** The table below records the pre-implementation audit state and is now stale as a description of the current source tree. Do not use its `MISSING` labels as the present implementation status. Consult `PROJECT_STATUS.md` for the current source inventory; runtime behavior remains unverified until tested in the game.

# FEATURE MATRIX — NFSMW Co-op Career Split Screen

**Date:** 2026-11-28  
**Target:** *Need for Speed: Most Wanted (2005)* PC v1.3 (`speed.exe`)  
**Status Legend:**
- **VANILLA ENGINE:** Already present and functional in unmodified `speed.exe` v1.3.
- **VANILLA DORMANT / BROKEN:** Partially present in `speed.exe` v1.3 from console builds, but disabled, incomplete, or crash-prone on PC.
- **REF ONLY (NOT IN WORKSPACE):** Demonstrated in a reference project (`SplitScreenMOD` for Quick Race, or `MW-Together` for 2-PC network sync), requiring clean adaptation/integration.
- **MISSING (TO IMPLEMENT):** Not implemented in `d:/Games/NFSMW` yet; must be engineered and verified across Stages 1–8.

> **Honesty Rule:** Because Stage 0 is the pre-implementation audit, **zero custom mod features are claimed as implemented or tested in `d:/Games/NFSMW` yet.**

---

## 1. Core Foundation & Infrastructure

| Feature / Subsystem | Vanilla `speed.exe` v1.3 | Reference Projects | Current Workspace State | Target Stage |
|---|---|---|---|---|
| Ultimate ASI Loader injection (`scripts/*.asi`) | External (`dinput8.dll` installed) | Used by all | **Present (`dinput8.dll`)** | Stage 1 |
| `speed.exe` v1.3 PE & signature version guard | N/A | Basic 2-check in refs | **MISSING (TO IMPLEMENT)** | Stage 1 |
| Hook chaining with `NFSMWExtraOptions.asi` | N/A | Partial `HookCall` in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 1 |
| Structured timestamped logging & `.ini` config | N/A | Separate designs | **MISSING (TO IMPLEMENT)** | Stage 1 |
| VEH crash handler with module+offset, regs, stack, VM stats | N/A | Present in both refs | **MISSING (TO IMPLEMENT)** | Stage 1 |

---

## 2. Split-Screen Rendering, Cameras & HUD

| Feature / Subsystem | Vanilla `speed.exe` v1.3 | Reference Projects | Current Workspace State | Target Stage |
|---|---|---|---|---|
| `eView(1)` & `eView(2)` structures (`0x009195E0`) | **VANILLA DORMANT** (`View(2)` never drawn on PC) | Restored via 2-pass `eDisplayFrameInner` in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 2 |
| Horizontal top/bottom D3D9 split-screen (P1 top, P2 bottom) | **VANILLA BROKEN** (renders P1 full screen only) | `StretchRect` + `Compose` in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 2 |
| `IDirect3DDevice9::Reset` / alt-tab / resolution change safety | Single-view only | Vtable 16 `Reset` hook in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 2 |
| Aspect-ratio adaptive FOV & 6-plane frustum recalculation | Single-view only | `RecalcView1` in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 2 |
| `FrameMalloc` overflow fix (`400 KB` -> `2 x 4 MB`) + headlight null guard | **VANILLA BROKEN** (crashes with 2 views + cops) | `InstallFrameMemory` in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 2 |
| Split-screen HUD FNG packages (`HUD_Player1.fng`, `HUD_Player2.fng`) | **VANILLA ENGINE** (`GLOBAL/InGameSplitScreen.bun` present) | Activated when `Sim::mUserMode == 1` | **VANILLA DORMANT** | Stage 2 |
| Separate per-player minimap (P1 upper half, P2 lower half) | **VANILLA BROKEN** (1 shared map on center line) | Dual-pass FE transform + 8-tile uncompress in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 2 |
| AI racer & flashing cop blips on split-screen minimaps | **VANILLA MISSING** (console split HUD lacked AI/cops) | `DrawAIRacerIcons` / `DrawCopIcons` in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 2 |
| Speedometer, tachometer, nitrous, Speedbreaker per player | **VANILLA DORMANT** (`HUD_Player1/2.fng`) | Functional when `LocalPlayer[0..1]` bound | **MISSING (TO IMPLEMENT)** | Stage 2 |
| HUD stays visible for P2 when P1 looks back | **VANILLA BROKEN** (`0x0057CAB9` hides HUD on look-back) | Patched in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 2 |

---

## 3. Input & Independent Player Contexts

| Feature / Subsystem | Vanilla `speed.exe` v1.3 | Reference Projects | Current Workspace State | Target Stage |
|---|---|---|---|---|
| Two `LocalPlayer` instances + two `PVehicle` human vehicles | **VANILLA DORMANT** (`CreatePlayers` / `CreateCars`) | Used in Quick Race by `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 2 |
| Simultaneous XInput Controller 1 + Controller 2 routing | **VANILLA BROKEN** (DirectInput single-focus issues) | Custom `IOModule` devices in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 2 |
| Keyboard + Controller & Keyboard + Keyboard combinations | **VANILLA MISSING** | Supported via `p2input.inc` bindings | **MISSING (TO IMPLEMENT)** | Stage 2 |
| Controller hotplug / reconnection & in-game rebinding | **VANILLA MISSING** | Partial in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 2 / 7 |
| Both players can navigate Pause & Front-End menus | **VANILLA BROKEN** (`cFEngJoyInput` has 1 queue) | 4-port `ActionQueue` expansion in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 2 / 7 |

---

## 4. Free Roam Co-op

| Feature / Subsystem | Vanilla `speed.exe` v1.3 | Reference Projects | Current Workspace State | Target Stage |
|---|---|---|---|---|
| Enter Rockport Career Free Roam with 2 local players | **VANILLA MISSING** (`0x00662A62` forces `userMode = 0`) | **NONE** (`SplitScreenMOD` is Quick Race only; `MW-Together` is 2 PCs) | **MISSING (TO IMPLEMENT)** | Stage 3 |
| Spawn P1 & P2 Career vehicles side-by-side/staggered on road | **VANILLA MISSING** (Free Roam spawns 1 car) | `WRoadNav` offset logic in `MW-Together` | **MISSING (TO IMPLEMENT)** | Stage 3 |
| Dual world streaming (`TrackStreamer` slot 0 & slot 1) | **VANILLA BROKEN** (`View(2)->Active == 0`) | `UpdateCameraMovers` hook + FMV quiet guard | **MISSING (TO IMPLEMENT)** | Stage 3 |
| Shared traffic & collisions + Player-to-Player collisions | **VANILLA ENGINE** (native `RBVehicle` rigid bodies) | Native when both cars are `DRIVER_HUMAN` in 1 process | **MISSING (TO IMPLEMENT)** | Stage 3 |
| Configurable distance management (free separation + optional soft notice/regroup, no forced abrupt teleports) | **VANILLA MISSING** | **NONE** | **MISSING (TO IMPLEMENT)** | Stage 3 |
| Triggering Career events & shops from Free Roam with 2 players | **VANILLA SINGLE-PLAYER ONLY** | Adapted from Career trigger hooks | **MISSING (TO IMPLEMENT)** | Stage 3 / 5 |

---

## 5. Complete Garage, Car Lot & Customization

| Feature / Subsystem | Vanilla `speed.exe` v1.3 | Reference Projects | Current Workspace State | Target Stage |
|---|---|---|---|---|
| Independent Player 1 & Player 2 garages (`FEPlayerCarDB`) | **VANILLA DORMANT** (`CurrentUserProfiles[2]` exists, unused in Career) | **NONE** (`SplitScreenMOD` clones P1 stable; `MW-Together` uses 2 PCs) | **MISSING (TO IMPLEMENT)** | Stage 4 |
| Independent active car selection (`CurrentCar`) per player | **VANILLA SINGLE-PLAYER ONLY** | **NONE** (local Career) | **MISSING (TO IMPLEMENT)** | Stage 4 |
| Independent money balances (`CurrentCash`) & car purchasing in Car Lot | **VANILLA SINGLE-PLAYER ONLY** | **NONE** (local Career) | **MISSING (TO IMPLEMENT)** | Stage 4 |
| Independent visual customization (body kits, spoilers, hoods, rims, paint, vinyls, decals) | **VANILLA SINGLE-PLAYER ONLY** | **NONE** (local Career) | **MISSING (TO IMPLEMENT)** | Stage 4 |
| Independent performance upgrades (engine, trans, suspension, nitrous, tires, brakes, turbo) | **VANILLA SINGLE-PLAYER ONLY** | **NONE** (local Career) | **MISSING (TO IMPLEMENT)** | Stage 4 |
| 6 composited car skin slots (`DUMMY_SKIN1..6`) so P1 + P2 + Boss custom vinyls all render | **VANILLA LIMIT (4 SLOTS)** | Patched in `MW-Together` (`0x00747F20`, `0x0075D2B4`) | **MISSING (TO IMPLEMENT)** | Stage 3 / 4 |
| Native Safe House / Car Lot / Customize Shop Player Switcher (P1 <-> P2) | **VANILLA MISSING** | **NONE** | **MISSING (TO IMPLEMENT)** | Stage 4 |

---

## 6. Co-op Career Racing & Blacklist Progression

| Feature / Subsystem | Vanilla `speed.exe` v1.3 | Reference Projects | Current Workspace State | Target Stage |
|---|---|---|---|---|
| Circuit, Sprint, Drag, Knockout, Tollbooth, Speedtrap in Co-op Career | **VANILLA SINGLE-PLAYER ONLY** | Quick Race in `SplitScreenMOD`; 2-PC Career in `MW-Together` | **MISSING (TO IMPLEMENT)** | Stage 5 |
| AI opponents spawn alongside P1 & P2 in Career races | **VANILLA BROKEN** (`0x0061DC86` skips AI in split-screen) | Patched for Quick Race in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 5 |
| Valid 2-player + AI starting grid & clean Race Restart | **VANILLA PARTIAL** | Grid/restart fixes in both refs | **MISSING (TO IMPLEMENT)** | Stage 5 |
| AI catch-up measured against leading human player | **VANILLA SINGLE-PLAYER ONLY** (`LocalPlayer[0]`) | `InstallCatchUp` in `MW-Together` | **MISSING (TO IMPLEMENT)** | Stage 5 |
| Finish-line waiting / spectating when one player finishes first | **VANILLA ABRUPT CUTOFF** (`NotifyRaceFinished`) | Delayed/spectate flow needed for Career | **MISSING (TO IMPLEMENT)** | Stage 5 |
| Per-player Knockout elimination (surviving player keeps racing) | **VANILLA BROKEN** | Implemented for Quick Race in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 5 |
| Per-player Speedtrap HUD score & independent camera trap icons | **VANILLA BROKEN** (global icon removal) | `GatherVisibleIcons` + `RaceInformation` in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 5 |
| Blacklist Rival / Boss races with original Boss AI + both players | **VANILLA SINGLE-PLAYER ONLY** | Networked version in `MW-Together` | **MISSING (TO IMPLEMENT)** | Stage 5 |
| Cooperative team win evaluation, rewards to both players, Rival Markers & Blacklist unlocks | **VANILLA SINGLE-PLAYER ONLY** | Partial networked version in `MW-Together` | **MISSING (TO IMPLEMENT)** | Stage 5 |
| Preserve Blacklist intros, cutscenes, FMVs (`.vp6` streamer-safe) | **VANILLA SINGLE-PLAYER ONLY** | Streamer quiet guard in `MW-Together` | **MISSING (TO IMPLEMENT)** | Stage 5 |

---

## 7. Co-op Police Pursuits

| Feature / Subsystem | Vanilla `speed.exe` v1.3 | Reference Projects | Current Workspace State | Target Stage |
|---|---|---|---|---|
| Simultaneous police chases in Career Free Roam & Career Races | **VANILLA SINGLE-PLAYER ONLY** | Quick Race cops in `SplitScreenMOD`; networked in `MW-Together` | **MISSING (TO IMPLEMENT)** | Stage 6 |
| Police dynamically target both P1 and P2 (`AICopManager`) | **VANILLA SINGLE-PLAYER ONLY** (`LocalPlayer[0]`) | Dual `AIPursuit` + closer-player target retargeting | **MISSING (TO IMPLEMENT)** | Stage 6 |
| Shared pursuit heat, Bounty, Cost-to-State & Pursuit Milestones | **VANILLA SINGLE-PLAYER ONLY** | Milestone/heat sync concepts in `MW-Together` | **MISSING (TO IMPLEMENT)** | Stage 6 |
| Roadblocks, Spike Strips, Rhinos & Helicopter in split-screen | **VANILLA DISABLED IN RACES / 1P ONLY** | Roadblock handoff + heavy support + camera spawn fixes | **MISSING (TO IMPLEMENT)** | Stage 6 |
| Cop sirens & `SoundAI` enabled in split-screen without speech crash | **VANILLA DISABLED / CRASHES** (`0x004E643C`, `0x00709DEA`) | Patched in `SplitScreenMOD` | **MISSING (TO IMPLEMENT)** | Stage 6 |
| Single-player bust lets surviving player continue; dual bust resolves pursuit penalties | **VANILLA TERMINATES IMMEDIATELY** | Quick Race bust meter/continue in `SplitScreenMOD`; Career penalty logic needed | **MISSING (TO IMPLEMENT)** | Stage 6 |
| Smart cop pool recycling & growable `FixedVector` limits | **VANILLA FIXED 20-CAR CAP** | Pool budget + out-of-view flee recycling | **MISSING (TO IMPLEMENT)** | Stage 6 |

---

## 8. Native UI & Cooperative Save System

| Feature / Subsystem | Vanilla `speed.exe` v1.3 | Reference Projects | Current Workspace State | Target Stage |
|---|---|---|---|---|
| Native FNG Main Menu / Career entry for **Co-op Career** | **VANILLA MISSING** | `IconScrollerMenu` pattern (`0x00573960`) + `SearchForString` (`0x0056BB80`) | **MISSING (TO IMPLEMENT)** | Stage 3 / 7 |
| Native NFSMW-styled HUD banners, Player Switcher, Pause options (no ImGui dashboard) | **VANILLA FNG ENGINE** | Chyron/Dialog/IconScroller patterns | **MISSING (TO IMPLEMENT)** | Stage 4 / 7 |
| Separate versioned Co-op Career save format (`CoopCareer/*.coop`) | **VANILLA SINGLE-PLAYER SAVE ONLY** | **NONE** (`MW-Together` mutates vanilla saves on 2 PCs) | **MISSING (TO IMPLEMENT)** | Stage 4 / 7 |
| Backup/restore (`.bak`), interrupted-session recovery, version migration, zero vanilla save mutation | **VANILLA MISSING** | **NONE** | **MISSING (TO IMPLEMENT)** | Stage 7 |
