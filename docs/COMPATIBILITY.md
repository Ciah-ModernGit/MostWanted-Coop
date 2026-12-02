# Compatibility Matrix — NFSMW Co-op Career Split Screen (`v1.6.0`)

- **Document Version:** `v1.6.0`
**Audit Date:** `2026-12-02`

---

## 1. Executable Support

| Executable / Release | Status | Notes |
|---|---|---|
| **NFSMW (2005) PC v1.3 (`speed.exe`, `6,029,312` bytes, MD5 `c0516b485065fabdd69579816b5df763`)** | **Supported** | Verified target (`ImageBase = 0x00400000`, `EntryPoint = 0x007C4040`). |
| **NFSMW PC v1.3 with 4GB / LAA flag enabled** | **Supported** | `VersionGuard` explicitly accepts both `LAA=False` and `LAA=True` v1.3 executables; recommended when pairing co-op with HD texture packs. |
| **NFSMW PC v1.2 / Encrypted Retail SafeDisc EXE / Demo** | **Cleanly Skipped** | `VersionGuard` logs the mismatch to `scripts\NFSMWCoopCareer.log` and aborts hook installation without modifying memory. |

---

## 2. Mod & ASI Plugin Interoperability

> Only claim runtime compatibility where verified or explicitly inspected in code; **Not verified** combinations have not been systematically tested.

| Mod / Plugin | Status | Notes |
|---|---|---|
| **Ultimate ASI Loader (`dinput8.dll` x86)** | **Required** | Required to load `scripts\NFSMWCoopCareer.asi`. Keep only one copy of `NFSMWCoopCareer.asi` inside `scripts\`. |
| **NFSMW Extra Options (`NFSMWExtraOptions.asi`)** | **Observed Compatible** | Inspected alongside `scripts\`; `HookManager::HookCall` chains `E8` call detours cleanly. Keep `ExperimentalSplitScreenFix = 0` in ExtraOptions settings. |
| **ThirteenAG Widescreen Fix (`NFSMW.WidescreenFix.asi`)** | **Designed Compatible *(Not systematically verified)*** | `CameraManager` queries live D3D9 backbuffer dimensions and applies split-screen scaling after `eViewPlatInterface::CalcMatrices`. |
| **Borderless Fullscreen & Overlays (`BorderlessWindowed = 1`)** | **Experimentally Implemented** | Sets `g_WindowedMode = 1` (`0x00982BF0`) + popup borderless window so `Win+Shift+S`, `PrintScreen`, and `F12` capture cleanly. Set `BorderlessWindowed = 0` if using a wrapper requiring exclusive fullscreen. |
| **`XtendedInput` (`XtendedInput.asi`)** | **Incompatible / Conflict** | `NFSMWCoopCareer.asi` implements its own XInput + DirectInput8 + Dual-Keyboard virtual `IOModule` devices and `Options -> Controls` hooks. Running both duplicates or overrides controller bindings. |
| **Addon Car Mods (Unlimiter / Binary / VltEd)** | **Designed Compatible *(Not systematically verified)*** | `VehicleManager` resolves vehicles via `Attrib::StringHash32` (`0x00454640`) and `FECarRecord::vehicleKey`; monitor 2 GB VA usage on stock non-LAA `speed.exe`. |

---

## 3. Input Devices & Operating Systems

| Platform / Hardware | Status | Notes |
|---|---|---|
| **Windows 10 / Windows 11 (x64 & x86 Desktop)** | **Supported** | Primary development target (D3D9 + DWM + Win32). |
| **XInput Controllers (`Slot 0..3`)** | **Experimentally Implemented** | Loaded dynamically after `IOModule::Initialize`; supports hot-plug notifications and partner slot isolation. |
| **USB DirectInput8 Controllers (`USB Direct 0..3`, INI `10..13`)** | **Experimentally Implemented** | Enumerated alongside XInput with `IG_` GUID deduplication; broad multi-brand hardware matrix remains pending verification. |
| **Shared Keyboard (`P1` + `P2`)** | **Experimentally Implemented** | Independent default keymaps (`Arrows` vs `W/S/A/D` + `Numpad`) customizable via `Options -> Controls`. |
| **Wine / Proton / Steam Deck (Linux)** | **Not verified** | Not tested; Win32 DWM/D3D9 borderless and raw input timing behavior may differ. |

See [`ENGINE_COMPATIBILITY.md`](ENGINE_COMPATIBILITY.md) and [`KNOWN_ISSUES.md`](KNOWN_ISSUES.md).
