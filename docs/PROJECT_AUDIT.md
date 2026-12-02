> **HISTORICAL BASELINE:** This audit describes the workspace on `2026-11-28` (Stage 0) before the current C++ implementation was added. Its statements that no co-op source existed are historical, not a description of the current repository. See [`FEATURE_MATRIX.md`](FEATURE_MATRIX.md) and [`../CHANGELOG.md`](../CHANGELOG.md) for the `v1.6.0` source state.

# PROJECT AUDIT — NFSMW Co-op Career Split Screen

**Date:** 2026-11-28  
**Target Game:** *Need for Speed: Most Wanted (2005)* — PC Version 1.3 (`speed.exe`)  
**Workspace:** `d:/Games/NFSMW`  
**Stage:** Stage 0 — Repository & Engine Audit

---

## 1. Executive Summary

`d:/Games/NFSMW` contains a live installation of **Need for Speed: Most Wanted (2005) PC v1.3** with Ultimate ASI Loader (`dinput8.dll`) and `NFSMWExtraOptions.asi` installed, and **zero pre-existing Co-op Career source code** in the workspace prior to this project.

A complete binary inspection of `d:/Games/NFSMW/speed.exe` alongside the four designated reference repositories (`NFS_MW_SplitScreenMOD`, `nfs-most-wanted-together`, `nfsmw-2005-re`, and `nfsmw-2005-sdk`) establishes the following ground-truth technical state:

1. **Leftover Console Split-Screen Subsystem in `speed.exe` v1.3:**  
   Electronic Arts left substantial PlayStation 2 / Xbox 2-player split-screen infrastructure inside the PC v1.3 binary (`Sim::mUserMode @ 0x00988E04`, `CreatePlayers @ 0x006F2700`, `CreateCars @ 0x006F47A0`, `eViews[1..2] @ 0x009195E0`, `cFrontendDatabase::CurrentUserProfiles[2] @ +0x10/+0x14`, and shipped `GLOBAL/InGameSplitScreen.bun`, `GLOBAL/HUDTEXSPLIT.BIN`, `GLOBAL/HUDTEXDRAGSPLIT.BIN`). However, the PC port intentionally disabled or broke major parts of it:
   - `CarLoaderPoolSizes[1] @ 0x008F7EF4` is set to `1` KB (cannot load any vehicles).
   - `StateBeginGameFlowLoadTrack @ 0x00662A62` only allows `Sim::mUserMode = 1` when `(FEDatabase->FEGameMode & 4) && (FEDatabase->iNumPlayers == 2)` (Quick Race only; Career Mode `FEGameMode & 1` forces `userMode = 0`).
   - PC rendering (`eDisplayFrame @ 0x006DE300`) only renders `eView(1)` and leaves `eView(2)->Active` (`+0x08`) cleared, starving both the second viewport and `TrackStreamer` slot 1.
   - `cFEngJoyInput` allocates only a 1-port `ActionQueue` array (`*0x0091CAD0`), and `PressStart.fng` lacks PC multi-controller routing.
   - When `Sim::mUserMode == 1`, `Game_InitRacers @ 0x0061DC86` skips spawning AI opponents, `ShowPostRace @ 0x0060AD7B` bypasses Career post-race/milestone/rival-marker screens, and `EAXSound` disables cop sirens (`0x004E643C`) and `SoundAI` (`0x007207E7`).

2. **Existing Mods in Workspace (`d:/Games/NFSMW/scripts/`):**
   - `NFSMWExtraOptions.asi` (278,528 bytes) + `NFSMWExtraOptionsSettings.ini` (14,516 bytes).
   - `ExperimentalSplitScreenFix = 0`, `CarSkinFix = 0`, `ExpandMemoryPools = 0` are currently disabled in the user's INI, while `ForceBlackEdition = 1`, `UnlockAllThings = 1`, `ShowMoreCarCategories = 1`, and `ShowDebugCarCustomize = 1` are active.
   - Any hooks installed by **NFSMW Co-op Career Split Screen** must detect already-patched `E8` relative calls, `E9` jumps, and vtable entries and chain cleanly rather than clobbering `NFSMWExtraOptions.asi` or WidescreenFix.

3. **Existing User Saves (`C:/Users/PC/Documents/NFS Most Wanted/`):**
   - Contains three live 63,596-byte vanilla single-player save files (`GOATS`, `KING`, `Mahmde`).
   - Per strict project rules, these files **must never be modified or overwritten**. All cooperative career persistence must live in a separate versioned directory (`%USERPROFILE%/Documents/NFS Most Wanted/CoopCareer/`).

---

## 2. Workspace Binary & Asset Inventory

| Item | Path | Size / Identity | Audit Status |
|---|---|---|---|
| Game Executable | `d:/Games/NFSMW/speed.exe` | `6,029,312` bytes, MD5 `c0516b485065fabdd69579816b5df763`, SHA-256 `80774c2e5d619b4f120b48d4462896fd504c263399d203a238769cffde1d253c` | **Verified** English PC v1.3 (`EntryPoint = 0x007C4040`, `ImageBase = 0x00400000`, `LARGE_ADDRESS_AWARE = False`) |
| ASI Loader | `d:/Games/NFSMW/dinput8.dll` | `2,169,856` bytes | **Verified** Ultimate ASI Loader (`scripts/*.asi` auto-load) |
| Installed Mod | `d:/Games/NFSMW/scripts/NFSMWExtraOptions.asi` | `278,528` bytes | **Verified** Active third-party ASI; requires hook-chaining compatibility |
| Resolution Config | `d:/Games/NFSMW/nfsmwres.ini` | `X=1600`, `Y=900` (16:9) | **Verified** Non-4:3 widescreen resolution; split-screen projection must be aspect-adaptive |
| Split-Screen FNG Bundle | `d:/Games/NFSMW/GLOBAL/InGameSplitScreen.bun` | `32,056` bytes | **Present** Contains `HUD_Player1.fng`, `HUD_Player2.fng`, drag split HUDs |
| Split-Screen Textures | `d:/Games/NFSMW/GLOBAL/HUDTEXSPLIT.BIN`, `HUDTEXDRAGSPLIT.BIN` | `48,256` B / `33,408` B | **Present** Console split-screen HUD texture packs shipped on PC |
| Co-op Career Mod Source | `d:/Games/NFSMW/src/` | *None prior to Stage 1* | **Not Yet Implemented** |

---

## 3. Audit of Reference Repositories

### 3.1 `Abdullah374/NFS_MW_SplitScreenMOD` (MIT License)
- **Scope:** Restores local 2-player (and experimental 4-player) split-screen for **Quick Race only** (`FEGameMode & 4`).
- **Implemented Mechanisms Audited:**
  - **Two-Pass D3D9 Split Rendering (`src/main.cpp`):** Hooks `eDisplayFrameInner` call at `0x006E759C` and `FEManager::Render` call at `0x006E71D0`. Renders `View(1)` into an offscreen `D3DPOOL_DEFAULT` render-target texture via `StretchRect`, swaps `View(1)` and `View(2)` camera (`+0x40`) and `bTList<CameraMover>` (`+0x44`), calls `DisplayComposite(1)`, `eView::SetupWorldLight`, `ResetRenderStates`, renders pass 2, captures pass 2, and composites top/bottom quads with a configurable divider inside a `D3DSBT_ALL` state block. Hooks `IDirect3DDevice9::Reset` (vtable slot 16) to release `D3DPOOL_DEFAULT` textures safely.
  - **Projection & Frustum Recalculation (`RecalcView1`):** Calls `eViewPlatInterface::CalcMatrices @ 0x006CF400`, scales projection rows for top/bottom half-height aspect (`ViewWidening`), multiplies `ViewProj` matrices, and recomputes all 6 Gribb-Hartmann frustum planes (`eViewPlatInfo + 320 bytes`) so objects at viewport edges do not pop out.
  - **Frame Memory Expansion (`InstallFrameMemory`):** Replaces the 400 KB per-frame `FrameMalloc` double buffer (`0x00915128` / `0x00915F80`, swap call at `0x006E7641`) with `2 x 4 MB` `VirtualAlloc` buffers and guards `RenderTextureHeadlights @ 0x007381A0` against null dereference on frame-heap exhaustion.
  - **Virtual Input Devices (`src/main.cpp`, `src/p2input.inc`):** Appends custom `InputDevice` instances to `IOModule @ 0x00920DE0` after `IOModule::Initialize` (`0x006660DD`), polling XInput (`xinput1_4` / `1_3` / `9_1_0`) pads 0–3 or configurable keyboard bindings across all 76 `GameActionNames @ 0x008F6D80`, forces default `PlayerSettings::GetControllerAttribs @ 0x006A8959` channel layout in split-screen so custom single-player layouts do not invert throttle/brake, and expands `cFEngJoyInput @ *0x0091CAD0` from 1 to 4 `ActionQueue`s.
  - **Dual Independent Minimaps (`RenderFEWithTwoMinimaps`):** Console `InGameSplitScreen.bun` only ships a single shared minimap straddling the center. The mod renders FE in two passes using `Hook_GIRenderObject` (`0x0089B46C`), `Hook_PolyRender3/4` (`0x006BE70F`, `0x006BE734`), and `Hook_UncompressMaps` (`0x00579A8F`, keeping up to 8 of the 9 minimap tile slots decompressed for both players), plus custom-drawn AI racer and flashing cop icons (`0x0092CE3C`, `0x0092CE9C`).
  - **Dual World Streaming (`Hook_UpdateCameraMovers @ 0x00480C16`):** Temporarily sets `View(2)->Active = 1` around `UpdateCameraMovers @ 0x0047C880` so `TrackStreamer` streams Rockport geometry around Player 2 as well as Player 1.
  - **Quick Race AI & Cops (`src/raceopts.inc`):** Enables AI opponents in Quick Race split-screen (`0x0061DC86`), enables cop sounds (`0x004E643C`) and `SoundAI` (`0x007207E7`) with a null-guard on `Speech::Manager::FlushSpeechForActor @ 0x00709DEA`, and handles single-player bust / knockout states inside Quick Race.
- **Limitations & Missing Features for Co-op Career:**
  - **Zero Career Mode support:** Only enters split-screen from the Quick Race menu (`UIQRMainMenu` -> `*0x009B9E68 = 2`).
  - **Zero Career Free Roam:** Cannot load Rockport Career Free Roam in 2-player mode.
  - **No Independent Garage / Ownership / Customization:** Simply `memcpy`s Player 1's `FEPlayerCarDB` (`0x8CC8` bytes) to Player 2's temporary multiplayer profile (`CopyCarStableToP2`) for Quick Race car selection; Player 2 cannot buy cars, own a separate garage, earn money, or customize cars in Career shops.
  - **No Blacklist, Boss Races, Milestones, Career Event Progression, or Cooperative Save System.**
  - **Monolithic Structure & GCC Attributes:** Written as monolithic `.inc` includes inside a single translation unit using `__attribute__((thiscall))` / `__attribute__((fastcall))` (MinGW-specific) rather than clean modular MSVC C++17 classes.

### 3.2 `StCost/nfs-most-wanted-together` (MIT License)
- **Scope:** Two-PC networked co-op career mod where each player runs their own single-player `speed.exe` instance (`Sim::mUserMode == 0`) and syncs a puppeted "ghost" vehicle over UDP.
- **Implemented Mechanisms Audited (Adaptable to Single-PC Local Co-op):**
  - **Career Event Entry & Grid Placement (`src/event.inl`):** Verifies `GRaceDatabase::GetRaceFromHash @ 0x005FA8A0`, `GRaceCustom` creation, career prologue detection (`PrologueNow`), Blacklist rival gate (`rivalgate.inl`), and 2-wide starting grid placement using `WRoadNav` road tangents/normals so co-op cars do not spawn inside each other.
  - **Cooperative Victory & Payouts (`src/coopwin.inl`):** Hooks `GRaceStatus` finish logic so that when either human player satisfies the Career event's win condition (1st place in Circuit/Sprint/Drag/Knockout/Boss, highest Speedtrap total, or Tollbooth completion), the team earns the Career event completion, cash reward, and post-race progression.
  - **Boss Race Scaling (`src/bosshelper.inl`):** Keeps the original Blacklist Boss AI in boss events while accounting for the extra human entrant, and measures AI rubber-band catch-up against the **leading** human player rather than penalizing or over-boosting AI from a trailing co-op partner.
  - **Career Milestones & Pursuits (`src/milestone.inl`, `src/pursuit.inl`, `src/roadblock.inl`):** Tracks Career `GMilestone` (`0x0091E00C` / career bin records) progress, Cost-to-State, bounty, cop target switching toward the closer player, and roadblock persistence until both players clear the roadblock.
  - **Car Pool, Skin Slots & Movie Streaming Safety (`src/budget.inl`, `src/stream.inl`):** Documents critical engine limits when extra custom cars + cops coexist:
    - Raising `CarLoaderPoolSizes` to ~82 MB (`82768` KB).
    - Raising composited car skin slots (`DUMMY_SKIN1..6`, patched at `0x00747F20` and `0x0075D2B4`) from `4` to `6` so 2 custom-vinyl player cars + Blacklist boss/AI cars do not spawn bodiless/invisible.
    - Quieting `TrackStreamer` slot 1 during `.vp6` FMV playback (`g_streamQuiet`) because the movie player borrows memory buffers from `TrackStreamer` once idle!
- **Conflicts & What Must NOT Be Copied:**
  - Its entire UDP networking stack, remote ghost interpolation, traffic mirroring/suppression, and `DRIVER_REMOTE` puppet physics are designed for **two separate processes** and would break local split-screen where both vehicles are real `DRIVER_HUMAN` `PVehicle`s sharing one physics world and one `TrackStreamer`.
  - Its assumptions that `Sim::mUserMode == 0` do not hold natively in local split-screen unless we explicitly mediate `Sim::GetUserMode()` per subsystem.

### 3.3 `s-b-repo/nfsmw-2005-re` (BSD-3-Clause License)
- Provides verified struct layouts and addresses for `cFrontendDatabase` (`0x0091CF90`), `UserProfile` (`0x9CB8` bytes), `CareerSettings` (`CurrentCar @ +0xA8`, `CurrentBin @ +0xB0`, `CurrentCash @ +0xB4`), `FEPlayerCarDB` (`+0x414`, size `0x8CC8`: `FECarRecord[200]`, `FECustomizationRecord[75]` of `0x198` bytes, `FECareerRecord[25]`), `LocalPlayer`, `GRaceStatus` (`*0x0091E000`), `GRacerInfo`, `AICopManager` (`*0x0092C67C - 0x54`), `TrackStreamer` (`0x009AA9D0`), and `cFEng` (`*0x0091CADC`).

### 3.4 `s-b-repo/nfsmw-2005-sdk` (BSD-3-Clause License; bundles `MinHook` under BSD-2-Clause)
- **Evaluation:** Provides clean CMake build patterns and vendored x86 `MinHook` (`extern/minhook`), plus typed wrappers for memory safety and logging. However, its high-level SDK surface covers only a small subset of Free Roam / Career / Split-Screen internals (missing `eView` split-screen passes, `FEPlayerCarDB` dual-profile switching, `AICopManager` dual pursuits, and `Minimap` dual transforms).
- **Decision:** Vendor `MinHook` (BSD-2-Clause) directly for function prologue detours alongside verified call-site/vtable chaining in our `HookManager`, and define exact verified POD struct layouts grounded in `nfsmw-2005-re` + our direct `speed.exe` disassemblies without introducing redundant wrapper layers.

---

## 4. Key Conflicts, Engine Bugs & Architectural Root Causes Identified

1. **The Career vs. Split-Screen Gate (`0x00662A62` & 45 `Sim::GetUserMode` Sites):**
   - Setting `Sim::mUserMode = 1` globally fixes 2-player creation (`CreatePlayers`, `CreateCars`, `HUD_Player1/2.fng`, `eViews`), **but** simultaneously disables Career AI racers (`0x0061DC86`), skips Career post-race/milestone/marker screens (`0x0060AD7B`), skips Career race triggers/rankings (`0x005FF317`, `0x006058B0`, `0x006120D6`, `0x006258C1`), hides world flares/props (`0x0075390B`), and silences police sirens/SoundAI (`0x004E6434`, `0x007207DF`).
   - **Resolution:** In Co-op Career mode, `Sim::mUserMode` is set to `1` for player/camera/HUD/input creation, while Career gameplay, AI opponents, post-race progression, and pursuit audio call sites are selectively routed to single-player Career semantics (`0`) with explicit 2-player cooperative handlers.

2. **`CreateCars @ 0x006F47A0` Frees `SplitScreenCustomization` (`db + 0x46C`):**
   - Disassembly of `CreateCars` confirms that after spawning Player 2's `PVehicle` using `FEDatabase->SplitScreenCarType` (`db + 0x470`) and `FEDatabase->SplitScreenCustomization` (`db + 0x46C`), the engine calls `bFree(db->SplitScreenCustomization)` (`0x004655F0`) and nulls the pointer.
   - **Resolution:** `VehicleManager` must hook `CreateCars @ 0x006F4EE5` so every Free Roam entry, Career Race entry, and Race Restart freshly populates `db + 0x470` and a game-heap `bMalloc(0x198)` buffer at `db + 0x46C` from **Player 2's persistent Co-op Career Garage** (and positions Player 2's car cleanly beside/behind Player 1 in Free Roam via `WRoadNav`).

3. **32-Bit 2 GB Virtual Address Space (`LARGE_ADDRESS_AWARE = False`):**
   - `speed.exe` PE `Characteristics = 0x010F` lacks `IMAGE_FILE_LARGE_ADDRESS_AWARE` (`0x0020`). Recklessly allocating hundreds of megabytes causes D3D9 `CreateTexture` or `TrackStreamer` out-of-memory crashes.
   - **Resolution:** Keep `FrameMalloc` at `2 x 4 MB` and `CarLoaderPoolSizes` at a conservative `82,768` KB (~81 MB, configurable in `.ini`), monitor `GlobalMemoryStatusEx` + largest contiguous free region in `CrashDiagnostics`, and release `D3DPOOL_DEFAULT` render targets on `IDirect3DDevice9::Reset`.

4. **Safe House / Car Lot / Customize Shop Single-Profile Assumption:**
   - Career menus (`SafeHouseMain.fng`, `CarLotMain.fng`, `CustomizeMain.fng`, `CustomizePerformance.fng`, etc.) hardcode `FEDatabase->CurrentUserProfiles[0]` (`db + 0x10`) for `CurrentCar`, `CurrentCash`, and `mPlayersCarStable`.
   - **Resolution:** Maintain two complete, isolated player garage contexts (`PlayerCareerState[0]` and `PlayerCareerState[1]`, each owning its own `FEPlayerCarDB`, `CurrentCar` handle, `CurrentCash`, and personal stats) plus a **Shared Campaign State** (Blacklist bin, completed events, milestones, bounty, unlocks). Provide a native FNG **Active Shop/Garage Player Switcher (Player 1 / Player 2)** in Safe House, Car Lot, and Customize menus that swaps the active stable/car/cash into `CurrentUserProfiles[0]` atomically while keeping campaign/unlock flags synchronized and syncing both players' configurations to the separate versioned Co-op Career save on exit/save.

---

## 5. Third-Party Licensing & Attribution Summary

All reference materials are permissively licensed and compatible with clean-room modular native C++ development:
- `Abdullah374/NFS_MW_SplitScreenMOD` — **MIT License**
- `StCost/nfs-most-wanted-together` — **MIT License**
- `s-b-repo/nfsmw-2005-re` (incorporating `berkayylmao` NFSPluginSDK MW05 headers) — **BSD-3-Clause License**
- `s-b-repo/nfsmw-2005-sdk` — **BSD-3-Clause License**
- `TsudaKageyu/minhook` — **BSD-2-Clause License**

Full copyright notices and license texts will be included in `THIRD-PARTY-NOTICES.txt` in Stage 1 and in the final Stage 8 release package. **Zero** EA proprietary binaries or extracted game assets will be redistributed.
