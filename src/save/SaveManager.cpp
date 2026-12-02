#include "save/SaveManager.h"

#include "core/ConfigurationManager.h"
#include "core/Logger.h"
#include "game/GameTypes.h"
#include "player/PlayerContext.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <type_traits>

namespace Coop::Save {

namespace {

constexpr uint32_t kSaveSchemaVersion = 1;
constexpr uint8_t kSaveMagic[8] = { 'N', 'F', 'M', 'W', 'C', 'O', 'O', 'P' };
constexpr char kSaveFileName[] = "coop_career.sav";
constexpr char kBackupSuffix[] = ".bak";
constexpr char kTempSuffix[] = ".tmp";

#pragma pack(push, 1)
struct PersistedPlayer {
    uint8_t playerIndex;
    char alias[32];
    int32_t cash;
    uint32_t currentCarHandle;
    uint32_t activeCarModelHash;
    Game::FEPlayerCarDBBlob carStable;
    Game::FECustomizationRecord fallbackCustomization;
    Player::PlayerStats stats;
};

struct SavePayload {
    PersistedPlayer players[Player::PlayerContext::kNumPlayers];
};

struct SaveHeader {
    uint8_t magic[8];
    uint32_t schemaVersion;
    uint32_t headerSize;
    uint32_t payloadSize;
    uint32_t payloadCrc32;
    uint64_t savedAtFileTime;
};
#pragma pack(pop)

static_assert(sizeof(Game::FEPlayerCarDBBlob) == 0x8CC8, "Unexpected FEPlayerCarDBBlob size");
static_assert(sizeof(Game::FECustomizationRecord) == 0x198, "Unexpected customization record size");
static_assert(std::is_trivially_copyable<PersistedPlayer>::value, "Save player record must be POD-like");
static_assert(std::is_trivially_copyable<SavePayload>::value, "Save payload must be POD-like");
static_assert(sizeof(SaveHeader) == 32, "Unexpected save header size");

char g_coopBaseDir[MAX_PATH] = {};
char g_savePath[MAX_PATH]    = {};
char g_activeProfile[64]     = {};
bool g_initialized           = false;

uint32_t ComputeCrc32(const void* data, size_t size) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i) {
        crc ^= bytes[i];
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

bool AppendPath(char* out, size_t outSize, const char* base, const char* suffix) {
    if (!out || outSize == 0 || !base || !suffix) return false;
    const int n = std::snprintf(out, outSize, "%s%s", base, suffix);
    return n > 0 && static_cast<size_t>(n) < outSize;
}

bool EnsureDirectory(const char* path) {
    if (!path || !path[0]) return false;
    if (CreateDirectoryA(path, nullptr)) return true;
    const DWORD err = GetLastError();
    if (err != ERROR_ALREADY_EXISTS) return false;
    const DWORD attrs = GetFileAttributesA(path);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

void MakeSafeFolderName(const char* source, const char* fallbackName, char out[64]) {
    if (!out) return;
    size_t used = 0;
    if (source) {
        for (size_t i = 0; source[i] != '\0' && used < 63; ++i) {
            const char c = source[i];
            const bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                              (c >= '0' && c <= '9') || c == '_' || c == '-';
            out[used++] = safe ? c : '_';
        }
    }
    if (used == 0) {
        const char* fb = (fallbackName && fallbackName[0]) ? fallbackName : "DefaultCoop";
        strncpy_s(out, 64, fb, _TRUNCATE);
    } else {
        out[used] = '\0';
    }
}

bool BuildDefaultSavePath() {
    char documents[MAX_PATH] = {};
    const HRESULT hr = SHGetFolderPathA(
        nullptr, CSIDL_PERSONAL | CSIDL_FLAG_CREATE, nullptr, SHGFP_TYPE_CURRENT, documents);
    if (FAILED(hr) || !documents[0]) {
        Core::Logger::Error("SaveManager: unable to resolve the Windows Documents directory (HRESULT=0x%08X).",
                            static_cast<unsigned>(hr));
        return false;
    }

    char nfsFolder[MAX_PATH] = {};
    int n = std::snprintf(nfsFolder, sizeof(nfsFolder), "%s\\NFS Most Wanted", documents);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(nfsFolder) || !EnsureDirectory(nfsFolder)) return false;

    n = std::snprintf(g_coopBaseDir, sizeof(g_coopBaseDir), "%s\\CoopCareer", nfsFolder);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(g_coopBaseDir) || !EnsureDirectory(g_coopBaseDir)) {
        g_coopBaseDir[0] = '\0';
        return false;
    }

    char safeSession[64] = {};
    MakeSafeFolderName(Core::ConfigurationManager::Get().sessionName, "DefaultCoop", safeSession);
    strncpy_s(g_activeProfile, sizeof(g_activeProfile), safeSession, _TRUNCATE);

    char sessionFolder[MAX_PATH] = {};
    n = std::snprintf(sessionFolder, sizeof(sessionFolder), "%s\\%s", g_coopBaseDir, safeSession);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(sessionFolder) || !EnsureDirectory(sessionFolder)) return false;

    n = std::snprintf(g_savePath, sizeof(g_savePath), "%s\\%s", sessionFolder, kSaveFileName);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(g_savePath)) {
        g_savePath[0] = '\0';
        return false;
    }
    return true;
}

void SnapshotPlayer(int index, PersistedPlayer& out) {
    const Player::PlayerContext& player = Player::PlayerContext::Get(index);
    std::memset(&out, 0, sizeof(out));
    out.playerIndex = static_cast<uint8_t>(index);
    strncpy_s(out.alias, sizeof(out.alias), player.Alias() ? player.Alias() : "", _TRUNCATE);
    out.cash = player.Cash();
    out.currentCarHandle = player.CurrentCarHandle();
    out.activeCarModelHash = player.ActiveCarModelHash();
    out.carStable = player.CarStable();
    out.fallbackCustomization = player.FallbackCustomization();
    out.stats = player.Stats();
}

bool ValidatePayload(const SavePayload& payload) {
    for (int i = 0; i < Player::PlayerContext::kNumPlayers; ++i) {
        const PersistedPlayer& p = payload.players[i];
        if (p.playerIndex != static_cast<uint8_t>(i)) return false;
        if (p.cash < 0) return false;
        if (std::memchr(p.alias, '\0', sizeof(p.alias)) == nullptr) return false;
    }
    return true;
}

void ApplyPayload(const SavePayload& payload) {
    // Called only after the entire header, payload length, checksum, and records validate.
    for (int i = 0; i < Player::PlayerContext::kNumPlayers; ++i) {
        const PersistedPlayer& saved = payload.players[i];
        Player::PlayerContext& player = Player::PlayerContext::Get(i);
        player.SetAlias(saved.alias);
        player.SetCash(saved.cash);
        player.SetCurrentCarHandle(saved.currentCarHandle);
        player.SetActiveCarModelHash(saved.activeCarModelHash);
        player.CarStable() = saved.carStable;
        player.FallbackCustomization() = saved.fallbackCustomization;
        player.Stats() = saved.stats;
        // Runtime engine pointers, controller connection state, and current event state
        // are deliberately not serialized or overwritten here.
    }
}

bool WriteExact(HANDLE file, const void* data, DWORD bytes) {
    const auto* cursor = static_cast<const uint8_t*>(data);
    DWORD writtenTotal = 0;
    while (writtenTotal < bytes) {
        DWORD written = 0;
        if (!WriteFile(file, cursor + writtenTotal, bytes - writtenTotal, &written, nullptr) || written == 0) {
            return false;
        }
        writtenTotal += written;
    }
    return true;
}

bool ReadExact(HANDLE file, void* data, DWORD bytes) {
    auto* cursor = static_cast<uint8_t*>(data);
    DWORD readTotal = 0;
    while (readTotal < bytes) {
        DWORD readNow = 0;
        if (!ReadFile(file, cursor + readTotal, bytes - readTotal, &readNow, nullptr) || readNow == 0) {
            return false;
        }
        readTotal += readNow;
    }
    return true;
}

bool WriteSaveFile(const char* path, const SavePayload& payload) {
    HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    SaveHeader header{};
    std::memcpy(header.magic, kSaveMagic, sizeof(kSaveMagic));
    header.schemaVersion = kSaveSchemaVersion;
    header.headerSize = sizeof(SaveHeader);
    header.payloadSize = sizeof(SavePayload);
    header.payloadCrc32 = ComputeCrc32(&payload, sizeof(payload));
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    header.savedAtFileTime = (static_cast<uint64_t>(now.dwHighDateTime) << 32) | now.dwLowDateTime;

    const bool ok = WriteExact(file, &header, sizeof(header)) &&
                    WriteExact(file, &payload, sizeof(payload)) &&
                    FlushFileBuffers(file) != FALSE;
    CloseHandle(file);
    return ok;
}

bool ReadSaveFile(const char* path, SavePayload& outPayload) {
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER fileSize{};
    const bool sizeOk = GetFileSizeEx(file, &fileSize) != FALSE &&
                        fileSize.QuadPart == static_cast<LONGLONG>(sizeof(SaveHeader) + sizeof(SavePayload));
    SaveHeader header{};
    SavePayload payload{};
    const bool readOk = sizeOk && ReadExact(file, &header, sizeof(header)) &&
                        ReadExact(file, &payload, sizeof(payload));
    CloseHandle(file);
    if (!readOk) return false;

    if (std::memcmp(header.magic, kSaveMagic, sizeof(kSaveMagic)) != 0 ||
        header.schemaVersion != kSaveSchemaVersion ||
        header.headerSize != sizeof(SaveHeader) ||
        header.payloadSize != sizeof(SavePayload) ||
        header.payloadCrc32 != ComputeCrc32(&payload, sizeof(payload)) ||
        !ValidatePayload(payload)) {
        return false;
    }

    outPayload = payload;
    return true;
}

} // namespace

bool SaveManager::Initialize() {
    if (g_initialized) return true;
    g_initialized = BuildDefaultSavePath();
    if (g_initialized) {
        Core::Logger::Info("SaveManager path prepared: %s", g_savePath);
    } else {
        Core::Logger::Error("SaveManager could not prepare the isolated co-op save directory.");
    }
    return g_initialized;
}

bool SaveManager::Save() {
    if (!Initialize()) return false;
    const bool ok = SaveToPath(g_savePath, true);
    if (ok) Core::Logger::Info("Co-op career state saved to isolated file: %s", g_savePath);
    else Core::Logger::Error("Failed to write co-op career save: %s", g_savePath);
    return ok;
}

bool SaveManager::Load() {
    if (!Initialize()) return false;
    const bool ok = LoadFromPath(g_savePath);
    if (ok) Core::Logger::Info("Co-op career state loaded from isolated storage: %s", g_savePath);
    else Core::Logger::Info("No valid co-op career save found yet at: %s", g_savePath);
    return ok;
}

bool SaveManager::SaveToPath(const char* primaryPath, bool createBackup) {
    if (!primaryPath || !primaryPath[0]) return false;

    char tempPath[MAX_PATH] = {};
    char backupPath[MAX_PATH] = {};
    if (!AppendPath(tempPath, sizeof(tempPath), primaryPath, kTempSuffix) ||
        !AppendPath(backupPath, sizeof(backupPath), primaryPath, kBackupSuffix)) {
        Core::Logger::Error("SaveManager: save path is too long.");
        return false;
    }

    SavePayload payload{};
    for (int i = 0; i < Player::PlayerContext::kNumPlayers; ++i) {
        SnapshotPlayer(i, payload.players[i]);
    }

    DeleteFileA(tempPath);
    if (!WriteSaveFile(tempPath, payload)) {
        DeleteFileA(tempPath);
        Core::Logger::Error("SaveManager: failed writing temporary save file '%s'.", tempPath);
        return false;
    }

    const DWORD attrs = GetFileAttributesA(primaryPath);
    const bool primaryExists = attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
    if (primaryExists && createBackup) {
        // Preserve the old primary before replacing it. If this fails, retain the old
        // primary and abort rather than risking an unbacked replacement.
        if (!CopyFileA(primaryPath, backupPath, FALSE)) {
            DeleteFileA(tempPath);
            Core::Logger::Error("SaveManager: could not preserve backup '%s' (error=%lu).",
                                backupPath, GetLastError());
            return false;
        }
    }

    const DWORD moveFlags = MOVEFILE_WRITE_THROUGH | (primaryExists ? MOVEFILE_REPLACE_EXISTING : 0);
    if (!MoveFileExA(tempPath, primaryPath, moveFlags)) {
        const DWORD error = GetLastError();
        DeleteFileA(tempPath);
        Core::Logger::Error("SaveManager: atomic replace failed for '%s' (error=%lu).", primaryPath, error);
        return false;
    }
    return true;
}

bool SaveManager::LoadFromPath(const char* primaryPath) {
    if (!primaryPath || !primaryPath[0]) return false;

    SavePayload payload{};
    if (ReadSaveFile(primaryPath, payload)) {
        ApplyPayload(payload);
        return true;
    }

    char backupPath[MAX_PATH] = {};
    if (AppendPath(backupPath, sizeof(backupPath), primaryPath, kBackupSuffix) &&
        ReadSaveFile(backupPath, payload)) {
        ApplyPayload(payload);
        Core::Logger::Warn("SaveManager: primary save invalid or missing; recovered from backup '%s'.", backupPath);
        return true;
    }

    return false;
}

void SaveManager::BuildProfileSavePath(
    const char* baseCoopDir,
    const char* profileName,
    char* outPath,
    size_t outCap) {
    if (!outPath || outCap == 0) return;
    outPath[0] = '\0';
    if (!baseCoopDir || !baseCoopDir[0]) return;

    char safeFolder[64] = {};
    MakeSafeFolderName(profileName, "DefaultCoop", safeFolder);

    size_t baseLen = std::strlen(baseCoopDir);
    bool hasSlash = baseLen > 0 && (baseCoopDir[baseLen - 1] == '\\' || baseCoopDir[baseLen - 1] == '/');
    int n = std::snprintf(
        outPath, outCap,
        hasSlash ? "%s%s\\%s" : "%s\\%s\\%s",
        baseCoopDir, safeFolder, kSaveFileName);
    if (n <= 0 || static_cast<size_t>(n) >= outCap) {
        outPath[0] = '\0';
    }
}

bool SaveManager::SwitchProfile(const char* profileName) {
    if (!Initialize()) return false;

    char safeFolder[64] = {};
    MakeSafeFolderName(profileName, Core::ConfigurationManager::Get().sessionName, safeFolder);
    if (_stricmp(safeFolder, g_activeProfile) == 0 && g_savePath[0] != '\0') {
        return true;
    }

    char folderPath[MAX_PATH] = {};
    int n = std::snprintf(folderPath, sizeof(folderPath), "%s\\%s", g_coopBaseDir, safeFolder);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(folderPath) || !EnsureDirectory(folderPath)) {
        return false;
    }

    char newPath[MAX_PATH] = {};
    BuildProfileSavePath(g_coopBaseDir, safeFolder, newPath, sizeof(newPath));
    if (!newPath[0]) return false;

    strncpy_s(g_activeProfile, sizeof(g_activeProfile), safeFolder, _TRUNCATE);
    strncpy_s(g_savePath, sizeof(g_savePath), newPath, _TRUNCATE);

    // Load dedicated profile co-op save if present
    SavePayload payload{};
    if (ReadSaveFile(g_savePath, payload)) {
        ApplyPayload(payload);
        Core::Logger::Info("SaveManager switched to profile '%s' (%s).", g_activeProfile, g_savePath);
        return true;
    }

    char backupPath[MAX_PATH] = {};
    if (AppendPath(backupPath, sizeof(backupPath), g_savePath, kBackupSuffix) && ReadSaveFile(backupPath, payload)) {
        ApplyPayload(payload);
        Core::Logger::Warn("SaveManager recovered profile '%s' from backup.", g_activeProfile);
        return true;
    }

    // Legacy DefaultCoop compatibility: only migrate DefaultCoop if its P1 alias matches this profile
    char legacyPath[MAX_PATH] = {};
    BuildProfileSavePath(g_coopBaseDir, Core::ConfigurationManager::Get().sessionName, legacyPath, sizeof(legacyPath));
    if (legacyPath[0] && _stricmp(legacyPath, g_savePath) != 0 && ReadSaveFile(legacyPath, payload)) {
        if (payload.players[0].alias[0] && profileName && _stricmp(payload.players[0].alias, profileName) == 0) {
            ApplyPayload(payload);
            Core::Logger::Info("SaveManager imported legacy DefaultCoop state for matching profile '%s'.", g_activeProfile);
            return true;
        }
    }

    // Fresh profile with no co-op save yet: reset Player 2 cleanly so another profile's cars never bleed in
    auto& p2 = Player::PlayerContext::Get(1);
    p2.SetAlias("Player 2");
    p2.SetCash(Core::ConfigurationManager::Get().player2StartingCash);
    p2.SetCurrentCarHandle(0xFFFFFFFFu);
    p2.SetActiveCarModelHash(0u);
    std::memset(&p2.CarStable(), 0xFF, sizeof(p2.CarStable()));
    std::memset(&p2.FallbackCustomization(), 0, sizeof(p2.FallbackCustomization()));
    p2.Stats() = {};
    Core::Logger::Info("SaveManager initialized fresh co-op slot for profile '%s' (%s).", g_activeProfile, g_savePath);
    return false;
}

const char* SaveManager::SavePath() {
    return Initialize() ? g_savePath : "";
}

const char* SaveManager::ActiveProfileName() {
    return g_activeProfile;
}

} // namespace Coop::Save
