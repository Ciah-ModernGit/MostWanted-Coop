# Uninstallation Guide — NFSMW Co-op Career Split Screen

`NFSMWCoopCareer.asi` never modifies `speed.exe` on disk and never overwrites or alters single-player save structures with incompatible data.

## Complete Uninstall

1. Exit *Need for Speed: Most Wanted*.
2. Open `<GameRoot>\scripts\` and delete:
   - `NFSMWCoopCareer.asi`
   - `NFSMWCoopCareer.ini`
   - `NFSMWCoopCareer_Controls.ini` (if generated)
   - `NFSMWCoopCareer.log` (if generated)
3. *(Optional)* To temporarily disable the mod without deleting your settings, open `scripts\NFSMWCoopCareer.ini` and set:
   ```ini
   [General]
   Enabled = 0
   ```
4. *(Optional)* Your Co-op Career garages and wallets are stored separately in:
   `%USERPROFILE%\Documents\NFS Most Wanted\CoopCareer\`
   You may keep this folder as a backup or delete it. Your original single-player profiles in `%USERPROFILE%\Documents\NFS Most Wanted\` remain completely intact.
