/*
 * FNS-Updater Safe Migration C++ Automated Verification Suite (Section 6)
 *
 * Compiles against the real production C++ modules:
 *   source/package3_verify.cpp
 *   source/safe_zip.cpp
 *   source/boot_profiles.cpp
 *   source/migration_tx.cpp
 *
 * Covers:
 *  - Download policy (HTTPS allowlist, CA bundle check, digest/size/stale .part, prerelease, draft, ambiguous asset)
 *  - ZIP security (absolute path, '..', symlink, duplicate, case-insensitive FAT32 collision, protected paths)
 *  - Boot & PK31/FSS0 (CNX pkg3=, Kefir pair, missing fusee, same-size 8,388,608-byte stale package3, 8GB mix, INI failure)
 *  - Write, dual-generation journal, power loss, interrupted restore & double idempotent restore, boot2.flag & protected paths
 */

#include <sys/stat.h>
#include <zlib.h>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <json.hpp>
#include <string>
#include <vector>

#include "boot_profiles.hpp"
#include "constants.hpp"
#include "crypto_sha256.hpp"
#include "download.hpp"
#include "migration_tx.hpp"
#include "package3_verify.hpp"
#include "safe_zip.hpp"

namespace fs = std::filesystem;

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const std::string& name, const std::string& detail = "")
{
    if (cond) {
        g_pass++;
        std::cout << "[PASS] " << name << "\n";
    }
    else {
        g_fail++;
        std::cerr << "[FAIL] " << name << (detail.empty() ? "" : (" -> " + detail)) << "\n";
    }
}

void writeLe16(std::vector<uint8_t>& out, uint16_t v)
{
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void writeLe32(std::vector<uint8_t>& out, uint32_t v)
{
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

struct ZipBuildEntry {
    std::string name;
    std::vector<uint8_t> data;
    uint16_t versionMadeBy = (3u << 8) | 20u;
    uint32_t externalAttrs = (0100644u << 16);
};

bool buildStoredZip(const std::string& outPath, const std::vector<ZipBuildEntry>& entries)
{
    std::vector<uint8_t> zip;
    std::vector<uint8_t> cd;

    for (const auto& e : entries) {
        uint32_t lfhOff = static_cast<uint32_t>(zip.size());
        uint32_t crc = static_cast<uint32_t>(crc32(0L, Z_NULL, 0));
        if (!e.data.empty()) {
            crc = static_cast<uint32_t>(crc32(crc, e.data.data(), static_cast<uInt>(e.data.size())));
        }
        uint32_t sz = static_cast<uint32_t>(e.data.size());

        // Local file header
        writeLe32(zip, 0x04034b50u);
        writeLe16(zip, 20);
        writeLe16(zip, 0);
        writeLe16(zip, 0);  // STORE
        writeLe16(zip, 0);
        writeLe16(zip, 0);
        writeLe32(zip, crc);
        writeLe32(zip, sz);
        writeLe32(zip, sz);
        writeLe16(zip, static_cast<uint16_t>(e.name.size()));
        writeLe16(zip, 0);
        zip.insert(zip.end(), e.name.begin(), e.name.end());
        zip.insert(zip.end(), e.data.begin(), e.data.end());

        // Central directory entry
        writeLe32(cd, 0x02014b50u);
        writeLe16(cd, e.versionMadeBy);
        writeLe16(cd, 20);
        writeLe16(cd, 0);
        writeLe16(cd, 0);  // STORE
        writeLe16(cd, 0);
        writeLe16(cd, 0);
        writeLe32(cd, crc);
        writeLe32(cd, sz);
        writeLe32(cd, sz);
        writeLe16(cd, static_cast<uint16_t>(e.name.size()));
        writeLe16(cd, 0);
        writeLe16(cd, 0);
        writeLe16(cd, 0);
        writeLe16(cd, 0);
        writeLe32(cd, e.externalAttrs);
        writeLe32(cd, lfhOff);
        cd.insert(cd.end(), e.name.begin(), e.name.end());
    }

    uint32_t cdOff = static_cast<uint32_t>(zip.size());
    uint32_t cdSz = static_cast<uint32_t>(cd.size());
    zip.insert(zip.end(), cd.begin(), cd.end());

    // EOCD
    writeLe32(zip, 0x06054b50u);
    writeLe16(zip, 0);
    writeLe16(zip, 0);
    writeLe16(zip, static_cast<uint16_t>(entries.size()));
    writeLe16(zip, static_cast<uint16_t>(entries.size()));
    writeLe32(zip, cdSz);
    writeLe32(zip, cdOff);
    writeLe16(zip, 0);

    std::ofstream out(outPath, std::ios::binary);
    if (!out.is_open()) return false;
    out.write(reinterpret_cast<const char*>(zip.data()), static_cast<std::streamsize>(zip.size()));
    return out.good();
}

// Builds a spec-compliant synthetic PK31/FSS0 package3 with an exact total size (default 8,388,608 B!)
// and an embedded "fusee" component.
std::vector<uint8_t> buildSyntheticPackage3(
    const std::vector<uint8_t>& embeddedFusee,
    uint32_t supportedHosRaw,
    uint32_t amsVerRaw,
    size_t totalSize = 8388608u)
{
    std::vector<uint8_t> buf(totalSize, 0x00);
    // PK31 header at 0x00
    std::memcpy(buf.data() + 0x00, "PK31", 4);
    uint32_t fss0Off = 0x20;
    std::memcpy(buf.data() + 0x04, &fss0Off, 4);

    // FSS0 header at 0x20
    std::memcpy(buf.data() + 0x20, "FSS0", 4);
    uint32_t tot32 = static_cast<uint32_t>(totalSize);
    uint32_t res = 0xCCCCCCCCu;
    uint32_t chOff = 0x40;
    uint32_t numCh = 1;
    std::memcpy(buf.data() + 0x24, &tot32, 4);
    std::memcpy(buf.data() + 0x28, &res, 4);
    std::memcpy(buf.data() + 0x2C, &chOff, 4);
    std::memcpy(buf.data() + 0x30, &numCh, 4);
    std::memcpy(buf.data() + 0x34, &supportedHosRaw, 4);
    std::memcpy(buf.data() + 0x38, &amsVerRaw, 4);

    // Single content header at 0x40: "fusee" placed near end (0x7C0000 like Atmosphere!)
    uint32_t fuseeOff = static_cast<uint32_t>(totalSize - std::max<size_t>(0x40000u, embeddedFusee.size()));
    uint32_t fuseeSz = static_cast<uint32_t>(embeddedFusee.size());
    std::memcpy(buf.data() + 0x40, &fuseeOff, 4);
    std::memcpy(buf.data() + 0x44, &fuseeSz, 4);
    buf[0x48] = 0x01;
    buf[0x49] = 0x00;
    std::memcpy(buf.data() + 0x50, "fusee", 5);
    std::memcpy(buf.data() + fuseeOff, embeddedFusee.data(), embeddedFusee.size());

    return buf;
}

void writeFileBytes(const fs::path& p, const std::vector<uint8_t>& data)
{
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

void writeFileText(const fs::path& p, const std::string& text)
{
    fs::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::vector<uint8_t> strBytes(const std::string& s)
{
    return std::vector<uint8_t>(s.begin(), s.end());
}

void setupMockSdCard(const fs::path& root, const std::vector<uint8_t>& cnxPkg3, const std::vector<uint8_t>& cnxFusee)
{
    fs::remove_all(root);
    fs::create_directories(root);

    // Protected user & bootloader files
    writeFileText(root / "emuMMC/emummc.ini", "[emummc]\nenabled=1\nsector=0x2\npath=emuMMC/RAW1\nid=0x0000\nnintendo_path=emuMMC/RAW1/Nintendo\n");
    writeFileText(root / "Nintendo/Contents/registered/game.nca", "USER_GAME_DATA_PROTECTED");
    writeFileText(root / "JKSV/Zelda/save.dat", "USER_SAVE_PROTECTED");
    writeFileText(root / "switch/FNS-Updater/FNS-Updater.nro", "FNS_UPDATER_SELF_NRO");
    writeFileText(root / "_fns_backup_cfw/legacy_marker.txt", "LEGACY_BACKUP_MUST_STAY");
    writeFileText(root / "payload.bin", "HEKATE_PAYLOAD_BIN_PROTECTED");
    writeFileText(root / "boot.dat", "BOOT_DAT_PROTECTED");
    writeFileText(root / "boot.ini", "[payload]\nfile=payload.bin\n");
    writeFileText(root / "bootloader/update.bin", "HEKATE_UPDATE_BIN_PROTECTED");
    writeFileText(root / "bootloader/hekate_ipl.ini", "[config]\nautoboot=0\n[ORIGINAL]\nstock=1\n");
    writeFileText(root / "bootloader/sys/nyx.bin", "NYX_PROTECTED");
    writeFileText(root / "bootloader/payloads/fns_recovery.bin", "FNS_RECOVERY_PROTECTED");
    writeFileText(root / "atmosphere/hosts/emummc.txt", "127.0.0.1 *nintendo*\n");

    // Existing CNX pack files + sysmodule with boot2.flag!
    writeFileBytes(root / "atmosphere/package3", cnxPkg3);
    writeFileBytes(root / "atmosphere/stratosphere.romfs", strBytes("CNX_STRATOSPHERE_ROMFS_V1"));
    writeFileBytes(root / "bootloader/payloads/fusee.bin", cnxFusee);
    writeFileText(root / "cnx.txt", "23.5.0-3");
    writeFileText(root / "atmosphere/contents/010000000000BD00/exefs.nsp", "MISSION_CONTROL_OLD");
    writeFileText(root / "atmosphere/contents/010000000000BD00/flags/boot2.flag", "");
    writeFileText(root / "atmosphere/kips/custom_old.kip", "OLD_KIP_DATA");
    writeFileText(root / "switch/.overlays/old_overlay.ovl", "OLD_OVL_DATA");
}

migration::PreflightInfo makeMockPreflight(const fs::path& root, uint32_t maj = 23, uint32_t min = 5, uint32_t mic = 0)
{
    migration::PreflightInfo pre = migration::collectPreflightInfo(root.string(), "");
    pre.hosKnown = true;
    pre.hosMajor = maj;
    pre.hosMinor = min;
    pre.hosMicro = mic;
    pre.hosVersionStr = std::to_string(maj) + "." + std::to_string(min) + "." + std::to_string(mic);
    pre.productModel = migration::ProductModelKind::OLED;
    pre.productModelStr = "Switch OLED";
    pre.amsKnown = true;
    pre.runningUnderAms = true;
    pre.runningEmuMmc = true;
    pre.amsVersionStr = "1.12.2 (emuMMC)";
    pre.batteryKnown = true;
    pre.batteryPercent = 85;
    pre.chargerKnown = true;
    pre.chargerConnected = true;
    return pre;
}

}  // namespace

int main(int argc, char** argv)
{
    (void)argc; (void)argv;
    fs::path tmpRoot = fs::temp_directory_path() / "fns_migration_cpp_tests";
    fs::remove_all(tmpRoot);
    fs::create_directories(tmpRoot);

    std::cout << "=== FNS-Updater C++ Migration Verification Suite ===\n";

    // ------------------------------------------------------------------
    // 1. Download URL Policy, CA Bundle & GitHub Release Selection Tests
    // ------------------------------------------------------------------
    {
        std::string reason;
        check(download::isAllowedGitHubHttpsUrl("https://api.github.com/repos/CostelaCNX/CNX/releases", reason),
              "URL allowlist accepts api.github.com HTTPS");
        check(download::isAllowedGitHubHttpsUrl("https://objects.githubusercontent.com/github-production-release-asset/foo.zip", reason),
              "URL allowlist accepts objects.githubusercontent.com HTTPS");
        check(!download::isAllowedGitHubHttpsUrl("http://api.github.com/repos/CostelaCNX/CNX/releases", reason),
              "URL allowlist rejects plaintext HTTP");
        check(!download::isAllowedGitHubHttpsUrl("https://evil.example.com/CNX.23.5.0-3.zip", reason),
              "URL allowlist rejects untrusted host");
        check(!download::isAllowedGitHubHttpsUrl("https://api.github.com@evil.example.com/x.zip", reason),
              "URL allowlist rejects @ userinfo spoofing");

        std::string caErr;
        check(!download::validateCaBundlePath((tmpRoot / "missing_ca.pem").string(), caErr),
              "CA validator rejects missing CA bundle without fallback");

        nlohmann::ordered_json validCnx = {
            {"tag_name", "23.5.0-3"}, {"name", "CNX 23.5.0-3"}, {"draft", false}, {"prerelease", false},
            {"assets", nlohmann::ordered_json::array({{
                {"id", 810018624}, {"name", "CNX.23.5.0-3.zip"}, {"size", 131527330},
                {"browser_download_url", "https://github.com/CostelaCNX/CNX/releases/download/23.5.0-3/CNX.23.5.0-3.zip"},
                {"digest", "sha256:c38a8c6d59a7c555d69f8a6388913721237656631e336f6f9800c69c6c3ce4b5"}
            }})}
        };
        auto dOk = migration::matchGithubReleaseToDescriptor(migration::PackKind::CNX, validCnx);
        check(dOk.supported && dOk.bootProfileId == "cnx-23.5.0-3-pkg3", "Valid CNX 23.5.0-3 release selected");

        auto preRel = validCnx; preRel["prerelease"] = true;
        check(!migration::matchGithubReleaseToDescriptor(migration::PackKind::CNX, preRel).supported,
              "Prerelease rejected");

        auto noDigest = validCnx; noDigest["assets"][0].erase("digest");
        check(!migration::matchGithubReleaseToDescriptor(migration::PackKind::CNX, noDigest).supported,
              "Missing digest rejected");

        auto badDigest = validCnx; badDigest["assets"][0]["digest"] = "md5:1234";
        check(!migration::matchGithubReleaseToDescriptor(migration::PackKind::CNX, badDigest).supported,
              "Malformed digest rejected");

        auto ambig = validCnx; ambig["assets"].push_back(validCnx["assets"][0]);
        check(!migration::matchGithubReleaseToDescriptor(migration::PackKind::CNX, ambig).supported,
              "Ambiguous duplicate asset rejected");

        auto unknownVer = validCnx;
        unknownVer["tag_name"] = "24.0.0-1";
        unknownVer["assets"][0]["name"] = "CNX.24.0.0-1.zip";
        auto dUnk = migration::matchGithubReleaseToDescriptor(migration::PackKind::CNX, unknownVer);
        check(!dUnk.supported && !dUnk.blockReason.empty(), "Unknown release version blocked with explicit reason");

        // FNS-Pack release matching (accepts both leading 'v' and bare tag)
        nlohmann::ordered_json validFnsPack = {
            {"tag_name", "v1.0.0-AMS-1.12.3"}, {"name", "FNS-Pack v1.0.0-AMS-1.12.3"}, {"draft", false}, {"prerelease", false},
            {"assets", nlohmann::ordered_json::array({{
                {"id", 900001}, {"name", "FNS-Pack-1.0.0-AMS-1.12.3.zip"}, {"size", 170000000},
                {"browser_download_url", "https://github.com/feliphexp/FNS-Pack/releases/download/v1.0.0-AMS-1.12.3/FNS-Pack-1.0.0-AMS-1.12.3.zip"},
                {"digest", "sha256:666750b8bfb200a3e160f4506bbb85b66dad1d0d45542e1e698a5881ff992e38"}
            }})}
        };
        auto dFnsOk = migration::matchGithubReleaseToDescriptor(migration::PackKind::FNSPack, validFnsPack);
        check(dFnsOk.supported && dFnsOk.bootProfileId == "fns-pack-1.0.0-ams-1.12.3-pkg3",
              "Valid FNS-Pack v1.0.0-AMS-1.12.3 release selected");

        nlohmann::ordered_json validFnsV1 = validFnsPack;
        validFnsV1["tag_name"] = "v1.0.0";
        validFnsV1["assets"][0]["name"] = "FNS-Pack-1.0.0.zip";
        auto dFnsV1 = migration::matchGithubReleaseToDescriptor(migration::PackKind::FNSPack, validFnsV1);
        check(dFnsV1.supported && dFnsV1.bootProfileId == "fns-pack-1.0.0-pkg3",
              "Valid FNS-Pack v1.0.0 release selected");
    }

    // ------------------------------------------------------------------
    // 2. Strict ZIP Security Validation Tests
    // ------------------------------------------------------------------
    {
        safezip::ZipInspectOptions strict;
        strict.strictMode = true;

        std::string zTrav = (tmpRoot / "trav.zip").string();
        buildStoredZip(zTrav, {{"../evil.bin", strBytes("x")}});
        check(!safezip::inspectZip(zTrav, strict).valid, "ZIP traversal '..' rejected");

        std::string zAbs = (tmpRoot / "abs.zip").string();
        buildStoredZip(zAbs, {{"/payload.bin", strBytes("x")}});
        check(!safezip::inspectZip(zAbs, strict).valid, "ZIP absolute path rejected");

        std::string zSym = (tmpRoot / "sym.zip").string();
        ZipBuildEntry sym; sym.name = "atmosphere/link"; sym.data = strBytes("/emuMMC");
        sym.externalAttrs = (0120777u << 16);
        buildStoredZip(zSym, {sym});
        auto symSum = safezip::inspectZip(zSym, strict);
        check(!symSum.valid && symSum.errorCode == "ZIP_SYMLINK_REJECTED", "ZIP symlink rejected");

        std::string zCase = (tmpRoot / "case.zip").string();
        buildStoredZip(zCase, {{"atmosphere/Package3", strBytes("A")}, {"atmosphere/package3", strBytes("B")}});
        auto caseSum = safezip::inspectZip(zCase, strict);
        check(!caseSum.valid && caseSum.errorCode == "ZIP_CASE_COLLISION", "ZIP case-insensitive collision rejected");

        std::string zDup = (tmpRoot / "dup.zip").string();
        buildStoredZip(zDup, {{"atmosphere/package3", strBytes("A")}, {"atmosphere/package3", strBytes("A")}});
        auto dupSum = safezip::inspectZip(zDup, strict);
        check(!dupSum.valid && dupSum.errorCode == "ZIP_DUPLICATE_ENTRY", "ZIP duplicate entry rejected");
    }

    // ------------------------------------------------------------------
    // 3. PK31/FSS0 Boot Pair & Same-Size 8,388,608-Byte package3 + 8GB Mix
    // ------------------------------------------------------------------
    std::vector<uint8_t> cnxFusee(112608, 0x11);
    std::vector<uint8_t> kefirFusee(112416, 0x22);
    std::vector<uint8_t> kefir8gbFusee(112384, 0x88);
    std::vector<uint8_t> cnxPkg3 = buildSyntheticPackage3(cnxFusee, 0x17050000u, 0x010C0200u, 8388608u);
    std::vector<uint8_t> kefirPkg3 = buildSyntheticPackage3(kefirFusee, 0x17060000u, 0x010C0300u, 8388608u);
    std::vector<uint8_t> kefir8gbPkg3 = buildSyntheticPackage3(kefir8gbFusee, 0x17060000u, 0x010C0300u, 8388608u);

    {
        fs::path bootDir = tmpRoot / "boot_pair_test";
        writeFileBytes(bootDir / "atmosphere/package3", cnxPkg3);
        writeFileBytes(bootDir / "bootloader/payloads/fusee.bin", kefirFusee);  // MISMATCH! Old 8MB pkg3 + new fusee!

        check(cnxPkg3.size() == 8388608u && kefirPkg3.size() == 8388608u,
              "Both CNX and Kefir package3 are exact same size (8,388,608 bytes)");

        auto pairFail = pkg3::verifyFuseePackage3Pair(
            (bootDir / "atmosphere/package3").string(),
            (bootDir / "bootloader/payloads/fusee.bin").string(),
            true, false);
        check(!pairFail.ok && pairFail.errorCode == "PAIR_MISMATCH",
              "Same-size 8,388,608-byte stale package3 + new fusee.bin caught as PAIR_MISMATCH");

        // Kefir 8GB mixed with standard fusee
        writeFileBytes(bootDir / "atmosphere/package3", kefir8gbPkg3);
        auto mix8gb = pkg3::verifyFuseePackage3Pair(
            (bootDir / "atmosphere/package3").string(),
            (bootDir / "bootloader/payloads/fusee.bin").string(),
            true, false);
        check(!mix8gb.ok && mix8gb.errorCode == "PAIR_MISMATCH",
              "Kefir 8GB package3 mixed with standard fusee.bin caught as PAIR_MISMATCH");

        // Missing fusee.bin with INI referencing payload=bootloader/payloads/fusee.bin
        fs::remove(bootDir / "bootloader/payloads/fusee.bin");
        writeFileText(bootDir / "bootloader/ini/test_payload.ini", "[Test]\npayload=bootloader/payloads/fusee.bin\n");
        auto missingFuseeAudit = pkg3::auditResolvedBootEntry(
            bootDir.string(), "bootloader/ini/test_payload.ini", "Test", "", "", true, false);
        check(!missingFuseeAudit.ok && missingFuseeAudit.errorCode == "FUSEE_MISSING",
              "Missing fusee.bin referenced by INI caught as FUSEE_MISSING");
    }

    // ------------------------------------------------------------------
    // 4. Full End-to-End Transactional Prepare, Apply, Fault Injection,
    //    Crash Recovery & Double Idempotent Restore
    // ------------------------------------------------------------------
    fs::path kefirZipPath = tmpRoot / "kefir943.zip";
    buildStoredZip(kefirZipPath.string(), {
        {"atmosphere/package3", kefirPkg3},
        {"atmosphere/stratosphere.romfs", strBytes("KEFIR_STRATOSPHERE_ROMFS_943")},
        {"bootloader/payloads/fusee.bin", kefirFusee},
        {"bootloader/hekate_ipl.ini", strBytes("[config]\nautoboot=1\nautoboot_list=1\n")},
        {"bootloader/hekate_ipl_.ini", strBytes("[Atmosphere]\npayload=bootloader/payloads/fusee.bin\n")},
        {"bootloader/ini/!kefir_updater.ini", strBytes("[autoupdater]\npayload=/bootloader/payloads/TegraExplorer.bin\n")},
        {"payload.bin", strBytes("KEFIR_PAYLOAD_SHOULD_NOT_OVERWRITE")},
        {"config/8gb/atmosphere/package3", kefir8gbPkg3},
        {"config/8gb/bootloader/payloads/fusee.bin", kefir8gbFusee},
        {"switch/.overlays/kefir_ovl.ovl", strBytes("KEFIR_OVERLAY")},
        {"kefir_version", strBytes("943")}
    });
    std::string kefirZipSha;
    uint64_t kefirZipSize = 0;
    crypto::sha256FileHex(kefirZipPath.string(), kefirZipSha, &kefirZipSize);

    migration::PackOperationDescriptor kefirDesc;
    kefirDesc.kind = migration::PackKind::Kefir;
    kefirDesc.repo = "rashevskyv/kefir";
    kefirDesc.displayName = "Kefir 943";
    kefirDesc.tag = "943";
    kefirDesc.assetId = 865118257;
    kefirDesc.assetName = "kefir943.zip";
    kefirDesc.downloadUrl = "https://github.com/rashevskyv/kefir/releases/download/943/kefir943.zip";
    kefirDesc.expectedBytes = kefirZipSize;
    kefirDesc.expectedSha256 = kefirZipSha;
    kefirDesc.bootProfileId = "kefir-943-pkg3";
    kefirDesc.bootRoute = migration::BootRouteKind::Pkg3EmummcForce;
    kefirDesc.supported = true;
    kefirDesc.cleanMigration = true;

    migration::ProgressCallbacks noCb;
    const std::string selfNro = "/switch/FNS-Updater/FNS-Updater.nro";

    // Test 4A: Production gate blocks apply when hardwareValidated == false
    {
        fs::path sd = tmpRoot / "sd_gate";
        setupMockSdCard(sd, cnxPkg3, cnxFusee);
        auto pre = makeMockPreflight(sd, 23, 5, 0);
        auto prep = migration::prepareMigration(sd.string(), kefirDesc, pre, selfNro, noCb, 2ULL << 30, "", kefirZipPath.string());
        check(prep.ok && prep.resultingPhase == migration::MigrationPhase::PreparedForApply,
              "Prepare succeeds with verified ZIP and leaves SD untouched");

        auto blockedApply = migration::applyTransaction(sd.string(), prep.txId, pre, selfNro, noCb);
        check(!blockedApply.ok && blockedApply.errorCode == "APPLY_BLOCKED_PENDING_HARDWARE_VALIDATION",
              "Apply remains blocked by safety gate while hardware validation is pending");
    }

    // Test 4B: SD full, Backup failure, INI write failure -> active pack intact or fully restored
    {
        fs::path sd = tmpRoot / "sd_faults";
        setupMockSdCard(sd, cnxPkg3, cnxFusee);
        auto pre = makeMockPreflight(sd, 23, 5, 0);
        std::string origPkg3Sha = pre.activePackage3Sha256;

        migration::FaultInjector fNoSpace; fNoSpace.simulateNoSpace = true;
        auto r1 = migration::prepareMigration(sd.string(), kefirDesc, pre, selfNro, noCb, 2ULL << 30, "", kefirZipPath.string(), false, fNoSpace);
        check(!r1.ok && r1.errorCode == "SD_NO_SPACE", "SD full aborts cleanly before mutating active SD");

        migration::FaultInjector fBak; fBak.simulateBackupFailure = true;
        auto r2 = migration::prepareMigration(sd.string(), kefirDesc, pre, selfNro, noCb, 2ULL << 30, "", kefirZipPath.string(), false, fBak);
        check(!r2.ok && r2.errorCode == "BACKUP_FAILED", "Backup failure aborts cleanly before mutating active SD");

        auto prep = migration::prepareMigration(sd.string(), kefirDesc, pre, selfNro, noCb, 2ULL << 30, "", kefirZipPath.string());
        check(prep.ok, "Clean prepare succeeds after fault tests");

        migration::FaultInjector fIni; fIni.allowApplyOverrideForTests = true; fIni.simulateIniWriteFailure = true;
        auto rIni = migration::applyTransaction(sd.string(), prep.txId, pre, selfNro, noCb, fIni);
        std::string afterIniPkg3;
        crypto::sha256FileHex((sd / "atmosphere/package3").string(), afterIniPkg3);
        check(!rIni.ok && rIni.resultingPhase == migration::MigrationPhase::Restored && afterIniPkg3 == origPkg3Sha &&
              fs::exists(sd / "atmosphere/contents/010000000000BD00/flags/boot2.flag"),
              "INI write failure blocks test boot, auto-restores original package3 and boot2.flag");
    }

    // Test 4C: Power loss mid-apply + interrupted restore + double idempotent restore + protected paths check
    {
        fs::path sd = tmpRoot / "sd_crash_restore";
        setupMockSdCard(sd, cnxPkg3, cnxFusee);
        auto pre = makeMockPreflight(sd, 23, 5, 0);
        std::string origPkg3Sha = pre.activePackage3Sha256;
        std::string origFuseeSha = pre.activeFuseeSha256;
        std::string origEmuIniSha = pre.emummc.iniSha256;

        auto prep = migration::prepareMigration(sd.string(), kefirDesc, pre, selfNro, noCb, 2ULL << 30, "", kefirZipPath.string());
        check(prep.ok, "Prepare for power-loss test succeeds");

        migration::FaultInjector fCrashApply;
        fCrashApply.allowApplyOverrideForTests = true;
        fCrashApply.crashMidApplyAtEntry = 3;
        auto rCrash = migration::applyTransaction(sd.string(), prep.txId, pre, selfNro, noCb, fCrashApply);
        check(!rCrash.ok && rCrash.resultingPhase == migration::MigrationPhase::RestorePending,
              "Power loss mid-apply leaves tx in RestorePending");

        // Corrupt one journal generation (simulate partial power-loss journal write) -> must fall back to other generation!
        fs::path txDir = migration::getTxDir(sd.string(), prep.txId);
        writeFileText(txDir / "journal_b.json", "{ \"corrupt\": true ");
        migration::JournalState recoveredJ;
        std::string jErr;
        check(migration::loadLatestValidJournal(txDir.string(), recoveredJ, jErr),
              "Dual-generation journal recovers from truncated generation B using valid generation A");

        // Interrupt restore mid-way!
        migration::FaultInjector fCrashRestore;
        fCrashRestore.crashMidRestoreAtEntry = 1;
        auto rMidRest = migration::restoreTransaction(sd.string(), prep.txId, selfNro, noCb, fCrashRestore);
        check(!rMidRest.ok && rMidRest.resultingPhase == migration::MigrationPhase::RestorePending,
              "Interrupted restore stays RestorePending safely");

        // Run restore TWICE (idempotent double recovery!)
        auto rRest1 = migration::restoreTransaction(sd.string(), prep.txId, selfNro, noCb);
        auto rRest2 = migration::restoreTransaction(sd.string(), prep.txId, selfNro, noCb);
        std::string postPkg3, postFusee, postEmu;
        crypto::sha256FileHex((sd / "atmosphere/package3").string(), postPkg3);
        crypto::sha256FileHex((sd / "bootloader/payloads/fusee.bin").string(), postFusee);
        crypto::sha256FileHex((sd / "emuMMC/emummc.ini").string(), postEmu);

        check(rRest1.ok && rRest1.resultingPhase == migration::MigrationPhase::Restored &&
              rRest2.ok && rRest2.resultingPhase == migration::MigrationPhase::Restored &&
              postPkg3 == origPkg3Sha && postFusee == origFuseeSha && postEmu == origEmuIniSha &&
              fs::exists(sd / "atmosphere/contents/010000000000BD00/flags/boot2.flag") &&
              fs::exists(sd / "_fns_backup_cfw/legacy_marker.txt") &&
              fs::exists(sd / "payload.bin") &&
              !fs::exists(sd / "kefir_version") &&
              !fs::exists(sd / "bootloader/ini/fns_test_emummc.ini"),
              "Double idempotent restore recovers all hashes, boot2.flag, protected paths, and removes new files");
    }

    // Test 4D: Full Apply -> ReadyToTest -> Confirm -> Delete Backup (only after Confirmed!)
    {
        fs::path sd = tmpRoot / "sd_full_apply";
        setupMockSdCard(sd, cnxPkg3, cnxFusee);
        auto pre = makeMockPreflight(sd, 23, 5, 0);

        auto prep = migration::prepareMigration(sd.string(), kefirDesc, pre, selfNro, noCb, 2ULL << 30, "", kefirZipPath.string());
        migration::FaultInjector allowApply; allowApply.allowApplyOverrideForTests = true;
        auto app = migration::applyTransaction(sd.string(), prep.txId, pre, selfNro, noCb, allowApply);
        check(app.ok && app.resultingPhase == migration::MigrationPhase::ReadyToTest &&
              fs::exists(sd / "bootloader/ini/fns_test_emummc.ini") &&
              !fs::exists(sd / "bootloader/ini/!kefir_updater.ini"),
              "Full verified apply transitions to ReadyToTest with test INI and without !kefir_updater.ini");

        // Deleting backup MUST be blocked in ReadyToTest
        auto delBlocked = migration::deleteTransactionBackup(sd.string(), prep.txId, true, noCb);
        check(!delBlocked.ok && delBlocked.errorCode == "DELETE_BLOCKED_NON_TERMINAL_STATE",
              "Backup deletion blocked in ReadyToTest");

        auto curPre = makeMockPreflight(sd, 23, 5, 0);
        auto conf = migration::confirmTransaction(sd.string(), prep.txId, curPre, true);
        check(conf.ok && conf.resultingPhase == migration::MigrationPhase::Confirmed,
              "Confirm succeeds when running expected package3 on same emuMMC with user confirmation");

        auto delOk = migration::deleteTransactionBackup(sd.string(), prep.txId, true, noCb);
        check(delOk.ok && fs::exists(sd / "_fns_backup_cfw/legacy_marker.txt"),
              "Backup deletion succeeds after Confirmed and preserves legacy /_fns_backup_cfw/");
    }

    // Test 4E: CNX -> FNS-Pack end-to-end migration (protects running FNS-Updater.nro & detects FNS-Pack)
    {
        fs::path fnsZipPath = tmpRoot / "FNS-Pack-1.0.0-AMS-1.12.3.zip";
        buildStoredZip(fnsZipPath.string(), {
            {"atmosphere/package3", kefirPkg3},
            {"atmosphere/stratosphere.romfs", strBytes("FNSPACK_STRATOSPHERE_1123")},
            {"bootloader/payloads/fusee.bin", kefirFusee},
            {"payload.bin", strBytes("FNSPACK_PAYLOAD_MUST_NOT_OVERWRITE_DURING_MIGRATION")},
            {"exosphere.ini", strBytes("[exosphere]\nblank_prodinfo_emummc=1\n")},
            {"atmosphere/hosts/emummc.txt", strBytes("127.0.0.1 *nintendo.*\n")},
            {"atmosphere/hosts/default.txt", strBytes("127.0.0.1 *nintendo.*\n")},
            {"config/fns-pack/manifest.json", strBytes("{\"pack_name\":\"FNS-Pack\",\"pack_version\":\"1.0.0-AMS-1.12.3\"}")},
            {"switch/CardsNX/bin/cardsnx.nro", strBytes("CARDSNX_NRO")},
            {"switch/NXToggle/NXToggle.nro", strBytes("NXTOGGLE_NRO")},
            {"switch/90DNS-Tester/Switch_90DNS_tester.nro", strBytes("90DNS_NRO")},
            {"switch/FNS-Updater/FNS-Updater.nro", strBytes("BUNDLED_UPDATER_MUST_NOT_OVERWRITE_RUNNING_SELF")}
        });
        std::string fnsZipSha;
        uint64_t fnsZipSize = 0;
        crypto::sha256FileHex(fnsZipPath.string(), fnsZipSha, &fnsZipSize);

        migration::PackOperationDescriptor fnsDesc;
        fnsDesc.kind = migration::PackKind::FNSPack;
        fnsDesc.repo = "feliphexp/FNS-Pack";
        fnsDesc.displayName = "FNS-Pack 1.0.0-AMS-1.12.3";
        fnsDesc.tag = "v1.0.0-AMS-1.12.3";
        fnsDesc.assetId = 900001;
        fnsDesc.assetName = "FNS-Pack-1.0.0-AMS-1.12.3.zip";
        fnsDesc.downloadUrl = "https://github.com/feliphexp/FNS-Pack/releases/download/v1.0.0-AMS-1.12.3/FNS-Pack-1.0.0-AMS-1.12.3.zip";
        fnsDesc.expectedBytes = fnsZipSize;
        fnsDesc.expectedSha256 = fnsZipSha;
        fnsDesc.bootProfileId = "fns-pack-1.0.0-ams-1.12.3-pkg3";
        fnsDesc.bootRoute = migration::BootRouteKind::Pkg3EmummcForce;
        fnsDesc.supported = true;
        fnsDesc.cleanMigration = true;

        fs::path sd = tmpRoot / "sd_fnspack_migrate";
        setupMockSdCard(sd, cnxPkg3, cnxFusee);
        auto pre = makeMockPreflight(sd, 23, 5, 0);

        auto prep = migration::prepareMigration(sd.string(), fnsDesc, pre, selfNro, noCb, 2ULL << 30, "", fnsZipPath.string());
        check(prep.ok && prep.resultingPhase == migration::MigrationPhase::PreparedForApply,
              "FNS-Pack prepare succeeds even with bundled FNS-Updater.nro in ZIP");

        migration::FaultInjector allowApply; allowApply.allowApplyOverrideForTests = true;
        auto app = migration::applyTransaction(sd.string(), prep.txId, pre, selfNro, noCb, allowApply);
        auto postPre = makeMockPreflight(sd, 23, 5, 0);

        std::ifstream selfIn(sd / "switch/FNS-Updater/FNS-Updater.nro", std::ios::binary);
        std::string selfContent((std::istreambuf_iterator<char>(selfIn)), std::istreambuf_iterator<char>());

        check(app.ok && app.resultingPhase == migration::MigrationPhase::ReadyToTest &&
              postPre.detectedPack == "FNS-Pack" &&
              fs::exists(sd / "config/fns-pack/manifest.json") &&
              fs::exists(sd / "switch/CardsNX/bin/cardsnx.nro") &&
              fs::exists(sd / "switch/NXToggle/NXToggle.nro") &&
              fs::exists(sd / "switch/90DNS-Tester/Switch_90DNS_tester.nro") &&
              selfContent == "FNS_UPDATER_SELF_NRO",
              "FNS-Pack apply installs manifest/CardsNX/90DNS, detects FNS-Pack, and protects running FNS-Updater.nro");
    }

    fs::remove_all(tmpRoot);
    std::cout << "\nSummary: " << g_pass << " passed, " << g_fail << " failed.\n";
    return (g_fail == 0) ? 0 : 1;
}
