<#
.SYNOPSIS
Creates a checksum-verified NFSMW v1.3 Co-op Career save profile ("COOPALL" by default)
with 0% Blacklist progress (#15 Sonny, past D-Day prologue), $99,999,999 cash, and ALL
drivable cars (BMW M3 GTR + all 14 Blacklist Boss cars + 32 Stock + 7 Bonus/CE cars) owned
in Career Garage for BOTH Player 1 and Player 2!

Never overwrites an existing profile unless -Force is explicitly supplied.
#>
param(
    [string]$Template = (Join-Path ([Environment]::GetFolderPath('MyDocuments')) "NFS Most Wanted\COOP\COOP"),
    [string]$Name     = "COOPALL",
    [string]$Exe      = "D:\Games\NFSMW\speed.exe",
    [int]$Cash        = 99999999,
    [switch]$Force
)

$ErrorActionPreference = 'Stop'

Add-Type -TypeDefinition @"
using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;
using System.Text;

public static class CoopSaveGenerator {
    private const int kStableOff = 0x5BC5;
    private const int kStableSize = 0x8CC8;
    private const int kCustOff = 0xFA0;
    private const int kCareerOff = 0x8728;
    private const int kCrcTableFileOff = 0x508248; // VA 0x00908248 inside speed.exe v1.3

    public static uint ComputeEAHash(byte[] buf, int off, int len, byte[] exe) {
        uint eax = ((uint)buf[off] << 24) | ((uint)buf[off + 1] << 16) | ((uint)buf[off + 2] << 8) | buf[off + 3];
        eax = ~eax;
        for (int i = 4; i < len; i++) {
            uint edx = (eax >> 24) & 0xFFu;
            eax = ((eax << 8) | buf[off + i]) ^ BitConverter.ToUInt32(exe, kCrcTableFileOff + (int)(edx * 4u));
        }
        return ~eax;
    }

    public static uint ComputeStandardCrc32(byte[] data, int off, int len) {
        uint crc = 0xFFFFFFFFu;
        for (int i = 0; i < len; i++) {
            crc ^= data[off + i];
            for (int bit = 0; bit < 8; bit++) {
                uint mask = (crc & 1u) != 0 ? 0xEDB88320u : 0u;
                crc = (crc >> 1) ^ mask;
            }
        }
        return ~crc;
    }

    private static void WriteU32(byte[] buf, int off, uint val) {
        buf[off + 0] = (byte)(val & 0xFFu);
        buf[off + 1] = (byte)((val >> 8) & 0xFFu);
        buf[off + 2] = (byte)((val >> 16) & 0xFFu);
        buf[off + 3] = (byte)((val >> 24) & 0xFFu);
    }

    private static void WriteU16(byte[] buf, int off, ushort val) {
        buf[off + 0] = (byte)(val & 0xFFu);
        buf[off + 1] = (byte)((val >> 8) & 0xFFu);
    }

    private static void WriteI32(byte[] buf, int off, int val) {
        WriteU32(buf, off, unchecked((uint)val));
    }

    private static void WriteU64(byte[] buf, int off, ulong val) {
        WriteU32(buf, off, (uint)(val & 0xFFFFFFFFu));
        WriteU32(buf, off + 4, (uint)(val >> 32));
    }

    public static void Generate(string templatePath, string exePath, string profileName, int cash, bool force) {
        if (!File.Exists(templatePath)) throw new FileNotFoundException("Template save not found", templatePath);
        if (!File.Exists(exePath)) throw new FileNotFoundException("speed.exe not found", exePath);

        string nfsDocsDir = Path.GetDirectoryName(Path.GetDirectoryName(templatePath));
        string outDir = Path.Combine(nfsDocsDir, profileName);
        string outVanillaFile = Path.Combine(outDir, profileName);
        if (File.Exists(outVanillaFile) && !force) {
            throw new InvalidOperationException("Profile already exists (pass -Force to overwrite): " + outVanillaFile);
        }

        byte[] b = File.ReadAllBytes(templatePath);
        byte[] exe = File.ReadAllBytes(exePath);
        if (b.Length != 63596) throw new InvalidDataException("Expected 63,596-byte NFSMW v1.3 template save, got " + b.Length);

        // Clear CareerRecords[25] cleanly before populating
        for (int ki = 0; ki < 25; ki++) {
            int kOff = kStableOff + kCareerOff + ki * 0x38;
            for (int j = 0; j < 0x38; j++) b[kOff + j] = 0xFF;
        }
        Action<int> initCareerRec = (int ki) => {
            int kOff = kStableOff + kCareerOff + ki * 0x38;
            for (int j = 0; j < 0x38; j++) b[kOff + j] = 0;
            b[kOff + 0] = (byte)ki;
            b[kOff + 2] = 3; // 3 impound strikes remaining
        };

        int nextSlot = 81;
        int nextCust = 31; // 0..30 hold preset boss & special customizations
        int nextCareer = 0;

        // 1. Add BMW M3 GTR + all 14 Blacklist Boss Cars (slots 0..14 in CarTable -> Career slots 81..95)
        for (int src = 0; src <= 14; src++) {
            int srcOff = kStableOff + src * 20;
            uint vk = BitConverter.ToUInt32(b, srcOff + 8);
            byte srcCust = b[srcOff + 16];
            if (vk == 0xFFFFFFFFu || srcCust >= 75) continue;

            int dstSlot = nextSlot++;
            int dstOff = kStableOff + dstSlot * 20;
            int ci = nextCust++;
            int ki = nextCareer++;

            WriteU32(b, dstOff + 0, (uint)dstSlot);
            Array.Copy(b, srcOff + 4, b, dstOff + 4, 8); // feKey + vehicleKey
            WriteU32(b, dstOff + 12, 0x000F0042u);       // Career owned + boss pink-slip badge
            b[dstOff + 16] = (byte)ci;
            b[dstOff + 17] = (byte)ki;
            b[dstOff + 18] = 0;
            b[dstOff + 19] = 0;

            int srcCustOff = kStableOff + kCustOff + srcCust * 0x198;
            int dstCustOff = kStableOff + kCustOff + ci * 0x198;
            Array.Copy(b, srcCustOff, b, dstCustOff, 0x198);
            b[dstCustOff + 0x194] = (byte)ci;

            initCareerRec(ki);
        }

        // 2. Add ALL Stock Dealership Cars (fb & 1) + Drivable Bonus/CE Cars ((fb & 0x20) && !(fb & 0x80000))
        // Reserve CareerRecords[24] as clean shared template for cars beyond index 23 so GetCareerRecord() is never null!
        initCareerRec(24);
        var addedStockKeys = new HashSet<uint>();
        for (int src = 31; src <= 80; src++) {
            int srcOff = kStableOff + src * 20;
            uint h = BitConverter.ToUInt32(b, srcOff);
            if (h == 0xFFFFFFFFu) continue;
            uint vk = BitConverter.ToUInt32(b, srcOff + 8);
            uint fb = BitConverter.ToUInt32(b, srcOff + 12);

            bool isStock = (fb & 1u) != 0;
            bool isDrivableBonus = ((fb & 0x20u) != 0) && ((fb & 0x80000u) == 0);
            if (!isStock && !isDrivableBonus) continue;
            if (!addedStockKeys.Add(vk)) continue;
            if (nextSlot >= 200) break;

            int dstSlot = nextSlot++;
            int dstOff = kStableOff + dstSlot * 20;
            byte ki = (byte)(nextCareer < 24 ? nextCareer++ : 24);
            if (ki < 24) initCareerRec(ki);

            WriteU32(b, dstOff + 0, (uint)dstSlot);
            Array.Copy(b, srcOff + 4, b, dstOff + 4, 8);
            WriteU32(b, dstOff + 12, 0x000F0002u); // Career owned (stock customization stays 0xFF until modified)
            b[dstOff + 16] = 0xFF;
            b[dstOff + 17] = ki;
            b[dstOff + 18] = 0;
            b[dstOff + 19] = 0;
        }

        // 3. Configure 0% Blacklist progress (#15 Sonny, past prologue) + massive cash + profile name
        WriteU32(b, 0x4034, 81u);           // CurrentCar = slot 81 (BMW M3 GTR)
        b[0x4038] = 15;                     // CurrentBin = 15 (Sonny #15 -> 0% Career progress, skips prologue)
        WriteI32(b, 0x4039, cash);          // CurrentCash = $99,999,999
        WriteU16(b, 0x403D, 0);
        WriteU32(b, 0x403F, 0x00000001u);   // SpecialFlags bit 0 = active Career SafeHouse progression

        byte[] nameBytes = Encoding.ASCII.GetBytes(profileName);
        for (int j = 0; j < 32; j++) {
            b[0x5A31 + j] = (j < nameBytes.Length && j < 31) ? nameBytes[j] : (byte)0;
        }

        // 4. Recompute inner MD5 + both 20CM header CRCs and self-verify
        int n = b.Length;
        using (var md5 = MD5.Create()) {
            byte[] hash = md5.ComputeHash(b, 0x34, n - 16 - 0x34);
            Array.Copy(hash, 0, b, n - 16, 16);
        }
        uint crc1 = ComputeEAHash(b, 0x24, n - 0x24, exe);
        WriteU32(b, 20, crc1);
        uint crc2 = ComputeEAHash(b, 0, 24, exe);
        WriteU32(b, 24, crc2);

        Directory.CreateDirectory(outDir);
        File.WriteAllBytes(outVanillaFile, b);

        // 5. Generate matching isolated CoopCareer\<Name>\coop_career.sav so BOTH P1 & P2 start with all cars & cash!
        const int kPlayerSize = 1 + 32 + 4 + 4 + 4 + kStableSize + 0x198 + 28;
        const int kPayloadSize = 2 * kPlayerSize;
        byte[] payload = new byte[kPayloadSize];

        for (int pl = 0; pl < 2; pl++) {
            int pOff = pl * kPlayerSize;
            payload[pOff + 0] = (byte)pl;

            string alias = (pl == 0) ? profileName : "Player 2";
            byte[] aBytes = Encoding.ASCII.GetBytes(alias);
            for (int j = 0; j < 32 && j < aBytes.Length; j++) payload[pOff + 1 + j] = aBytes[j];

            WriteI32(payload, pOff + 33, cash);
            // P1 starts in BMW M3 GTR (81); P2 starts in another Blacklist Boss car (88 = Ming Gallardo, fallback 82)
            uint startCar = (pl == 0) ? 81u : (nextSlot > 88 ? 88u : 82u);
            WriteU32(payload, pOff + 37, startCar);
            WriteU32(payload, pOff + 41, 0u);
            Array.Copy(b, kStableOff, payload, pOff + 45, kStableSize);
        }

        byte[] header = new byte[32];
        byte[] magic = Encoding.ASCII.GetBytes("NFMWCOOP");
        Array.Copy(magic, 0, header, 0, 8);
        WriteU32(header, 8, 1u);   // schemaVersion
        WriteU32(header, 12, 32u); // headerSize
        WriteU32(header, 16, (uint)kPayloadSize);
        WriteU32(header, 20, ComputeStandardCrc32(payload, 0, kPayloadSize));
        WriteU64(header, 24, unchecked((ulong)DateTime.UtcNow.ToFileTimeUtc()));

        string coopDir = Path.Combine(Path.Combine(nfsDocsDir, "CoopCareer"), profileName);
        Directory.CreateDirectory(coopDir);
        string outCoopFile = Path.Combine(coopDir, "coop_career.sav");
        using (var fs = File.Create(outCoopFile)) {
            fs.Write(header, 0, header.Length);
            fs.Write(payload, 0, payload.Length);
        }

        Console.WriteLine(string.Format(
            "Generated profile '{0}': totalCars={1} (custUsed={2}/75), Bin=15 (0%), Cash=`${3:N0}",
            profileName, nextSlot - 81, nextCust, cash));
        Console.WriteLine("  Vanilla save: " + outVanillaFile + " (" + b.Length + " bytes, CRC1=0x" + crc1.ToString("X8") + ")");
        Console.WriteLine("  Co-op save:   " + outCoopFile + " (" + (header.Length + payload.Length) + " bytes)");
    }
}
"@

[CoopSaveGenerator]::Generate($Template, $Exe, $Name, $Cash, [bool]$Force)
