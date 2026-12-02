# Compatibility Matrix — NFSMW Co-op Career Split Screen

## Executable Support

| Executable / Release | Status | Notes |
|---|---|---|
| **NFSMW (2005) PC v1.3 (`speed.exe`, 6,029,312 bytes, MD5 `c0516b485065fabdd69579816b5df763`)** | **Supported** | Primary verified target (`EntryPoint = 0x007C4040`). |
| **NFSMW PC v1.3 with 4GB / LAA header flag enabled** | **Supported** | `VersionGuard` supports both `LAA=False` and `LAA=True` builds of v1.3. |
| **NFSMW PC v1.2 / Encrypted Retail SafeDisc EXE** | **Cleanly Skipped** | `VersionGuard` logs a clear message and aborts patching without crashing. |

## Mod & ASI Plugin Interoperability

| Mod / Plugin | Status | Notes |
|---|---|---|
| **Ultimate ASI Loader (`dinput8.dll`)** | **Required** | Standard ASI loader; keep `NFSMWCoopCareer.asi` inside `scripts\` only. |
| **NFSMW Extra Options (`NFSMWExtraOptions.asi`)** | **Compatible** | Audited in `scripts\`; relative `E8` call hooks chain cleanly via `HookManager::HookCall`. Avoid using ExtraOptions hotkeys that force incompatible camera modes mid-split. |
| **ThirteenAG Widescreen Fix (`NFSMW.WidescreenFix.asi`)** | **Compatible** | `SplitScreenRenderer` dynamically queries the live `IDirect3DDevice9` backbuffer dimensions (`1280x720`, `1920x1080`, `2560x1440`, ultrawide) and hooks `IDirect3DDevice9::Reset`. |
| **XtendedInput (`XtendedInput.asi`)** | **Note** | `NFSMWCoopCareer.asi` includes its own built-in XInput + Dual-Keyboard virtual `InputDevice` router. Using two separate XInput replacement ASIs simultaneously may duplicate controller menu inputs. |
| **Addon Car Mods (Unlimiter / Binary / VltEd)** | **Compatible** | Stock and addon cars resolved via `Attrib::StringHash32` (`0x00454640`) and `FECarRecord::vehicleKey` work for both Player 1 and Player 2. |
