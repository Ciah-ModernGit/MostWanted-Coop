#pragma once

#include <cstdint>

namespace Coop::Save {

class SaveManager {
public:
    // Resolves Documents\\NFS Most Wanted\\CoopCareer\\<SessionName> and creates
    // only the co-op directory tree. It never opens or modifies vanilla save files.
    static bool Initialize();

    // Convenience wrappers for the configured co-op career path.
    static bool Save();
    static bool Load();

    // Explicit-path helpers are exposed for host tests and controlled tooling.
    // SaveToPath writes a same-directory temporary file, preserves the previous
    // primary as .bak, then atomically replaces the primary where possible.
    static bool SaveToPath(const char* primaryPath, bool createBackup = true);

    // Loads the primary first, then attempts <primaryPath>.bak if the primary is
    // missing or invalid. Player contexts are applied only after full validation.
    static bool LoadFromPath(const char* primaryPath);

    // Per-profile co-op storage helpers (isolates each vanilla NFSMW Career profile
    // into CoopCareer\<ProfileName>\coop_career.sav so COOPALL, KING, COOP never collide).
    static bool SwitchProfile(const char* profileName);
    static void BuildProfileSavePath(
        const char* baseCoopDir,
        const char* profileName,
        char* outPath,
        size_t outCap);

    static const char* SavePath();
    static const char* ActiveProfileName();
};

} // namespace Coop::Save
