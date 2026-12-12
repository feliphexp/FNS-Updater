#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pkg3 {

struct ContentComponent {
    std::string name;
    uint32_t offset = 0;
    uint32_t size = 0;
    uint8_t type = 0;
    uint8_t flags = 0;
    std::string sha256;
};

struct Package3Info {
    bool valid = false;
    std::string errorCode;
    std::string errorMessage;

    uint64_t fileSize = 0;
    std::string fileSha256;

    uint32_t fss0Offset = 0;
    uint32_t totalSize = 0;
    uint32_t contentHeaderOffset = 0;
    uint32_t numContentHeaders = 0;

    uint32_t supportedHosRaw = 0;
    uint32_t amsVersionRaw = 0;
    std::string supportedHosStr;
    std::string amsVersionStr;

    bool hasEmbeddedFusee = false;
    uint32_t embeddedFuseeOffset = 0;
    uint32_t embeddedFuseeSize = 0;
    std::string embeddedFuseeSha256;

    std::vector<ContentComponent> components;
};

struct BootPairVerification {
    bool ok = false;
    std::string errorCode;       // "", "PACKAGE3_UNREADABLE", "FUSEE_MISSING", "PAIR_MISMATCH"
    std::string errorMessage;
    std::string recommendedAction;

    Package3Info package3;
    bool fuseePresent = false;
    uint64_t fuseeSize = 0;
    std::string fuseeSha256;
    bool embeddedFuseeMatchesExternal = false;
};

struct HekateBootEntry {
    bool found = false;
    std::string sectionName;
    std::string pkg3Path;             // Value of pkg3= or fss0=
    std::string payloadPath;          // Value of payload=
    bool emummcForce = false;
    bool emummcForceDisable = false;
    bool stock = false;
    std::string kip1;
    std::string rawSection;
};

struct HekateIniGlobalConfig {
    bool found = false;
    int autoboot = 0;
    int autobootList = 0;
};

struct BootEntryAudit {
    bool ok = false;
    std::string errorCode;
    std::string errorMessage;
    std::string recommendedAction;
    HekateBootEntry entry;
    BootPairVerification pair;
    std::string observedTestIniSha256;
};

// Le e valida a estrutura PK31 + FSS0 + tabela de componentes de atmosphere/package3,
// incluindo bounds check estrito e SHA-256 do arquivo inteiro e do componente embutido "fusee".
Package3Info inspectPackage3File(const std::string& package3Path);

// Valida o par package3 + fusee.bin (e compara o SHA-256 do fusee embutido no PK31 com o externo
// quando requireIdenticalEmbeddedFusee == true).
BootPairVerification verifyFuseePackage3Pair(
    const std::string& package3Path,
    const std::string& fuseePath,
    bool requireIdenticalEmbeddedFusee,
    bool fuseeOptional = false);

// Analisa uma secao [sectionName] de um arquivo INI do Hekate.
HekateBootEntry parseHekateBootEntry(const std::string& iniPath, const std::string& sectionName);

// Analisa [config] de um hekate_ipl.ini (para detectar autoboot).
HekateIniGlobalConfig parseHekateGlobalConfig(const std::string& iniPath);

// Valida a entrada de boot de teste no disco (seja pkg3= ou payload=), exigindo que o arquivo
// referenciado exista, bata o SHA-256 esperado e cumpra a garantia de emuMMC / par fusee+package3.
BootEntryAudit auditResolvedBootEntry(
    const std::string& rootPath,
    const std::string& iniRelPath,
    const std::string& sectionName,
    const std::string& expectedPackage3Sha256,
    const std::string& expectedFuseeSha256,
    bool requireIdenticalEmbeddedFusee,
    bool requireEmummcForce);

std::string formatPackedVersion(uint32_t packed);
int compareVersions(uint32_t aMajor, uint32_t aMinor, uint32_t aMicro,
                    uint32_t bMajor, uint32_t bMinor, uint32_t bMicro);

}  // namespace pkg3
