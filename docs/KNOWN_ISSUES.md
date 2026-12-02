# Known Issues & Engine Constraints (`v1.6.0`)

- **Document Version:** `v1.6.0`
**Audit Date:** `2026-12-02`

---

1. **32-Bit 2 GB Virtual Address Space (`LARGE_ADDRESS_AWARE = False`):**
   - Stock `speed.exe` v1.3 (`Characteristics = 0x010F`) has `LARGE_ADDRESS_AWARE = False`, limiting virtual memory to 2 GB. Combining heavy HD texture packs (`Texmod` / 4K road packs) or large addon car packs with 2-player `FrameMalloc` (`2 x 4 MB`) and `CarMemoryPoolKB` can approach that ceiling. Keep `CarMemoryPoolKB = 82768` (or reduce to `65536` on heavily modded setups) or apply a 4GB/LAA patch to `speed.exe`.
2. **Prologue Story Sequence Stays 1-Player by Design:**
   - `CareerManager` keeps Razor's Blacklist Bin 16 M3 GTR sabotage prologue and Mia's initial Car Lot tutorial in 1-player mode so scripted NIS/FMV story triggers execute cleanly. Co-op Split Screen activates once your Career profile owns its first car and enters Rockport Free Roam.
3. **Motion Blur Disabled During Active Split Screen:**
   - Full-screen backbuffer motion blur (`0x009017DC`) blends consecutive frames across passes, which would ghost Player 1's view onto Player 2's view. `SplitScreenRenderer` forces motion blur off during active 2P rendering and restores the original state when returning to menus/1P.
4. **Input Hook Conflict with `XtendedInput.asi`:**
   - `NFSMWCoopCareer.asi` installs its own virtual `IOModule` devices (`XInput`, `DirectInput8`, dual keyboards) and native `Options -> Controls` hooks. Using `XtendedInput.asi` simultaneously can duplicate or hijack menu/vehicle bindings. Disable `XtendedInput.asi` when running this mod.
5. **Legacy `[TAB]` Key Configuration Retained as Fallback Only:**
   - Car Select, Car Lot, and Customize Shop run in Simultaneous Top/Bottom Split Screen without `[TAB]` player switching. `[Input] ShopSwitchPlayerKey = 9` in [`../config/NFSMWCoopCareer.ini`](../config/NFSMWCoopCareer.ini) remains only as a legacy fallback setting and for switching tabs inside `Options -> Controls`.
6. **Limited Cross-Machine / Full-Campaign Verification:**
   - While targeted desktop playtesting verified key `v1.6.0` fixes (Free Roam triggers, Simultaneous Customize Shop, pursuit reinforcement limits, P2 evade crash fixes, Both-Must-Evade garage lock, and Blacklist Boss progression), full Blacklist `#15 -> #1` campaign completion, all 6 race modes systematically, and multi-GPU / Wine / Proton compatibility remain pending broader testing. See [`TEST_REPORT.md`](TEST_REPORT.md).
7. **Test Executable Banner Version Mismatch (`CoopCoreTests.cpp`):**
   - Line 1174 of [`../tests/CoopCoreTests.cpp`](../tests/CoopCoreTests.cpp#L1174) prints `NFSMW Co-op Career Split Screen v1.1.0 — Verification Test Suite` even though the test suite executes all Stage 1–11 `v1.6.0` tests (untouched during documentation-only revision).
