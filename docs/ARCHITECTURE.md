# Architecture and implementation boundary

**Revision:** 1.0.5 — 2026-11-29  
**Target:** Need for Speed: Most Wanted (2005), PC `speed.exe` v1.3, Win32 x86  
**Build:** C++17 ASI plugin for Windows

> This file documents the architecture that is actually represented in the current source tree. The desired full co-op Career design is a roadmap, not an implemented or runtime-verified feature. Use `PROJECT_STATUS.md` and `TEST_REPORT.md` for the evidence boundary.

## 1. Runtime startup

```mermaid
flowchart TD
    A[ASI loader attaches plugin] --> B[DllMain: disable thread callbacks]
    B --> C[Queue worker thread and return]
    C --> D[Pin module for process lifetime]
    D --> E[Resolve game and scripts paths]
    E --> F[Load INI and initialize log]
    F --> G[Verify supported speed.exe layout and signatures]
    G -->|unsupported| H[Abort without patching]
    G -->|supported| I[Initialize diagnostics and hook manager]
    I --> J[Install early input/render hooks]
    J --> K[Hook IOModule initialization]
    K --> L[Install late input, render, Career and vehicle hooks]
    J --> M[Worker fallback checks for an already initialized IOModule]
    M --> L
```

The worker-thread path keeps configuration I/O, XInput DLL loading, diagnostics, and hook installation out of `DllMain` while the Windows loader lock is held. The plugin pins its module for the process lifetime after worker startup; it is intentionally not hot-unloadable. Late subsystem installation has an interlocked duplicate guard.

## 2. Source modules

| Directory | Existing implementation | Boundary |
|---|---|---|
| `src/core/` | Bootstrap, configuration, logger, version guard, hook manager, crash diagnostics | Static source reviewed; Windows runtime not tested |
| `src/game/` | Fixed address map and game structure declarations | Must match the exact supported executable; not portable to other versions |
| `src/input/` | XInput polling, keyboard fallback, virtual input-device registration, input hooks | Source exists; device behavior needs in-game validation |
| `src/player/` | Two in-memory player contexts and runtime state | Not a complete pair of independently persisted Career profiles |
| `src/render/` | Camera helpers, two-pass split-screen renderer, D3D9 hooks | Source exists; render correctness/reset behavior not runtime-verified |
| `src/world/` | Career user-mode mediation, streaming helpers, early P2 vehicle creation path | Prototype; not a complete co-op gameplay lifecycle |
| `src/save/` | Versioned standalone save container, CRC, backup/restore logic | Not connected to Career load/save events |
| `tests/` | Host-side tests for helper logic, hook mechanics, save backend and static executable addresses | Not executed in this Linux review environment |

## 3. Input defaults

The install package includes `config/NFSMWCoopCareer_Controls.ini`, copied to the game's `scripts` directory.

- Player 1 uses XInput slot 0 by default; keyboard fallback is Arrow keys, Space, X, Left Shift, Left Ctrl, A, R, C, B, Esc.
- Player 2 uses XInput slot 1 by default; keyboard fallback is I/K/J/L, H, O, U, N, M, Y, V, P, Backspace.
- Keyboard fallback is enabled for both by default. Setting `Player1Device=-1` or `Player2Device=-2` in `NFSMWCoopCareer.ini` forces the matching keyboard set; `-1` selects Set A and `-2` selects Set B.
- Each controller and keyboard binding can be edited in `NFSMWCoopCareer_Controls.ini`. Values are read as XInput binding names or hexadecimal Windows virtual-key codes.

These are mappings in the code/configuration, not proof that both devices work correctly in the live game.

## 4. Not implemented end-to-end

The current tree does not contain a working implementation for:

- independent P1/P2 garage inventories, purchases, cash, and customization transactions;
- automatic co-op save/load integrated into Career lifecycle events;
- native Career co-op menu, garage player switcher, and complete UI flow;
- cooperative race entry, finish coordination, rewards, or Blacklist/boss progression;
- police pursuit coordination, shared heat/bounty, and single-player bust continuation.

The standalone `SaveManager` must not be mistaken for complete vanilla-save isolation. Until the engine Career state is synchronized and the save manager is connected to all relevant game events, test only with disposable game/profile copies.

## 5. Evidence required before calling it working

1. Build with Visual Studio 2022 x86 tools on Windows.
2. Run `CoopCoreTests.exe` against the exact `speed.exe` to validate the expected PE layout, call targets, vtable entries, and patch bytes.
3. Confirm `scripts/NFSMWCoopCareer.log` records successful initialization and both virtual devices.
4. Test two input devices, split viewport/cameras, HUD/minimap composition, alt-tab/device reset, Free Roam and Career load transitions on a disposable game copy.
5. Capture logs and gameplay evidence for every claimed pass. A successful file copy or host test alone is not a live-game pass.

See `IMPLEMENTATION_ROADMAP.md` for future stages and `PROJECT_STATUS.md` for the latest inventory.
