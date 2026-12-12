#pragma once

#include <json.hpp>
#include <string>
#include <vector>

#include "migration_types.hpp"

namespace migration {

struct BootProfile {
    std::string profileId;              // e.g. "cnx-23.5.0-3-pkg3", "kefir-943-pkg3"
    PackKind packKind = PackKind::Unknown;
    std::string repo;
    std::string supportedTag;
    std::string expectedAssetName;
    std::string referenceZipSha256;     // Documented reference ZIP digest (optional cross-check)
    std::string expectedAmsVersion;     // e.g. "1.12.2" or "1.12.3"
    uint32_t maxHosMajor = 0;
    uint32_t maxHosMinor = 0;
    uint32_t maxHosMicro = 0;

    BootRouteKind testBootRoute = BootRouteKind::Pkg3EmummcForce;
    bool requireIdenticalEmbeddedFusee = true;
    bool forbid8gbVariantMix = true;
    bool requiresAdaptedHekateAbove2350 = false;
    std::string adaptedUpdateBinSha256;
    std::string adaptedEmummcKipmSha256;

    std::string testIniRelPath;         // "bootloader/ini/fns_test_emummc.ini"
    std::string testSectionName;        // "FNS - Testar emuMMC"
    std::string notes;
};

struct PreflightCheckResult {
    bool canPrepare = false;
    bool canApply = false;
    std::string errorCode;
    std::string reason;
    std::string recommendedAction;
    std::vector<std::string> warnings;
};

// Retorna todos os perfis verificados publicados pelo FNS-Updater.
const std::vector<BootProfile>& getVerifiedBootProfiles();

// Busca um perfil verificado por PackKind + tag (retorna nullptr se desconhecido/nao verificado).
const BootProfile* findVerifiedProfile(PackKind kind, const std::string& tag);

// Busca um perfil verificado pelo profileId (retorna nullptr se desconhecido).
const BootProfile* findVerifiedProfileById(const std::string& profileId);

// Seleciona estritamente um release + asset do GitHub para CNX ou Kefir:
// - Rejeita draft e prerelease
// - Exige nome exato (CNX.<tag>.zip ou kefir<tag>.zip com tag numerica)
// - Exige exatamente 1 asset compativel
// - Exige digest "sha256:<64hex>" valido e tamanho > 0
// - Bloqueia tags/layouts fora dos perfis verificados com blockReason claro
PackOperationDescriptor matchGithubReleaseToDescriptor(
    PackKind kind,
    const nlohmann::ordered_json& releaseObj,
    bool allowLocalhostForTests = false);

// Analisa /emuMMC/emummc.ini a partir de rootPath.
EmummcConfigInfo parseEmummcIni(const std::string& rootPath);

// Coleta diagnostico real do ambiente (HOS, modelo, AMS, emuMMC, bateria/carregador, hashes do bootloader).
// Em ambiente Switch consulta libnx (checando todos os Result); em testes host le do rootPath.
PreflightInfo collectPreflightInfo(const std::string& rootPath, const std::string& romfsRecoveryPath = "romfs:/fns_recovery.bin");

// Valida pre-requisitos de preparacao e aplicacao (incluindo gate de recuperador e validacao em hardware real).
PreflightCheckResult evaluatePreflight(
    const PreflightInfo& info,
    const BootProfile& profile,
    bool allowApplyOverrideForTests = false);

// Politicas de caminho estritas (usadas na inspecao do ZIP, no planejamento, na aplicacao e na restauracao):
// 1) Verifica se um caminho relativo e protegido (jamais sobrescrito, apagado ou colidido).
bool isProtectedPath(const std::string& relPath, const std::string& selfNroPath = "");

// 2) Verifica se um caminho relativo de destino pertence a lista permitida do perfil.
bool isAllowedDestinationForProfile(
    const std::string& relPath,
    const BootProfile& profile,
    const std::string& selfNroPath,
    std::string& reasonOut);

// 3) Verifica se uma entrada do ZIP e segura para ser extraida para o staging isolado da transacao
//    (bloqueia colisoes com dados protegidos de usuario e caminhos fora de escopo perigosos).
bool isAllowedZipEntryForStaging(
    const std::string& relPath,
    bool isDir,
    const BootProfile& profile,
    const std::string& selfNroPath,
    std::string& reasonOut);

// 4) Verifica se o caminho do ZIP pertence a variante 8 GB do Kefir (nunca misturar com a padrao).
bool isKefir8gbVariantPath(const std::string& relPath);

// Gera o conteudo canonico do INI de teste em bootloader/ini/fns_test_emummc.ini (sem autoboot).
std::string buildTestBootIniContent(const BootProfile& profile);

}  // namespace migration
