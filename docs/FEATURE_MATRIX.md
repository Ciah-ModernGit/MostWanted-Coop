# Feature Matrix — NFSMW Co-op Career Split Screen (`v1.6.0`)

- **Document Version:** `v1.6.0`
- **Audit Date:** `2026-12-02`
**Target:** *Need for Speed: Most Wanted (2005)* PC v1.3 (`speed.exe`, `6,029,312` bytes)

> This matrix reflects the `v1.6.0` implementation status alongside its verification boundary. See [`IMPLEMENTATION_ROADMAP.md`](IMPLEMENTATION_ROADMAP.md) for stage history and [`TEST_REPORT.md`](TEST_REPORT.md) for automated vs. runtime test evidence. *(Note: Stage 0 on `2026-11-28` began from zero custom co-op source code; see [`PROJECT_AUDIT.md`](PROJECT_AUDIT.md) for that historical baseline.)*

### Status Legend
- **Implemented:** Code present in `src/` and covered by previously reported automated unit/signature checks (`CoopCoreTests.exe`).
- **Experimentally implemented:** Implemented in-engine via `speed.exe` hooks and used in targeted desktop testing, but relies on runtime memory assumptions and awaits broader end-to-end / multi-hardware verification.
- **Partially supported:** Functional within explicit design or engine constraints noted below.
- **Planned:** Future work not yet implemented.
- **Not verified:** Not systematically tested across target configurations.

---

## 1. Core Foundation & Safety Infrastructure

| Feature / Subsystem | Module | Status | Notes |
|---|---|---|---|
| Ultimate ASI Loader integration (`scripts\NFSMWCoopCareer.asi`) | `ModBootstrap` | **Implemented** | Synchronous main-thread initialization + process singleton mutex. |
| `speed.exe` v1.3 PE & multi-point byte `VersionGuard` | `VersionGuard` | **Implemented** | Aborts cleanly without patching unsupported EXEs. |
| MinHook detours + `E8` call chaining + rollback | `HookManager` | **Implemented** | Chains cleanly with `NFSMWExtraOptions.asi`. |
| INI configuration + VEH crash logger | `ConfigurationManager`, `CrashDiagnostics`, `Logger` | **Implemented** | Captures exception registers, VA memory headroom, and stack dump to log. |

---

## 2. Split-Screen Rendering, Cameras & HUD

| Feature / Subsystem | Module | Status | Notes |
|---|---|---|---|
| Two-pass D3D9 horizontal split screen (`eView[1]` top, `eView[2]` bottom) | `SplitScreenRenderer`, `CameraManager` | **Experimentally implemented** | Dynamic backbuffer sizing + `IDirect3DDevice9::Reset` handling + divider control. |
| `FrameMalloc` 2x4 MB expansion & `CarLoaderPoolSizes` 82 MB pool | `SplitScreenRenderer`, `ModBootstrap` | **Implemented** | Safely clamped when non-LAA free VA is tight. |
| Car skin compositor `512x512`->`256x256` swatch bounds guard (`0x0073B010`) | `SplitScreenRenderer` | **Experimentally implemented** | Fixes `0x0073B324` race-entry crash (`v1.5.1`). |
| Separate P1 & P2 minimaps + live racer/police blips | `SplitScreenRenderer` | **Experimentally implemented** | Merged 8-tile decompression budget (`<= 9` slots). |
| Motion blur during active split screen | `SplitScreenRenderer` | **Partially supported** | Forced off (`0x009017DC`) during 2P rendering to avoid cross-view ghosting; restored on 1P return. |
| DWM `BorderlessWindowed = 1` + `F12`/`PrintScreen` BMP capture | `SplitScreenRenderer` | **Experimentally implemented** | Writes to clipboard + `Documents\NFS Most Wanted\Screenshots\`. |

---

## 3. Input Routing & Native Controls UI

| Feature / Subsystem | Module | Status | Notes |
|---|---|---|---|
| XInput (`Slot 0..3`) + USB DirectInput8 (`Slot 0..3`, INI `10..13`) | `InputRouter` | **Experimentally implemented** | Includes `IG_` GUID deduplication & `AssignPlayerControllerSlot` zero-collision swap. |
| Dual independent keyboards + configurable bindings | `InputRouter` | **Experimentally implemented** | Persisted in `NFSMWCoopCareer_Controls.ini`. |
| Native `Options -> Controls` (`P1/P2` tabs, `[3] Slot`, `[4] Detect Pad`) | `InputRouter`, `NativeUIManager` | **Experimentally implemented** | Styled native EA buttons + live top-right **DETECTED CONTROLLERS** radar. |
| Mid-game controller hot-plug PS5-style toast notifications | `InputRouter`, `NativeUIManager` | **Experimentally implemented** | Works without restarting `speed.exe`; broad multi-brand pad matrix **Not verified**. |

---

## 4. Free Roam, Garages & Simultaneous Split-Screen Shops

| Feature / Subsystem | Module | Status | Notes |
|---|---|---|---|
| Career Free Roam co-op entry + side-by-side spawn (`3.3m`) | `CareerManager`, `VehicleManager` | **Experimentally implemented** | `CareerAwareGetUserMode` mediates `Sim::GetUserMode` Career sites; `F8` regroup hotkey. |
| Dual `TrackStreamer` + `.vp6` FMV quiet guard | `CareerManager` | **Experimentally implemented** | Preserves video playback compatibility in Career cutscenes. |
| Free Roam location triggers + Co-op mutual consent | `CareerManager` | **Experimentally implemented** | Both P1 and P2 can enter Safe Houses, Car Lots, Customize Shops, and Events (`v1.6.0`). |
| Simultaneous Split-Screen Car Select, Car Lot & Customize Shop | `SplitCarSelect`, `SplitCustomizeShop`, `GarageManager` | **Experimentally implemented** | Dual independent cash wallets, 3D previews, Performance/Parts/Visuals editing without `[TAB]` (`v1.6.0`). |
| Razor Prologue & Mia Car Lot Tutorial (Bin 16) | `CareerManager` | **Partially supported** | Kept 1-player intentionally until the Career profile owns its first car. |

---

## 5. Career Racing, Blacklist Bosses & Police Pursuits

| Feature / Subsystem | Module | Status | Notes |
|---|---|---|---|
| 2-wide starting grid (AI/Boss front, P1+P2 back row) & Co-op Team Victory | `RaceCoordinator` | **Experimentally implemented** | Pays full rewards to both players (`FullRewardEachPlayer = 1`). |
| Blacklist Boss multi-race progression (`#15`–`#1`) | `RaceCoordinator` | **Experimentally implemented** | `0x006058B0`/`0x0060AC20`/`0x00603220`/`0x008A170C` Team Victory fixes (`v1.6.0`); full `#15 -> #1` campaign **Not verified**. |
| All 6 race modes (Circuit, Sprint, Drag, Knockout, Tollbooth, Speedtrap) across all tiers | `RaceCoordinator` | **Not verified** *(sys. matrix)* | Core logic/hooks present; systematic playthrough across every tier/mode pending verification. |
| Unbiased Co-op Police Pursuits (`SharedHeat`, bounded reinforcements) | `PursuitCoordinator` | **Experimentally implemented** | Includes cop audio fixes (`0x004E643C`, `0x007207E7`, `0x00709DEA`) & P2 evade crash guards (`v1.6.0`). |
| `SharedTeamBust = 1` & Both-Must-Evade garage lock | `PursuitCoordinator`, `CareerManager` | **Experimentally implemented** | Partner danger HUD warning; evaded player roams free while shops lock until partner evades (`v1.6.0`). |

---

## 6. Save System, Testing & Future Roadmap

| Feature / Subsystem | Module | Status | Notes |
|---|---|---|---|
| Isolated per-profile `coop_career.sav` + `.bak` + vanilla save guard | `SaveManager`, `GarageManager` | **Implemented** | `Hook_BuildProfileSaveBuffer @ 0x0058FD10` prevents P2 leaking into P1's vanilla profile. |
| Automated unit + PE signature console test suite (`CoopCoreTests.exe`) | `tests/CoopCoreTests.cpp` | **Implemented** | Previously reported `743 passed` for `v1.6.0`; not re-executed in `2026-12-02` docs-only pass. |
| Save format schema v2+ automatic migration | `SaveManager` | **Planned** | Schema v1 currently in use; future schema bump will add migration. |
| Automated D3D9 GPU / live input regression harness | — | **Planned** | Desktop playtesting is manual today. |
| Wine / Proton / Steam Deck & multi-GPU compatibility matrix | — | **Not verified** | Untested outside native Windows 10/11 desktops. |
