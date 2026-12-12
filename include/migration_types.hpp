#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace migration {

enum class PackKind {
    Unknown = 0,
    FNSPack,
    CNX,
    Kefir,
    OQB,
    HATS
};

enum class BootRouteKind {
    Unknown = 0,
    Pkg3EmummcForce,
    PayloadFusee
};

enum class MigrationPhase {
    None = 0,
    Preparing,
    PreparedForApply,   // "Preparado para aplicar"
    Applying,
    ReadyToTest,        // "Pronto para testar"
    Confirmed,          // "Troca confirmada"
    Restoring,
    Restored,           // "Pacote anterior restaurado"
    RestorePending,     // "Restauração pendente"
    Blocked
};

enum class PlanAction {
    Create = 0,         // Destination did not exist before; created by migration
    Replace,            // Destination existed before; replaced by migration
    Delete,             // Destination existed before; removed by migration
    Quarantine          // Destination existed before; moved/quarantined preserving original state (e.g. boot2.flag)
};

enum class ProductModelKind {
    Unknown = 0,
    EristaV1,
    EristaDev,
    MarikoV2,
    Lite,
    OLED
};

enum class EmummcType {
    Unknown = 0,
    None,
    FileBased,
    PartitionRaw
};

inline std::string packKindToString(PackKind k)
{
    switch (k) {
        case PackKind::FNSPack: return "FNS-Pack";
        case PackKind::CNX:     return "CNX";
        case PackKind::Kefir:   return "Kefir";
        case PackKind::OQB:     return "OQB";
        case PackKind::HATS:    return "HATS";
        default:                return "Unknown";
    }
}

inline PackKind packKindFromString(const std::string& s)
{
    if (s == "FNS-Pack") return PackKind::FNSPack;
    if (s == "CNX")      return PackKind::CNX;
    if (s == "Kefir")    return PackKind::Kefir;
    if (s == "OQB")      return PackKind::OQB;
    if (s == "HATS")     return PackKind::HATS;
    return PackKind::Unknown;
}

inline std::string bootRouteToString(BootRouteKind r)
{
    switch (r) {
        case BootRouteKind::Pkg3EmummcForce: return "pkg3_emummcforce";
        case BootRouteKind::PayloadFusee:    return "payload_fusee";
        default:                             return "unknown";
    }
}

inline BootRouteKind bootRouteFromString(const std::string& s)
{
    if (s == "pkg3_emummcforce") return BootRouteKind::Pkg3EmummcForce;
    if (s == "payload_fusee")    return BootRouteKind::PayloadFusee;
    return BootRouteKind::Unknown;
}

inline std::string phaseToId(MigrationPhase p)
{
    switch (p) {
        case MigrationPhase::None:             return "none";
        case MigrationPhase::Preparing:        return "preparing";
        case MigrationPhase::PreparedForApply: return "prepared_for_apply";
        case MigrationPhase::Applying:         return "applying";
        case MigrationPhase::ReadyToTest:      return "ready_to_test";
        case MigrationPhase::Confirmed:        return "confirmed";
        case MigrationPhase::Restoring:        return "restoring";
        case MigrationPhase::Restored:         return "restored";
        case MigrationPhase::RestorePending:   return "restore_pending";
        case MigrationPhase::Blocked:          return "blocked";
        default:                               return "none";
    }
}

inline MigrationPhase phaseFromId(const std::string& s)
{
    if (s == "preparing")          return MigrationPhase::Preparing;
    if (s == "prepared_for_apply") return MigrationPhase::PreparedForApply;
    if (s == "applying")           return MigrationPhase::Applying;
    if (s == "ready_to_test")      return MigrationPhase::ReadyToTest;
    if (s == "confirmed")          return MigrationPhase::Confirmed;
    if (s == "restoring")          return MigrationPhase::Restoring;
    if (s == "restored")           return MigrationPhase::Restored;
    if (s == "restore_pending")    return MigrationPhase::RestorePending;
    if (s == "blocked")            return MigrationPhase::Blocked;
    return MigrationPhase::None;
}

inline std::string phaseToDisplayPtBr(MigrationPhase p)
{
    switch (p) {
        case MigrationPhase::None:             return "Nenhuma migração ativa";
        case MigrationPhase::Preparing:        return "Preparando migração";
        case MigrationPhase::PreparedForApply: return "Preparado para aplicar";
        case MigrationPhase::Applying:         return "Aplicando migração";
        case MigrationPhase::ReadyToTest:      return "Pronto para testar";
        case MigrationPhase::Confirmed:        return "Troca confirmada";
        case MigrationPhase::Restoring:        return "Restaurando pacote anterior";
        case MigrationPhase::Restored:         return "Pacote anterior restaurado";
        case MigrationPhase::RestorePending:   return "Restauração pendente";
        case MigrationPhase::Blocked:          return "Bloqueado";
        default:                               return "Desconhecido";
    }
}

inline std::string planActionToString(PlanAction a)
{
    switch (a) {
        case PlanAction::Create:     return "create";
        case PlanAction::Replace:    return "replace";
        case PlanAction::Delete:     return "delete";
        case PlanAction::Quarantine: return "quarantine";
        default:                     return "replace";
    }
}

inline PlanAction planActionFromString(const std::string& s)
{
    if (s == "create")     return PlanAction::Create;
    if (s == "replace")    return PlanAction::Replace;
    if (s == "delete")     return PlanAction::Delete;
    if (s == "quarantine") return PlanAction::Quarantine;
    return PlanAction::Replace;
}

// Single immutable operation descriptor carried from UI selection through download,
// staging, PK31/fusee verification, planning, apply, and confirmation.
struct PackOperationDescriptor {
    std::string txId;
    PackKind kind = PackKind::Unknown;
    std::string repo;               // e.g. "CostelaCNX/CNX" or "rashevskyv/kefir"
    std::string displayName;        // e.g. "CNX 23.5.0-3"
    std::string tag;                // e.g. "23.5.0-3" or "943"
    uint64_t assetId = 0;
    std::string assetName;          // e.g. "CNX.23.5.0-3.zip" or "kefir943.zip"
    std::string downloadUrl;        // Authenticated HTTPS URL from GitHub API
    uint64_t expectedBytes = 0;
    std::string expectedSha256;     // 64 lowercase hex chars validated from API digest "sha256:..."
    std::string bootProfileId;      // e.g. "cnx-23.5.0-3-pkg3" or "kefir-943-pkg3"
    BootRouteKind bootRoute = BootRouteKind::Unknown;
    bool prerelease = false;
    bool draft = false;
    bool supported = false;
    bool cleanMigration = true;
    std::string blockReason;
    std::string releaseBody;
};

struct EmummcConfigInfo {
    bool iniPresent = false;
    bool enabled = false;
    EmummcType type = EmummcType::Unknown;
    std::string sector;
    std::string path;
    std::string id;
    std::string nintendoPath;
    std::string iniSha256;
};

struct PreflightInfo {
    bool hosKnown = false;
    std::string hosVersionStr = "Desconhecido";
    uint32_t hosMajor = 0;
    uint32_t hosMinor = 0;
    uint32_t hosMicro = 0;

    ProductModelKind productModel = ProductModelKind::Unknown;
    std::string productModelStr = "Desconhecido";

    bool amsKnown = false;
    bool runningUnderAms = false;
    bool runningEmuMmc = false;
    std::string amsVersionStr = "Desconhecido";

    EmummcConfigInfo emummc;

    bool batteryKnown = false;
    int batteryPercent = -1;
    bool chargerKnown = false;
    bool chargerConnected = false;

    std::string detectedPack = "Desconhecido";
    std::string activePackage3Sha256;
    std::string activeFuseeSha256;
    std::string activeUpdateBinSha256;
    std::string activePayloadBinSha256;
    std::string activeEmummcKipmSha256;
    bool hasHekateIpl = false;
    bool hasPayloadBin = false;
    bool hasUpdateBin = false;
    bool hasRecoveryPayloadOnSd = false;
    bool hasRecoveryPayloadInRomfs = false;

    bool hardwareValidated = false;
    std::string rebootRouteNote;
};

struct PlanEntry {
    std::string destRelPath;        // Normalized relative path on SD (no leading '/')
    std::string stagingRelPath;     // Relative path inside tx/staging/ (empty for Delete/Quarantine)
    std::string backupRelPath;      // Relative path inside tx/backup/ (empty if !existedBefore)
    PlanAction action = PlanAction::Replace;
    bool existedBefore = false;
    std::string oldSha256;          // Empty if !existedBefore
    std::string newSha256;          // Empty if Delete/Quarantine
    uint64_t oldSize = 0;
    uint64_t newSize = 0;
    std::string stage;              // "quarantine", "normal", "boot_critical", "test_ini"
    bool isBootCritical = false;
};

struct MigrationPlan {
    int schemaVersion = 1;
    std::string txId;
    PackOperationDescriptor descriptor;
    std::string detectedHosVersion;
    std::string detectedSourcePack;
    std::string emummcIniSha256;
    std::string emummcTypeStr;
    std::string emummcNintendoPath;
    std::string testBootIniRelPath;     // e.g. "bootloader/ini/fns_test_emummc.ini"
    std::string testBootSectionName;    // e.g. "FNS - Testar emuMMC"
    std::string expectedPackage3Sha256;
    std::string expectedFuseeSha256;
    std::string expectedEmbeddedFuseeSha256;
    std::string expectedStratosphereSha256;
    std::string expectedTestIniSha256;
    bool embeddedFuseeVerified = false;
    std::vector<PlanEntry> entries;
    std::string planSha256;
};

struct JournalState {
    int schemaVersion = 1;
    std::string txId;
    uint64_t seq = 0;
    MigrationPhase phase = MigrationPhase::None;
    std::string planSha256;
    int currentEntryIndex = -1;     // Entry currently in-flight (intent recorded before mutation)
    std::string currentOp;          // "prepare", "apply_entry", "write_test_ini", "audit", "restore_entry", etc.
    std::string currentTargetPath;
    std::vector<std::string> completedApplyPaths;
    std::vector<std::string> completedRestorePaths;
    std::string lastErrorCode;
    std::string lastErrorMessage;
    std::string restoreOutcome;
    std::string checksumSha256;     // SHA-256 of canonical journal body (excluding checksum field)
};

struct MigrationResult {
    bool ok = false;
    bool cancelled = false;
    MigrationPhase resultingPhase = MigrationPhase::None;
    long httpStatus = 0;
    int curlCode = 0;
    std::string errorCode;
    std::string summary;
    std::string detail;
    std::string recommendedAction;
    std::string txId;
    std::string logPath;
    std::string expectedHash;
    std::string observedHash;
    std::string failedOperation;
    std::string restoreOutcome;
};

struct ProgressCallbacks {
    std::function<void(int current, int total, const std::string& phase)> onProgress;
    std::function<bool()> shouldCancel;
    std::function<void()> onYield;
};

// Optional deterministic fault injection for automated tests (never enabled in production).
struct FaultInjector {
    bool simulateNoSpace = false;
    bool simulatePartialWrite = false;
    bool simulateSyncFailure = false;
    bool simulateRenameFailure = false;
    bool simulateBackupFailure = false;
    bool simulateIniWriteFailure = false;
    int crashBeforeMutateAtEntry = -1;    // Simulate power loss AFTER journal intent, BEFORE file write
    int crashMidApplyAtEntry = -1;        // Simulate power loss mid-apply after N entries
    int crashMidRestoreAtEntry = -1;      // Simulate power loss mid-restore after N entries
    std::string failOnPathContains;
    bool allowApplyOverrideForTests = false; // ONLY for automated test harnesses on temp dirs!
};

}  // namespace migration
