#include "migration_tx.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <ctime>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <json.hpp>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#include "constants.hpp"
#include "crypto_sha256.hpp"
#include "download.hpp"
#include "package3_verify.hpp"
#include "safe_zip.hpp"

namespace migration {

namespace {

std::string joinPath(const std::string& base, const std::string& rel)
{
    std::string b = base;
    while (b.size() > 1 && b.back() == '/') b.pop_back();
    std::string r = rel;
    std::replace(r.begin(), r.end(), '\\', '/');
    while (!r.empty() && r.front() == '/') r.erase(r.begin());
    if (b.empty() || b == "/") return "/" + r;
    if (r.empty()) return b;
    return b + "/" + r;
}

std::string toLowerAscii(std::string s)
{
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string trimWs(const std::string& s)
{
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) b++;
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) e--;
    return s.substr(b, e - b);
}

bool isDirPath(const std::string& p)
{
    struct stat st{};
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool isRegularFile(const std::string& p)
{
    struct stat st{};
    return stat(p.c_str(), &st) == 0 && !S_ISDIR(st.st_mode);
}

uint64_t getFileSizeOrZero(const std::string& p)
{
    struct stat st{};
    if (stat(p.c_str(), &st) != 0 || S_ISDIR(st.st_mode) || st.st_size < 0) return 0;
    return static_cast<uint64_t>(st.st_size);
}

void collectRelFilesIterative(const std::string& baseDir, std::vector<std::string>& outRel)
{
    if (!isDirPath(baseDir)) return;
    std::vector<std::string> stack;
    stack.push_back("");
    while (!stack.empty()) {
        std::string cur = stack.back();
        stack.pop_back();
        std::string full = cur.empty() ? baseDir : joinPath(baseDir, cur);
        DIR* d = opendir(full.c_str());
        if (!d) continue;
        struct dirent* ent = nullptr;
        while ((ent = readdir(d)) != nullptr) {
            if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) continue;
            std::string rel = cur.empty() ? std::string(ent->d_name) : (cur + "/" + ent->d_name);
            std::string child = joinPath(baseDir, rel);
            if (isDirPath(child)) stack.push_back(rel);
            else outRel.push_back(rel);
        }
        closedir(d);
    }
    std::sort(outRel.begin(), outRel.end());
}

std::string readTextFile(const std::string& p)
{
    std::ifstream in(p, std::ios::binary);
    if (!in.is_open()) return "";
    std::ostringstream oss;
    oss << in.rdbuf();
    return oss.str();
}

void removeEmptyParentDirs(const std::string& rootPath, const std::string& relPath)
{
    std::string cur = relPath;
    while (true) {
        size_t pos = cur.find_last_of('/');
        if (pos == std::string::npos || pos == 0) break;
        cur = cur.substr(0, pos);
        std::string lo = toLowerAscii(cur);
        // Nunca remove diretorios raiz principais
        if (lo == "atmosphere" || lo == "bootloader" || lo == "switch" || lo == "config" ||
            lo == "emummc" || lo == "nintendo" || lo == "bootloader/ini" || lo == "bootloader/payloads") {
            break;
        }
        std::string full = joinPath(rootPath, cur);
        if (rmdir(full.c_str()) != 0) break;
    }
}

std::string escapeJsonStr(const std::string& s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c >= 0x20) out.push_back(static_cast<char>(c));
    }
    return out;
}

std::string sanitizeTsvField(std::string s)
{
    for (char& c : s) {
        if (c == '|' || c == '\n' || c == '\r') c = '_';
    }
    return s;
}

// Serializa corpo canonico do journal (uma linha por campo, compativel tanto com JSON quanto com parser C bare-metal)
std::string serializeJournalBody(const JournalState& st)
{
    std::ostringstream oss;
    oss << "{\n";
    oss << "  \"schema_version\": " << st.schemaVersion << ",\n";
    oss << "  \"tx_id\": \"" << escapeJsonStr(st.txId) << "\",\n";
    oss << "  \"seq\": " << st.seq << ",\n";
    oss << "  \"phase\": \"" << escapeJsonStr(phaseToId(st.phase)) << "\",\n";
    oss << "  \"plan_sha256\": \"" << escapeJsonStr(st.planSha256) << "\",\n";
    oss << "  \"current_entry_index\": " << st.currentEntryIndex << ",\n";
    oss << "  \"current_op\": \"" << escapeJsonStr(st.currentOp) << "\",\n";
    oss << "  \"current_target_path\": \"" << escapeJsonStr(st.currentTargetPath) << "\",\n";
    oss << "  \"completed_apply_count\": " << st.completedApplyPaths.size() << ",\n";
    oss << "  \"completed_restore_count\": " << st.completedRestorePaths.size() << ",\n";
    oss << "  \"last_error_code\": \"" << escapeJsonStr(st.lastErrorCode) << "\",\n";
    oss << "  \"last_error_message\": \"" << escapeJsonStr(st.lastErrorMessage) << "\",\n";
    oss << "  \"restore_outcome\": \"" << escapeJsonStr(st.restoreOutcome) << "\",\n";
    return oss.str();
}

std::string serializeJournalFull(JournalState& st)
{
    std::string body = serializeJournalBody(st);
    st.checksumSha256 = crypto::sha256StringHex(body);
    return body + "  \"checksum_sha256\": \"" + st.checksumSha256 + "\"\n}\n";
}

bool parseAndVerifyJournalFile(const std::string& path, JournalState& out, std::string& errOut)
{
    std::string raw = readTextFile(path);
    if (raw.empty()) {
        errOut = "Journal vazio ou ausente: " + path;
        return false;
    }

    const std::string marker = "  \"checksum_sha256\": \"";
    size_t pos = raw.rfind(marker);
    if (pos == std::string::npos) {
        errOut = "Journal sem campo checksum_sha256: " + path;
        return false;
    }

    std::string body = raw.substr(0, pos);
    std::string computed = crypto::sha256StringHex(body);

    if (!nlohmann::json::accept(raw)) {
        errOut = "Journal JSON corrompido/truncado: " + path;
        return false;
    }

    try {
        nlohmann::json j = nlohmann::json::parse(raw);
        std::string storedChecksum = j.value("checksum_sha256", "");
        if (storedChecksum != computed) {
            errOut = "Checksum SHA-256 do journal inválido em " + path;
            return false;
        }
        out = JournalState{};
        out.schemaVersion = j.value("schema_version", 1);
        out.txId = j.value("tx_id", "");
        out.seq = j.value("seq", 0ULL);
        out.phase = phaseFromId(j.value("phase", "none"));
        out.planSha256 = j.value("plan_sha256", "");
        out.currentEntryIndex = j.value("current_entry_index", -1);
        out.currentOp = j.value("current_op", "");
        out.currentTargetPath = j.value("current_target_path", "");
        out.lastErrorCode = j.value("last_error_code", "");
        out.lastErrorMessage = j.value("last_error_message", "");
        out.restoreOutcome = j.value("restore_outcome", "");
        out.checksumSha256 = storedChecksum;
        if (out.txId.empty() || out.seq == 0) {
            errOut = "Campos obrigatórios ausentes no journal: " + path;
            return false;
        }
        return true;
    }
    catch (const std::exception& e) {
        errOut = std::string("Falha ao interpretar journal: ") + e.what();
        return false;
    }
}

std::string serializePlanTsv(const MigrationPlan& plan)
{
    std::ostringstream oss;
    oss << "#FNSPLAN v1\n";
    oss << "META tx_id=" << sanitizeTsvField(plan.txId) << "\n";
    oss << "META profile_id=" << sanitizeTsvField(plan.descriptor.bootProfileId) << "\n";
    oss << "META pack_kind=" << packKindToString(plan.descriptor.kind) << "\n";
    oss << "META repo=" << sanitizeTsvField(plan.descriptor.repo) << "\n";
    oss << "META tag=" << sanitizeTsvField(plan.descriptor.tag) << "\n";
    oss << "META asset_id=" << plan.descriptor.assetId << "\n";
    oss << "META asset_name=" << sanitizeTsvField(plan.descriptor.assetName) << "\n";
    oss << "META display_name=" << sanitizeTsvField(plan.descriptor.displayName) << "\n";
    oss << "META boot_route=" << bootRouteToString(plan.descriptor.bootRoute) << "\n";
    oss << "META expected_zip_bytes=" << plan.descriptor.expectedBytes << "\n";
    oss << "META expected_zip_sha256=" << plan.descriptor.expectedSha256 << "\n";
    oss << "META detected_hos=" << sanitizeTsvField(plan.detectedHosVersion) << "\n";
    oss << "META source_pack=" << sanitizeTsvField(plan.detectedSourcePack) << "\n";
    oss << "META emummc_ini_sha256=" << plan.emummcIniSha256 << "\n";
    oss << "META emummc_type=" << sanitizeTsvField(plan.emummcTypeStr) << "\n";
    oss << "META emummc_nintendo_path=" << sanitizeTsvField(plan.emummcNintendoPath) << "\n";
    oss << "META test_ini=" << sanitizeTsvField(plan.testBootIniRelPath) << "\n";
    oss << "META test_section=" << sanitizeTsvField(plan.testBootSectionName) << "\n";
    oss << "META expected_pkg3_sha256=" << plan.expectedPackage3Sha256 << "\n";
    oss << "META expected_fusee_sha256=" << plan.expectedFuseeSha256 << "\n";
    oss << "META expected_embedded_fusee_sha256=" << plan.expectedEmbeddedFuseeSha256 << "\n";
    oss << "META expected_stratosphere_sha256=" << plan.expectedStratosphereSha256 << "\n";
    oss << "META expected_test_ini_sha256=" << plan.expectedTestIniSha256 << "\n";
    oss << "META embedded_fusee_verified=" << (plan.embeddedFuseeVerified ? "1" : "0") << "\n";

    for (size_t i = 0; i < plan.entries.size(); ++i) {
        const auto& e = plan.entries[i];
        oss << "ENTRY|" << i
            << "|" << planActionToString(e.action)
            << "|" << (e.existedBefore ? "1" : "0")
            << "|" << sanitizeTsvField(e.stage)
            << "|" << sanitizeTsvField(e.destRelPath)
            << "|" << sanitizeTsvField(e.stagingRelPath)
            << "|" << sanitizeTsvField(e.backupRelPath)
            << "|" << e.oldSha256
            << "|" << e.newSha256
            << "|" << e.oldSize
            << "|" << e.newSize
            << "\n";
    }
    return oss.str();
}

std::string serializePlanJson(const MigrationPlan& plan)
{
    nlohmann::ordered_json j;
    j["schema_version"] = plan.schemaVersion;
    j["tx_id"] = plan.txId;
    j["plan_sha256"] = plan.planSha256;
    j["descriptor"] = {
        {"kind", packKindToString(plan.descriptor.kind)},
        {"repo", plan.descriptor.repo},
        {"display_name", plan.descriptor.displayName},
        {"tag", plan.descriptor.tag},
        {"asset_id", plan.descriptor.assetId},
        {"asset_name", plan.descriptor.assetName},
        {"expected_bytes", plan.descriptor.expectedBytes},
        {"expected_sha256", plan.descriptor.expectedSha256},
        {"boot_profile_id", plan.descriptor.bootProfileId},
        {"boot_route", bootRouteToString(plan.descriptor.bootRoute)}
    };
    j["environment"] = {
        {"detected_hos", plan.detectedHosVersion},
        {"source_pack", plan.detectedSourcePack},
        {"emummc_ini_sha256", plan.emummcIniSha256},
        {"emummc_type", plan.emummcTypeStr},
        {"emummc_nintendo_path", plan.emummcNintendoPath}
    };
    j["critical_hashes"] = {
        {"package3_sha256", plan.expectedPackage3Sha256},
        {"fusee_sha256", plan.expectedFuseeSha256},
        {"embedded_fusee_sha256", plan.expectedEmbeddedFuseeSha256},
        {"stratosphere_sha256", plan.expectedStratosphereSha256},
        {"test_ini_sha256", plan.expectedTestIniSha256},
        {"embedded_fusee_verified", plan.embeddedFuseeVerified},
        {"test_boot_ini", plan.testBootIniRelPath},
        {"test_boot_section", plan.testBootSectionName}
    };

    nlohmann::ordered_json arr = nlohmann::ordered_json::array();
    for (const auto& e : plan.entries) {
        arr.push_back({
            {"dest", e.destRelPath},
            {"action", planActionToString(e.action)},
            {"existed_before", e.existedBefore},
            {"stage", e.stage},
            {"staging_rel", e.stagingRelPath},
            {"backup_rel", e.backupRelPath},
            {"old_sha256", e.oldSha256},
            {"new_sha256", e.newSha256},
            {"old_size", e.oldSize},
            {"new_size", e.newSize}
        });
    }
    j["entries"] = arr;
    return j.dump(2) + "\n";
}

bool parsePlanTsv(const std::string& content, MigrationPlan& planOut, std::string& errOut)
{
    std::istringstream iss(content);
    std::string line;
    if (!std::getline(iss, line) || trimWs(line) != "#FNSPLAN v1") {
        errOut = "Cabeçalho inválido em plan.tsv.";
        return false;
    }

    planOut = MigrationPlan{};
    planOut.schemaVersion = 1;
    planOut.planSha256 = crypto::sha256StringHex(content);

    while (std::getline(iss, line)) {
        line = trimWs(line);
        if (line.empty()) continue;

        if (line.rfind("META ", 0) == 0) {
            std::string kv = line.substr(5);
            size_t eq = kv.find('=');
            if (eq == std::string::npos) continue;
            std::string k = kv.substr(0, eq);
            std::string v = kv.substr(eq + 1);

            if (k == "tx_id") { planOut.txId = v; planOut.descriptor.txId = v; }
            else if (k == "profile_id") planOut.descriptor.bootProfileId = v;
            else if (k == "pack_kind") planOut.descriptor.kind = packKindFromString(v);
            else if (k == "repo") planOut.descriptor.repo = v;
            else if (k == "tag") planOut.descriptor.tag = v;
            else if (k == "asset_id") { try { planOut.descriptor.assetId = std::stoull(v); } catch (...) {} }
            else if (k == "asset_name") planOut.descriptor.assetName = v;
            else if (k == "display_name") planOut.descriptor.displayName = v;
            else if (k == "boot_route") planOut.descriptor.bootRoute = bootRouteFromString(v);
            else if (k == "expected_zip_bytes") { try { planOut.descriptor.expectedBytes = std::stoull(v); } catch (...) {} }
            else if (k == "expected_zip_sha256") planOut.descriptor.expectedSha256 = v;
            else if (k == "detected_hos") planOut.detectedHosVersion = v;
            else if (k == "source_pack") planOut.detectedSourcePack = v;
            else if (k == "emummc_ini_sha256") planOut.emummcIniSha256 = v;
            else if (k == "emummc_type") planOut.emummcTypeStr = v;
            else if (k == "emummc_nintendo_path") planOut.emummcNintendoPath = v;
            else if (k == "test_ini") planOut.testBootIniRelPath = v;
            else if (k == "test_section") planOut.testBootSectionName = v;
            else if (k == "expected_pkg3_sha256") planOut.expectedPackage3Sha256 = v;
            else if (k == "expected_fusee_sha256") planOut.expectedFuseeSha256 = v;
            else if (k == "expected_embedded_fusee_sha256") planOut.expectedEmbeddedFuseeSha256 = v;
            else if (k == "expected_stratosphere_sha256") planOut.expectedStratosphereSha256 = v;
            else if (k == "expected_test_ini_sha256") planOut.expectedTestIniSha256 = v;
            else if (k == "embedded_fusee_verified") planOut.embeddedFuseeVerified = (v == "1");
        }
        else if (line.rfind("ENTRY|", 0) == 0) {
            std::vector<std::string> cols;
            size_t start = 0;
            while (true) {
                size_t pipe = line.find('|', start);
                if (pipe == std::string::npos) {
                    cols.push_back(line.substr(start));
                    break;
                }
                cols.push_back(line.substr(start, pipe - start));
                start = pipe + 1;
            }
            if (cols.size() < 12) {
                errOut = "Linha ENTRY malformada em plan.tsv.";
                return false;
            }
            PlanEntry e;
            e.action = planActionFromString(cols[2]);
            e.existedBefore = (cols[3] == "1");
            e.stage = cols[4];
            e.destRelPath = cols[5];
            e.stagingRelPath = cols[6];
            e.backupRelPath = cols[7];
            e.oldSha256 = cols[8];
            e.newSha256 = cols[9];
            try { e.oldSize = std::stoull(cols[10]); } catch (...) {}
            try { e.newSize = std::stoull(cols[11]); } catch (...) {}
            e.isBootCritical = (e.stage == "boot_critical" || e.stage == "test_ini");
            planOut.entries.push_back(std::move(e));
        }
    }

    if (planOut.txId.empty() || planOut.descriptor.bootProfileId.empty() || planOut.entries.empty()) {
        errOut = "plan.tsv incompleto (sem tx_id, profile_id ou entradas).";
        return false;
    }
    return true;
}

bool setActiveTxId(const std::string& rootPath, const std::string& txId, std::string& errOut)
{
    std::string activePath = getActiveTxFilePath(rootPath);
    std::string obs;
    return safezip::writeBytesVerifiedAtomic(
        activePath,
        reinterpret_cast<const uint8_t*>(txId.data()),
        txId.size(),
        obs,
        errOut);
}

void clearActiveTxId(const std::string& rootPath)
{
    std::string activePath = getActiveTxFilePath(rootPath);
    std::remove(activePath.c_str());
}

bool validatePlanPathsAndBackups(
    const std::string& txDir,
    const MigrationPlan& plan,
    const BootProfile& profile,
    const std::string& selfNroPath,
    bool verifyStagingToo,
    std::string& errCodeOut,
    std::string& errMsgOut)
{
    for (const auto& e : plan.entries) {
        std::string allowReason;
        if (!isAllowedDestinationForProfile(e.destRelPath, profile, selfNroPath, allowReason)) {
            errCodeOut = "PLAN_PATH_OUT_OF_PROFILE";
            errMsgOut = "Plano rejeitado: caminho fora da lista permitida do perfil (" + allowReason + ").";
            return false;
        }
        if (e.existedBefore) {
            if (e.backupRelPath.empty() || !crypto::isValidSha256Hex(e.oldSha256)) {
                errCodeOut = "BACKUP_METADATA_INVALID";
                errMsgOut = "Backup ausente ou sem SHA-256 válido no plano para: " + e.destRelPath;
                return false;
            }
            std::string bakFull = joinPath(joinPath(txDir, "backup"), e.backupRelPath);
            std::string obs;
            if (!crypto::sha256FileHex(bakFull, obs) || obs != e.oldSha256) {
                errCodeOut = "BACKUP_CORRUPT";
                errMsgOut = "Backup corrompido ou divergente em tx/backup para: " + e.destRelPath;
                return false;
            }
        }
        if (verifyStagingToo && (e.action == PlanAction::Create || e.action == PlanAction::Replace)) {
            if (e.stage == "test_ini") continue;  // Conteudo canonico verificado por expectedTestIniSha256
            if (e.stagingRelPath.empty() || !crypto::isValidSha256Hex(e.newSha256)) {
                errCodeOut = "STAGING_METADATA_INVALID";
                errMsgOut = "Staging ausente ou sem SHA-256 no plano para: " + e.destRelPath;
                return false;
            }
            std::string stgFull = joinPath(joinPath(txDir, "staging"), e.stagingRelPath);
            std::string obs;
            if (!crypto::sha256FileHex(stgFull, obs) || obs != e.newSha256) {
                errCodeOut = "STAGING_CORRUPT";
                errMsgOut = "Arquivo em staging corrompido ou alterado para: " + e.destRelPath;
                return false;
            }
        }
    }
    return true;
}

bool shouldMatchFaultPath(const FaultInjector& faults, const std::string& relPath)
{
    if (faults.failOnPathContains.empty()) return true;
    return toLowerAscii(relPath).find(toLowerAscii(faults.failOnPathContains)) != std::string::npos;
}

std::string emummcTypeToString(EmummcType t)
{
    switch (t) {
        case EmummcType::FileBased:    return "file_based";
        case EmummcType::PartitionRaw: return "partition_raw";
        case EmummcType::None:         return "none";
        default:                       return "unknown";
    }
}

bool isBootCriticalRelPath(const std::string& lo)
{
    return (lo == "atmosphere/package3" ||
            lo == "atmosphere/stratosphere.romfs" ||
            lo == "bootloader/payloads/fusee.bin");
}

}  // namespace

std::string generateTxId(PackKind kind, const std::string& tag)
{
    std::time_t now = std::time(nullptr);
    static uint32_t seqCounter = 0;
    seqCounter++;
    std::string cleanTag;
    for (char c : tag) {
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_') {
            cleanTag.push_back(c);
        }
        else {
            cleanTag.push_back('_');
        }
    }
    return "tx_" + std::to_string(static_cast<unsigned long long>(now)) + "_" +
           std::to_string(seqCounter) + "_" + toLowerAscii(packKindToString(kind)) + "_" + cleanTag;
}

std::string getTxRootDir(const std::string& rootPath)
{
    return joinPath(rootPath, "config/fns-updater/tx");
}

std::string getTxDir(const std::string& rootPath, const std::string& txId)
{
    return joinPath(getTxRootDir(rootPath), txId);
}

std::string getActiveTxFilePath(const std::string& rootPath)
{
    return joinPath(getTxRootDir(rootPath), "active_tx.txt");
}

std::string getStructuredLogPath(const std::string& rootPath)
{
    return joinPath(rootPath, "config/fns-updater/last_update.log");
}

bool loadLatestValidJournal(const std::string& txDir, JournalState& out, std::string& errOut)
{
    JournalState a, b;
    std::string errA, errB;
    bool okA = parseAndVerifyJournalFile(joinPath(txDir, "journal_a.json"), a, errA);
    bool okB = parseAndVerifyJournalFile(joinPath(txDir, "journal_b.json"), b, errB);

    if (okA && okB) {
        out = (a.seq >= b.seq) ? a : b;
        return true;
    }
    if (okA) {
        out = a;
        return true;
    }
    if (okB) {
        out = b;
        return true;
    }
    errOut = "Nenhuma geração válida do journal encontrada (A: " + errA + " | B: " + errB + ").";
    return false;
}

bool writeNextJournalGeneration(
    const std::string& txDir,
    JournalState& state,
    std::string& errOut,
    const FaultInjector& faults)
{
    state.seq += 1;
    std::string serialized = serializeJournalFull(state);
    std::string targetFile = ((state.seq % 2ULL) == 0ULL)
        ? joinPath(txDir, "journal_a.json")
        : joinPath(txDir, "journal_b.json");

    bool simPartial = faults.simulatePartialWrite && shouldMatchFaultPath(faults, "journal");
    bool simSync = faults.simulateSyncFailure && shouldMatchFaultPath(faults, "journal");
    bool simRename = faults.simulateRenameFailure && shouldMatchFaultPath(faults, "journal");

    std::string obs;
    return safezip::writeBytesVerifiedAtomic(
        targetFile,
        reinterpret_cast<const uint8_t*>(serialized.data()),
        serialized.size(),
        obs,
        errOut,
        simPartial,
        simSync,
        simRename);
}

bool loadVerifiedPlan(
    const std::string& txDir,
    const std::string& expectedPlanSha256,
    MigrationPlan& planOut,
    std::string& errOut)
{
    std::string tsvPath = joinPath(txDir, "plan.tsv");
    std::string raw = readTextFile(tsvPath);
    if (raw.empty()) {
        errOut = "Plano plan.tsv ausente ou vazio em: " + tsvPath;
        return false;
    }
    std::string actualSha = crypto::sha256StringHex(raw);
    if (!expectedPlanSha256.empty() && actualSha != crypto::toLowerHex(expectedPlanSha256)) {
        errOut = "SHA-256 de plan.tsv (" + actualSha.substr(0, 16) +
                 "...) diverge do registrado no journal (" + expectedPlanSha256.substr(0, 16) + "...).";
        return false;
    }
    return parsePlanTsv(raw, planOut, errOut);
}

ActiveTxSummary inspectActiveTransaction(const std::string& rootPath, const std::string& selfNroPath)
{
    ActiveTxSummary sum;

    std::string legacyDir = joinPath(rootPath, "_fns_backup_cfw");
    if (isDirPath(legacyDir)) {
        sum.hasLegacyBackup = true;
        sum.legacyBackupBytes = safezip::calculateDirSizeBytes(legacyDir);
    }

    std::string txId = trimWs(readTextFile(getActiveTxFilePath(rootPath)));
    std::string txRoot = getTxRootDir(rootPath);

    // Se active_tx.txt estiver vazio, procura a transacao mais recente em tx/ para exibir estado terminal/backup
    if (txId.empty() && isDirPath(txRoot)) {
        DIR* d = opendir(txRoot.c_str());
        if (d) {
            std::vector<std::string> dirs;
            struct dirent* ent = nullptr;
            while ((ent = readdir(d)) != nullptr) {
                if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) continue;
                std::string name(ent->d_name);
                if (name.rfind("tx_", 0) == 0 && isDirPath(joinPath(txRoot, name))) {
                    dirs.push_back(name);
                }
            }
            closedir(d);
            std::sort(dirs.begin(), dirs.end());
            if (!dirs.empty()) txId = dirs.back();
        }
    }

    if (txId.empty()) return sum;

    std::string txDir = getTxDir(rootPath, txId);
    if (!isDirPath(txDir)) return sum;

    sum.hasTx = true;
    sum.txId = txId;
    sum.txDir = txDir;
    sum.txBackupBytes = safezip::calculateDirSizeBytes(joinPath(txDir, "backup"));

    std::string jErr;
    if (loadLatestValidJournal(txDir, sum.journal, jErr)) {
        sum.journalValid = true;
        sum.phase = sum.journal.phase;
        sum.lastErrorCode = sum.journal.lastErrorCode;
        sum.lastErrorMessage = sum.journal.lastErrorMessage;

        // Se o journal indica Applying ou Restoring interrompido (queda de energia!), classificar como RestorePending
        if (sum.phase == MigrationPhase::Applying || sum.phase == MigrationPhase::Restoring) {
            sum.phase = MigrationPhase::RestorePending;
            sum.lastErrorCode = "INTERRUPTED_TRANSACTION";
            sum.lastErrorMessage = "Operação interrompida antes de concluir; restauração pendente pelo recuperador.";
        }

        std::string pErr;
        if (loadVerifiedPlan(txDir, sum.journal.planSha256, sum.plan, pErr)) {
            sum.planValid = true;
            sum.targetDisplayName = sum.plan.descriptor.displayName;
            sum.profileId = sum.plan.descriptor.bootProfileId;

            const BootProfile* prof = findVerifiedProfileById(sum.profileId);
            if (prof) {
                std::string bCode, bMsg;
                sum.backupValid = validatePlanPathsAndBackups(txDir, sum.plan, *prof, selfNroPath, false, bCode, bMsg);
            }
        }
        else {
            sum.lastErrorMessage = pErr;
        }
    }
    else {
        sum.phase = MigrationPhase::RestorePending;
        sum.lastErrorCode = "JOURNAL_INVALID";
        sum.lastErrorMessage = jErr;
    }

    return sum;
}

MigrationResult prepareMigration(
    const std::string& rootPath,
    const PackOperationDescriptor& descriptorIn,
    const PreflightInfo& preflight,
    const std::string& selfNroPath,
    const ProgressCallbacks& cb,
    uint64_t freeSpaceBytes,
    const std::string& caBundlePath,
    const std::string& localVerifiedZipPath,
    bool allowLocalhostForTests,
    const FaultInjector& faults)
{
    MigrationResult res;
    res.logPath = getStructuredLogPath(rootPath);

    // 1. Garante apenas UMA operacao pendente por vez
    ActiveTxSummary active = inspectActiveTransaction(rootPath, selfNroPath);
    if (active.hasTx &&
        (active.phase == MigrationPhase::Preparing ||
         active.phase == MigrationPhase::PreparedForApply ||
         active.phase == MigrationPhase::Applying ||
         active.phase == MigrationPhase::ReadyToTest ||
         active.phase == MigrationPhase::Restoring ||
         active.phase == MigrationPhase::RestorePending)) {
        res.errorCode = "PENDING_TX_EXISTS";
        res.resultingPhase = active.phase;
        res.summary = "Já existe uma migração pendente (" + active.txId + ").";
        res.detail = "Estado atual: " + phaseToDisplayPtBr(active.phase) + ". Conclua, confirme, cancele ou restaure antes de iniciar outra.";
        res.recommendedAction = "Finalize ou restaure a transação pendente em Ferramentas ou no recuperador pelo Hekate.";
        writeStructuredDiagnosticLog(rootPath, active.planValid ? &active.plan : nullptr, &preflight, res);
        return res;
    }

    // 2. Valida descritor imutavel e perfil verificado
    if (!descriptorIn.supported || descriptorIn.bootProfileId.empty()) {
        res.errorCode = "UNSUPPORTED_PROFILE";
        res.resultingPhase = MigrationPhase::Blocked;
        res.summary = "Pacote bloqueado na seleção.";
        res.detail = descriptorIn.blockReason.empty() ? "Perfil ou versão não suportado." : descriptorIn.blockReason;
        res.recommendedAction = "Selecione uma release estável com perfil verificado (FNS-Pack 1.0.0-AMS-1.12.3, CNX 23.5.0-3 ou Kefir 943).";
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    const BootProfile* profile = findVerifiedProfileById(descriptorIn.bootProfileId);
    if (!profile) {
        res.errorCode = "UNKNOWN_PROFILE";
        res.resultingPhase = MigrationPhase::Blocked;
        res.summary = "Perfil de boot desconhecido: " + descriptorIn.bootProfileId;
        res.recommendedAction = "Atualize o FNS-Updater ou escolha um perfil suportado.";
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    if (descriptorIn.expectedBytes == 0 || !crypto::isValidSha256Hex(descriptorIn.expectedSha256)) {
        res.errorCode = "DIGEST_MISSING";
        res.resultingPhase = MigrationPhase::Blocked;
        res.summary = "Descritor sem tamanho ou SHA-256 autenticado.";
        res.recommendedAction = "A API autenticada deve fornecer digest sha256 válido.";
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    // 3. Avalia preflight (emuMMC existente, HOS compativel, Hekate para HOS > 23.5.0, bateria)
    PreflightCheckResult pre = evaluatePreflight(preflight, *profile, faults.allowApplyOverrideForTests);
    if (!pre.canPrepare) {
        res.errorCode = pre.errorCode;
        res.resultingPhase = MigrationPhase::Blocked;
        res.summary = "Pré-verificação bloqueou a migração.";
        res.detail = pre.reason;
        res.recommendedAction = pre.recommendedAction;
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    // 4. Cria diretorio exclusivo desta transacao sob /config/fns-updater/tx/<tx_id>/
    PackOperationDescriptor desc = descriptorIn;
    if (desc.txId.empty()) {
        desc.txId = generateTxId(desc.kind, desc.tag);
    }
    res.txId = desc.txId;

    std::string txDir = getTxDir(rootPath, desc.txId);
    std::string partPath = joinPath(txDir, "download.part");
    std::string zipPath = joinPath(txDir, "package.zip");
    std::string stagingDir = joinPath(txDir, "staging");
    std::string backupDir = joinPath(txDir, "backup");

    auto cleanupOnPrepareAbort = [&]() {
        safezip::removeDirIterative(txDir);
        clearActiveTxId(rootPath);
    };

    if (!safezip::makeDirs(txDir) || !safezip::makeDirs(stagingDir) || !safezip::makeDirs(backupDir)) {
        res.errorCode = "IO_MKDIR_FAILED";
        res.summary = "Falha ao criar diretório da transação: " + txDir;
        res.recommendedAction = "Verifique espaço livre e integridade do cartão microSD.";
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    std::string actErr;
    if (!setActiveTxId(rootPath, desc.txId, actErr)) {
        cleanupOnPrepareAbort();
        res.errorCode = "IO_WRITE_ERROR";
        res.summary = "Falha ao registrar transação ativa: " + actErr;
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    // 5. Download autenticado (TLS estrito + CA + .part + tamanho exato + SHA-256) OU copia verificada de fixture local
    if (cb.onProgress) cb.onProgress(5, 100, "1/5 Baixando e autenticando pacote (TLS + SHA-256)…");

    if (faults.simulateNoSpace) {
        cleanupOnPrepareAbort();
        res.errorCode = "SD_NO_SPACE";
        res.httpStatus = 507;
        res.summary = "Espaço insuficiente no cartão microSD (ZIP + staging + backup + temporários).";
        res.detail = "Simulação de SD cheio antes do download/extração. Pacote ativo intacto.";
        res.recommendedAction = "Libere espaço no cartão microSD antes de tentar novamente.";
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    if (localVerifiedZipPath.empty()) {
        download::StrictHttpResult dlRes = download::strictDownloadVerifiedAsset(
            desc.downloadUrl,
            partPath,
            zipPath,
            desc.expectedBytes,
            desc.expectedSha256,
            caBundlePath,
            allowLocalhostForTests,
            freeSpaceBytes);

        res.httpStatus = dlRes.httpCode;
        res.curlCode = dlRes.curlCode;
        res.expectedHash = desc.expectedSha256;
        res.observedHash = dlRes.observedSha256;

        if (!dlRes.ok) {
            cleanupOnPrepareAbort();
            res.cancelled = dlRes.cancelled;
            res.errorCode = dlRes.errorCode;
            res.failedOperation = "download_asset";
            res.summary = dlRes.cancelled ? "Download cancelado; sistema intacto." : "Falha no download autenticado do pacote.";
            res.detail = dlRes.errorMessage;
            res.recommendedAction = "Nenhuma alteração foi feita no cartão ativo. Verifique Wi-Fi, data/hora do Switch e bundle CA.";
            writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
            return res;
        }
    }
    else {
        // Caminho deterministico para testes locais: verifica tamanho e SHA-256 do ZIP antes de aceitar!
        std::remove(partPath.c_str());
        uint64_t obsSize = 0;
        std::string obsSha;
        if (!crypto::sha256FileHex(localVerifiedZipPath, obsSha, &obsSize)) {
            cleanupOnPrepareAbort();
            res.errorCode = "ZIP_OPEN_FAILED";
            res.summary = "Não foi possível ler o ZIP local para verificação.";
            writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
            return res;
        }
        res.expectedHash = desc.expectedSha256;
        res.observedHash = obsSha;
        if (obsSize != desc.expectedBytes) {
            cleanupOnPrepareAbort();
            res.errorCode = "SIZE_MISMATCH";
            res.summary = "Tamanho do ZIP diverge do esperado pela API.";
            res.detail = "Esperado=" + std::to_string(desc.expectedBytes) + " Observado=" + std::to_string(obsSize);
            writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
            return res;
        }
        if (obsSha != crypto::toLowerHex(desc.expectedSha256)) {
            cleanupOnPrepareAbort();
            res.errorCode = "DIGEST_MISMATCH";
            res.summary = "SHA-256 do ZIP diverge do digest autenticado.";
            res.detail = "Esperado=" + desc.expectedSha256 + " Observado=" + obsSha;
            writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
            return res;
        }
        std::string copyObs, copyErr;
        if (!safezip::copyFileVerifiedSha256(localVerifiedZipPath, zipPath, desc.expectedSha256, copyObs, copyErr)) {
            cleanupOnPrepareAbort();
            res.errorCode = "IO_WRITE_ERROR";
            res.summary = "Falha ao copiar ZIP verificado para a transação.";
            res.detail = copyErr;
            writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
            return res;
        }
    }

    if (cb.shouldCancel && cb.shouldCancel()) {
        cleanupOnPrepareAbort();
        res.cancelled = true;
        res.errorCode = "USER_CANCELLED";
        res.summary = "Preparação cancelada antes de tocar no cartão ativo.";
        return res;
    }

    // 6. Inspecao estrita do ZIP (caminhos normalizados, sem symlinks, sem duplicatas/colisoes, sem caminhos protegidos)
    if (cb.onProgress) cb.onProgress(20, 100, "2/5 Inspecionando ZIP com política estrita…");
    safezip::ZipInspectOptions zopts;
    zopts.strictMode = true;
    zopts.pathPolicy = [&](const std::string& normPath, bool isDir, std::string& reasonOut) -> bool {
        return isAllowedZipEntryForStaging(normPath, isDir, *profile, selfNroPath, reasonOut);
    };

    safezip::ZipSummary summary = safezip::inspectZip(zipPath, zopts);
    if (!summary.valid) {
        cleanupOnPrepareAbort();
        res.errorCode = summary.errorCode.empty() ? "ZIP_INVALID" : summary.errorCode;
        res.httpStatus = 415;
        res.failedOperation = "inspect_zip";
        res.summary = "ZIP rejeitado na auditoria de segurança.";
        res.detail = summary.error;
        res.recommendedAction = "Nenhuma alteração foi feita no cartão ativo.";
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    // Verifica espaco para staging + backup estimado + margem de seguranca (128 MB)
    uint64_t estimatedBackup = safezip::calculateDirSizeBytes(joinPath(rootPath, "atmosphere")) +
                               safezip::calculateDirSizeBytes(joinPath(rootPath, "switch/.overlays")) +
                               (16ULL * 1024ULL * 1024ULL);
    uint64_t neededBytes = summary.totalUncompressedBytes + estimatedBackup + (96ULL * 1024ULL * 1024ULL);
    if (freeSpaceBytes > 0 && freeSpaceBytes < neededBytes) {
        cleanupOnPrepareAbort();
        res.errorCode = "SD_NO_SPACE";
        res.httpStatus = 507;
        res.failedOperation = "space_check";
        res.summary = "Espaço livre insuficiente no microSD para staging + backup + temporários.";
        res.detail = "Necessário aproximado: " + std::to_string(neededBytes / 1048576ULL) +
                     " MB | Disponível: " + std::to_string(freeSpaceBytes / 1048576ULL) + " MB.";
        res.recommendedAction = "Libere espaço no cartão microSD antes de preparar a migração.";
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    // 7. Extrai para staging isolado verificando CRC32 de cada arquivo
    if (cb.onProgress) cb.onProgress(35, 100, "3/5 Extraindo para staging (CRC32)…");
    safezip::ExtractCallbacks ecb;
    ecb.shouldCancel = cb.shouldCancel;
    ecb.onYield = cb.onYield;
    ecb.onProgress = [&](int cur, int tot, const std::string&) {
        if (cb.onProgress && tot > 0) {
            int pct = 35 + static_cast<int>((static_cast<double>(cur) / static_cast<double>(tot)) * 30.0);
            cb.onProgress(pct, 100, "3/5 Extraindo para staging (CRC32)…");
        }
    };

    safezip::ExtractResult extRes = safezip::extractZipVerified(zipPath, stagingDir, ecb, nullptr, zopts);
    if (!extRes.success) {
        cleanupOnPrepareAbort();
        res.cancelled = extRes.cancelled;
        res.errorCode = extRes.errorCode.empty() ? "ZIP_EXTRACT_FAILED" : extRes.errorCode;
        res.httpStatus = extRes.httpLikeError;
        res.failedOperation = "extract_staging";
        res.summary = extRes.cancelled ? "Extração cancelada; cartão ativo intacto." : "Falha ao extrair ZIP para staging.";
        res.detail = extRes.errorMessage;
        res.recommendedAction = "Nenhuma alteração foi feita no cartão ativo. Tente novamente.";
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    // 8. Valida PK31/FSS0 + par fusee.bin/package3 no staging ANTES de planejar ou tocar em nada!
    if (cb.onProgress) cb.onProgress(68, 100, "4/5 Validando PK31/FSS0 e par fusee/package3…");
    std::string stagedPkg3 = joinPath(stagingDir, "atmosphere/package3");
    std::string stagedFusee = joinPath(stagingDir, "bootloader/payloads/fusee.bin");
    std::string stagedRomfs = joinPath(stagingDir, "atmosphere/stratosphere.romfs");

    pkg3::BootPairVerification pair = pkg3::verifyFuseePackage3Pair(
        stagedPkg3,
        stagedFusee,
        profile->requireIdenticalEmbeddedFusee,
        false);

    if (!pair.ok) {
        cleanupOnPrepareAbort();
        res.errorCode = pair.errorCode;
        res.failedOperation = "verify_boot_pair_staging";
        res.summary = "Falha na auditoria PK31 / par fusee.bin + package3 no pacote extraído.";
        res.detail = pair.errorMessage;
        res.recommendedAction = pair.recommendedAction;
        res.expectedHash = pair.package3.embeddedFuseeSha256;
        res.observedHash = pair.fuseeSha256;
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    // Confere compatibilidade do HOS com o supported_hos_version real embutido no FSS0 do package3!
    uint32_t pk3HosMaj = (pair.package3.supportedHosRaw >> 24) & 0xFFu;
    uint32_t pk3HosMin = (pair.package3.supportedHosRaw >> 16) & 0xFFu;
    uint32_t pk3HosMic = (pair.package3.supportedHosRaw >> 8) & 0xFFu;
    if (preflight.hosKnown &&
        pkg3::compareVersions(preflight.hosMajor, preflight.hosMinor, preflight.hosMicro,
                              pk3HosMaj, pk3HosMin, pk3HosMic) > 0) {
        cleanupOnPrepareAbort();
        res.errorCode = "HOS_INCOMPATIBLE";
        res.failedOperation = "verify_pk31_hos";
        res.summary = "package3 do pacote não suporta o HOS instalado.";
        res.detail = "HOS instalado=" + preflight.hosVersionStr + " | Máximo no FSS0=" + pair.package3.supportedHosStr;
        res.recommendedAction = "Use um pacote atualizado compatível com seu HOS para evitar 'Unknown pkg1 version'.";
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    // Bloqueia explicitamente mistura da variante 8GB do Kefir com a padrao!
    if (profile->forbid8gbVariantMix) {
        std::string staged8gbPkg3 = joinPath(stagingDir, "config/8gb/atmosphere/package3");
        std::string staged8gbFusee = joinPath(stagingDir, "config/8gb/bootloader/payloads/fusee.bin");
        std::string h8Pkg3, h8Fusee;
        if (isRegularFile(staged8gbPkg3) && crypto::sha256FileHex(staged8gbPkg3, h8Pkg3) &&
            h8Pkg3 == pair.package3.fileSha256) {
            cleanupOnPrepareAbort();
            res.errorCode = "VARIANT_8GB_MIX";
            res.failedOperation = "verify_8gb_separation";
            res.summary = "Detectada mistura da variante 8 GB do Kefir com o perfil padrão.";
            res.recommendedAction = "Nunca misture package3/fusee da variante 8 GB com a variante padrão.";
            writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
            return res;
        }
        if (isRegularFile(staged8gbFusee) && crypto::sha256FileHex(staged8gbFusee, h8Fusee) &&
            h8Fusee == pair.fuseeSha256) {
            cleanupOnPrepareAbort();
            res.errorCode = "VARIANT_8GB_MIX";
            res.failedOperation = "verify_8gb_separation";
            res.summary = "Detectado fusee.bin da variante 8 GB no destino padrão.";
            res.recommendedAction = "Nunca misture fusee.bin da variante 8 GB com a variante padrão.";
            writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
            return res;
        }
    }

    std::string romfsSha;
    if (!isRegularFile(stagedRomfs) || !crypto::sha256FileHex(stagedRomfs, romfsSha)) {
        cleanupOnPrepareAbort();
        res.errorCode = "STRATOSPHERE_MISSING";
        res.failedOperation = "verify_stratosphere";
        res.summary = "atmosphere/stratosphere.romfs ausente ou ilegível no pacote.";
        res.recommendedAction = "Rebaixe o pacote autenticado.";
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    // 9. Constroi o MigrationPlan completo e cria backup verificado por SHA-256 de TUDO que sera alterado/quarentenado
    if (cb.onProgress) cb.onProgress(75, 100, "5/5 Gerando plano e backup verificado (SHA-256)…");

    MigrationPlan plan;
    plan.schemaVersion = 1;
    plan.txId = desc.txId;
    plan.descriptor = desc;
    plan.detectedHosVersion = preflight.hosVersionStr;
    plan.detectedSourcePack = preflight.detectedPack;
    plan.emummcIniSha256 = preflight.emummc.iniSha256;
    plan.emummcTypeStr = emummcTypeToString(preflight.emummc.type);
    plan.emummcNintendoPath = preflight.emummc.nintendoPath;
    plan.testBootIniRelPath = profile->testIniRelPath;
    plan.testBootSectionName = profile->testSectionName;
    plan.expectedPackage3Sha256 = pair.package3.fileSha256;
    plan.expectedFuseeSha256 = pair.fuseeSha256;
    plan.expectedEmbeddedFuseeSha256 = pair.package3.embeddedFuseeSha256;
    plan.expectedStratosphereSha256 = romfsSha;
    plan.embeddedFuseeVerified = pair.embeddedFuseeMatchesExternal;

    std::string testIniContent = buildTestBootIniContent(*profile);
    plan.expectedTestIniSha256 = crypto::sha256StringHex(testIniContent);

    // Mapeia todos os arquivos permitidos do staging
    std::vector<std::string> stagedFiles;
    collectRelFilesIterative(stagingDir, stagedFiles);

    std::unordered_map<std::string, std::string> targetLowerToStagedRel;
    std::vector<PlanEntry> quarantineEntries;
    std::vector<PlanEntry> normalEntries;
    std::vector<PlanEntry> bootCriticalEntries;

    bool isMarikoFamily = (preflight.productModel == ProductModelKind::MarikoV2 ||
                           preflight.productModel == ProductModelKind::Lite ||
                           preflight.productModel == ProductModelKind::OLED);

    for (const auto& rel : stagedFiles) {
        std::string lo = toLowerAscii(rel);
        std::string allowReason;
        if (!isAllowedDestinationForProfile(rel, *profile, selfNroPath, allowReason)) {
            continue;  // Explicitamente fora do escopo (ex: payload.bin, update.bin, hekate_ipl.ini, config/8gb/, install.bat)
        }
        // Politica explicita para warmboot_mariko/: pula em Erista; em Mariko apenas adiciona se nao existir
        if (lo.rfind("warmboot_mariko/", 0) == 0) {
            if (!isMarikoFamily) continue;
            if (isRegularFile(joinPath(rootPath, rel))) continue;
        }
        // Politica explicita para atmosphere/hosts/: preserva regras personalizadas do usuario ja existentes
        // se o usuario ja tiver emummc.txt / default.txt customizado — mas arquivos novos do pacote entram no plano
        if (lo.rfind("atmosphere/hosts/", 0) == 0 && isRegularFile(joinPath(rootPath, rel))) {
            continue;
        }
        // test_ini e sempre gerado de forma controlada e gravado por ultimo
        if (lo == toLowerAscii(profile->testIniRelPath)) {
            continue;
        }
        targetLowerToStagedRel[lo] = rel;
    }

    // Coleta arquivos existentes para quarentena segura (preservando boot2.flag no backup!)
    // Jamais executa disableOldSysmoduleFlags antes do backup!
    if (desc.cleanMigration) {
        const std::vector<std::string> quarantineDirs = {
            "atmosphere/contents",
            "atmosphere/kips",
            "atmosphere/kip_patches",
            "atmosphere/exefs_patches",
            "switch/.overlays"
        };
        for (const auto& qdir : quarantineDirs) {
            std::string fullQ = joinPath(rootPath, qdir);
            std::vector<std::string> liveRel;
            collectRelFilesIterative(fullQ, liveRel);
            for (const auto& sub : liveRel) {
                std::string fullRel = qdir + "/" + sub;
                std::string lo = toLowerAscii(fullRel);
                std::string allowReason;
                if (!isAllowedDestinationForProfile(fullRel, *profile, selfNroPath, allowReason)) {
                    continue;  // Protege nextendo_*, arquivos fora do perfil, etc.
                }
                if (targetLowerToStagedRel.find(lo) != targetLowerToStagedRel.end()) {
                    continue;  // Sera substituido com backup em normal/boot_critical
                }
                std::string liveFull = joinPath(rootPath, fullRel);
                PlanEntry e;
                e.destRelPath = fullRel;
                e.backupRelPath = fullRel;
                e.action = PlanAction::Quarantine;
                e.existedBefore = true;
                e.stage = "quarantine";
                e.oldSize = getFileSizeOrZero(liveFull);
                if (!crypto::sha256FileHex(liveFull, e.oldSha256)) {
                    cleanupOnPrepareAbort();
                    res.errorCode = "BACKUP_READ_FAILED";
                    res.failedOperation = "hash_quarantine_source";
                    res.summary = "Falha ao calcular SHA-256 de arquivo existente para quarentena: " + fullRel;
                    writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
                    return res;
                }
                quarantineEntries.push_back(std::move(e));
            }
        }
    }

    // Constroi entradas para arquivos novos/substituidos do staging
    for (const auto& kv : targetLowerToStagedRel) {
        const std::string& lo = kv.first;
        const std::string& stagedRel = kv.second;
        std::string stagedFull = joinPath(stagingDir, stagedRel);
        std::string liveFull = joinPath(rootPath, stagedRel);

        PlanEntry e;
        e.destRelPath = stagedRel;
        e.stagingRelPath = stagedRel;
        e.existedBefore = isRegularFile(liveFull);
        e.action = e.existedBefore ? PlanAction::Replace : PlanAction::Create;
        e.newSize = getFileSizeOrZero(stagedFull);
        if (!crypto::sha256FileHex(stagedFull, e.newSha256)) {
            cleanupOnPrepareAbort();
            res.errorCode = "STAGING_HASH_FAILED";
            res.summary = "Falha ao calcular SHA-256 em staging: " + stagedRel;
            writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
            return res;
        }
        if (e.existedBefore) {
            e.backupRelPath = stagedRel;
            e.oldSize = getFileSizeOrZero(liveFull);
            if (!crypto::sha256FileHex(liveFull, e.oldSha256)) {
                cleanupOnPrepareAbort();
                res.errorCode = "BACKUP_READ_FAILED";
                res.summary = "Falha ao calcular SHA-256 de arquivo existente: " + stagedRel;
                writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
                return res;
            }
        }

        if (isBootCriticalRelPath(lo)) {
            e.stage = "boot_critical";
            e.isBootCritical = true;
            bootCriticalEntries.push_back(std::move(e));
        }
        else {
            e.stage = "normal";
            normalEntries.push_back(std::move(e));
        }
    }

    // Ordena boot_critical deterministica: stratosphere.romfs -> package3 -> fusee.bin
    auto bootOrderRank = [](const std::string& rel) -> int {
        std::string lo = toLowerAscii(rel);
        if (lo == "atmosphere/stratosphere.romfs") return 1;
        if (lo == "atmosphere/package3") return 2;
        if (lo == "bootloader/payloads/fusee.bin") return 3;
        return 4;
    };
    std::sort(bootCriticalEntries.begin(), bootCriticalEntries.end(),
              [&](const PlanEntry& a, const PlanEntry& b) {
                  return bootOrderRank(a.destRelPath) < bootOrderRank(b.destRelPath);
              });

    // Entrada final obrigatoria (sempre aplicada POR ULTIMO): bootloader/ini/fns_test_emummc.ini
    PlanEntry testIniEntry;
    testIniEntry.destRelPath = profile->testIniRelPath;
    testIniEntry.stage = "test_ini";
    testIniEntry.isBootCritical = true;
    testIniEntry.newSha256 = plan.expectedTestIniSha256;
    testIniEntry.newSize = testIniContent.size();
    std::string liveTestIni = joinPath(rootPath, profile->testIniRelPath);
    testIniEntry.existedBefore = isRegularFile(liveTestIni);
    testIniEntry.action = testIniEntry.existedBefore ? PlanAction::Replace : PlanAction::Create;
    if (testIniEntry.existedBefore) {
        testIniEntry.backupRelPath = profile->testIniRelPath;
        testIniEntry.oldSize = getFileSizeOrZero(liveTestIni);
        crypto::sha256FileHex(liveTestIni, testIniEntry.oldSha256);
    }

    // Monta ordem canonica final no plano
    plan.entries.reserve(quarantineEntries.size() + normalEntries.size() + bootCriticalEntries.size() + 1);
    for (auto& e : quarantineEntries) plan.entries.push_back(std::move(e));
    for (auto& e : normalEntries) plan.entries.push_back(std::move(e));
    for (auto& e : bootCriticalEntries) plan.entries.push_back(std::move(e));
    plan.entries.push_back(std::move(testIniEntry));

    // Cria backup verificado por SHA-256 de TODOS os destinos que ja existiam (inclusive boot2.flag, INI, package3, fusee)
    int backupTotal = 0;
    for (const auto& e : plan.entries) if (e.existedBefore) backupTotal++;
    int backupDone = 0;

    for (const auto& e : plan.entries) {
        if (!e.existedBefore) continue;
        if (cb.shouldCancel && cb.shouldCancel()) {
            cleanupOnPrepareAbort();
            res.cancelled = true;
            res.errorCode = "USER_CANCELLED";
            res.summary = "Preparação cancelada durante backup; sistema ativo intacto.";
            return res;
        }
        if (faults.simulateBackupFailure && shouldMatchFaultPath(faults, e.destRelPath)) {
            cleanupOnPrepareAbort();
            res.errorCode = "BACKUP_FAILED";
            res.failedOperation = "backup:" + e.destRelPath;
            res.summary = "Falha simulada/real ao criar backup verificado.";
            res.detail = "Falha ao copiar " + e.destRelPath + " para backup; cartão ativo permaneceu intacto.";
            res.recommendedAction = "Verifique espaço livre e saúde do cartão microSD.";
            writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
            return res;
        }

        std::string srcLive = joinPath(rootPath, e.destRelPath);
        std::string dstBak = joinPath(backupDir, e.backupRelPath);
        std::string obsSha, copyErr;
        if (!safezip::copyFileVerifiedSha256(srcLive, dstBak, e.oldSha256, obsSha, copyErr)) {
            cleanupOnPrepareAbort();
            res.errorCode = "BACKUP_FAILED";
            res.failedOperation = "backup:" + e.destRelPath;
            res.expectedHash = e.oldSha256;
            res.observedHash = obsSha;
            res.summary = "Falha ao verificar cópia de backup antes de tocar no cartão.";
            res.detail = copyErr;
            res.recommendedAction = "Nenhuma alteração foi feita no cartão ativo. Verifique o cartão microSD.";
            writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
            return res;
        }

        backupDone++;
        if (cb.onProgress && backupTotal > 0 && (backupDone % 8 == 0 || backupDone == backupTotal)) {
            int pct = 75 + static_cast<int>((static_cast<double>(backupDone) / static_cast<double>(backupTotal)) * 20.0);
            cb.onProgress(pct, 100, "5/5 Salvando backup verificado (SHA-256)…");
        }
        if ((backupDone & 7) == 0 && cb.onYield) cb.onYield();
    }

    // Salva test_boot.ini canonico dentro da transacao (usado tanto no NRO quanto pelo recuperador Hekate!)
    {
        std::string obs, err;
        std::string stagedTestIni = joinPath(txDir, "test_boot.ini");
        if (!safezip::writeBytesVerifiedAtomic(
                stagedTestIni,
                reinterpret_cast<const uint8_t*>(testIniContent.data()),
                testIniContent.size(),
                obs,
                err)) {
            cleanupOnPrepareAbort();
            res.errorCode = "IO_WRITE_ERROR";
            res.summary = "Falha ao gravar test_boot.ini na pasta da transação.";
            res.detail = err;
            writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
            return res;
        }
    }

    // Grava plan.tsv (canonico assinado por SHA-256) e plan.json (legivel)
    std::string planTsv = serializePlanTsv(plan);
    plan.planSha256 = crypto::sha256StringHex(planTsv);
    std::string planJson = serializePlanJson(plan);

    std::string obsSha, wErr;
    if (!safezip::writeBytesVerifiedAtomic(
            joinPath(txDir, "plan.tsv"),
            reinterpret_cast<const uint8_t*>(planTsv.data()),
            planTsv.size(),
            obsSha,
            wErr) ||
        !safezip::writeBytesVerifiedAtomic(
            joinPath(txDir, "plan.json"),
            reinterpret_cast<const uint8_t*>(planJson.data()),
            planJson.size(),
            obsSha,
            wErr)) {
        cleanupOnPrepareAbort();
        res.errorCode = "PLAN_WRITE_FAILED";
        res.summary = "Falha ao gravar plano da transação.";
        res.detail = wErr;
        writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
        return res;
    }

    // Grava geracao inicial do journal dual (seq=1 -> journal_b.json, seq=2 -> journal_a.json para ambas geracoes validas!)
    JournalState journal;
    journal.txId = plan.txId;
    journal.seq = 0;
    journal.phase = MigrationPhase::PreparedForApply;
    journal.planSha256 = plan.planSha256;
    journal.currentEntryIndex = -1;
    journal.currentOp = "prepared";

    if (!writeNextJournalGeneration(txDir, journal, wErr, faults) ||
        !writeNextJournalGeneration(txDir, journal, wErr, faults)) {
        cleanupOnPrepareAbort();
        res.errorCode = "JOURNAL_WRITE_FAILED";
        res.summary = "Falha ao gravar journal inicial da transação.";
        res.detail = wErr;
        writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
        return res;
    }

    if (cb.onProgress) cb.onProgress(100, 100, "Preparação concluída e verificada!");

    res.ok = true;
    res.resultingPhase = MigrationPhase::PreparedForApply;
    res.summary = "Preparado para aplicar (" + desc.displayName + ").";
    if (!pre.canApply) {
        res.detail = pre.reason;
        res.recommendedAction = pre.recommendedAction;
    }
    else {
        res.detail = "ZIP autenticado, PK31/fusee validado e backup SHA-256 concluído. Cartão ativo ainda intacto.";
        res.recommendedAction = "Reinicie para o Hekate → Payloads → fns_recovery.bin para aplicar com segurança fora do Atmosphère.";
    }

    writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
    return res;
}

MigrationResult cancelPreparedTransaction(const std::string& rootPath, const std::string& txId)
{
    MigrationResult res;
    res.txId = txId;
    res.logPath = getStructuredLogPath(rootPath);

    std::string txDir = getTxDir(rootPath, txId);
    if (!isDirPath(txDir)) {
        clearActiveTxId(rootPath);
        res.ok = true;
        res.resultingPhase = MigrationPhase::None;
        res.summary = "Nenhuma transação ativa para cancelar.";
        return res;
    }

    JournalState j;
    std::string jErr;
    if (loadLatestValidJournal(txDir, j, jErr)) {
        if (j.phase != MigrationPhase::Preparing && j.phase != MigrationPhase::PreparedForApply) {
            res.errorCode = "CANNOT_CANCEL_ACTIVE_MUTATION";
            res.resultingPhase = j.phase;
            res.summary = "Não é possível descartar a transação porque o cartão ativo já foi modificado.";
            res.detail = "Estado atual: " + phaseToDisplayPtBr(j.phase);
            res.recommendedAction = "Use a Restauração Idempotente para voltar ao pacote anterior com segurança.";
            return res;
        }
    }

    safezip::removeDirIterative(txDir);
    clearActiveTxId(rootPath);
    res.ok = true;
    res.resultingPhase = MigrationPhase::None;
    res.summary = "Preparação cancelada e temporários removidos; cartão ativo intacto.";
    writeStructuredDiagnosticLog(rootPath, nullptr, nullptr, res);
    return res;
}

MigrationResult applyTransaction(
    const std::string& rootPath,
    const std::string& txId,
    const PreflightInfo& preflight,
    const std::string& selfNroPath,
    const ProgressCallbacks& cb,
    const FaultInjector& faults)
{
    MigrationResult res;
    res.txId = txId;
    res.logPath = getStructuredLogPath(rootPath);

    std::string txDir = getTxDir(rootPath, txId);
    JournalState journal;
    std::string err;
    if (!loadLatestValidJournal(txDir, journal, err)) {
        res.errorCode = "JOURNAL_INVALID";
        res.resultingPhase = MigrationPhase::RestorePending;
        res.summary = "Journal inválido ou corrompido; artefatos preservados para inspeção.";
        res.detail = err;
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    MigrationPlan plan;
    if (!loadVerifiedPlan(txDir, journal.planSha256, plan, err)) {
        res.errorCode = "PLAN_INVALID";
        res.resultingPhase = MigrationPhase::RestorePending;
        res.summary = "Plano inválido ou adulterado; aplicação abortada e artefatos preservados.";
        res.detail = err;
        writeStructuredDiagnosticLog(rootPath, nullptr, &preflight, res);
        return res;
    }

    const BootProfile* profile = findVerifiedProfileById(plan.descriptor.bootProfileId);
    if (!profile) {
        res.errorCode = "UNKNOWN_PROFILE";
        res.resultingPhase = MigrationPhase::Blocked;
        res.summary = "Perfil do plano desconhecido: " + plan.descriptor.bootProfileId;
        writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
        return res;
    }

    // Gate obrigatorio: aplicacao bloqueada se recuperador ou validacao em hardware real estiverem pendentes
    PreflightCheckResult pre = evaluatePreflight(preflight, *profile, faults.allowApplyOverrideForTests);
    if (!pre.canApply) {
        res.errorCode = pre.errorCode;
        res.resultingPhase = journal.phase;
        res.summary = "Aplicação bloqueada pelo gate de segurança.";
        res.detail = pre.reason;
        res.recommendedAction = pre.recommendedAction;
        writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
        return res;
    }

    if (journal.phase != MigrationPhase::PreparedForApply) {
        res.errorCode = "INVALID_TX_STATE_FOR_APPLY";
        res.resultingPhase = journal.phase;
        res.summary = "Estado atual (" + phaseToDisplayPtBr(journal.phase) + ") não permite iniciar aplicação.";
        res.recommendedAction = "Se a aplicação anterior foi interrompida, execute a restauração a partir do último registro válido.";
        writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
        return res;
    }

    // Revalida todos os caminhos do plano contra allowlist + integridade de backup e staging ANTES de tocar no SD!
    std::string valCode, valMsg;
    if (!validatePlanPathsAndBackups(txDir, plan, *profile, selfNroPath, true, valCode, valMsg)) {
        res.errorCode = valCode;
        res.resultingPhase = MigrationPhase::PreparedForApply;
        res.summary = "Falha na pré-validação do plano/backup/staging antes da escrita.";
        res.detail = valMsg;
        res.recommendedAction = "Cartão ativo não foi modificado. Cancele e reprepare a migração.";
        writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
        return res;
    }

    // Revalida par PK31/fusee no staging uma ultima vez
    std::string stagingDir = joinPath(txDir, "staging");
    pkg3::BootPairVerification stgPair = pkg3::verifyFuseePackage3Pair(
        joinPath(stagingDir, "atmosphere/package3"),
        joinPath(stagingDir, "bootloader/payloads/fusee.bin"),
        profile->requireIdenticalEmbeddedFusee,
        false);
    if (!stgPair.ok || stgPair.package3.fileSha256 != plan.expectedPackage3Sha256 ||
        stgPair.fuseeSha256 != plan.expectedFuseeSha256) {
        res.errorCode = stgPair.ok ? "STAGING_HASH_DRIFT" : stgPair.errorCode;
        res.resultingPhase = MigrationPhase::PreparedForApply;
        res.summary = "Divergência no par package3/fusee em staging antes de aplicar.";
        res.detail = stgPair.errorMessage;
        res.recommendedAction = "Cartão ativo intacto. Reprepare a migração.";
        writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
        return res;
    }

    std::string testIniText = readTextFile(joinPath(txDir, "test_boot.ini"));
    if (crypto::sha256StringHex(testIniText) != plan.expectedTestIniSha256) {
        res.errorCode = "TEST_INI_STAGING_CORRUPT";
        res.resultingPhase = MigrationPhase::PreparedForApply;
        res.summary = "Arquivo test_boot.ini em staging diverge do hash do plano.";
        writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
        return res;
    }

    // Inicia aplicacao transacional gravando intencao no journal ANTES de cada mutacao!
    const int total = static_cast<int>(plan.entries.size());
    bool applyFailed = false;

    for (int i = 0; i < total; ++i) {
        const auto& e = plan.entries[static_cast<size_t>(i)];

        // 1) Grava INTENCAO no journal dual + fsync ANTES de alterar qualquer byte no SD!
        journal.phase = MigrationPhase::Applying;
        journal.currentEntryIndex = i;
        journal.currentOp = (e.stage == "test_ini") ? "write_test_ini" : ("apply_" + planActionToString(e.action));
        journal.currentTargetPath = e.destRelPath;
        if (!writeNextJournalGeneration(txDir, journal, err, faults)) {
            res.errorCode = "JOURNAL_WRITE_FAILED";
            res.failedOperation = "journal_intent:" + e.destRelPath;
            res.detail = err;
            applyFailed = true;
            break;
        }

        // Fault test: interrupcao EXATAMENTE entre gravacao da intencao no journal e mutacao do arquivo!
        if (faults.crashBeforeMutateAtEntry == i) {
            res.errorCode = "SIMULATED_POWER_LOSS_BEFORE_MUTATE";
            res.resultingPhase = MigrationPhase::RestorePending;
            res.failedOperation = "crash_before_mutate:" + e.destRelPath;
            res.summary = "Perda de energia simulada após gravação de intenção no journal.";
            res.detail = "Estado interrompido registrado no journal (seq=" + std::to_string(journal.seq) + ").";
            writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
            return res;
        }

        std::string dstFull = joinPath(rootPath, e.destRelPath);
        bool stepOk = false;
        std::string obsSha, stepErr;

        if (e.action == PlanAction::Delete || e.action == PlanAction::Quarantine) {
            if (isRegularFile(dstFull)) {
                stepOk = (std::remove(dstFull.c_str()) == 0);
                if (!stepOk) stepErr = "Falha ao remover arquivo quarentenado/deletado: " + e.destRelPath;
                else removeEmptyParentDirs(rootPath, e.destRelPath);
            }
            else {
                stepOk = true;
            }
        }
        else if (e.stage == "test_ini") {
            bool simIniFail = faults.simulateIniWriteFailure ||
                              (faults.simulatePartialWrite && shouldMatchFaultPath(faults, e.destRelPath));
            bool simSync = faults.simulateSyncFailure && shouldMatchFaultPath(faults, e.destRelPath);
            bool simRen = faults.simulateRenameFailure && shouldMatchFaultPath(faults, e.destRelPath);
            if (simIniFail) {
                stepOk = false;
                stepErr = "Falha simulada ao gravar INI de teste: " + e.destRelPath;
            }
            else {
                stepOk = safezip::writeBytesVerifiedAtomic(
                    dstFull,
                    reinterpret_cast<const uint8_t*>(testIniText.data()),
                    testIniText.size(),
                    obsSha,
                    stepErr,
                    false,
                    simSync,
                    simRen);
            }
            if (!stepOk) {
                res.errorCode = "INI_WRITE_ERROR";
            }
        }
        else {
            std::string srcFull = joinPath(stagingDir, e.stagingRelPath);
            bool matchPath = shouldMatchFaultPath(faults, e.destRelPath);
            stepOk = safezip::copyFileVerifiedSha256(
                srcFull,
                dstFull,
                e.newSha256,
                obsSha,
                stepErr,
                faults.simulatePartialWrite && matchPath,
                faults.simulateSyncFailure && matchPath,
                faults.simulateRenameFailure && matchPath);
        }

        if (!stepOk) {
            if (res.errorCode.empty()) res.errorCode = "APPLY_IO_ERROR";
            res.failedOperation = journal.currentOp + ":" + e.destRelPath;
            res.expectedHash = e.newSha256;
            res.observedHash = obsSha;
            res.detail = stepErr;
            applyFailed = true;
            break;
        }

        // 2) Registra conclusao da operacao no journal + fsync
        journal.completedApplyPaths.push_back(e.destRelPath);
        journal.currentEntryIndex = -1;
        journal.currentOp = "applied_entry";
        if (!writeNextJournalGeneration(txDir, journal, err, faults)) {
            res.errorCode = "JOURNAL_WRITE_FAILED";
            res.failedOperation = "journal_commit:" + e.destRelPath;
            res.detail = err;
            applyFailed = true;
            break;
        }

        // Fault test: perda de energia no meio da aplicacao (deixa transacao incompleta para recuperador!)
        if (faults.crashMidApplyAtEntry == i) {
            res.errorCode = "SIMULATED_POWER_LOSS_MID_APPLY";
            res.resultingPhase = MigrationPhase::RestorePending;
            res.failedOperation = "crash_mid_apply:" + e.destRelPath;
            res.summary = "Perda de energia simulada durante a aplicação (entrada " + std::to_string(i) + ").";
            res.detail = "Aplicação interrompida; execute restoreTransaction ou recuperador Hekate.";
            writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
            return res;
        }

        if (cb.onProgress && (i % 4 == 0 || i + 1 == total)) {
            cb.onProgress(i + 1, total, "Aplicando arquivos verificados (SHA-256)…");
        }
        if ((i & 7) == 0 && cb.onYield) cb.onYield();
    }

    // 3) Auditoria final pos-aplicacao no destino FINAL (reabrindo tudo no disco!)
    if (!applyFailed) {
        pkg3::BootEntryAudit bootAudit = pkg3::auditResolvedBootEntry(
            rootPath,
            plan.testBootIniRelPath,
            plan.testBootSectionName,
            plan.expectedPackage3Sha256,
            plan.expectedFuseeSha256,
            profile->requireIdenticalEmbeddedFusee,
            true);

        std::string obsRomfs, obsEmuIni;
        bool romfsOk = crypto::sha256FileHex(joinPath(rootPath, "atmosphere/stratosphere.romfs"), obsRomfs) &&
                       obsRomfs == plan.expectedStratosphereSha256;
        bool emuIniOk = plan.emummcIniSha256.empty() ||
                        (crypto::sha256FileHex(joinPath(rootPath, "emuMMC/emummc.ini"), obsEmuIni) &&
                         obsEmuIni == plan.emummcIniSha256);

        if (!bootAudit.ok) {
            res.errorCode = bootAudit.errorCode;
            res.failedOperation = "post_apply_boot_audit";
            res.detail = bootAudit.errorMessage;
            res.recommendedAction = bootAudit.recommendedAction;
            res.expectedHash = plan.expectedPackage3Sha256;
            res.observedHash = bootAudit.pair.package3.fileSha256;
            applyFailed = true;
        }
        else if (!romfsOk) {
            res.errorCode = "STRATOSPHERE_HASH_MISMATCH";
            res.failedOperation = "post_apply_romfs_audit";
            res.expectedHash = plan.expectedStratosphereSha256;
            res.observedHash = obsRomfs;
            res.detail = "SHA-256 de atmosphere/stratosphere.romfs no destino difere do plano.";
            applyFailed = true;
        }
        else if (!emuIniOk) {
            res.errorCode = "EMUMMC_INI_MODIFIED";
            res.failedOperation = "post_apply_emummc_audit";
            res.expectedHash = plan.emummcIniSha256;
            res.observedHash = obsEmuIni;
            res.detail = "emuMMC/emummc.ini sofreu alteração inesperada!";
            applyFailed = true;
        }
    }

    if (applyFailed) {
        journal.phase = MigrationPhase::RestorePending;
        journal.lastErrorCode = res.errorCode;
        journal.lastErrorMessage = res.detail;
        std::string jErr2;
        writeNextJournalGeneration(txDir, journal, jErr2);

        // Aciona restauracao idempotente automatica em caso de falha de escrita/INI/auditoria!
        FaultInjector cleanFaults;
        MigrationResult restRes = restoreTransaction(rootPath, txId, selfNroPath, cb, cleanFaults);
        res.ok = false;
        res.restoreOutcome = restRes.ok ? "AUTO_RESTORED_OK" : ("AUTO_RESTORE_FAILED:" + restRes.errorCode);
        res.resultingPhase = restRes.ok ? MigrationPhase::Restored : MigrationPhase::RestorePending;
        res.summary = restRes.ok
            ? "Aplicação falhou e o pacote anterior foi restaurado e verificado com sucesso."
            : "Aplicação falhou; restauração pendente pelo recuperador no Hekate.";
        if (res.recommendedAction.empty()) {
            res.recommendedAction = restRes.ok
                ? "O boot de teste foi bloqueado e o pacote anterior foi restaurado com SHA-256 validado."
                : "Abra o Hekate → Payloads → fns_recovery.bin e escolha 'Restaurar pacote anterior'.";
        }
        writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
        return res;
    }

    // Sucesso total verificado -> Pronto para testar!
    journal.phase = MigrationPhase::ReadyToTest;
    journal.currentEntryIndex = -1;
    journal.currentOp = "ready_to_test";
    journal.lastErrorCode.clear();
    journal.lastErrorMessage.clear();
    if (!writeNextJournalGeneration(txDir, journal, err)) {
        res.errorCode = "JOURNAL_WRITE_FAILED";
        res.resultingPhase = MigrationPhase::RestorePending;
        res.summary = "Arquivos aplicados, mas falha ao gravar estado ReadyToTest no journal.";
        res.detail = err;
        writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
        return res;
    }

    res.ok = true;
    res.resultingPhase = MigrationPhase::ReadyToTest;
    res.summary = "Pronto para testar (" + plan.descriptor.displayName + ").";
    res.detail = "Todos os hashes (package3, fusee.bin, stratosphere.romfs e INI de teste) foram verificados no destino final.";
    res.recommendedAction =
        "No Hekate, abra 'More Configs' → '[FNS - Testar emuMMC]'. "
        "Verifique o 'E' na versão do sistema e seus dados antes de confirmar a troca no FNS-Updater.";
    writeStructuredDiagnosticLog(rootPath, &plan, &preflight, res);
    return res;
}

MigrationResult restoreTransaction(
    const std::string& rootPath,
    const std::string& txId,
    const std::string& selfNroPath,
    const ProgressCallbacks& cb,
    const FaultInjector& faults)
{
    MigrationResult res;
    res.txId = txId;
    res.logPath = getStructuredLogPath(rootPath);

    std::string txDir = getTxDir(rootPath, txId);
    JournalState journal;
    std::string err;
    if (!loadLatestValidJournal(txDir, journal, err)) {
        res.errorCode = "JOURNAL_INVALID";
        res.resultingPhase = MigrationPhase::RestorePending;
        res.summary = "Não foi possível restaurar: journal inválido (artefatos preservados).";
        res.detail = err;
        writeStructuredDiagnosticLog(rootPath, nullptr, nullptr, res);
        return res;
    }

    MigrationPlan plan;
    if (!loadVerifiedPlan(txDir, journal.planSha256, plan, err)) {
        res.errorCode = "PLAN_INVALID";
        res.resultingPhase = MigrationPhase::RestorePending;
        res.summary = "Não foi possível restaurar: plano inválido (artefatos preservados).";
        res.detail = err;
        writeStructuredDiagnosticLog(rootPath, nullptr, nullptr, res);
        return res;
    }

    const BootProfile* profile = findVerifiedProfileById(plan.descriptor.bootProfileId);
    if (!profile) {
        res.errorCode = "UNKNOWN_PROFILE";
        res.resultingPhase = MigrationPhase::RestorePending;
        res.summary = "Perfil desconhecido no plano; restauração bloqueada.";
        writeStructuredDiagnosticLog(rootPath, &plan, nullptr, res);
        return res;
    }

    // Valida TODOS os caminhos do plano contra a lista permitida do perfil TAMBEM durante a restauracao
    // e valida integralmente o SHA-256 de cada arquivo de backup!
    std::string valCode, valMsg;
    if (!validatePlanPathsAndBackups(txDir, plan, *profile, selfNroPath, false, valCode, valMsg)) {
        res.errorCode = valCode;
        res.resultingPhase = MigrationPhase::RestorePending;
        res.summary = "Restauração bloqueada: plano ou backup inválido (artefatos preservados).";
        res.detail = valMsg;
        res.recommendedAction = "Inspecione os arquivos em " + txDir + " antes de prosseguir manualmente.";
        writeStructuredDiagnosticLog(rootPath, &plan, nullptr, res);
        return res;
    }

    // Se a transacao estava interrompida exatamente em um indice durante apply, esse indice pode ter escrita parcial
    int interruptedApplyIdx = (journal.phase == MigrationPhase::Applying) ? journal.currentEntryIndex : -1;

    std::string backupDir = joinPath(txDir, "backup");
    std::string conflictsDir = joinPath(txDir, "conflicts");
    std::vector<std::string> conflictingPaths;

    // Restaura em ordem REVERSA (remove test_ini PRIMEIRO, depois restaura boot_critical, normal e quarantine!)
    const int total = static_cast<int>(plan.entries.size());
    int doneCount = 0;

    for (int i = total - 1; i >= 0; --i) {
        const auto& e = plan.entries[static_cast<size_t>(i)];
        std::string dstFull = joinPath(rootPath, e.destRelPath);

        // Limpa eventuais temporarios residuais (.fnstmp / .fnsold) da entrada
        std::remove((dstFull + ".fnstmp").c_str());
        std::remove((dstFull + ".fnsold").c_str());

        // Verifica alteracoes conflitantes do usuario ANTES de sobrescrever/remover
        bool isAlreadyRestored = false;
        if (e.existedBefore) {
            if (isRegularFile(dstFull)) {
                std::string curSha;
                if (crypto::sha256FileHex(dstFull, curSha)) {
                    if (curSha == e.oldSha256) {
                        isAlreadyRestored = true;
                    }
                    else if (i != interruptedApplyIdx &&
                             !e.newSha256.empty() &&
                             curSha != e.newSha256) {
                        // Usuario alterou o arquivo manualmente fora da migracao -> preserva para inspecao!
                        std::string obs, cerr;
                        safezip::copyFileVerifiedSha256(dstFull, joinPath(conflictsDir, e.destRelPath), curSha, obs, cerr);
                        conflictingPaths.push_back(e.destRelPath);
                        doneCount++;
                        continue;
                    }
                }
            }
        }
        else {
            if (!isRegularFile(dstFull)) {
                isAlreadyRestored = true;
            }
            else {
                std::string curSha;
                if (crypto::sha256FileHex(dstFull, curSha) &&
                    i != interruptedApplyIdx &&
                    !e.newSha256.empty() &&
                    curSha != e.newSha256) {
                    // Arquivo criado pela migracao foi editado pelo usuario -> preserva copia e NAO apaga silenciosamente!
                    std::string obs, cerr;
                    safezip::copyFileVerifiedSha256(dstFull, joinPath(conflictsDir, e.destRelPath), curSha, obs, cerr);
                    conflictingPaths.push_back(e.destRelPath);
                    doneCount++;
                    continue;
                }
            }
        }

        if (!isAlreadyRestored) {
            journal.phase = MigrationPhase::Restoring;
            journal.currentEntryIndex = i;
            journal.currentOp = e.existedBefore ? "restore_file" : "remove_created_file";
            journal.currentTargetPath = e.destRelPath;
            if (!writeNextJournalGeneration(txDir, journal, err, faults)) {
                res.errorCode = "JOURNAL_WRITE_FAILED";
                res.resultingPhase = MigrationPhase::RestorePending;
                res.failedOperation = "restore_journal_intent:" + e.destRelPath;
                res.detail = err;
                writeStructuredDiagnosticLog(rootPath, &plan, nullptr, res);
                return res;
            }

            if (e.existedBefore) {
                std::string bakFull = joinPath(backupDir, e.backupRelPath);
                std::string obsSha, copyErr;
                if (!safezip::copyFileVerifiedSha256(bakFull, dstFull, e.oldSha256, obsSha, copyErr)) {
                    res.errorCode = "RESTORE_IO_ERROR";
                    res.resultingPhase = MigrationPhase::RestorePending;
                    res.failedOperation = "restore_copy:" + e.destRelPath;
                    res.expectedHash = e.oldSha256;
                    res.observedHash = obsSha;
                    res.detail = copyErr;
                    writeStructuredDiagnosticLog(rootPath, &plan, nullptr, res);
                    return res;
                }
            }
            else {
                if (isRegularFile(dstFull) && std::remove(dstFull.c_str()) != 0) {
                    res.errorCode = "RESTORE_DELETE_ERROR";
                    res.resultingPhase = MigrationPhase::RestorePending;
                    res.failedOperation = "restore_unlink:" + e.destRelPath;
                    res.detail = "Falha ao remover arquivo criado pela migração: " + e.destRelPath;
                    writeStructuredDiagnosticLog(rootPath, &plan, nullptr, res);
                    return res;
                }
                removeEmptyParentDirs(rootPath, e.destRelPath);
            }

            journal.completedRestorePaths.push_back(e.destRelPath);
            journal.currentEntryIndex = -1;
            journal.currentOp = "restored_entry";
            writeNextJournalGeneration(txDir, journal, err);
        }

        doneCount++;
        if (faults.crashMidRestoreAtEntry == doneCount - 1) {
            res.errorCode = "SIMULATED_POWER_LOSS_MID_RESTORE";
            res.resultingPhase = MigrationPhase::RestorePending;
            res.failedOperation = "crash_mid_restore:" + e.destRelPath;
            res.summary = "Interrupção simulada durante a restauração (pode ser retomada com segurança).";
            writeStructuredDiagnosticLog(rootPath, &plan, nullptr, res);
            return res;
        }

        if (cb.onProgress && (doneCount % 4 == 0 || doneCount == total)) {
            cb.onProgress(doneCount, total, "Restaurando pacote anterior (SHA-256)…");
        }
        if ((doneCount & 7) == 0 && cb.onYield) cb.onYield();
    }

    // Se houve conflitos com edicoes do usuario, NAO declara sucesso parcial!
    if (!conflictingPaths.empty()) {
        journal.phase = MigrationPhase::RestorePending;
        journal.lastErrorCode = "RESTORE_CONFLICT";
        journal.lastErrorMessage = "Alterações de usuário conflitantes preservadas em tx/conflicts/ (" +
                                   std::to_string(conflictingPaths.size()) + " arquivo(s)).";
        journal.restoreOutcome = "CONFLICT_PRESERVED";
        writeNextJournalGeneration(txDir, journal, err);

        res.ok = false;
        res.errorCode = "RESTORE_CONFLICT";
        res.resultingPhase = MigrationPhase::RestorePending;
        res.restoreOutcome = "CONFLICT_PRESERVED";
        res.summary = "Restauração pendente: alterações manuais conflitantes detectadas e preservadas.";
        res.detail = "Arquivos em conflito preservados em " + conflictsDir + ": " + conflictingPaths.front();
        res.recommendedAction = "Inspecione a pasta conflicts/, resolva o conflito e rode a restauração novamente.";
        writeStructuredDiagnosticLog(rootPath, &plan, nullptr, res);
        return res;
    }

    // Revalidacao INTEGRAL de TODOS os hashes e ausencias antes de declarar "Pacote anterior restaurado"!
    for (const auto& e : plan.entries) {
        std::string dstFull = joinPath(rootPath, e.destRelPath);
        if (e.existedBefore) {
            std::string obsSha;
            if (!isRegularFile(dstFull) || !crypto::sha256FileHex(dstFull, obsSha) || obsSha != e.oldSha256) {
                res.ok = false;
                res.errorCode = "RESTORE_VERIFY_FAILED";
                res.resultingPhase = MigrationPhase::RestorePending;
                res.failedOperation = "verify_restored:" + e.destRelPath;
                res.expectedHash = e.oldSha256;
                res.observedHash = obsSha;
                res.summary = "Revalidação pós-restauração falhou em: " + e.destRelPath;
                res.recommendedAction = "Execute a restauração novamente pelo recuperador no Hekate.";
                writeStructuredDiagnosticLog(rootPath, &plan, nullptr, res);
                return res;
            }
        }
        else {
            if (isRegularFile(dstFull)) {
                res.ok = false;
                res.errorCode = "RESTORE_EXTRA_FILE_REMAINS";
                res.resultingPhase = MigrationPhase::RestorePending;
                res.failedOperation = "verify_removed:" + e.destRelPath;
                res.summary = "Arquivo criado pela migração ainda presente após restauração: " + e.destRelPath;
                writeStructuredDiagnosticLog(rootPath, &plan, nullptr, res);
                return res;
            }
        }
    }

    // Revalida tambem integridade do emuMMC/emummc.ini
    if (!plan.emummcIniSha256.empty()) {
        std::string obsEmu;
        if (!crypto::sha256FileHex(joinPath(rootPath, "emuMMC/emummc.ini"), obsEmu) ||
            obsEmu != plan.emummcIniSha256) {
            res.ok = false;
            res.errorCode = "EMUMMC_INI_MISMATCH_AFTER_RESTORE";
            res.resultingPhase = MigrationPhase::RestorePending;
            res.summary = "emuMMC/emummc.ini diverge do registrado antes da migração!";
            writeStructuredDiagnosticLog(rootPath, &plan, nullptr, res);
            return res;
        }
    }

    journal.phase = MigrationPhase::Restored;
    journal.currentEntryIndex = -1;
    journal.currentOp = "restored_verified";
    journal.lastErrorCode.clear();
    journal.lastErrorMessage.clear();
    journal.restoreOutcome = "RESTORED_ALL_HASHES_VERIFIED";
    writeNextJournalGeneration(txDir, journal, err);
    clearActiveTxId(rootPath);

    res.ok = true;
    res.resultingPhase = MigrationPhase::Restored;
    res.restoreOutcome = "RESTORED_ALL_HASHES_VERIFIED";
    res.summary = "Pacote anterior restaurado e validado integralmente (todos os SHA-256 conferidos).";
    res.detail = "Todos os originais, módulos quarentenados (com boot2.flag) foram repostos e arquivos novos removidos.";
    res.recommendedAction = "Reinicie normalmente pelo Hekate. O backup só será apagado se você solicitar explicitamente.";
    writeStructuredDiagnosticLog(rootPath, &plan, nullptr, res);
    return res;
}

MigrationResult confirmTransaction(
    const std::string& rootPath,
    const std::string& txId,
    const PreflightInfo& currentPreflight,
    bool userConfirmedEmuMmcAndData)
{
    MigrationResult res;
    res.txId = txId;
    res.logPath = getStructuredLogPath(rootPath);

    if (!userConfirmedEmuMmcAndData) {
        res.errorCode = "USER_CONFIRMATION_REQUIRED";
        res.summary = "Confirmação explícita obrigatória após conferir o 'E' na versão do sistema e seus dados.";
        return res;
    }

    std::string txDir = getTxDir(rootPath, txId);
    JournalState journal;
    std::string err;
    if (!loadLatestValidJournal(txDir, journal, err) || journal.phase != MigrationPhase::ReadyToTest) {
        res.errorCode = "INVALID_STATE_FOR_CONFIRM";
        res.resultingPhase = journal.phase;
        res.summary = "A troca só pode ser confirmada quando o estado for 'Pronto para testar'.";
        res.detail = err;
        return res;
    }

    MigrationPlan plan;
    if (!loadVerifiedPlan(txDir, journal.planSha256, plan, err)) {
        res.errorCode = "PLAN_INVALID";
        res.summary = "Plano inválido ao confirmar troca.";
        res.detail = err;
        return res;
    }

    // Verifica que estamos no pacote esperado (package3 SHA-256) e na MESMA emuMMC!
    if (currentPreflight.activePackage3Sha256 != plan.expectedPackage3Sha256) {
        res.errorCode = "PACK_IDENTITY_MISMATCH";
        res.resultingPhase = MigrationPhase::ReadyToTest;
        res.expectedHash = plan.expectedPackage3Sha256;
        res.observedHash = currentPreflight.activePackage3Sha256;
        res.summary = "Pacote ativo não corresponde ao pacote esperado pela migração.";
        res.recommendedAction = "Inicie primeiro pela entrada '[FNS - Testar emuMMC]' no Hekate antes de confirmar.";
        writeStructuredDiagnosticLog(rootPath, &plan, &currentPreflight, res);
        return res;
    }

    if (!plan.emummcIniSha256.empty() && currentPreflight.emummc.iniSha256 != plan.emummcIniSha256) {
        res.errorCode = "EMUMMC_IDENTITY_MISMATCH";
        res.resultingPhase = MigrationPhase::ReadyToTest;
        res.expectedHash = plan.emummcIniSha256;
        res.observedHash = currentPreflight.emummc.iniSha256;
        res.summary = "Identidade de /emuMMC/emummc.ini difere da emuMMC original.";
        res.recommendedAction = "Não confirme a troca; verifique sua emuMMC ou restaure o pacote anterior.";
        writeStructuredDiagnosticLog(rootPath, &plan, &currentPreflight, res);
        return res;
    }

    if (currentPreflight.amsKnown && !currentPreflight.runningEmuMmc) {
        res.errorCode = "NOT_RUNNING_EMUMMC";
        res.resultingPhase = MigrationPhase::ReadyToTest;
        res.summary = "O console não reportou execução em emuMMC (verifique o 'E' na versão do sistema).";
        res.recommendedAction = "Reinicie no Hekate e inicie explicitamente pela emuMMC antes de confirmar.";
        writeStructuredDiagnosticLog(rootPath, &plan, &currentPreflight, res);
        return res;
    }

    journal.phase = MigrationPhase::Confirmed;
    journal.currentOp = "confirmed_by_user";
    journal.currentEntryIndex = -1;
    writeNextJournalGeneration(txDir, journal, err);
    clearActiveTxId(rootPath);

    res.ok = true;
    res.resultingPhase = MigrationPhase::Confirmed;
    res.summary = "Troca confirmada (" + plan.descriptor.displayName + " na mesma emuMMC).";
    res.detail = "Identidade do pacote, emuMMC e confirmação do usuário verificados.";
    res.recommendedAction = "Agora você pode manter o backup ou apagá-lo manualmente em Ferramentas quando desejar.";
    writeStructuredDiagnosticLog(rootPath, &plan, &currentPreflight, res);
    return res;
}

MigrationResult deleteTransactionBackup(
    const std::string& rootPath,
    const std::string& txId,
    bool explicitUserConfirmation,
    const ProgressCallbacks& cb)
{
    MigrationResult res;
    res.txId = txId;
    res.logPath = getStructuredLogPath(rootPath);

    if (!explicitUserConfirmation) {
        res.errorCode = "EXPLICIT_CONFIRMATION_REQUIRED";
        res.summary = "Exclusão de backup exige confirmação explícita do usuário.";
        return res;
    }

    std::string txDir = getTxDir(rootPath, txId);
    JournalState journal;
    std::string err;
    if (!loadLatestValidJournal(txDir, journal, err)) {
        res.errorCode = "JOURNAL_INVALID";
        res.summary = "Não é seguro apagar o backup: journal inválido ou ausente.";
        res.detail = err;
        return res;
    }

    if (journal.phase != MigrationPhase::Confirmed && journal.phase != MigrationPhase::Restored) {
        res.errorCode = "DELETE_BLOCKED_NON_TERMINAL_STATE";
        res.resultingPhase = journal.phase;
        res.summary = "Exclusão do backup bloqueada: a migração não está em estado encerrado verificado.";
        res.detail = "Estado atual: " + phaseToDisplayPtBr(journal.phase) +
                     " (permitido somente após 'Troca confirmada' ou 'Pacote anterior restaurado').";
        res.recommendedAction = "Confirme a troca ou conclua a restauração antes de liberar o espaço do backup.";
        return res;
    }

    safezip::ExtractCallbacks ecb;
    ecb.onProgress = cb.onProgress;
    ecb.shouldCancel = cb.shouldCancel;
    ecb.onYield = cb.onYield;

    safezip::deleteBackupSafely(joinPath(txDir, "backup"), ecb);
    safezip::deleteBackupSafely(joinPath(txDir, "staging"), ecb);
    std::remove(joinPath(txDir, "package.zip").c_str());
    std::remove(joinPath(txDir, "download.part").c_str());

    res.ok = true;
    res.resultingPhase = journal.phase;
    res.summary = "Backup e arquivos temporários da transação " + txId + " apagados com segurança.";
    res.detail = "Backup legado /_fns_backup_cfw/ (se existir) permanece preservado separadamente.";
    writeStructuredDiagnosticLog(rootPath, nullptr, nullptr, res);
    return res;
}

void writeStructuredDiagnosticLog(
    const std::string& rootPath,
    const MigrationPlan* plan,
    const PreflightInfo* preflight,
    const MigrationResult& result,
    const std::vector<std::string>& extraLines)
{
    std::string logPath = getStructuredLogPath(rootPath);
    size_t slash = logPath.find_last_of('/');
    if (slash != std::string::npos) {
        safezip::makeDirs(logPath.substr(0, slash));
    }

    std::ostringstream oss;
    oss << "=== FNS-Updater Migration Diagnostic Log ===\n";
    oss << "tx_id: " << (result.txId.empty() ? (plan ? plan->txId : "none") : result.txId) << "\n";
    oss << "phase: " << phaseToId(result.resultingPhase) << " (" << phaseToDisplayPtBr(result.resultingPhase) << ")\n";
    oss << "ok: " << (result.ok ? "true" : "false") << " | cancelled: " << (result.cancelled ? "true" : "false") << "\n";
    if (!result.errorCode.empty()) oss << "error_code: " << result.errorCode << "\n";
    if (result.httpStatus != 0) oss << "http_status: " << result.httpStatus << "\n";
    if (result.curlCode != 0) oss << "curl_code: " << result.curlCode << "\n";
    if (!result.failedOperation.empty()) oss << "failed_operation: " << result.failedOperation << "\n";
    if (!result.restoreOutcome.empty()) oss << "restore_outcome: " << result.restoreOutcome << "\n";

    if (plan) {
        oss << "source_repo: " << plan->descriptor.repo << "\n";
        oss << "pack_kind: " << packKindToString(plan->descriptor.kind) << "\n";
        oss << "tag: " << plan->descriptor.tag << "\n";
        oss << "asset_id: " << plan->descriptor.assetId << "\n";
        oss << "asset_name: " << plan->descriptor.assetName << "\n";
        oss << "boot_profile: " << plan->descriptor.bootProfileId << "\n";
        oss << "boot_route: " << bootRouteToString(plan->descriptor.bootRoute) << "\n";
        oss << "test_boot_ini: " << plan->testBootIniRelPath << " [" << plan->testBootSectionName << "]\n";
        oss << "expected_zip_sha256: " << plan->descriptor.expectedSha256 << "\n";
        oss << "expected_package3_sha256: " << plan->expectedPackage3Sha256 << "\n";
        oss << "expected_fusee_sha256: " << plan->expectedFuseeSha256 << "\n";
        oss << "expected_embedded_fusee_sha256: " << plan->expectedEmbeddedFuseeSha256 << "\n";
        oss << "expected_stratosphere_sha256: " << plan->expectedStratosphereSha256 << "\n";
        oss << "expected_test_ini_sha256: " << plan->expectedTestIniSha256 << "\n";
        oss << "affected_paths_count: " << plan->entries.size() << "\n";
        size_t listed = 0;
        for (const auto& e : plan->entries) {
            if (e.isBootCritical || listed < 25) {
                oss << "  path[" << planActionToString(e.action) << "/" << e.stage << "]: " << e.destRelPath << "\n";
                listed++;
            }
        }
    }

    if (preflight) {
        oss << "detected_hos: " << preflight->hosVersionStr << " (known=" << (preflight->hosKnown ? "1" : "0") << ")\n";
        oss << "detected_model: " << preflight->productModelStr << "\n";
        oss << "detected_pack: " << preflight->detectedPack << "\n";
        oss << "detected_ams: " << preflight->amsVersionStr << "\n";
        oss << "emummc_type: " << emummcTypeToString(preflight->emummc.type)
            << " | enabled=" << (preflight->emummc.enabled ? "1" : "0") << "\n";
        oss << "battery: " << (preflight->batteryKnown ? (std::to_string(preflight->batteryPercent) + "%") : "unknown")
            << " | charger=" << (preflight->chargerKnown ? (preflight->chargerConnected ? "connected" : "unconnected") : "unknown") << "\n";
    }

    if (!result.expectedHash.empty()) oss << "expected_sha256: " << result.expectedHash << "\n";
    if (!result.observedHash.empty()) oss << "observed_sha256: " << result.observedHash << "\n";
    if (!result.summary.empty()) oss << "summary: " << result.summary << "\n";
    if (!result.detail.empty()) oss << "detail: " << result.detail << "\n";
    if (!result.recommendedAction.empty()) oss << "action: " << result.recommendedAction << "\n";

    // Guia especifico de diagnostico (Secao 5): diferenciacao clara de erros comuns de boot no Switch
    oss << "\n--- Guia de Diagnóstico FNS-Updater ---\n";
    oss << "• fusee.bin ausente (FUSEE_MISSING): use o par do mesmo ZIP autenticado ou restaure pelo Hekate.\n";
    oss << "• package3 ilegível (PACKAGE3_UNREADABLE): arquivo truncado/corrompido; rebaixe o ZIP autenticado ou restaure pelo Hekate.\n";
    oss << "• Incorrect fusee version! (PAIR_MISMATCH / PACKAGE3_HASH_MISMATCH): fusee.bin e atmosphere/package3 não são do mesmo build/variante; use o par do mesmo ZIP ou restaure o pacote anterior pelo Hekate.\n";
    oss << "• Unknown pkg1 version (HOS_INCOMPATIBLE / BOOTLOADER_PREP_REQUIRED): confira a compatibilidade do bootloader (Hekate + bootloader/sys/emummc.kipm) com a versão de HOS instalada.\n";

    for (const auto& l : extraLines) {
        oss << "note: " << l << "\n";
    }

    std::string content = oss.str();
    std::string obs, err;
    safezip::writeBytesVerifiedAtomic(
        logPath,
        reinterpret_cast<const uint8_t*>(content.data()),
        content.size(),
        obs,
        err);
}

}  // namespace migration
