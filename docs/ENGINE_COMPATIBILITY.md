# ENGINE COMPATIBILITY — `speed.exe` v1.3 Technical Reference (`v1.6.0`)

- **Original Reverse-Engineering Date:** `2026-11-28` *(updated for `v1.6.0` on `2026-12-02`)*
**Verified Binary:** `speed.exe` (NFSMW 2005 PC English v1.3)

---

## 1. Executable Identity & PE Layout

All memory addresses in this project were verified directly against the installed executable before any code design:

| Property | Verified Value | Engineering Implication |
|---|---|---|
| File Size | `6,029,312` bytes | Canonical English PC Patch 1.3 No-CD / DRM-free layout |
| MD5 | `c0516b485065fabdd69579816b5df763` | Exact match required or signature-verified by `VersionGuard` |
| SHA-256 | `80774c2e5d619b4f120b48d4462896fd504c263399d203a238769cffde1d253c` | Logged on startup for deterministic diagnostics |
| Machine / Subsystem | `0x014C` (PE32 i386), Win32 GUI | Mod must compile as 32-bit x86 (`-A Win32`) DLL renamed `.asi` |
| `ImageBase` | `0x00400000` (relocs stripped) | Fixed virtual addresses; no ASLR relocation delta on `speed.exe` |
| `AddressOfEntryPoint` | `0x007C4040` (`RVA 0x003C4040`) | Checked by `VersionGuard` before touching game memory |
| `TimeDateStamp` | `0x438E4C8C` | PC 1.3 build timestamp |
| `Characteristics` | `0x010F` (`LARGE_ADDRESS_AWARE = False`) | **2 GB (`0x7FFFFFFF`) virtual address limit** on unpatched `speed.exe`! Pool expansions must remain bounded (~40–50 MB overhead max) |
| `.text` Section | `0x00401000 .. 0x0088F2A5` (`0x48E2A5` bytes) | Requires `VirtualProtect(..., PAGE_EXECUTE_READWRITE)` + `FlushInstructionCache` for patches |
| `.rdata` Section | `0x00890000 .. 0x008E971D` (`0x05971D` bytes) | Houses C++ vtables (`PVehicle`, `RBVehicle`, `Minimap`, `RaceInformation`, `GraphicInterface`) |
| `.data` / BSS | `0x008EA000 .. 0x009C6E10` (`0x0DCE10` bytes) | Houses engine singletons (`FEDatabase`, `TheGameFlowManager`, `Sim::mUserMode`, `eViews`, `VehicleLists`) |

### VersionGuard Multi-Point Signature Check
Before installing any patch or hook, `VersionGuard` verifies:
1. Main module `ImageBase == 0x00400000` and `EntryPointVA == 0x007C4040`.
2. `UIQRMainMenu::Setup @ 0x007AA730` prologue bytes `6A FF 68 3C 2B 88 00`.
3. `StateBeginGameFlowLoadTrack @ 0x00662A5D` bytes `A1 90 CF 91 00 F6 80 2C 01 00 00 04`.
4. `CarLoaderPoolSizes[0] @ 0x008F7EF0 == 50000` (or already expanded by a known mod).

If any check fails, `ModBootstrap` logs a diagnostic to `scripts\NFSMWCoopCareer.log` and aborts hook installation without patching the unsupported executable. `ModBootstrap::OnProcessAttach` initializes deterministically on the main thread (since `v1.1.0`) and defers `LoadLibraryA("xinput...")` and late hooks until `IOModule::Initialize` (`0x006660DD`) completes.

---

## 2. How `Sim::mUserMode` (`0x00988E04`) Controls the Engine

### 2.1 Single Write Site in `speed.exe`
`Sim::mUserMode` (`int` at `0x00988E04`, read by `Sim::GetUserMode @ 0x006E8DF0`) is written at **only one instruction** in the entire executable (`Sim::Init @ 0x006FC40A`), called from **only one call site** (`0x00662ACF` inside `StateBeginGameFlowLoadTrack`):

```asm
00662A5D: mov  eax, dword ptr ds:[0091CF90h]   ; eax = FEDatabase
00662A62: test byte ptr [eax+0000012Ch], 4     ; FEDatabase->FEGameMode & 4 (Quick Race)
00662A69: je   00662A77
00662A6B: cmp  byte ptr [eax], 2               ; FEDatabase->iNumPlayers == 2
00662A6E: jne  00662A77
00662A70: mov  esi, 1                          ; userMode = 1 (Split-Screen)
00662A75: jmp  00662A79
00662A77: xor  esi, esi                        ; userMode = 0 (Single-Player)
...
00662AA9: test byte ptr [eax+0000012Ch], 1     ; FEDatabase->FEGameMode & 1 (Career Mode)
00662AB0: mov  eax, 8A8F48h                    ; "CareerGame"
00662AB5: jne  00662ABC
00662AB7: mov  eax, 8A8F3Ch                    ; "QuickGame"
00662ABC: push esi                             ; userMode -> [0x00988E04]
...
00662ACF: call 006FC3A0                        ; Sim::Init(activityHash, userMode)
```

### 2.2 Complete Audit of All 45 `Sim::GetUserMode` (`0x006E8DF0`) Call Sites

Static scan of `.text` (`0x00401000..0x00890000`) confirmed **45 direct `E8` call sites** to `0x006E8DF0` plus direct reads of `0x00988E04` (in `CreatePlayers @ 0x006F2700`, `CreateCars @ 0x006F4A4B`, `CarLoader @ 0x00747F00+`, `WorldModel/Flare` visibility). Below is their verified classification for **Co-op Career**:

| # | Call Site VA | Subsystem / Function Role | Vanilla Behavior when `GetUserMode() == 1` | Required Co-op Career Policy |
|---|---|---|---|---|
| 01 | `0x0041A963` | AI / Particle / LOD budget | Halves count (`shr word, 1`) | Keep `1` (saves per-view budget) |
| 02 | `0x004684B0` | Split-screen query helper (`!= 0`) | Returns `1` | Keep `1` |
| 03 | `0x00479F20` | Camera / effect single-player gate | Skips when `!= 0` | Keep `1` |
| 04–05 | `0x004C2144`, `0x004C2153` | `EAXSound` listener view routing | Routes audio across views `1` & `2` | Keep `1` (2-player spatial audio) |
| 06–09 | `0x004D0FE3`, `0x004D1033`, `0x004D1053`, `0x004D1E50` | `EAXSound` bank/mix mode setup | Selects 2-player engine sound mix | Keep `1` (both cars get engine audio) |
| 10 | `0x004E6434` | `CSTATEMGR_CarState::UpdateParams` | **Skips attaching sound to car type `2` (cops)!** (`je 0x4E6446` at `0x004E643C`) | **Override / NOP `0x004E643C`** when cops active so sirens & cop engines play |
| 11–12 | `0x004F2F68`, `0x004F2FCD` | Audio player stream loop (`1` vs `2` players) | Loops over 2 player audio slots | Keep `1` |
| 13–15 | `0x00529CE0`, `0x00529DDE`, `0x0052BF94` | Pause / Options menu item builders | Adjusts split-screen pause/options items | Keep `1` + add Co-op controls/options |
| 16–17 | `0x0054277D`, `0x0054FE03` | Post-race / Results FE screen setup | Selects 2-player results layout in Quick Race | **Return `0` in Career Co-op** when Career post-race / milestone / marker screens are needed |
| 18–19 | `0x005592E0`, `0x00559476` | `cFEng` joypad routing | Routes P1/P2 joyports in FE | Keep `1` + expand `cFEngJoyInput` to 4 queues |
| 20 | `0x00568360` | Minimap zoom/radius constant | Uses split-screen map zoom (`0x00895B14`) | Keep `1` (paired with dual-minimap transform) |
| 21–24 | `0x0057A6E6`, `0x0057A7D6`, `0x0057D136`, `0x00594EA6` | `FEngHud` / `RaceInformation` / `Tachometer` | Binds per-player HUD elements (`HUD_Player1/2.fng`) | Keep `1` |
| 25 | `0x0059DB99` | `Minimap::Update` | Skips Career/race icon path when `== 1` | Keep `1` + draw Career/AI/Cop icons explicitly |
| 26 | `0x005E8C30` | `GRaceStatus::AddRacer` | Sets names `"PLAYER 1"` / `"PLAYER 2"` (`0x7B070984/5`) | Keep `1`, then write profile aliases (`P1` / `P2`) into `GRacerInfo + 0x08` |
| 27 | `0x005FF317` | `GManager` / Free Roam & Career trigger tick | **Skips Career world triggers when `!= 0`!** | **Return `0` in Career Co-op** so Free Roam race/shop triggers & GPS work! |
| 28 | `0x00605630` | `GRaceStatus::IsSplitScreen` helper | Returns `1` | Contextual: `0` for Career progression queries |
| 29 | `0x006058B0` | `GRaceStatus::CalculateRanking` / Career stats | **Skips Career ranking/pursuit updates when `== 1`!** | **Detoured (`RaceCoordinator::Hook_CalculateRanking`, `v1.6.0`)** + paired with `ShowPostRace` (`0x0060AC20`), `ResetBossProgress` (`0x00603220`), and `PostRaceResults::Notify` (`0x008A170C`) for Co-op Team Victory Boss progression! |
| 30 | `0x0060AD7B` | `ShowPostRace` | **Skips `InGamePhotoMaster.fng` & Career post-race flow!** | **Return `0` in Career Co-op** so Boss markers, Milestone rewards & Career payouts run! |
| 31–33 | `0x00611609`, `0x00611A79`, `0x00611CC4` | `NotifyRaceFinished` / Race end state | Ends race immediately when 1st human finishes in 1P, or forces QR split finish | **Hook `NotifyRaceFinished`**: wait for P2 (or spectate/timeout) and evaluate Cooperative Team Win! |
| 34 | `0x006120D6` | Career post-race / pursuit handoff | **Skips Career local-player handoff when `== 1`!** | **Return `0` in Career Co-op** |
| 35 | `0x0061DC86` | `Game_InitRacers` | **Skips spawning ALL AI opponents when `!= 0`!** | **Return `0`** when Career Race or Quick Race w/ AI is active! |
| 36 | `0x006258C1` | Career / Free-Roam post-event transition | **Skips `GRaceStatus` Career cleanup when `== 1`!** | **Return `0` in Career Co-op** |
| 37–42 | `0x00638454`, `0x0063C0E4`, `0x0064014C`, `0x0064027B`, `0x00641892`, `0x00642257` | `HUD_Player1.fng` / `HUD_Player2.fng` loader & joyport binding | Loads `InGameSplitScreen.bun` and binds P1 & P2 HUDs | Keep `1` (essential for dual native HUDs!) |
| 43–44 | `0x006690D1`, `0x00682A2C` | Vehicle / Physics / Damage split-screen flags | Adjusts vehicle flags for 2 local players | Keep `1` |
| 45 | `0x007207DF` | `SoundAI::Construct` | **Aborts `SoundAI` creation when `== 1`!** (`je 0x00720835` at `0x007207E7`) | **Override / NOP `0x007207E7`** + guard `FlushSpeechForActor @ 0x00709DEA` so pursuit audio works! |

> **Critical Insight:** Sites **27 (`0x005FF317`), 29 (`0x006058B0`), 30 (`0x0060AD7B`), 34 (`0x006120D6`), 35 (`0x0061DC86`), and 36 (`0x006258C1`)** explain *why* nobody previously had Career Mode working inside native split-screen: turning on `Sim::mUserMode = 1` silently disabled Free Roam triggers, AI racers, Career rankings, and Career post-race/Blacklist screens! Replacing those specific `E8` calls with `CareerAwareGetUserMode()` (returning `0` when `CoopCareerActive`, `1` in Quick Race split-screen) unlocks the entire Career state machine while keeping 2 `LocalPlayer`s, 2 `PVehicle`s, 2 `eView`s, and 2 native HUDs!

---

## 3. Memory Pools, Fixed Capacities & Streaming Constraints

| Engine Resource | Address | Vanilla PC Limit | Co-op Career Requirement & Mitigation |
|---|---|---|---|
| `CarLoaderPoolSizes[0..1]` | `0x008F7EF0`, `0x008F7EF4` | `50000` KB (1P), `1` KB (2P) | Set both to `82768` KB (configurable in `.ini`, capped safely if free VA < 512 MB) |
| `FrameMalloc` double buffer | `0x00915128`, `0x00915F80` (swap `@ 0x006E7641`) | `400` KB per frame | Allocate `2 x 4 MB` (`0x400000`) via `VirtualAlloc` + null-guard `RenderTextureHeadlights @ 0x007381A0` |
| Composited Car Skin Slots (`DUMMY_SKIN`) | `0x00747F20`, `0x0075D2B4` | `4` skin slots | Patch slot limit to `6` so P1 custom vinyl + P2 custom vinyl + Boss + 3 AI cars never lose car bodies |
| `VehicleLists` (`ListableSet<IVehicle>`) | `0x0092CD18` (stride `0x60`) | `20` total vehicles (`VL_ALL`) | Keep active racer + cop + traffic count within safe pool or recycle distant out-of-sight cops (`AIGoalFleePursuit`) |
| `Minimap` Tile Decompression Pool | `UncompressMaps` call `@ 0x00579A8F` | `9` slots (4 used per map) | Merge P1's 4 tiles + P2's 4 tiles (`<= 8 <= 9` slots) so neither player's minimap corrupts when kilometers apart |
| `TrackStreamer` Dual Streaming | `0x009AA9D0` (`UpdateCameraMovers @ 0x0047C880`) | Only streams `View(1)` on PC | Enable `View(2)->Active` during `UpdateCameraMovers` **except** when `.vp6` FMV movies play (`FMV` borrows idle streamer buffers!) |
| Motion Blur (`g_MotionBlurEnable`) | `0x009017DC` | Blends previous frame's backbuffer | Force `0` while 2-pass split-screen is active (otherwise P1's frame blurs into P2's view), restore when leaving split-screen |

---

## 4. Compatibility with Existing Mods

### 4.1 `NFSMWExtraOptions.asi` (Installed in `d:/Games/NFSMW/scripts/`)
- **Load Order:** Ultimate ASI Loader loads `.asi` plugins alphabetically (`NFSMWCoopCareer.asi` loads before `NFSMWExtraOptions.asi`). Installing late hooks inside `IOModule::Initialize` (`0x006660DD`, executed by `WinMain` after *all* ASI `DllMain`s have finished) guarantees we see any `DllMain` patches made by `NFSMWExtraOptions.asi` and chain to them rather than overwriting them!
- **`ExperimentalSplitScreenFix`:** Currently `0` in the user's `NFSMWExtraOptionsSettings.ini`. If a user enables it (`1`), our `VersionGuard` / `HookManager` detects modified bytes, logs a warning recommending `ExperimentalSplitScreenFix = 0`, and chains safely.
- **`ForceBlackEdition = 1` / `UnlockAllThings = 1` / `ShowMoreCarCategories = 1`:** Fully compatible with our `GarageManager` and `CareerManager`.

### 4.2 ThirteenAG `NFSMW.WidescreenFix.asi` *(Designed Compatible — Not Systematically Verified)*
- WidescreenFix hooks FOV/aspect inside `eViewPlatInterface::CalcMatrices @ 0x006CF400` and adjusts HUD 4:3 scaling.
- `CameraManager` calls `eView_CalcMatrices` first and applies half-height split-screen scaling afterward so horizontal aspect correction is preserved across standard (`16:9`, `16:10`, ultrawide) resolutions; full matrix verification across external WidescreenFix builds remains pending.
