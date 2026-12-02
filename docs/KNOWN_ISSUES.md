# Known Issues & Engine Constraints

1. **32-Bit 2 GB Virtual Address Space (`LARGE_ADDRESS_AWARE = False`)**:
   - Stock `speed.exe` v1.3 is a 32-bit PE32 executable without `LARGE_ADDRESS_AWARE`. Combining heavy HD texture packs (`Texmod` / 4K road packs) with 2-player `FrameMalloc` and `CarMemoryPoolKB` can approach the 2 GB VA ceiling. Keep `CarMemoryPoolKB = 82768` (or `65536` on heavily modded installs) or apply a 4GB/LAA patch to `speed.exe` if using heavy texture mods.
2. **Prologue Story Sequence (Blacklist Bin 16 Intro)**:
   - By design, `CareerManager::IsCareerProfilePastIntro` keeps the scripted Razor M3 GTR sabotage prologue and Mia's initial Car Lot tutorial in 1-player mode so scripted NIS/FMV story triggers execute natively. Co-op Career Split Screen activates automatically as soon as your Career profile owns its first car and enters Rockport!
3. **Garage / Shop Editing Uses `[TAB]` Active-Player Toggle**:
   - NFSMW's Front-End (`cFEng`) uses a single global 3D garage turntable (`FeGarageMain.fng`). Both players buy and customize cars seamlessly in the authentic Safe House / Car Lot / Customize Shop by pressing **`[TAB]`** to switch the active garage/wallet between Player 1 and Player 2 (indicated by the top `CO-OP CAREER GARAGE` bar).
4. **Motion Blur Disabled During Active Split Screen**:
   - Full-screen backbuffer motion blur (`0x009017DC`) blends consecutive frames, which in 2-pass rendering would ghost Player 1's view onto Player 2's view. `SplitScreenRenderer` automatically disables motion blur during 2P gameplay and restores the user's setting when returning to 1P.
