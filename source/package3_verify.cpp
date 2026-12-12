#include "package3_verify.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

#include "crypto_sha256.hpp"

#ifdef _WIN32
#define PKG3_FSEEK(f, o, w) _fseeki64(f, static_cast<__int64>(o), w)
#define PKG3_FTELL(f) static_cast<int64_t>(_ftelli64(f))
#else
#define PKG3_FSEEK(f, o, w) fseeko(f, static_cast<off_t>(o), w)
#define PKG3_FTELL(f) static_cast<int64_t>(ftello(f))
#endif

namespace pkg3 {

namespace {

inline uint32_t readLe32(const uint8_t* p)
{
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

std::string trimWs(const std::string& s)
{
    size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) b++;
    size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) e--;
    return s.substr(b, e - b);
}

std::string toLowerAscii(std::string s)
{
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

std::string joinRootRel(const std::string& root, const std::string& rel)
{
    std::string b = root;
    while (b.size() > 1 && b.back() == '/') b.pop_back();
    std::string r = rel;
    std::replace(r.begin(), r.end(), '\\', '/');
    while (!r.empty() && r.front() == '/') r.erase(r.begin());
    if (b.empty() || b == "/") return "/" + r;
    if (r.empty()) return b;
    return b + "/" + r;
}

bool hashFileRange(FILE* fp, uint64_t offset, uint64_t length, std::string& hexOut)
{
    if (PKG3_FSEEK(fp, static_cast<int64_t>(offset), SEEK_SET) != 0) return false;
    crypto::Sha256 sha;
    std::vector<uint8_t> buf(64 * 1024);
    uint64_t remaining = length;
    while (remaining > 0) {
        size_t chunk = static_cast<size_t>(std::min<uint64_t>(remaining, buf.size()));
        size_t got = fread(buf.data(), 1, chunk, fp);
        if (got != chunk) return false;
        sha.update(buf.data(), got);
        remaining -= got;
    }
    hexOut = sha.finishHex();
    return true;
}

}  // namespace

std::string formatPackedVersion(uint32_t packed)
{
    uint32_t maj = (packed >> 24) & 0xFFu;
    uint32_t min = (packed >> 16) & 0xFFu;
    uint32_t mic = (packed >> 8) & 0xFFu;
    return std::to_string(maj) + "." + std::to_string(min) + "." + std::to_string(mic);
}

int compareVersions(uint32_t aMajor, uint32_t aMinor, uint32_t aMicro,
                    uint32_t bMajor, uint32_t bMinor, uint32_t bMicro)
{
    if (aMajor != bMajor) return (aMajor < bMajor) ? -1 : 1;
    if (aMinor != bMinor) return (aMinor < bMinor) ? -1 : 1;
    if (aMicro != bMicro) return (aMicro < bMicro) ? -1 : 1;
    return 0;
}

Package3Info inspectPackage3File(const std::string& package3Path)
{
    Package3Info info;

    FILE* fp = fopen(package3Path.c_str(), "rb");
    if (!fp) {
        info.errorCode = "PACKAGE3_UNREADABLE";
        info.errorMessage = "Não foi possível abrir package3 em: " + package3Path;
        return info;
    }

    if (PKG3_FSEEK(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        info.errorCode = "PACKAGE3_UNREADABLE";
        info.errorMessage = "Falha ao obter tamanho de package3.";
        return info;
    }
    int64_t fsz = PKG3_FTELL(fp);
    if (fsz < 0x60) {
        fclose(fp);
        info.errorCode = "PACKAGE3_UNREADABLE";
        info.errorMessage = "package3 truncado ou menor que cabeçalho mínimo PK31/FSS0.";
        return info;
    }
    info.fileSize = static_cast<uint64_t>(fsz);

    // 1. Le cabecalho PK31 (0x20 bytes)
    uint8_t pk31Hdr[0x20];
    if (PKG3_FSEEK(fp, 0, SEEK_SET) != 0 || fread(pk31Hdr, 1, sizeof(pk31Hdr), fp) != sizeof(pk31Hdr)) {
        fclose(fp);
        info.errorCode = "PACKAGE3_UNREADABLE";
        info.errorMessage = "Falha de leitura do cabeçalho PK31.";
        return info;
    }
    if (std::memcmp(pk31Hdr, "PK31", 4) != 0) {
        fclose(fp);
        info.errorCode = "PACKAGE3_UNREADABLE";
        info.errorMessage = "Assinatura PK31 inválida em package3 (arquivo corrompido ou formato desconhecido).";
        return info;
    }

    uint32_t fss0Offset = readLe32(pk31Hdr + 0x04);
    if (fss0Offset < 0x20u || static_cast<uint64_t>(fss0Offset) + 0x20ULL > info.fileSize) {
        fclose(fp);
        info.errorCode = "PACKAGE3_UNREADABLE";
        info.errorMessage = "Offset FSS0 fora dos limites de package3.";
        return info;
    }
    info.fss0Offset = fss0Offset;

    // 2. Le cabecalho FSS0 (0x20 bytes)
    uint8_t fss0Hdr[0x20];
    if (PKG3_FSEEK(fp, static_cast<int64_t>(fss0Offset), SEEK_SET) != 0 ||
        fread(fss0Hdr, 1, sizeof(fss0Hdr), fp) != sizeof(fss0Hdr)) {
        fclose(fp);
        info.errorCode = "PACKAGE3_UNREADABLE";
        info.errorMessage = "Falha de leitura do cabeçalho FSS0 em package3.";
        return info;
    }
    if (std::memcmp(fss0Hdr, "FSS0", 4) != 0) {
        fclose(fp);
        info.errorCode = "PACKAGE3_UNREADABLE";
        info.errorMessage = "Assinatura FSS0 inválida em package3.";
        return info;
    }

    uint32_t totalSize = readLe32(fss0Hdr + 0x04);
    uint32_t contentHeaderOffset = readLe32(fss0Hdr + 0x0C);
    uint32_t numContentHeaders = readLe32(fss0Hdr + 0x10);
    uint32_t supportedHosRaw = readLe32(fss0Hdr + 0x14);
    uint32_t amsVersionRaw = readLe32(fss0Hdr + 0x18);

    if (totalSize < fss0Offset + 0x20u || static_cast<uint64_t>(totalSize) > info.fileSize) {
        fclose(fp);
        info.errorCode = "PACKAGE3_UNREADABLE";
        info.errorMessage = "Tamanho total FSS0 inválido ou maior que o arquivo package3.";
        return info;
    }
    if (numContentHeaders == 0 || numContentHeaders > 64) {
        fclose(fp);
        info.errorCode = "PACKAGE3_UNREADABLE";
        info.errorMessage = "Número de componentes FSS0 fora do intervalo esperado (" +
                            std::to_string(numContentHeaders) + ").";
        return info;
    }
    uint64_t tableBytes = static_cast<uint64_t>(numContentHeaders) * 0x20ULL;
    if (contentHeaderOffset < fss0Offset + 0x20u ||
        static_cast<uint64_t>(contentHeaderOffset) + tableBytes > static_cast<uint64_t>(totalSize) ||
        static_cast<uint64_t>(contentHeaderOffset) + tableBytes > info.fileSize) {
        fclose(fp);
        info.errorCode = "PACKAGE3_UNREADABLE";
        info.errorMessage = "Tabela de componentes FSS0 excede os limites de package3.";
        return info;
    }

    info.totalSize = totalSize;
    info.contentHeaderOffset = contentHeaderOffset;
    info.numContentHeaders = numContentHeaders;
    info.supportedHosRaw = supportedHosRaw;
    info.amsVersionRaw = amsVersionRaw;
    info.supportedHosStr = formatPackedVersion(supportedHosRaw);
    info.amsVersionStr = formatPackedVersion(amsVersionRaw);

    // 3. Le todas as entradas da tabela de componentes (0x20 bytes cada)
    std::vector<uint8_t> table(static_cast<size_t>(tableBytes));
    if (PKG3_FSEEK(fp, static_cast<int64_t>(contentHeaderOffset), SEEK_SET) != 0 ||
        fread(table.data(), 1, table.size(), fp) != table.size()) {
        fclose(fp);
        info.errorCode = "PACKAGE3_UNREADABLE";
        info.errorMessage = "Falha de leitura da tabela de componentes FSS0.";
        return info;
    }

    info.components.reserve(numContentHeaders);
    for (uint32_t i = 0; i < numContentHeaders; ++i) {
        const uint8_t* ent = table.data() + static_cast<size_t>(i) * 0x20u;
        uint32_t cOff = readLe32(ent + 0x00);
        uint32_t cSize = readLe32(ent + 0x04);
        uint8_t cType = ent[0x08];
        uint8_t cFlags = ent[0x09];

        // Bounds check estrito sem overflow
        if (cOff > totalSize || cSize > totalSize - cOff ||
            static_cast<uint64_t>(cOff) + static_cast<uint64_t>(cSize) > info.fileSize) {
            fclose(fp);
            info.errorCode = "PACKAGE3_UNREADABLE";
            info.errorMessage = "Componente FSS0 #" + std::to_string(i) + " com offset/tamanho fora dos limites.";
            return info;
        }

        char nameBuf[17];
        std::memcpy(nameBuf, ent + 0x10, 16);
        nameBuf[16] = '\0';
        std::string compName(nameBuf);

        ContentComponent comp;
        comp.name = compName;
        comp.offset = cOff;
        comp.size = cSize;
        comp.type = cType;
        comp.flags = cFlags;

        if (toLowerAscii(compName) == "fusee") {
            if (cSize == 0) {
                fclose(fp);
                info.errorCode = "PACKAGE3_UNREADABLE";
                info.errorMessage = "Componente embutido 'fusee' dentro de package3 tem tamanho zero.";
                return info;
            }
            if (!hashFileRange(fp, cOff, cSize, comp.sha256)) {
                fclose(fp);
                info.errorCode = "PACKAGE3_UNREADABLE";
                info.errorMessage = "Falha ao ler/calcular SHA-256 do componente 'fusee' embutido em package3.";
                return info;
            }
            info.hasEmbeddedFusee = true;
            info.embeddedFuseeOffset = cOff;
            info.embeddedFuseeSize = cSize;
            info.embeddedFuseeSha256 = comp.sha256;
        }

        info.components.push_back(std::move(comp));
    }

    // 4. Calcula SHA-256 completo do package3 em streaming
    if (!hashFileRange(fp, 0, info.fileSize, info.fileSha256)) {
        fclose(fp);
        info.errorCode = "PACKAGE3_UNREADABLE";
        info.errorMessage = "Falha ao calcular SHA-256 completo de package3.";
        return info;
    }

    fclose(fp);
    info.valid = true;
    return info;
}

BootPairVerification verifyFuseePackage3Pair(
    const std::string& package3Path,
    const std::string& fuseePath,
    bool requireIdenticalEmbeddedFusee,
    bool fuseeOptional)
{
    BootPairVerification res;
    res.package3 = inspectPackage3File(package3Path);
    if (!res.package3.valid) {
        res.errorCode = "PACKAGE3_UNREADABLE";
        res.errorMessage = res.package3.errorMessage;
        res.recommendedAction = "Rebaixe o pacote autenticado ou restaure o pacote anterior pelo recuperador no Hekate.";
        return res;
    }

    // Verifica se fusee.bin existe
    struct stat st{};
    bool fuseeExists = (!fuseePath.empty() && stat(fuseePath.c_str(), &st) == 0 && !S_ISDIR(st.st_mode));
    if (!fuseeExists) {
        if (fuseeOptional) {
            res.ok = true;
            return res;
        }
        res.errorCode = "FUSEE_MISSING";
        res.errorMessage = "bootloader/payloads/fusee.bin ausente no pacote/destino: " + fuseePath;
        res.recommendedAction = "Não tente iniciar via Fusée. Use o par do mesmo ZIP autenticado ou restaure o pacote anterior pelo Hekate.";
        return res;
    }

    if (!crypto::sha256FileHex(fuseePath, res.fuseeSha256, &res.fuseeSize) || res.fuseeSize == 0) {
        res.errorCode = "FUSEE_MISSING";
        res.errorMessage = "bootloader/payloads/fusee.bin ilegível ou vazio: " + fuseePath;
        res.recommendedAction = "Restaure o pacote anterior pelo recuperador no Hekate ou reprepare a migração com o ZIP autenticado.";
        return res;
    }
    res.fuseePresent = true;

    if (requireIdenticalEmbeddedFusee) {
        if (!res.package3.hasEmbeddedFusee) {
            res.errorCode = "PAIR_MISMATCH";
            res.errorMessage = "package3 não contém componente 'fusee' embutido para validação do par.";
            res.recommendedAction = "Use um perfil suportado ou restaure o pacote anterior pelo Hekate.";
            return res;
        }

        res.embeddedFuseeMatchesExternal = (res.fuseeSha256 == res.package3.embeddedFuseeSha256);
        if (!res.embeddedFuseeMatchesExternal) {
            res.errorCode = "PAIR_MISMATCH";
            res.errorMessage =
                "Par fusee.bin/package3 incompatível (causaria 'Incorrect fusee version!'). "
                "fusee externo=" + res.fuseeSha256.substr(0, 16) +
                "... difere do fusee embutido em package3=" + res.package3.embeddedFuseeSha256.substr(0, 16) + "...";
            res.recommendedAction =
                "Erro evitado: 'Incorrect fusee version!'. Use fusee.bin e atmosphere/package3 do MESMO ZIP e mesma variante (não misture 8 GB com padrão) ou restaure o pacote anterior pelo Hekate.";
            return res;
        }
    }

    res.ok = true;
    return res;
}

HekateBootEntry parseHekateBootEntry(const std::string& iniPath, const std::string& sectionName)
{
    HekateBootEntry entry;
    std::ifstream in(iniPath);
    if (!in.is_open()) return entry;

    std::string targetLower = toLowerAscii(trimWs(sectionName));
    std::string currentSection;
    bool inside = false;
    std::string line;

    while (std::getline(in, line)) {
        std::string trimmed = trimWs(line);
        if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#' || trimmed[0] == '{') {
            continue;
        }
        if (trimmed.front() == '[' && trimmed.back() == ']' && trimmed.size() >= 2) {
            currentSection = trimWs(trimmed.substr(1, trimmed.size() - 2));
            if (inside) break;  // Saiu da secao alvo
            if (toLowerAscii(currentSection) == targetLower) {
                inside = true;
                entry.found = true;
                entry.sectionName = currentSection;
            }
            continue;
        }
        if (!inside) continue;

        entry.rawSection += trimmed + "\n";
        size_t eq = trimmed.find('=');
        if (eq == std::string::npos) continue;

        std::string key = toLowerAscii(trimWs(trimmed.substr(0, eq)));
        std::string val = trimWs(trimmed.substr(eq + 1));

        if (key == "pkg3" || key == "fss0") {
            entry.pkg3Path = val;
        }
        else if (key == "payload") {
            entry.payloadPath = val;
        }
        else if (key == "emummcforce") {
            entry.emummcForce = (val == "1");
        }
        else if (key == "emummc_force_disable") {
            entry.emummcForceDisable = (val == "1");
        }
        else if (key == "stock") {
            entry.stock = (val == "1");
        }
        else if (key == "kip1") {
            entry.kip1 = val;
        }
    }
    return entry;
}

HekateIniGlobalConfig parseHekateGlobalConfig(const std::string& iniPath)
{
    HekateIniGlobalConfig cfg;
    std::ifstream in(iniPath);
    if (!in.is_open()) return cfg;

    bool inside = false;
    std::string line;
    while (std::getline(in, line)) {
        std::string trimmed = trimWs(line);
        if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#' || trimmed[0] == '{') continue;
        if (trimmed.front() == '[' && trimmed.back() == ']') {
            std::string sec = toLowerAscii(trimWs(trimmed.substr(1, trimmed.size() - 2)));
            if (inside) break;
            if (sec == "config") {
                inside = true;
                cfg.found = true;
            }
            continue;
        }
        if (!inside) continue;
        size_t eq = trimmed.find('=');
        if (eq == std::string::npos) continue;
        std::string key = toLowerAscii(trimWs(trimmed.substr(0, eq)));
        std::string val = trimWs(trimmed.substr(eq + 1));
        try {
            if (key == "autoboot") cfg.autoboot = std::stoi(val);
            else if (key == "autoboot_list") cfg.autobootList = std::stoi(val);
        }
        catch (...) {
        }
    }
    return cfg;
}

BootEntryAudit auditResolvedBootEntry(
    const std::string& rootPath,
    const std::string& iniRelPath,
    const std::string& sectionName,
    const std::string& expectedPackage3Sha256,
    const std::string& expectedFuseeSha256,
    bool requireIdenticalEmbeddedFusee,
    bool requireEmummcForce)
{
    BootEntryAudit audit;
    std::string iniFullPath = joinRootRel(rootPath, iniRelPath);

    if (!crypto::sha256FileHex(iniFullPath, audit.observedTestIniSha256)) {
        audit.errorCode = "INI_MISSING";
        audit.errorMessage = "Arquivo INI de teste ausente ou ilegível: " + iniRelPath;
        audit.recommendedAction = "Restaure o pacote anterior pelo recuperador no Hekate.";
        return audit;
    }

    audit.entry = parseHekateBootEntry(iniFullPath, sectionName);
    if (!audit.entry.found) {
        audit.errorCode = "INI_SECTION_MISSING";
        audit.errorMessage = "Seção [" + sectionName + "] não encontrada em " + iniRelPath;
        audit.recommendedAction = "Restaure o pacote anterior pelo recuperador no Hekate.";
        return audit;
    }

    if (audit.entry.emummcForceDisable || audit.entry.stock) {
        audit.errorCode = "EMUMMC_POLICY_VIOLATION";
        audit.errorMessage = "Entrada de teste aponta para Stock ou desativa emuMMC (emummc_force_disable=1).";
        audit.recommendedAction = "Bloqueado para proteger a sysMMC. Restaure o pacote anterior.";
        return audit;
    }

    bool usesPkg3 = !audit.entry.pkg3Path.empty();
    bool usesPayload = !audit.entry.payloadPath.empty();

    if (!usesPkg3 && !usesPayload) {
        audit.errorCode = "INI_INVALID_TARGET";
        audit.errorMessage = "Entrada [" + sectionName + "] não define pkg3= nem payload=.";
        audit.recommendedAction = "Restaure o pacote anterior pelo recuperador no Hekate.";
        return audit;
    }

    if (usesPkg3) {
        if (requireEmummcForce && !audit.entry.emummcForce) {
            audit.errorCode = "EMUMMC_FORCE_MISSING";
            audit.errorMessage = "Entrada pkg3= sem emummcforce=1 (risco de iniciar sysMMC).";
            audit.recommendedAction = "Bloqueado para proteger a sysMMC. Restaure o pacote anterior.";
            return audit;
        }
        std::string pkg3Full = joinRootRel(rootPath, audit.entry.pkg3Path);
        std::string fuseeFull = expectedFuseeSha256.empty()
            ? ""
            : joinRootRel(rootPath, "bootloader/payloads/fusee.bin");

        audit.pair = verifyFuseePackage3Pair(
            pkg3Full,
            fuseeFull,
            requireIdenticalEmbeddedFusee && !expectedFuseeSha256.empty(),
            expectedFuseeSha256.empty());

        if (!audit.pair.ok) {
            audit.errorCode = audit.pair.errorCode;
            audit.errorMessage = audit.pair.errorMessage;
            audit.recommendedAction = audit.pair.recommendedAction;
            return audit;
        }
    }
    else {
        // Rota payload= (ex: payload=bootloader/payloads/fusee.bin)
        std::string payloadFull = joinRootRel(rootPath, audit.entry.payloadPath);
        std::string pkg3Full = joinRootRel(rootPath, "atmosphere/package3");
        audit.pair = verifyFuseePackage3Pair(pkg3Full, payloadFull, requireIdenticalEmbeddedFusee, false);
        if (!audit.pair.ok) {
            audit.errorCode = audit.pair.errorCode;
            audit.errorMessage = audit.pair.errorMessage;
            audit.recommendedAction = audit.pair.recommendedAction;
            return audit;
        }
    }

    if (!expectedPackage3Sha256.empty() &&
        audit.pair.package3.fileSha256 != crypto::toLowerHex(expectedPackage3Sha256)) {
        audit.errorCode = "PACKAGE3_HASH_MISMATCH";
        audit.errorMessage =
            "SHA-256 de atmosphere/package3 no destino (" + audit.pair.package3.fileSha256.substr(0, 16) +
            "...) difere do esperado (" + expectedPackage3Sha256.substr(0, 16) + "...).";
        audit.recommendedAction =
            "Detectado package3 divergente (mesmo com tamanho igual de 8.388.608 bytes). Boot de teste bloqueado; acione restauração.";
        return audit;
    }

    if (!expectedFuseeSha256.empty()) {
        if (!audit.pair.fuseePresent ||
            audit.pair.fuseeSha256 != crypto::toLowerHex(expectedFuseeSha256)) {
            audit.errorCode = "FUSEE_HASH_MISMATCH";
            audit.errorMessage =
                "SHA-256 de fusee.bin no destino difere do esperado pelo plano.";
            audit.recommendedAction =
                "Boot de teste bloqueado para evitar 'Incorrect fusee version!'. Restaure o pacote anterior.";
            return audit;
        }
    }

    audit.ok = true;
    return audit;
}

}  // namespace pkg3
