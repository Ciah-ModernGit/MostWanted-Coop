# Co-op Save Format (schema version 1)

This describes the standalone storage backend in `src/save/SaveManager.cpp`. It is not a statement that the live Career lifecycle already calls the save manager.

## Location

The default file is created below the Windows Documents directory:

```text
Documents/NFS Most Wanted/CoopCareer/<SessionName>/coop_career.sav
```

`SessionName` is restricted to ASCII letters, digits, `_`, and `-`; all other characters become `_`. The save manager does not use the game's vanilla save path.

## Container

The file contains a fixed 32-byte header followed by a fixed-size payload for two player records.

| Header field | Type | Meaning |
|---|---|---|
| Magic | 8 bytes | `NFMWCOOP` |
| Schema version | `uint32` | Currently `1` |
| Header size | `uint32` | Must equal 32 |
| Payload size | `uint32` | Must equal the compiled payload size |
| Payload CRC32 | `uint32` | IEEE CRC-32 over the complete payload |
| Save timestamp | `uint64` | Windows FILETIME value |

Each player record stores the player index, alias, cash, current-car handle, active model hash, the `0x8CC8`-byte car stable, the `0x198`-byte fallback customization record, and `PlayerStats`.

Runtime pointers, `LocalPlayer`/vehicle bindings, `eView` pointers, controller connection state, and transient race/pursuit state are deliberately excluded.

## Write and recovery behavior

1. Serialize both player contexts into a bounded in-memory payload.
2. Write header + payload to `<primary>.tmp` and flush the file.
3. When a primary exists and backup rotation is enabled, copy the old primary to `<primary>.bak`.
4. Replace the primary with the temporary file using `MoveFileExA` with write-through semantics.
5. On load, validate exact file size, magic, schema, header/payload sizes, CRC32, player indices, aliases, and nonnegative cash before applying either player's data.
6. If the primary is missing or invalid, attempt `.bak`. The loader never applies half a payload.

The format has no migration implementation yet. A future incompatible layout must increment the schema version and add an explicit migration path rather than reinterpreting old bytes.

## Integration boundary

The storage code is currently standalone. It is not called by `CareerManager`, vehicle creation, race completion, purchases, or shutdown. The actual engine state is not yet fully synchronized into both player contexts. Do not treat this as end-to-end save isolation until those lifecycle hooks and vanilla-save non-write tests exist.
