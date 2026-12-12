#include "boot_profiles.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

#include "constants.hpp"
#include "crypto_sha256.hpp"
#include "download.hpp"
#include "package3_verify.hpp"

#ifdef __SWITCH__
#include <switch.h>
#include "current_cfw.hpp"
#endif

namespace migration {

namespace {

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

std::string normalizeRel(std::string p)
{
    std::replace(p.begin(), p.end(), '\\', '/');
    while (!p.empty() && p.front() == '/') p.erase(p.begin());
    while (!p.empty() && p.back() == '/') p.pop_back();
    return p;
}

std::string joinRootRel(const std::string& root, const std::string& rel)
{
    std::string b = root;
    while (b.size() > 1 && b.back() == '/') b.pop_back();
    std::string r = normalizeRel(rel);
    if (b.empty() || b == "/") return "/" + r;
    if (r.empty()) return b;
    return b + "/" + r;
}

bool fileExists(const std::string& p)
{
    struct stat st{};
    return stat(p.c_str(), &st) == 0 && !S_ISDIR(st.st_mode);
}

bool isAllDigits(const std::string& s)
{
    if (s.empty()) return false;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
    }
    return true;
}

bool hasPrefixPath(const std::string& lowerPath, const std::string& lowerPrefix)
{
    if (lowerPath == lowerPrefix) return true;
    if (lowerPath.size() > lowerPrefix.size() &&
        lowerPath.compare(0, lowerPrefix.size(), lowerPrefix) == 0 &&
        lowerPath[lowerPrefix.size()] == '/') {
        return true;
    }
    return false;
}

std::string stripLeadingV(const std::string& tag)
{
    if (tag.size() > 1 && (tag[0] == 'v' || tag[0] == 'V')) {
        return tag.substr(1);
    }
    return tag;
}

}  // namespace

const std::vector<BootProfile>& getVerifiedBootProfiles()
{
    static const std::vector<BootProfile> profiles = {
        BootProfile{
            /*profileId=*/"fns-pack-1.0.0-ams-1.12.3-pkg3",
            /*packKind=*/PackKind::FNSPack,
            /*repo=*/"feliphexp/FNS-Pack",
            /*supportedTag=*/"1.0.0-AMS-1.12.3",
            /*expectedAssetName=*/"FNS-Pack-1.0.0-AMS-1.12.3.zip",
            /*referenceZipSha256=*/"",
            /*expectedAmsVersion=*/"1.12.3",
            /*maxHosMajor=*/23,
            /*maxHosMinor=*/6,
            /*maxHosMicro=*/0,
            /*testBootRoute=*/BootRouteKind::Pkg3EmummcForce,
            /*requireIdenticalEmbeddedFusee=*/true,
            /*forbid8gbVariantMix=*/true,
            /*requiresAdaptedHekateAbove2350=*/true,
            /*adaptedUpdateBinSha256=*/"d8cd25e8851d5621243dd5f303e3caa3e06a14d02fda0c87849ad611738b7d4c",
            /*adaptedEmummcKipmSha256=*/"a33167321f1796714e990b3422dd701ef35e04b5485bdb2d39c665f25f10f77e",
            /*testIniRelPath=*/FNS_TEST_BOOT_INI_REL,
            /*testSectionName=*/FNS_TEST_BOOT_SECTION,
            /*notes=*/"FNS Pack Oficial 1.0.0-AMS-1.12.3 (AMS 1.12.3 com splash IA 'FNS Pack', Hekate PT-BR v6.5.5, CardsNX v2.2, 90DNS Tester, Exosphere + DNS.MITM, pkg3 + emummcforce=1)."
        },
        BootProfile{
            /*profileId=*/"fns-pack-1.0.0-pkg3",
            /*packKind=*/PackKind::FNSPack,
            /*repo=*/"feliphexp/FNS-Pack",
            /*supportedTag=*/"1.0.0",
            /*expectedAssetName=*/"FNS-Pack-1.0.0.zip",
            /*referenceZipSha256=*/"",
            /*expectedAmsVersion=*/"1.12.3",
            /*maxHosMajor=*/23,
            /*maxHosMinor=*/6,
            /*maxHosMicro=*/0,
            /*testBootRoute=*/BootRouteKind::Pkg3EmummcForce,
            /*requireIdenticalEmbeddedFusee=*/true,
            /*forbid8gbVariantMix=*/true,
            /*requiresAdaptedHekateAbove2350=*/true,
            /*adaptedUpdateBinSha256=*/"d8cd25e8851d5621243dd5f303e3caa3e06a14d02fda0c87849ad611738b7d4c",
            /*adaptedEmummcKipmSha256=*/"a33167321f1796714e990b3422dd701ef35e04b5485bdb2d39c665f25f10f77e",
            /*testIniRelPath=*/FNS_TEST_BOOT_INI_REL,
            /*testSectionName=*/FNS_TEST_BOOT_SECTION,
            /*notes=*/"FNS Pack Oficial v1.0.0 (AMS 1.12.3 com splash IA 'FNS Pack', Hekate PT-BR v6.5.5, CardsNX v2.2, 90DNS Tester, Exosphere + DNS.MITM, pkg3 + emummcforce=1)."
        },
        BootProfile{
            /*profileId=*/"cnx-23.5.0-3-pkg3",
            /*packKind=*/PackKind::CNX,
            /*repo=*/"CostelaCNX/CNX",
            /*supportedTag=*/"23.5.0-3",
            /*expectedAssetName=*/"CNX.23.5.0-3.zip",
            /*referenceZipSha256=*/"c38a8c6d59a7c555d69f8a6388913721237656631e336f6f9800c69c6c3ce4b5",
            /*expectedAmsVersion=*/"1.12.2",
            /*maxHosMajor=*/23,
            /*maxHosMinor=*/5,
            /*maxHosMicro=*/0,
            /*testBootRoute=*/BootRouteKind::Pkg3EmummcForce,
            /*requireIdenticalEmbeddedFusee=*/true,
            /*forbid8gbVariantMix=*/true,
            /*requiresAdaptedHekateAbove2350=*/false,
            /*adaptedUpdateBinSha256=*/"6f1dfc21c8a670f0d90649a85661a1128570f7fb83e299047e8c85cac361c198",
            /*adaptedEmummcKipmSha256=*/"a0154fcbd43dad6ef5d076e5565ed4a8216686aeab89b3107878f33d33a63d22",
            /*testIniRelPath=*/FNS_TEST_BOOT_INI_REL,
            /*testSectionName=*/FNS_TEST_BOOT_SECTION,
            /*notes=*/"Referência CNX 23.5.0-3 (AMS 1.12.2, HOS <= 23.5.0, pkg3 + emummcforce=1, fusee embutido idêntico ao externo)."
        },
        BootProfile{
            /*profileId=*/"kefir-943-pkg3",
            /*packKind=*/PackKind::Kefir,
            /*repo=*/"rashevskyv/kefir",
            /*supportedTag=*/"943",
            /*expectedAssetName=*/"kefir943.zip",
            /*referenceZipSha256=*/"a810a52e9cc2674d8786f49203dc8cf8ce6ad7533a980dc9e1f117d23c1fe2b3",
            /*expectedAmsVersion=*/"1.12.3",
            /*maxHosMajor=*/23,
            /*maxHosMinor=*/6,
            /*maxHosMicro=*/0,
            /*testBootRoute=*/BootRouteKind::Pkg3EmummcForce,
            /*requireIdenticalEmbeddedFusee=*/true,
            /*forbid8gbVariantMix=*/true,
            /*requiresAdaptedHekateAbove2350=*/true,
            /*adaptedUpdateBinSha256=*/"d8cd25e8851d5621243dd5f303e3caa3e06a14d02fda0c87849ad611738b7d4c",
            /*adaptedEmummcKipmSha256=*/"a33167321f1796714e990b3422dd701ef35e04b5485bdb2d39c665f25f10f77e",
            /*testIniRelPath=*/FNS_TEST_BOOT_INI_REL,
            /*testSectionName=*/FNS_TEST_BOOT_SECTION,
            /*notes=*/"Referência Kefir 943 padrão 4GB (AMS 1.12.3, HOS <= 23.6.0, pkg3 + emummcforce=1; não promove hekate_ipl_.ini nem executa TegraExplorer; em HOS > 23.5.0 exige Hekate/emummc.kipm adaptado preparado separadamente)."
        }
    };
    return profiles;
}

const BootProfile* findVerifiedProfile(PackKind kind, const std::string& tag)
{
    std::string normTag = (kind == PackKind::FNSPack) ? stripLeadingV(tag) : tag;
    for (const auto& p : getVerifiedBootProfiles()) {
        if (p.packKind == kind && p.supportedTag == normTag) {
            return &p;
        }
    }
    return nullptr;
}

const BootProfile* findVerifiedProfileById(const std::string& profileId)
{
    for (const auto& p : getVerifiedBootProfiles()) {
        if (p.profileId == profileId) {
            return &p;
        }
    }
    return nullptr;
}

PackOperationDescriptor matchGithubReleaseToDescriptor(
    PackKind kind,
    const nlohmann::ordered_json& releaseObj,
    bool allowLocalhostForTests)
{
    PackOperationDescriptor desc;
    desc.kind = kind;
    desc.repo = (kind == PackKind::FNSPack) ? "feliphexp/FNS-Pack" :
                (kind == PackKind::CNX) ? "CostelaCNX/CNX" :
                (kind == PackKind::Kefir) ? "rashevskyv/kefir" : "";
    desc.supported = false;

    if (kind != PackKind::FNSPack && kind != PackKind::CNX && kind != PackKind::Kefir) {
        desc.blockReason = "Escopo de migração segura suporta apenas FNS-Pack, CNX e Kefir estáveis.";
        return desc;
    }

    if (!releaseObj.is_object()) {
        desc.blockReason = "Objeto de release inválido retornado pela API do GitHub.";
        return desc;
    }

    desc.draft = (releaseObj.contains("draft") && releaseObj["draft"].is_boolean())
        ? releaseObj["draft"].get<bool>() : false;
    desc.prerelease = (releaseObj.contains("prerelease") && releaseObj["prerelease"].is_boolean())
        ? releaseObj["prerelease"].get<bool>() : false;
    desc.tag = (releaseObj.contains("tag_name") && releaseObj["tag_name"].is_string())
        ? trimWs(releaseObj["tag_name"].get<std::string>()) : "";
    desc.releaseBody = (releaseObj.contains("body") && releaseObj["body"].is_string())
        ? releaseObj["body"].get<std::string>() : "";
    std::string relName = (releaseObj.contains("name") && releaseObj["name"].is_string() && !releaseObj["name"].get<std::string>().empty())
        ? releaseObj["name"].get<std::string>()
        : (packKindToString(kind) + " " + desc.tag);
    desc.displayName = relName;

    if (desc.tag.empty()) {
        desc.blockReason = "Release sem tag_name válido.";
        return desc;
    }

    if (desc.draft) {
        desc.blockReason = "Release rascunho (draft) bloqueada: apenas releases estáveis publicadas são aceitas.";
        return desc;
    }
    if (desc.prerelease) {
        desc.blockReason = "Pré-release (" + desc.tag + ") bloqueada: apenas releases estáveis são aceitas.";
        return desc;
    }

    std::string expectedAsset;
    if (kind == PackKind::FNSPack) {
        expectedAsset = "FNS-Pack-" + stripLeadingV(desc.tag) + ".zip";
    }
    else if (kind == PackKind::CNX) {
        expectedAsset = "CNX." + desc.tag + ".zip";
    }
    else {
        if (!isAllDigits(desc.tag)) {
            desc.blockReason = "Tag do Kefir '" + desc.tag + "' não é numérica (esperado kefir<numero>.zip).";
            return desc;
        }
        expectedAsset = "kefir" + desc.tag + ".zip";
    }

    if (!releaseObj.contains("assets") || !releaseObj["assets"].is_array() || releaseObj["assets"].empty()) {
        desc.blockReason = "Release " + desc.tag + " não possui assets publicados.";
        return desc;
    }

    int matchCount = 0;
    const nlohmann::ordered_json* matchedAsset = nullptr;
    for (const auto& asset : releaseObj["assets"]) {
        if (!asset.is_object()) continue;
        if (!asset.contains("name") || !asset["name"].is_string()) continue;
        std::string nm = asset["name"].get<std::string>();
        if (nm == expectedAsset) {
            matchCount++;
            matchedAsset = &asset;
        }
    }

    if (matchCount == 0) {
        desc.blockReason = "Asset esperado '" + expectedAsset + "' não encontrado na release " + desc.tag + ".";
        return desc;
    }
    if (matchCount > 1) {
        desc.blockReason = "Seleção ambígua: múltiplos assets correspondem a '" + expectedAsset + "' na release " + desc.tag + ".";
        return desc;
    }

    const auto& asset = *matchedAsset;
    desc.assetName = expectedAsset;

    if (!asset.contains("id") || !asset["id"].is_number_unsigned()) {
        if (asset.contains("id") && asset["id"].is_number_integer() && asset["id"].get<int64_t>() > 0) {
            desc.assetId = static_cast<uint64_t>(asset["id"].get<int64_t>());
        }
        else {
            desc.blockReason = "Asset '" + expectedAsset + "' sem ID numérico válido.";
            return desc;
        }
    }
    else {
        desc.assetId = asset["id"].get<uint64_t>();
    }

    if (!asset.contains("size") || !asset["size"].is_number() || asset["size"].get<int64_t>() <= 0) {
        desc.blockReason = "Asset '" + expectedAsset + "' sem tamanho válido em bytes.";
        return desc;
    }
    desc.expectedBytes = static_cast<uint64_t>(asset["size"].get<int64_t>());

    if (!asset.contains("browser_download_url") || !asset["browser_download_url"].is_string()) {
        desc.blockReason = "Asset '" + expectedAsset + "' sem browser_download_url.";
        return desc;
    }
    desc.downloadUrl = asset["browser_download_url"].get<std::string>();
    std::string urlReason;
    if (!download::isAllowedGitHubHttpsUrl(desc.downloadUrl, urlReason, allowLocalhostForTests)) {
        desc.blockReason = "URL do asset bloqueada: " + urlReason;
        return desc;
    }

    // Valida digest obrigatorio no formato "sha256:<64 hex>"
    if (!asset.contains("digest") || !asset["digest"].is_string()) {
        desc.blockReason = "Asset '" + expectedAsset + "' sem campo digest SHA-256 autenticado pela API do GitHub.";
        return desc;
    }
    std::string digestField = asset["digest"].get<std::string>();
    if (!crypto::parseApiSha256Digest(digestField, desc.expectedSha256)) {
        desc.blockReason = "Campo digest inválido para '" + expectedAsset + "' (esperado sha256:<64 hex>).";
        return desc;
    }

    // Verifica se a versao/layout pertence a um perfil explicitamente verificado
    const BootProfile* profile = findVerifiedProfile(kind, desc.tag);
    if (!profile) {
        desc.blockReason =
            "Versão/layout '" + packKindToString(kind) + " " + desc.tag +
            "' ainda não está validado nos perfis de migração segura (perfis verificados: FNS-Pack 1.0.0-AMS-1.12.3, CNX 23.5.0-3 e Kefir 943).";
        return desc;
    }

    desc.bootProfileId = profile->profileId;
    desc.bootRoute = profile->testBootRoute;
    desc.supported = true;
    desc.blockReason.clear();
    return desc;
}

EmummcConfigInfo parseEmummcIni(const std::string& rootPath)
{
    EmummcConfigInfo cfg;
    std::string iniPath = joinRootRel(rootPath, "emuMMC/emummc.ini");
    if (!fileExists(iniPath)) {
        cfg.type = EmummcType::None;
        return cfg;
    }

    cfg.iniPresent = true;
    crypto::sha256FileHex(iniPath, cfg.iniSha256);

    std::ifstream in(iniPath);
    if (!in.is_open()) {
        cfg.type = EmummcType::Unknown;
        return cfg;
    }

    std::string line;
    bool inEmummcSection = false;
    while (std::getline(in, line)) {
        std::string t = trimWs(line);
        if (t.empty() || t[0] == ';' || t[0] == '#') continue;
        if (t.front() == '[' && t.back() == ']') {
            std::string sec = toLowerAscii(trimWs(t.substr(1, t.size() - 2)));
            inEmummcSection = (sec == "emummc");
            continue;
        }
        if (!inEmummcSection) continue;

        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string k = toLowerAscii(trimWs(t.substr(0, eq)));
        std::string v = trimWs(t.substr(eq + 1));

        if (k == "enabled") cfg.enabled = (v == "1");
        else if (k == "sector") cfg.sector = v;
        else if (k == "path") cfg.path = v;
        else if (k == "id") cfg.id = v;
        else if (k == "nintendo_path") cfg.nintendoPath = v;
    }

    if (!cfg.enabled) {
        cfg.type = EmummcType::None;
    }
    else if (!cfg.sector.empty() && toLowerAscii(cfg.sector) != "0x0" && cfg.sector != "0") {
        cfg.type = EmummcType::PartitionRaw;
    }
    else if (!cfg.path.empty()) {
        cfg.type = EmummcType::FileBased;
    }
    else {
        cfg.type = EmummcType::Unknown;
    }
    return cfg;
}

PreflightInfo collectPreflightInfo(const std::string& rootPath, const std::string& romfsRecoveryPath)
{
    PreflightInfo info;
    info.hardwareValidated = FNS_MIGRATION_HARDWARE_VALIDATED;
    info.emummc = parseEmummcIni(rootPath);

    std::string pkg3Path = joinRootRel(rootPath, "atmosphere/package3");
    std::string fuseePath = joinRootRel(rootPath, "bootloader/payloads/fusee.bin");
    std::string updatePath = joinRootRel(rootPath, "bootloader/update.bin");
    std::string payloadPath = joinRootRel(rootPath, "payload.bin");
    std::string kipmPath = joinRootRel(rootPath, "bootloader/sys/emummc.kipm");
    std::string hekateIplPath = joinRootRel(rootPath, "bootloader/hekate_ipl.ini");
    std::string recoverySdPath = joinRootRel(rootPath, "bootloader/payloads/fns_recovery.bin");

    info.hasHekateIpl = fileExists(hekateIplPath);
    info.hasPayloadBin = fileExists(payloadPath);
    info.hasUpdateBin = fileExists(updatePath);
    info.hasRecoveryPayloadOnSd = fileExists(recoverySdPath);
    info.hasRecoveryPayloadInRomfs = (!romfsRecoveryPath.empty() && fileExists(romfsRecoveryPath));

    if (fileExists(pkg3Path)) crypto::sha256FileHex(pkg3Path, info.activePackage3Sha256);
    if (fileExists(fuseePath)) crypto::sha256FileHex(fuseePath, info.activeFuseeSha256);
    if (info.hasUpdateBin) crypto::sha256FileHex(updatePath, info.activeUpdateBinSha256);
    if (info.hasPayloadBin) crypto::sha256FileHex(payloadPath, info.activePayloadBinSha256);
    if (fileExists(kipmPath)) crypto::sha256FileHex(kipmPath, info.activeEmummcKipmSha256);

    // Identifica pacote instalado por arquivos reais (sem depender apenas de cnx.txt)
    if (fileExists(joinRootRel(rootPath, "config/fns-pack/manifest.json")) ||
        fileExists(joinRootRel(rootPath, "bootloader/res/bootlogo_fns.bmp"))) {
        info.detectedPack = "FNS-Pack";
    }
    else if (fileExists(joinRootRel(rootPath, "switch/kefir-updater/kefir-updater.nro")) ||
             fileExists(joinRootRel(rootPath, "kefir_version")) ||
             fileExists(joinRootRel(rootPath, "bootloader/bootlogo_kefir.bmp"))) {
        info.detectedPack = "Kefir";
    }
    else if (fileExists(joinRootRel(rootPath, "cnx.txt")) ||
             fileExists(joinRootRel(rootPath, "bootloader/res/bootlogo_atmo_sys.bmp"))) {
        info.detectedPack = "CNX";
    }
    else if (fileExists(pkg3Path)) {
        info.detectedPack = "Atmosphère (outro)";
    }

#ifdef __SWITCH__
    SetSysFirmwareVersion fwVer{};
    if (R_SUCCEEDED(setsysGetFirmwareVersion(&fwVer)) && fwVer.display_version[0] != '\0') {
        info.hosKnown = true;
        info.hosVersionStr = fwVer.display_version;
        info.hosMajor = fwVer.major;
        info.hosMinor = fwVer.minor;
        info.hosMicro = fwVer.micro;
    }

    SetSysProductModel model = SetSysProductModel_Invalid;
    if (R_SUCCEEDED(setsysGetProductModel(&model))) {
        switch (model) {
            case SetSysProductModel_Nx:
                info.productModel = ProductModelKind::EristaV1;
                info.productModelStr = "Switch V1 (Erista)";
                info.rebootRouteNote =
                    "Erista V1: reinício para payload com o console ligado usa reboot_to_payload; "
                    "após desligamento completo pode exigir injetor RCM externo se não houver modchip.";
                break;
            case SetSysProductModel_Copper:
                info.productModel = ProductModelKind::EristaDev;
                info.productModelStr = "Switch V1 Dev";
                info.rebootRouteNote = "Erista Dev: após desligamento completo pode exigir injetor RCM externo.";
                break;
            case SetSysProductModel_Iowa:
                info.productModel = ProductModelKind::MarikoV2;
                info.productModelStr = "Switch V2 (Mariko)";
                info.rebootRouteNote =
                    "Mariko V2: o reinício só chega ao Hekate se o modchip e /payload.bin estiverem intactos; "
                    "o modelo sozinho não confirma o funcionamento do modchip.";
                break;
            case SetSysProductModel_Hoag:
                info.productModel = ProductModelKind::Lite;
                info.productModelStr = "Switch Lite";
                info.rebootRouteNote =
                    "Switch Lite: depende do modchip + /payload.bin intacto para alcançar o Hekate.";
                break;
            case SetSysProductModel_Aula:
                info.productModel = ProductModelKind::OLED;
                info.productModelStr = "Switch OLED";
                info.rebootRouteNote =
                    "Switch OLED: depende do modchip + /payload.bin intacto para alcançar o Hekate.";
                break;
            default:
                info.productModel = ProductModelKind::Unknown;
                info.productModelStr = "Desconhecido";
                info.rebootRouteNote = "Modelo não identificado com segurança.";
                break;
        }
    }

    if (CurrentCfw::running_cfw == CFW::ams) {
        info.runningUnderAms = true;
        std::string ams = CurrentCfw::getAmsInfo();
        if (!ams.empty()) {
            info.amsKnown = true;
            info.amsVersionStr = ams;
            info.runningEmuMmc = (toLowerAscii(ams).find("emu") != std::string::npos);
        }
    }

    if (R_SUCCEEDED(psmInitialize())) {
        u32 pct = 0;
        if (R_SUCCEEDED(psmGetBatteryChargePercentage(&pct)) && pct <= 100) {
            info.batteryKnown = true;
            info.batteryPercent = static_cast<int>(pct);
        }
        PsmChargerType chg = PsmChargerType_Unconnected;
        if (R_SUCCEEDED(psmGetChargerType(&chg))) {
            info.chargerKnown = true;
            info.chargerConnected = (chg != PsmChargerType_Unconnected);
        }
        psmExit();
    }
#else
    info.rebootRouteNote = "Ambiente host (sem hardware Switch conectado).";
#endif

    return info;
}

PreflightCheckResult evaluatePreflight(
    const PreflightInfo& info,
    const BootProfile& profile,
    bool allowApplyOverrideForTests)
{
    PreflightCheckResult res;

    // 1. Escopo obrigatorio: emuMMC existente e ativa
    if (!info.emummc.iniPresent || !info.emummc.enabled || info.emummc.type == EmummcType::None) {
        res.errorCode = "EMUMMC_REQUIRED";
        res.reason = "Escopo bloqueado: nenhuma emuMMC ativa encontrada em /emuMMC/emummc.ini.";
        res.recommendedAction = "Esta migração segura opera somente com uma emuMMC existente (arquivo ou partição).";
        return res;
    }

    if (info.emummc.type == EmummcType::Unknown) {
        res.errorCode = "EMUMMC_UNKNOWN_CONFIG";
        res.reason = "Configuração de /emuMMC/emummc.ini não reconhecida (sem sector nem path válidos).";
        res.recommendedAction = "Verifique /emuMMC/emummc.ini no Hekate antes de tentar migrar.";
        return res;
    }

    // 2. Verifica HOS conhecido e compativel com o perfil
    if (!info.hosKnown) {
        res.errorCode = "HOS_UNKNOWN";
        res.reason = "Versão de HOS desconhecida (falha ao consultar setsysGetFirmwareVersion).";
        res.recommendedAction = "Não é seguro prosseguir sem identificar o HOS instalado.";
        return res;
    }

    if (pkg3::compareVersions(info.hosMajor, info.hosMinor, info.hosMicro,
                              profile.maxHosMajor, profile.maxHosMinor, profile.maxHosMicro) > 0) {
        res.errorCode = "HOS_INCOMPATIBLE";
        res.reason = "HOS instalado (" + info.hosVersionStr + ") é superior ao máximo verificado para o perfil " +
                     profile.profileId + " (" + std::to_string(profile.maxHosMajor) + "." +
                     std::to_string(profile.maxHosMinor) + "." + std::to_string(profile.maxHosMicro) + ").";
        res.recommendedAction = "Aguarde um perfil verificado compatível com seu HOS. Não misture versões para evitar 'Unknown pkg1 version'.";
        return res;
    }

    // 3. Verifica exigencia de bootloader/Hekate adaptado para HOS > 23.5.0 (ex: Kefir 943 em HOS 23.6.0)
    if (profile.requiresAdaptedHekateAbove2350 &&
        pkg3::compareVersions(info.hosMajor, info.hosMinor, info.hosMicro, 23, 5, 0) > 0) {
        bool kipmOk = (!info.activeEmummcKipmSha256.empty() &&
                       info.activeEmummcKipmSha256 == profile.adaptedEmummcKipmSha256);
        bool updateOk = (!info.activeUpdateBinSha256.empty() &&
                         info.activeUpdateBinSha256 == profile.adaptedUpdateBinSha256);
        if (!kipmOk || !updateOk) {
            res.errorCode = "BOOTLOADER_PREP_REQUIRED";
            res.reason =
                "HOS " + info.hosVersionStr + " exige Hekate e bootloader/sys/emummc.kipm adaptados para boot pkg3=. "
                "O número de versão exibido do Hekate sozinho não garante essa compatibilidade, e o FNS-Updater não altera Hekate/Nyx/payload.bin durante a migração.";
            res.recommendedAction =
                "Prepare separadamente um conjunto Hekate/Nyx/emummc.kipm compatível com HOS " + info.hosVersionStr +
                " e confirme que o menu do Hekate abre antes de aplicar esta migração (evita 'Unknown pkg1 version').";
            return res;
        }
    }

    // 4. Verifica se o Hekate atual tem menu disponivel (autoboot aviso)
    if (!info.hasHekateIpl) {
        res.warnings.push_back("bootloader/hekate_ipl.ini não encontrado no microSD; confirme que o Hekate está instalado e acessível.");
    }
    if (!info.hasUpdateBin && !info.hasPayloadBin) {
        res.warnings.push_back("Nem bootloader/update.bin nem payload.bin foram localizados; valide o acesso ao Hekate antes de aplicar.");
    }

    // 5. Checagem de energia antes de preparar/aplicar
    if (!info.batteryKnown) {
        res.warnings.push_back("Nível de bateria desconhecido: conecte o carregador antes de aplicar.");
    }
    else if (info.batteryPercent < 20 && !info.chargerConnected) {
        res.errorCode = "LOW_BATTERY";
        res.reason = "Bateria muito baixa (" + std::to_string(info.batteryPercent) + "%) sem carregador conectado.";
        res.recommendedAction = "Conecte o carregador ou carregue acima de 30% antes de preparar ou aplicar a migração.";
        return res;
    }
    else if (info.batteryPercent < 30 && !info.chargerConnected) {
        res.warnings.push_back("Bateria abaixo de 30% (" + std::to_string(info.batteryPercent) + "%): recomenda-se conectar o carregador.");
    }

    // 6. Rota de teste somente pkg3= + emummcforce=1 validada (nunca payload= sem garantia real de emuMMC)
    if (profile.testBootRoute != BootRouteKind::Pkg3EmummcForce) {
        res.errorCode = "UNSAFE_TEST_BOOT_ROUTE";
        res.reason = "O Hekate ignora emummcforce=1 em entradas payload=; rota de teste bloqueada por segurança.";
        res.recommendedAction = "Use apenas um perfil com rota pkg3= + emummcforce=1 validada.";
        return res;
    }

    // Preparacao (download autenticado + staging + validacao PK31/fusee + plano + backup) e permitida
    res.canPrepare = true;

    // 7. Gate obrigatorio de aplicacao (Spec Intro, Secao 4 e Secao 6):
    // Aplicacao permanece bloqueada enquanto o recuperador compilado nao estiver presente
    // OU a validacao real em console/hardware estiver pendente!
    if (!allowApplyOverrideForTests) {
        if (!info.hasRecoveryPayloadInRomfs && !info.hasRecoveryPayloadOnSd) {
            res.canApply = false;
            res.errorCode = "APPLY_BLOCKED_NO_RECOVERY_BINARY";
            res.reason =
                "Aplicação bloqueada: binário compilado do recuperador offline (fns_recovery.bin) ausente "
                "(requer compilação do app-rcm com devkitARM). Apenas preparação, auditoria e diagnóstico estão liberados.";
            res.recommendedAction =
                "Compile app-rcm com devkitARM para gerar resources/fns_recovery.bin e conclua a validação em console reserva.";
            return res;
        }
        if (!info.hardwareValidated) {
            res.canApply = false;
            res.errorCode = "APPLY_BLOCKED_PENDING_HARDWARE_VALIDATION";
            res.reason =
                "Aplicação bloqueada: combinação de boot e recuperação offline ainda pendentes de validação em hardware real "
                "(Erista V1 e Mariko/OLED/Lite, emuMMC por arquivos e por partição).";
            res.recommendedAction =
                "Use o fluxo de Preparação + Auditoria no cartão de testes e valide a recuperação pelo Hekate em equipamento real antes de habilitar a aplicação.";
            return res;
        }
    }

    res.canApply = true;
    return res;
}

bool isKefir8gbVariantPath(const std::string& relPath)
{
    std::string lo = toLowerAscii(normalizeRel(relPath));
    return hasPrefixPath(lo, "config/8gb") || lo.find("/8gb/") != std::string::npos;
}

bool isProtectedPath(const std::string& relPath, const std::string& selfNroPath)
{
    std::string lo = toLowerAscii(normalizeRel(relPath));
    if (lo.empty()) return true;

    // Dados de usuario, emuMMC, saves, FNS-Updater, transacoes e backup legado
    if (hasPrefixPath(lo, "emummc") ||
        hasPrefixPath(lo, "nintendo") ||
        hasPrefixPath(lo, "emutendo") ||
        hasPrefixPath(lo, "jksv") ||
        hasPrefixPath(lo, "backup") ||
        hasPrefixPath(lo, "_fns_backup_cfw") ||
        hasPrefixPath(lo, "config/fns-updater") ||
        hasPrefixPath(lo, "switch/fns-updater")) {
        return true;
    }

    // Proprio .nro em execucao
    if (!selfNroPath.empty()) {
        std::string selfLo = toLowerAscii(normalizeRel(selfNroPath));
        if (lo == selfLo) return true;
    }

    // Credenciais Tinfoil e patches Nextendo
    if (lo == "switch/tinfoil/credentials.json" ||
        lo == "switch/tinfoil/gdrive.token" ||
        lo == "switch/tinfoil/locations.conf" ||
        lo == "switch/tinfoil/options.json" ||
        hasPrefixPath(lo, "switch/tinfoil/themes") ||
        lo.rfind("atmosphere/exefs_patches/nextendo_", 0) == 0) {
        return true;
    }

    // Logs/erpt do Atmosphere
    if (hasPrefixPath(lo, "atmosphere/erpt_reports") ||
        hasPrefixPath(lo, "atmosphere/fatal_errors") ||
        hasPrefixPath(lo, "atmosphere/crash_reports")) {
        return true;
    }

    // Conjunto Hekate/Nyx, payloads de boot, Stock e recuperador offline (Secao 4.3)
    if (lo == "payload.bin" ||
        lo == "payload.bin.apg" ||
        lo == "boot.dat" ||
        lo == "boot.ini" ||
        lo == "cleaninstall.flag" ||
        lo == "hbmenu.nro" ||
        lo == "atmosphere/reboot_payload.bin" ||
        lo == "bootloader/update.bin" ||
        lo == "bootloader/hekate_ipl.ini" ||
        lo == "bootloader/hekate_ipl_.ini" ||
        lo == "bootloader/nyx.bin" ||
        lo == "bootloader/payloads/fns_recovery.bin" ||
        hasPrefixPath(lo, "bootloader/sys") ||
        hasPrefixPath(lo, "bootloader/res")) {
        return true;
    }

    // Todos os INIs em bootloader/ini/ sao protegidos EXCETO a entrada de teste gerenciada pelo FNS!
    if (hasPrefixPath(lo, "bootloader/ini")) {
        if (lo != toLowerAscii(FNS_TEST_BOOT_INI_REL)) {
            return true;
        }
    }

    return false;
}

bool isAllowedDestinationForProfile(
    const std::string& relPath,
    const BootProfile& profile,
    const std::string& selfNroPath,
    std::string& reasonOut)
{
    std::string norm = normalizeRel(relPath);
    std::string lo = toLowerAscii(norm);

    if (norm.empty()) {
        reasonOut = "Caminho de destino vazio.";
        return false;
    }

    if (profile.forbid8gbVariantMix && isKefir8gbVariantPath(lo)) {
        reasonOut = "Variante 8 GB do Kefir bloqueada no perfil padrão 4 GB: " + norm;
        return false;
    }

    if (isProtectedPath(lo, selfNroPath)) {
        reasonOut = "Caminho protegido pelo FNS-Updater/Hekate: " + norm;
        return false;
    }

    // Lista positiva estrita de destinos permitidos para migracao gerenciada CNX <-> Kefir
    if (lo == "atmosphere/package3" ||
        lo == "atmosphere/stratosphere.romfs" ||
        lo == "bootloader/payloads/fusee.bin" ||
        lo == toLowerAscii(profile.testIniRelPath) ||
        lo == "exosphere.ini" ||
        hasPrefixPath(lo, "atmosphere/config") ||
        hasPrefixPath(lo, "atmosphere/config_templates") ||
        hasPrefixPath(lo, "atmosphere/contents") ||
        hasPrefixPath(lo, "atmosphere/exefs_patches") ||
        hasPrefixPath(lo, "atmosphere/kip_patches") ||
        hasPrefixPath(lo, "atmosphere/kips") ||
        hasPrefixPath(lo, "atmosphere/hosts") ||
        hasPrefixPath(lo, "switch/.overlays") ||
        hasPrefixPath(lo, "warmboot_mariko")) {
        return true;
    }

    if (profile.packKind == PackKind::FNSPack &&
        (hasPrefixPath(lo, "config/fns-pack") ||
         hasPrefixPath(lo, "config/ultrahand") ||
         hasPrefixPath(lo, "switch/cardsnx") ||
         hasPrefixPath(lo, "switch/nxtoggle") ||
         hasPrefixPath(lo, "switch/90dns-tester") ||
         hasPrefixPath(lo, "switch/homenx-video"))) {
        return true;
    }
    if (profile.packKind == PackKind::CNX && lo == "cnx.txt") {
        return true;
    }
    if (profile.packKind == PackKind::Kefir && lo == "kefir_version") {
        return true;
    }

    reasonOut = "Destino fora da lista permitida do perfil " + profile.profileId + ": " + norm;
    return false;
}

bool isAllowedZipEntryForStaging(
    const std::string& relPath,
    bool isDir,
    const BootProfile& profile,
    const std::string& selfNroPath,
    std::string& reasonOut)
{
    (void)isDir;
    std::string norm = normalizeRel(relPath);
    std::string lo = toLowerAscii(norm);

    if (lo.empty()) {
        reasonOut = "Entrada ZIP vazia.";
        return false;
    }

    // FNS-Pack inclui FNS-Updater.nro no ZIP completo para instalacoes limpas no microSD.
    // Durante migracao pelo proprio FNS-Updater, o arquivo pode entrar no staging isolado,
    // mas JAMAIS sobrescreve o executavel em execucao gracas a isProtectedPath() / isAllowedDestinationForProfile().
    bool isFnsPackBundledUpdater =
        (profile.packKind == PackKind::FNSPack && lo == "switch/fns-updater/fns-updater.nro");

    // Bloqueia colisoes vindas do ZIP contra dados do usuario, a propria homebrew e o recuperador!
    if (hasPrefixPath(lo, "emummc") ||
        hasPrefixPath(lo, "nintendo") ||
        hasPrefixPath(lo, "emutendo") ||
        hasPrefixPath(lo, "jksv") ||
        hasPrefixPath(lo, "backup") ||
        hasPrefixPath(lo, "_fns_backup_cfw") ||
        hasPrefixPath(lo, "config/fns-updater") ||
        (!isFnsPackBundledUpdater && hasPrefixPath(lo, "switch/fns-updater")) ||
        lo == "bootloader/payloads/fns_recovery.bin") {
        reasonOut = "ZIP contém colisão proibida com área protegida: " + norm;
        return false;
    }

    if (!isFnsPackBundledUpdater && !selfNroPath.empty() && lo == toLowerAscii(normalizeRel(selfNroPath))) {
        reasonOut = "ZIP tenta colidir com o executável do FNS-Updater: " + norm;
        return false;
    }

    // Demais entradas normais do pacote oficial (ex: bootloader/update.bin, payload.bin, config/8gb/ no Kefir)
    // podem existir no ZIP oficial, mas NAO serao aplicadas no destino real graças a isAllowedDestinationForProfile()!
    (void)profile;
    return true;
}

std::string buildTestBootIniContent(const BootProfile& profile)
{
    std::ostringstream oss;
    oss << "# Gerado pelo FNS-Updater (teste seguro de migracao em emuMMC)\n";
    oss << "# Perfil: " << profile.profileId << "\n";
    oss << "[" << profile.testSectionName << "]\n";
    oss << "pkg3=atmosphere/package3\n";
    oss << "emummcforce=1\n";
    oss << "cal0blank=1\n";
    return oss.str();
}

}  // namespace migration
