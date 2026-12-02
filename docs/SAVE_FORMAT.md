# Co-op Save Format (Schema Version 1 — `v1.6.0`)

- **Document Version:** `v1.6.0`
- **Audit Date:** `2026-12-02`
**Implementation:** [`../src/save/SaveManager.h`](../src/save/SaveManager.h) & [`../src/save/SaveManager.cpp`](../src/save/SaveManager.cpp)

---

## 1. Save Location & Vanilla Profile Isolation

Co-op Career state is stored separately from vanilla *Need for Speed: Most Wanted* single-player save files:

```text
%USERPROFILE%\Documents\NFS Most Wanted\CoopCareer\<ProfileName>\coop_career.sav
```

- When a vanilla profile alias is active (for example `COOP`, `COOPALL`, `KING`), `SaveManager::SwitchProfile` isolates co-op data under `CoopCareer\<ProfileName>\`.
- If no profile alias is active, `<ProfileName>` falls back to `[General] SessionName` from `NFSMWCoopCareer.ini` (default `DefaultCoop`).
- `ProfileName` / `SessionName` folder tokens are sanitized to safe path characters so directory traversal is impossible.
- **Vanilla Save Protection:** Blacklist rank, unlocked milestones, and Player 1's vanilla profile continue using `Documents\NFS Most Wanted\<Profile>\<Profile>`. `GarageManager` hooks `UserProfile::SaveToBuffer` (`Hook_BuildProfileSaveBuffer @ 0x0058FD10`) to ensure Player 1's clean state is written to the vanilla save while Player 2's cars and cash remain isolated in `coop_career.sav`.

---

## 2. Binary Container Layout (`NFMWCOOP`)

Each `coop_career.sav` consists of a fixed **32-byte `SaveHeader`** followed by a fixed-size **`SavePayload`** covering both local players (`PersistedPlayer[2]`):

| Header Field | Type | Meaning |
|---|---|---|
| `magic` | `uint8_t[8]` | ASCII `NFMWCOOP` |
| `schemaVersion` | `uint32_t` | Currently `1` (`kSaveSchemaVersion`) |
| `headerSize` | `uint32_t` | Must equal `32` |
| `payloadSize` | `uint32_t` | Must equal `sizeof(SavePayload)` |
| `payloadCrc32` | `uint32_t` | IEEE CRC-32 over the entire `SavePayload` |
| `savedAtFileTime` | `uint64_t` | Windows `FILETIME` timestamp |

Each `PersistedPlayer` record stores:
- `playerIndex` (`0` or `1`) and `alias[32]`
- `cash` (`int32_t`), `currentCarHandle` (`uint32_t`), `activeCarModelHash` (`uint32_t`)
- `FEPlayerCarDBBlob` (`0x8CC8` bytes — player's complete Career car stable, verified by `static_assert`)
- `FECustomizationRecord` (`0x198` bytes — fallback customization record, verified by `static_assert`)
- `PlayerStats` (co-op wins, races, pursuits, etc.)

Transient runtime pointers (`LocalPlayer`, `PVehicle`, `eView`, hardware controller connection handles) are never persisted.

---

## 3. Atomic Write & `.bak` Backup Recovery

1. **Serialize:** Serialize both `PlayerContext` records in memory.
2. **Temp Write & Flush:** Write `SaveHeader` + `SavePayload` to `coop_career.sav.tmp` and flush to disk.
3. **Backup Rotation:** When `coop_career.sav` already exists and backup creation is enabled, copy/preserve it as `coop_career.sav.bak`.
4. **Atomic Replace:** Promote `.tmp` to `coop_career.sav` via `MoveFileExA` with write-through semantics.
5. **Validated Load & Fallback:** On load (`SaveManager::LoadFromPath`), verify exact file size, `NFMWCOOP` magic, `schemaVersion == 1`, `headerSize == 32`, `payloadSize`, IEEE CRC-32, player indices, null-terminated aliases, and non-negative cash. If the primary file is missing or corrupt, `SaveManager` automatically falls back to `coop_career.sav.bak`. Neither player's context is modified if validation fails.

> **Schema Evolution Note:** Schema version `1` has no automatic migration path from hypothetical future versions; any incompatible future layout change must increment `kSaveSchemaVersion` and implement an explicit migrator.

---

## 4. Lifecycle Triggers & Optional Starter Save Tool

- `SaveManager` is wired into Career startup (`SwitchProfile`), Car Select / Customize / Garage purchases (`GarageManager`), race rewards (`RaceCoordinator`), and shutdown/save lifecycle hooks.
- Advanced users can generate a checksum-valid vanilla + co-op starter save (`COOPALL` or custom alias) from an existing NFSMW v1.3 profile using [`../tools/New-BossCoopSave.ps1`](../tools/New-BossCoopSave.ps1).
- Uninstalling the mod does **not** automatically delete `Documents\NFS Most Wanted\CoopCareer\`; see [`UNINSTALL_GUIDE.md`](UNINSTALL_GUIDE.md).
