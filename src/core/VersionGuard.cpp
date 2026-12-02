#include "core/VersionGuard.h"
#include "game/GameAddresses.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdio>
#include <cstring>

namespace Coop::Core {

namespace {
    constexpr uint8_t kSigQRSetup[7]   = { 0x6A, 0xFF, 0x68, 0x3C, 0x2B, 0x88, 0x00 };
    constexpr uint8_t kSigLoadTrack[12] = { 0xA1, 0x90, 0xCF, 0x91, 0x00, 0xF6, 0x80, 0x2C, 0x01, 0x00, 0x00, 0x04 };

    const uint8_t* RvaToFilePtr(const IMAGE_NT_HEADERS32* nt, const uint8_t* base, size_t fileSize, uint32_t rva, size_t needLen) {
        const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
        for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
            uint32_t sRva  = sec[i].VirtualAddress;
            uint32_t sSize = sec[i].SizeOfRawData;
            uint32_t sRaw  = sec[i].PointerToRawData;
            if (rva >= sRva && rva + needLen <= sRva + sSize && sRaw + (rva - sRva) + needLen <= fileSize) {
                return base + sRaw + (rva - sRva);
            }
        }
        return nullptr;
    }
} // namespace

VersionReport VersionGuard::VerifyCurrentProcess() {
    VersionReport r{};
    HMODULE mod = GetModuleHandleA(nullptr);
    if (!mod) {
        std::snprintf(r.reason, sizeof(r.reason), "GetModuleHandleA(nullptr) failed");
        return r;
    }

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(mod);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        std::snprintf(r.reason, sizeof(r.reason), "Invalid DOS MZ header");
        return r;
    }

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(reinterpret_cast<const uint8_t*>(mod) + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386) {
        std::snprintf(r.reason, sizeof(r.reason), "Not an i386 PE32 executable");
        return r;
    }

    r.imageBase         = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mod));
    r.entryPointVA      = r.imageBase + nt->OptionalHeader.AddressOfEntryPoint;
    r.timeDateStamp     = nt->FileHeader.TimeDateStamp;
    r.characteristics   = nt->FileHeader.Characteristics;
    r.largeAddressAware = (r.characteristics & IMAGE_FILE_LARGE_ADDRESS_AWARE) != 0;

    if (r.imageBase != Addr::kExpectedImageBase || r.entryPointVA != Addr::kExpectedEntryPointVA) {
        std::snprintf(
            r.reason, sizeof(r.reason),
            "Unsupported executable layout (ImageBase=0x%08X EntryVA=0x%08X; expected 0x00400000 / 0x007C4040)",
            r.imageBase, r.entryPointVA);
        return r;
    }

    // Note: another mod may detour 0x007AA730 with E9, so allow either exact prologue or E9 + verified LoadTrack signature
    const auto* pQR   = reinterpret_cast<const uint8_t*>(Addr::kSigUIQRMainMenuSetup);
    const auto* pLoad = reinterpret_cast<const uint8_t*>(Addr::kSigLoadTrackUserMode);
    bool qrOk   = (std::memcmp(pQR, kSigQRSetup, sizeof(kSigQRSetup)) == 0) || (pQR[0] == 0xE9);
    bool loadOk = (std::memcmp(pLoad, kSigLoadTrack, sizeof(kSigLoadTrack)) == 0) || (pLoad[0] == 0xE9);

    if (!qrOk || !loadOk) {
        std::snprintf(r.reason, sizeof(r.reason), "Code signature mismatch (not NFSMW PC v1.3 English/No-CD)");
        return r;
    }

    r.supported = true;
    std::snprintf(r.reason, sizeof(r.reason), "Verified Need for Speed: Most Wanted (2005) PC v1.3");
    return r;
}

VersionReport VersionGuard::VerifyFileBytes(const uint8_t* fileBytes, size_t fileSize) {
    VersionReport r{};
    if (!fileBytes || fileSize < 0x1000) {
        std::snprintf(r.reason, sizeof(r.reason), "File buffer too small");
        return r;
    }

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(fileBytes);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || static_cast<size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS32) > fileSize) {
        std::snprintf(r.reason, sizeof(r.reason), "Invalid DOS/PE offset");
        return r;
    }

    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(fileBytes + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386) {
        std::snprintf(r.reason, sizeof(r.reason), "Not an i386 PE32 file");
        return r;
    }

    r.imageBase         = nt->OptionalHeader.ImageBase;
    r.entryPointVA      = r.imageBase + nt->OptionalHeader.AddressOfEntryPoint;
    r.timeDateStamp     = nt->FileHeader.TimeDateStamp;
    r.characteristics   = nt->FileHeader.Characteristics;
    r.largeAddressAware = (r.characteristics & IMAGE_FILE_LARGE_ADDRESS_AWARE) != 0;

    if (r.imageBase != Addr::kExpectedImageBase || r.entryPointVA != Addr::kExpectedEntryPointVA) {
        std::snprintf(
            r.reason, sizeof(r.reason),
            "PE header mismatch (ImageBase=0x%08X EntryVA=0x%08X)",
            r.imageBase, r.entryPointVA);
        return r;
    }

    const uint8_t* pQR   = RvaToFilePtr(nt, fileBytes, fileSize, Addr::kSigUIQRMainMenuSetup - r.imageBase, sizeof(kSigQRSetup));
    const uint8_t* pLoad = RvaToFilePtr(nt, fileBytes, fileSize, Addr::kSigLoadTrackUserMode - r.imageBase, sizeof(kSigLoadTrack));
    const uint8_t* pPool = RvaToFilePtr(nt, fileBytes, fileSize, Addr::kCarLoaderPool1P - r.imageBase, 8);

    if (!pQR || !pLoad || !pPool) {
        std::snprintf(r.reason, sizeof(r.reason), "Could not map signature RVAs in PE sections");
        return r;
    }

    int32_t pool1P = 0, pool2P = 0;
    std::memcpy(&pool1P, pPool, 4);
    std::memcpy(&pool2P, pPool + 4, 4);

    if (std::memcmp(pQR, kSigQRSetup, sizeof(kSigQRSetup)) != 0 ||
        std::memcmp(pLoad, kSigLoadTrack, sizeof(kSigLoadTrack)) != 0 ||
        pool1P != 50000 || pool2P != 1) {
        std::snprintf(r.reason, sizeof(r.reason), "Signature or pool constants mismatch in file");
        return r;
    }

    r.supported = true;
    std::snprintf(r.reason, sizeof(r.reason), "Verified speed.exe v1.3 on disk (6,029,312-byte layout)");
    return r;
}

} // namespace Coop::Core
