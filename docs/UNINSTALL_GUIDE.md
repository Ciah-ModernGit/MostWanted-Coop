# Uninstallation Guide — NFSMW Co-op Career Split Screen (`v1.6.0`)

`NFSMWCoopCareer.asi` patches `speed.exe` only in memory at runtime — it never modifies `speed.exe` on disk, and **uninstalling the mod does NOT automatically delete your Co-op Career saves or vanilla single-player saves**.

---

## 1. Remove the Mod Plugin & Configuration

1. Close *Need for Speed: Most Wanted* (`speed.exe`).
2. Open `<GameRoot>\scripts\` and delete:
   - `NFSMWCoopCareer.asi`
   - `NFSMWCoopCareer.ini`
   - `NFSMWCoopCareer_Controls.ini` *(if present)*
   - `NFSMWCoopCareer.log` *(if present)*
3. Check `<GameRoot>\` (the folder containing `speed.exe`) and delete `NFSMWCoopCareer.asi` if an older installation placed a copy there.
4. *(Optional)* Only delete `<GameRoot>\dinput8.dll` (Ultimate ASI Loader) if you do **not** use any other `.asi` mods (such as `NFSMWExtraOptions.asi` or Widescreen Fix).

---

## 2. Temporarily Disable Without Uninstalling

To keep your files and settings intact while playing vanilla single-player, edit `<GameRoot>\scripts\NFSMWCoopCareer.ini`:

```ini
[General]
Enabled = 0
```

---

## 3. Save Files & Optional Manual Cleanup

Uninstalling the files above leaves all save data untouched:
- **Vanilla Single-Player Saves:** `%USERPROFILE%\Documents\NFS Most Wanted\<Profile>\` — completely preserved.
- **Co-op Career Saves:** `%USERPROFILE%\Documents\NFS Most Wanted\CoopCareer\` — kept intact by default as your backup. Delete this folder **manually** only if you want to permanently remove your Co-op Career garages, wallets, and backups (`.bak`).
- **Screenshots:** `%USERPROFILE%\Documents\NFS Most Wanted\Screenshots\` — kept intact unless manually removed.

---

## 4. Clean Source Build Artifacts (Developers Only)

If you built from source inside `SOURCE_CODE\`, you may also remove the generated (gitignored) directories:
- `SOURCE_CODE\build\`
- `SOURCE_CODE\dist\`

Related guides: [`INSTALL_GUIDE.md`](INSTALL_GUIDE.md) | [`SAVE_FORMAT.md`](SAVE_FORMAT.md) | [`../README.md`](../README.md)
