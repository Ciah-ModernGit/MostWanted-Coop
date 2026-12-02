# Release Documentation — NFSMW Co-op Career Split Screen `v1.6.0`

- **Version:** `v1.6.0`
- **Target Game:** *Need for Speed: Most Wanted (2005)* PC Version 1.3 (`speed.exe`, `6,029,312` bytes, EntryPoint `0x007C4040`)
**Release Assets (GitHub Releases):** `CoopCareerMod.zip` *(published separately on GitHub Releases; not committed inside the Git repository)* and GitHub-generated source archives.

---

## 1. Release Summary

`v1.6.0` delivers three major gameplay and usability upgrades on top of the `v1.4.0`–`v1.5.1` split-screen foundation:
1. **Free Roam Location Triggers with Co-op Mutual Consent** — Both Player 1 and Player 2 can discover and initiate Safe Houses, Car Lots, Customize Shops, and Race Events together.
2. **True Simultaneous Split-Screen Car Lot & Customize Shop** — Both players browse, buy cars, and customize Performance/Parts/Visuals at the same time in top/bottom split viewports without `[TAB]` player switching.
3. **Co-op Pursuit & Blacklist Boss Progression Fixes** — Bounded pursuit reinforcements so escapes complete cleanly, P2 pursuit-evasion crash fixes, the **Both-Must-Evade** garage lock rule, and **Co-op Team Victory** Blacklist Boss progression whenever either Player 1 or Player 2 places 1st.

---

## 2. Changes in `v1.6.0`

### Added
- **Free Roam Trigger & Consent System (`CareerManager`)**: Attached `Engage_Mechanic` to `HUD_Player1.fng` (`Hook_FEngHudCtor @ 0x006E9A7C`), hooked `Script::PlayerIsLocal @ 0x0060A760` + `IEngageable`, and added mutual trigger consent (`EvaluateTriggerConsent`) + anchor attribution (`ChooseTriggerAnchorPlayer`).
- **Simultaneous Split-Screen Shops (`SplitCarSelect`, `SplitCustomizeShop`)**: Hooked `CustomizeMain` vtable slots (`0x008B8088` / `0x008B808C`) and `CarPartDatabase @ 0x009B26A8` so Player 1 (top) and Player 2 (bottom) modify cars simultaneously with independent wallets and dual Exit confirmation.
- **Both-Must-Evade Rule (`PursuitCoordinator`, `CareerManager`, `NativeUIManager`)**: First evaded player enters Free Roam while Safe Houses, Car Lots, and Customize Shops stay locked until both players evade.

### Fixed
- **Blacklist Boss Multi-Race Progression (`RaceCoordinator`)**: Detoured `GRaceStatus::CalculateRanking @ 0x006058B0`, `ShowPostRace @ 0x0060AC20`, `GRaceStatus::ResetBossProgress @ 0x00603220`, and hooked `PostRaceResults::Notify @ 0x008A170C` so a 1st-place finish by **either** Player 1 or Player 2 registers as a Co-op Team Victory and advances Boss challenges cleanly.
- **Endless Police Pursuit Spawning (`PursuitCoordinator`)**: Adjusted reinforcement/cooldown behavior so pursuits remain escapable.
- **Player 2 Pursuit Evade Crashes (`0x0059019E`, `0x004112DE`)**: Detoured `CoolDownAllCars1/2/3` (`0x00590160`, `0x005901E0`, `0x00590260`) and `AICopManager::RecordPursuitResult` (`0x00411240`) to handle `NULL` `UserProfile[1]` safely.

For prior releases (`v1.1.0`–`v1.5.1`), see [`CHANGELOG.md`](CHANGELOG.md).

---

## 3. Installation Instructions

> Always back up `%USERPROFILE%\Documents\NFS Most Wanted\` before installing.

1. Ensure Ultimate ASI Loader (`dinput8.dll`) is in your NFSMW game root next to `speed.exe` v1.3.
2. **From Prebuilt Release (`CoopCareerMod.zip` on GitHub Releases):** Extract `scripts\NFSMWCoopCareer.asi`, `scripts\NFSMWCoopCareer.ini`, and `scripts\NFSMWCoopCareer_Controls.ini` into `<NFSMW>\scripts\`. Ensure no duplicate `NFSMWCoopCareer.asi` exists in `<NFSMW>\` root.
3. **From Source Repository:** Run [`../BUILD_AND_INSTALL.bat`](../BUILD_AND_INSTALL.bat) (requires Visual Studio MSVC x86 + CMake 3.20+), which compiles Release x86, executes `CoopCoreTests.exe` against `speed.exe`, installs to `scripts\`, preserves existing `.ini` configs, and populates local `dist\`.

Full guide: [`INSTALL_GUIDE.md`](INSTALL_GUIDE.md).

---

## 4. Compatibility Limitations

- **Required Binary:** Unmodified English PC v1.3 `speed.exe` (`6,029,312` bytes, `EntryPoint = 0x007C4040`). SafeDisc retail and v1.2 EXEs are skipped cleanly by `VersionGuard`.
- **2 GB Virtual Address Limit:** Stock `speed.exe` has `LARGE_ADDRESS_AWARE = False`. Keep `CarMemoryPoolKB = 82768` (or `65536`) or apply a 4GB LAA patch when running heavy texture/car packs.
- **Prologue:** Razor M3 GTR sabotage & Mia's Car Lot tutorial stay 1P by design until your Career profile owns a car.
- **Motion Blur:** Automatically disabled (`0x009017DC`) during active 2-pass split screen to avoid cross-view ghosting.
- **Conflicting Mod:** Disable `XtendedInput.asi` (duplicates native `InputRouter` bindings).
- **Unverified Environments:** Wine/Proton/Linux and multi-GPU/ultrawide matrices are not systematically verified. See [`COMPATIBILITY.md`](COMPATIBILITY.md).

---

## 5. Known Issues

- Broad end-to-end Blacklist `#15 -> #1` completion and all 6 race modes across varied hardware setups remain pending verification.
- Console test banner inside [`../tests/CoopCoreTests.cpp`](../tests/CoopCoreTests.cpp#L1174) prints `v1.1.0` despite executing Stage 1–11 `v1.6.0` tests (untouched during documentation-only pass).
- Legacy `[TAB]` key binding (`ShopSwitchPlayerKey = 9`) remains in config as fallback only; shops now run simultaneously in split screen.

Full list: [`KNOWN_ISSUES.md`](KNOWN_ISSUES.md).

---

## 6. Test Coverage Statement

- **Documentation Pass Verification:** No automated binaries were built or executed during the `2026-12-02` documentation revision (`build\CoopCoreTests.exe` is not part of the Git tree). Static inspection of [`../tests/CoopCoreTests.cpp`](../tests/CoopCoreTests.cpp) confirmed all 14 check blocks are present.
- **Previously Reported Automated Result:** Prior build verification on `2026-12-02` reported **743 passed, 0 failed, 0 skipped** in `CoopCoreTests.exe` against `speed.exe` v1.3 (pure C++ unit logic + static PE/byte audits).
- **Coverage Boundary:** `CoopCoreTests.exe` does **not** test live Direct3D 9 rendering, physical controller hardware, audio, or full multi-hour Career campaigns. Interactive desktop testing covered targeted `v1.6.0` scenarios only. See [`TEST_REPORT.md`](TEST_REPORT.md).

---

## 7. Upgrade Instructions (from `v1.1.0`–`v1.5.1`)

1. Close `speed.exe` and back up `%USERPROFILE%\Documents\NFS Most Wanted\` (including `CoopCareer\`).
2. Replace `scripts\NFSMWCoopCareer.asi` with the `v1.6.0` `.asi` build.
3. Keep your existing `scripts\NFSMWCoopCareer_Controls.ini` and `scripts\NFSMWCoopCareer.ini` (building with `BUILD_AND_INSTALL.bat` preserves them automatically). If upgrading from before `v1.4.0`, compare your `NFSMWCoopCareer.ini` against [`../config/NFSMWCoopCareer.ini`](../config/NFSMWCoopCareer.ini) to pick up newer defaults such as `[Pursuit] SharedTeamBust = 1`, `[CoopCareer] MaxAIRacers = 4`, and USB Direct slot documentation (`10..13`).
4. Launch `speed.exe` and confirm `NFSMW Co-op Career Split Screen v1.6.0 initializing` in `scripts\NFSMWCoopCareer.log`.

---

## 8. Uninstallation Instructions

1. Exit *Need for Speed: Most Wanted*.
2. Delete `NFSMWCoopCareer.asi`, `NFSMWCoopCareer.ini`, `NFSMWCoopCareer_Controls.ini`, and `NFSMWCoopCareer.log` from `<NFSMW>\scripts\` (plus any legacy `<NFSMW>\NFSMWCoopCareer.asi` if present).
3. Your vanilla profiles (`Documents\NFS Most Wanted\`) and Co-op saves (`Documents\NFS Most Wanted\CoopCareer\`) are **never automatically deleted**; remove `CoopCareer\` manually only if you no longer wish to keep it.

Full guide: [`UNINSTALL_GUIDE.md`](UNINSTALL_GUIDE.md).

---

## 9. Third-Party Credits

See [`../THIRD-PARTY-NOTICES.txt`](../THIRD-PARTY-NOTICES.txt) for complete notices:
- **MinHook** (`BSD 2-Clause`)
- **NFS_MW_SplitScreenMOD** (`MIT`)
- **nfs-most-wanted-together** (`MIT`)
- **nfsmw-2005-re / nfsmw-2005-sdk** (`BSD 3-Clause`)
