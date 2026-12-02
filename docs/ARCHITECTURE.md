# Architecture and Implementation Boundary — NFSMW Co-op Career (`v1.6.0`)

- **Revision:** `1.6.0 — 2026-12-02`
- **Target:** *Need for Speed: Most Wanted (2005)*, PC `speed.exe` v1.3, Win32 x86
**Build:** C++17 ASI plugin (`NFSMWCoopCareer.asi`) for Windows

> This document describes the architecture implemented in the `v1.6.0` source tree. For per-feature verification status and evidence boundaries, see [`FEATURE_MATRIX.md`](FEATURE_MATRIX.md), [`IMPLEMENTATION_ROADMAP.md`](IMPLEMENTATION_ROADMAP.md), and [`TEST_REPORT.md`](TEST_REPORT.md).

---

## 1. Runtime Startup (Deterministic Synchronous Main-Thread Boot)

```mermaid
flowchart TD
    A[Ultimate ASI Loader attaches NFSMWCoopCareer.asi] --> B[DllMain calls ModBootstrap::OnProcessAttach]
    B --> C[DisableThreadLibraryCalls + Pin module + Process Singleton Mutex]
    C --> D[Resolve game root & scripts dir; load NFSMWCoopCareer.ini]
    D --> E{VersionGuard::VerifyCurrentProcess}
    E -->|Unsupported EXE| F[Log reason & abort without patching]
    E -->|PC v1.3 Verified| G[Install CrashDiagnostics VEH + HookManager]
    G --> H[Load Controls INI + Resize CarLoaderPoolSizes & optional BorderlessWindowed]
    H --> I[Install early InputRouter & SplitScreenRenderer hooks + Hook IOModule::Initialize]
    I --> J[Main Thread: IOModule::Initialize completes -> InstallLateSubsystems]
    J --> K[Deferred XInput load + Late hooks for Input, Render, Garage, Career, Vehicle, Race, Pursuit, NativeUI]
    K --> L[Register PostHud frame callbacks on SplitScreenRenderer]
```

To avoid race conditions against `speed.exe`'s single-threaded heap (`bMalloc` / `GameNew`) and loader-lock stalls (fixed in `v1.1.0`), `ModBootstrap::OnProcessAttach` runs **synchronously on the main game thread** with no `CreateThread` background worker:
- Heavy `LoadLibraryA("xinput...")` and `VirtualAlloc`-backed `VirtualInputDevice` / `FEJoyInput` setup are deferred until `Hook_IOModuleInitialize` runs on the main thread inside `WinMain`.
- An interlocked duplicate guard (`s_lateInstalled`) prevents double installation even if an injector attaches late, and a `Local\NFSMWCoopCareer_<PID>` mutex keeps duplicate `.asi` files inert.

---

## 2. Source Modules

| Directory | Implemented Components in `v1.6.0` | Architectural Role |
|---|---|---|
| `src/dllmain.cpp` | `DllMain` entry point | Forwards `DLL_PROCESS_ATTACH` / `DLL_PROCESS_DETACH` to `ModBootstrap`. |
| `src/core/` | `ModBootstrap`, `VersionGuard`, `HookManager`, `ConfigurationManager`, `CrashDiagnostics`, `Logger` | Boot orchestration, PE/byte signature checking, MinHook + `E8` call chaining + `WriteMemory` rollback, INI config, VEH crash logger, timestamped log. |
| `src/game/` | `GameAddresses.h`, `GameTypes.h` | Verified fixed virtual addresses and binary struct layouts (`FEPlayerCarDBBlob`, `FECustomizationRecord`, `GRaceStatus`, `eView`, etc.) for English PC v1.3 `speed.exe`. |
| `src/player/` | `PlayerContext` | Isolated runtime contexts for Player 1 and Player 2 (alias, cash, `FEPlayerCarDB`, active car handle/key, controller/keyboard slot, stats). |
| `src/input/` | `InputRouter` | XInput (`0..3`) + USB DirectInput8 (`10..13`) + dual isolated keyboard sets (`NFSMWCoopCareer_Controls.ini`), auto-swap zero-collision slot assignment, hot-plug detection, and `Options -> Controls` (`UIOptionsPCController`) integration. |
| `src/render/` | `SplitScreenRenderer`, `CameraManager` | D3D9 2-pass top/bottom viewport split (`eView[1]` / `eView[2]`), `FrameMalloc` (`2 x 4 MB`), `IDirect3DDevice9::Reset` safety, dual per-player minimaps, DWM `BorderlessWindowed`, `F12`/`PrintScreen` `.bmp` + clipboard capture, `0x0073B010` skin compositor swatch bounds guard (`v1.5.1`). |
| `src/world/` | `CareerManager`, `VehicleManager` | `CareerAwareGetUserMode` mediation, side-by-side Free Roam spawning (`3.3m`), dual `TrackStreamer` + `.vp6` FMV quiet guard, `F8` regroup, Free Roam shop/event trigger consent (`Engage_Mechanic`, `v1.6.0`), `Pursuit`-locked garages, and `Hook_ConstructP2Vehicle`. |
| `src/garage/` | `GarageManager`, `SplitCarSelect`, `SplitCustomizeShop` | Independent P1/P2 car stables & cash wallets, `Hook_BuildProfileSaveBuffer` (`0x0058FD10`) vanilla save protection, Simultaneous Split-Screen Car Select / Car Lot (`Car_Select.fng`), and Simultaneous Customize Shop (`CustomizeMain`, `v1.6.0`) with legacy `[TAB]` fallback. |
| `src/gameplay/` | `RaceCoordinator`, `PursuitCoordinator` | 2-wide starting grid (`Hook_InitRacersFinish @ 0x0061E27C`), AI/Boss retention, Co-op Team Victory payouts, **v1.6.0** Blacklist Boss multi-race progression hooks (`0x006058B0`, `0x0060AC20`, `0x00603220`, `0x008A170C`), dual-player `AIPursuit` sync, bounded cop reinforcements, `SharedHeat`, `SharedTeamBust`, Both-Must-Evade garage lock, and P2 evade crash guards (`0x00590160`, `0x00411240`). |
| `src/ui/` | `NativeUIManager` | State-block-safe D3D9 overlays styled to match EA Black Box UI: `SELECTING`/`READY` Car Select headers, Customize banners, native `Options -> Controls` buttons (`[3] Slot`, `[4] Detect Pad`) + live Detected Controllers radar, PS5-style hot-plug toasts, and pursuit/consent HUD prompts. |
| `src/save/` | `SaveManager` | Per-profile isolated binary container (`Documents\NFS Most Wanted\CoopCareer\<ProfileName>\coop_career.sav`), IEEE CRC32 validation, `.tmp` atomic write + `.bak` backup & fallback recovery. |
| `tests/` | `CoopCoreTests.cpp` | Standalone 32-bit console verification suite (`14` check blocks across Stages 1–11 + static `speed.exe` v1.3 PE/signature audits). |

---

## 3. Input & Configuration Defaults (`v1.6.0`)

Install packages and source installs deploy [`../config/NFSMWCoopCareer.ini`](../config/NFSMWCoopCareer.ini) and [`../config/NFSMWCoopCareer_Controls.ini`](../config/NFSMWCoopCareer_Controls.ini) to `<GameRoot>\scripts\`:

- **Device Slot Encoding (`[Input]`):**
  - `0..3` = XInput Controller Slot `0..3` (default: `Player1Device = 0`, `Player2Device = 1`)
  - `10..13` = USB DirectInput8 Controller Slot `0..3`
  - `-1` = Controller OFF (Keyboard Only)
- **Keyboard Fallback (`Player1KeyboardFallback = 1`, `Player2KeyboardFallback = 1`):**
  - **Player 1 (`[Player1Keyboard]`):** `Up`/`Down`/`Left`/`Right`, `Space` (Handbrake), `Right Ctrl` / `X` (Speedbreaker), `Left Shift` / `N` (Nitrous), `Left Ctrl` / `Right Alt` (Shift Down/Up), `R` (Reset), `Enter` (Engage), `B` (Blacklist/SMS), `M` / `9` / `T` / `V` / `L` / `P`.
  - **Player 2 (`[Player2Keyboard]`):** `W/S/A/D` or `Numpad 8/5/4/6`, `F` / `Numpad 0` (Handbrake), `E` / `Numpad +` (Speedbreaker), `Q` / `Right Shift` (Nitrous), `Z` / `C` (Shift Down/Up), `G` (Reset), `Y` (Engage), `U` (Blacklist/SMS), `I` / `K` / `O`.
- All keyboard and controller bindings are persisted as hex Virtual-Key codes or named pad tokens (`RT`, `LT`, `LSLEFT`, `BUTTON1`..`16`, etc.) and editable live in **`Options -> Controls`**.

---

## 4. Verification & Evidence Boundary

- Automated console tests (`CoopCoreTests.exe`) validate unit logic, data layouts, save/config round-trips, and static `speed.exe` v1.3 instruction signatures.
- Live runtime rendering, physical controllers, audio, and multi-race campaign flows cannot be exercised by `CoopCoreTests.exe` alone and require desktop testing on a Windows system with unmodified `speed.exe` v1.3. See [`TEST_REPORT.md`](TEST_REPORT.md) and [`ENGINE_COMPATIBILITY.md`](ENGINE_COMPATIBILITY.md).
