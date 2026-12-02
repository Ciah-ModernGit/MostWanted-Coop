# Test & Verification Report — NFSMW Co-op Career Split Screen (`v1.6.0`)

- **Document Version:** `v1.6.0`
- **Documentation Audit Date:** `2026-12-02`
- **Target Game Executable:** *Need for Speed: Most Wanted (2005)* PC v1.3 (`speed.exe`, `6,029,312` bytes, MD5 `c0516b485065fabdd69579816b5df763`, `EntryPoint = 0x007C4040`)
**Plugin Target:** `scripts\NFSMWCoopCareer.asi` (Win32 PE32 x86 Release)

> **Verification Honesty Notice:** During this documentation consistency revision (`2026-12-02`), `build\CoopCoreTests.exe` was **not** present in the repository working tree and was **not** rebuilt or executed (per strict documentation-only revision scope). The `v1.6.0` automated result (`743 passed, 0 failed, 0 skipped`) reported in [`../CHANGELOG.md`](../CHANGELOG.md) is therefore labeled below as a **previously reported automated test result**, and static inspection of [`../tests/CoopCoreTests.cpp`](../tests/CoopCoreTests.cpp) (1,211 lines) confirms the test definitions exist in source. Note also that line 1174 of `tests/CoopCoreTests.cpp` still prints a legacy `v1.1.0` banner string in stdout despite executing all Stage 1–11 v1.6.0 suites.

---

## 1. Verified Automated Tests (This Documentation Audit Pass)

- **Executable Automated Tests Run in This Pass:** **None executed** (documentation-only scope; no binaries were compiled or launched).
- **Source Inspection Performed (`2026-12-02`):** Static read-only verification of [`../tests/CoopCoreTests.cpp`](../tests/CoopCoreTests.cpp) confirmed all 14 check blocks (12 named test functions plus pointer-size and Stage 3 inline checks) are implemented and invoked from `main()`:
  1. `sizeof(void*) == 4` (Win32 x86 guard)
  2. `TestVersionGuardAndBinaryAddresses` (verifies `speed.exe` v1.3 size, PE headers, and byte signatures when `speed.exe` path is supplied)
  3. `TestHookManagerChainingAndRollback`
  4. `TestConfigurationAndDiagnostics`
  5. `TestStage2TwoPlayerFoundation`
  6. `TestSaveManagerVersionedPersistence`
  7. Stage 3 `CareerManager::EvaluateCareerAwareUserMode` & `VehicleManager::ComputeStaggeredSpawnBehind`
  8. `TestStage4To6GarageRaceBossAndPursuitLogic`
  9. `TestSplitCarSelectAndPerProfileSaves`
  10. `TestStage8ControllerSlotsDirectInputAndCollisionGuard`
  11. `TestStage9SideBySideFreeRoamAndCoopGridLayout`
  12. `TestSkinSwatchCacheSanitizer`
  13. `TestStage10FreeRoamConsentCarLotAndCustomizeShop`
  14. `TestStage11BlacklistBossTeamProgression`

To execute the automated test suite locally from a Windows build environment:

```bat
BUILD_AND_INSTALL.bat
```

Or run manually after compiling with [`../build.bat`](../build.bat):

```bat
build\CoopCoreTests.exe "D:\Games\NFSMW\speed.exe"
```

---

## 2. Previously Reported Automated Tests

These totals were recorded in prior build/release sessions and [`../CHANGELOG.md`](../CHANGELOG.md), and were **not** re-executed during this documentation pass:

| Version | Reported Date | Command / Binary | Reported Automated Result | Scope & Evidence Boundary |
|---|---|---|---|---|
| **v1.6.0** *(Current)* | `2026-12-02` *(prior session)* | `CoopCoreTests.exe` against `speed.exe` v1.3 | **743 passed, 0 failed, 0 skipped** | Pure C++ logic (Stages 1–11: `VersionGuard`, `HookManager`, config/save round-trips, Split Car Select & Simultaneous Customize Shop state machines, Free Roam trigger consent, Blacklist Boss multi-race Team Victory progression, pursuit & controller slot math) + static PE signature checks on `speed.exe` v1.3. |
| **v1.5.1** *(Historical)* | Prior release record | `CoopCoreTests.exe` | **644 passed, 0 failed** *(skip count not recorded)* | Added `0x0073B010` / `0x0073B061` / `0x0073B324` skin compositor audits & `TestSkinSwatchCacheSanitizer`. |
| **v1.5.0** *(Historical)* | Prior release record | `CoopCoreTests.exe` | **625 passed, 0 failed** *(skip count not recorded)* | Added `InitRacersFinish` (`0x0061E27C`) audit & `TestStage9SideBySideFreeRoamAndCoopGridLayout`. |
| **v1.1.0** *(Historical Baseline)* | `2026-11-29` | `CoopCoreTests.exe "d:\Games\NFSMW\speed.exe"` | **231 passed, 0 failed, 0 skipped** | Preserved historical baseline below (Sections 2.1–2.2). |

### 2.1 Historical `v1.1.0` Automated Test Baseline (`2026-11-29`)

> Preserved verbatim as the historical `v1.1.0` baseline (`231 passed, 0 failed, 0 skipped`). Do not treat this table as representing all v1.6.0 subsystems.

- **PE32 & `VersionGuard` (`v1.1.0`):** `sizeof(void*) == 4`, `speed.exe` size `6,029,312` bytes, `ImageBase = 0x00400000`, `EntryPoint = 0x007C4040`, invalid binary rejection.
- **`speed.exe` Binary Offset & Byte Audit (`v1.1.0`):** Verified 40 `E8` call sites, 5 vtable slots, and 11 inline byte-patch signatures across early `InputRouter`, `SplitScreenRenderer`, `CameraManager`, `CareerManager`, `VehicleManager`, `GarageManager`, `RaceCoordinator`, and `PursuitCoordinator`.
- **`HookManager` (`v1.1.0`):** Call chaining with `NFSMWExtraOptions.asi`, duplicate call-hook guard, MinHook trampoline creation & rollback.
- **`SaveManager` (`v1.1.0`):** Versioned `coop_career.sav` serialization, CRC32 validation, `.bak` backup rotation, corruption recovery, atomic failure non-mutation.
- **Early Gameplay Logic (`v1.1.0`):** Stock-catalog vs. owned-car isolation, Boss AI count, Cooperative Team Victory math, `SharedTeamBust` & cop retargeting helpers.

### 2.2 Historical `v1.1.0` 20-Case Matrix Snapshot (`2026-11-29`)

| ID | Historical `v1.1.0` Case | Recorded `v1.1.0` Status | Historical Note |
|---|---|---|---|
| **TC-01** | Clean boot on `speed.exe` v1.3 via Ultimate ASI Loader | PASS (Boot/Hook Init) | v1.1.0 process smoke check |
| **TC-02** | Unsupported EXE safety (`VersionGuard`) | PASS | Verified on non-v1.3 buffers |
| **TC-03** | Single-player Career & vanilla saves untouched | PASS | Verified `Hook_BuildProfileSaveBuffer @ 0x0058FD10` |
| **TC-04** | Top/Bottom split-screen camera & frustum math | PASS (Math/Hooks) / READY (GPU) | `0x006CFC09`, `0x006E759C`, `0x006E71D0` |
| **TC-05** | Independent P1 & P2 controllers + keyboard fallback | PASS (Unit/Hooks) / READY (Live) | Superseded by Stage 8 XInput + USB DirectInput8 in v1.4.0 |
| **TC-06** | P2 vehicle spawn without `0x006F4CE0` crash | PASS (Binary/Logic) / READY (Live) | `Attrib::StringHash32` + `Hook_ConstructP2Vehicle` |
| **TC-07** | Dual garages, wallets & `[TAB]` shop switcher | PASS (Logic/Hooks) / READY (Live) | `[TAB]` shop switcher superseded in v1.6.0 by Simultaneous Split-Screen shops |
| **TC-08** | Customization persistence across restarts | PASS (Save/Load) | `FECustomizationRecord` (`0x198`) & `FEPlayerCarDBBlob` (`0x8CC8`) |
| **TC-09** | Career Free Roam co-op & dual `TrackStreamer` | PASS (Hooks/Math) / READY (Live) | Upgraded in v1.5.0/v1.6.0 with side-by-side spawn & mutual trigger consent |
| **TC-10** | Dual per-player minimaps with AI & police blips | PASS (Hooks/Math) / READY (Live) | `0x0089B46C`, `0x006BE70F`, `0x006BE734`, `0x00579A8F`, `0x008A2040/44` |
| **TC-11** | Career Circuit & Sprint races + 2-wide grid | PASS (Math/Hooks) / READY (Live) | Upgraded in v1.5.0 (`Hook_InitRacersFinish @ 0x0061E27C`) |
| **TC-12** | Career Lap Knockout per-player elimination | PASS (Hooks) / READY (Live) | `Hook_KnockOut @ 0x0061146A` |
| **TC-13** | Career Tollbooth & Speedtrap (0-opponent safety) | PASS | `0x0061DD1F` underflow fix |
| **TC-14** | Blacklist Boss races (`P1 + P2 vs. Boss`) | PASS (Logic/Hooks) / READY (Live) | Multi-race progression fixed in v1.6.0 (`0x006058B0`..`0x008A170C`) |
| **TC-15** | Cooperative Team Victory payout | PASS | `0x00611B21` + `0x00611BA5` |
| **TC-16** | Police pursuits target both players fairly | PASS (Logic/Hooks) / READY (Live) | Updated in v1.6.0 for evasion fixes & Both-Must-Evade lock |
| **TC-17** | Roadblocks, Rhinos, helicopters & cop audio | PASS (Binary Patches) / READY (Live) | `0x0043EF4A`, `0x004E643C`, `0x007207E7`, `0x00709DEA` |
| **TC-18** | Shared Team Bust (`SharedTeamBust = 1`) | PASS (Logic/Hooks) / READY (Live) | `EvaluateSharedTeamBust` |
| **TC-19** | Resolution changes, Widescreen & D3D9 `Reset` | PASS (Code Audit) / READY (Live) | Dynamic `GetDesc` sizing & state-block reset |
| **TC-20** | Coexistence with `NFSMWExtraOptions.asi` | PASS | Hook chaining verified at runtime & in tests |

---

## 3. Interactive Runtime Tests

The repository does **not** include an automated GUI/Direct3D/controller runtime test suite. Interactive gameplay testing across versions `v1.4.0`–`v1.6.0` has been manual desktop playtesting focused on targeted user-reported scenarios:

- **Targeted Desktop Playtesting Reported Prior to `v1.6.0` Release:**
  - Split-screen Career entry (`AutoEnableCoopCareer = 1`) with separate minimaps and HUDs.
  - Native `Options -> Controls` (`< >` switcher, `[3] Slot`, `[4] Detect Pad`, PS5-style hot-plug toasts).
  - Side-by-side Free Roam spawning, shop trigger consent, and Simultaneous Split-Screen Car Select / Car Lot / Customize Shop.
  - Pursuit cooldown/reinforcement escape behavior, P2 pursuit-evade crash fixes (`0x0059019E`, `0x004112DE`), and Both-Must-Evade garage lock.
  - Blacklist Boss multi-race progression with Team Victory (`0x006058B0`, `0x0060AC20`, `0x00603220`, `0x008A170C`).

> **Boundary:** Because these were manual interactive desktop sessions on a single development machine rather than scripted reproducible hardware tests, they are **not** equivalent to broad automated regression coverage across external machines.

---

## 4. Pending Verification

The following scenarios remain **Pending Verification** (untested or not systematically benchmarked across environments):

1. **Full Campaign End-to-End Playthrough:** Uninterrupted Career playthrough from Blacklist #15 through Blacklist #1 Razor and the Final Pursuit without manual saves or restarts.
2. **All 6 Race Modes Across Multiple Tiers:** Comprehensive desktop verification of Circuit, Sprint, Drag, Lap Knockout, Tollbooth, and Speedtrap in both Career and Quick Race with varied `MaxAIRacers` (`0..6`) and player finish orders.
3. **Broad GPU, OS & Multi-Monitor Matrix:** Multi-vendor GPU verification (NVIDIA, AMD, Intel integrated), Windows 10 vs. Windows 11, ultrawide aspect ratios, non-100% Windows DPI scaling, and Wine/Proton/Linux (`Not verified`).
4. **Hardware Controller Matrix:** Simultaneous 2x XInput, 2x DirectInput8 generic USB pads, mixed XInput + DirectInput8, steering wheels, and repeated hot-plug/disconnect cycles mid-pursuit or mid-shop.
5. **Memory Stress Near 2 GB VA Limit:** Long-session memory stability with stock `LAA=False` `speed.exe` combined with third-party texture packs or custom car packs.
6. **Third-Party ASI Compatibility Matrix:** Runtime testing with third-party ASIs beyond `dinput8.dll` and `NFSMWExtraOptions.asi` (e.g., `NFSMW.WidescreenFix.asi`, `NFSMWUnlimiter.asi`, custom HUD/script mods).
7. **Automated UI/D3D9 Harness:** Automated pixel/frame/input testing does not exist in the project.

---

## 5. Known Failures

- **Automated Unit Suite (`CoopCoreTests.exe`):** `0` recorded failures in previously reported runs (`v1.1.0`, `v1.5.0`, `v1.5.1`, `v1.6.0`), though not re-executed during this documentation pass.
- **Open Runtime Constraints & Known Issues:** Tracked in [`KNOWN_ISSUES.md`](KNOWN_ISSUES.md) (including 32-bit 2 GB VA ceiling without LAA, Prologue 1P-only design, Motion Blur disabled in split screen, `XtendedInput` conflict, and hardcoded `v1.1.0` banner string in `tests/CoopCoreTests.cpp:1174`).

---

## 6. Environment-Specific Limitations

1. **Console Unit Test Scope (`CoopCoreTests.exe`):** The test binary is a standalone 32-bit console executable. It does **not** load `NFSMWCoopCareer.asi` inside `speed.exe`, initialize Direct3D 9, render split-screen viewports, poll physical XInput/DirectInput8 controllers, play audio, or mutate live game heaps.
2. **External `speed.exe` Dependency for Signature Tests:** Binary offset and signature audits inside `TestVersionGuardAndBinaryAddresses` require a local unmodified NFSMW PC v1.3 `speed.exe` (`6,029,312` bytes); otherwise binary signature checks are skipped (`g_skipped > 0`).
3. **No Dedicated GPU/Desktop Test Runner in Repository:** Headless or CI environments without Direct3D 9 adapters or an installed copy of NFSMW v1.3 can only verify C++ compilation and non-binary unit checks.
