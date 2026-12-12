#pragma once

constexpr int ON = 1;
constexpr int OFF = 0;

#include <cstdint>
#include <json.hpp>
#include <string>
#include <utility>
#include <vector>

namespace download {

    struct StrictHttpResult {
        bool ok = false;
        bool cancelled = false;
        long httpCode = 0;
        int curlCode = 0;
        std::string effectiveUrl;
        std::string errorCode;
        std::string errorMessage;
        uint64_t bytesWritten = 0;
        std::string observedSha256;
    };

    // Validadores estritos para o fluxo de pacotes CFW (HTTPS + host GitHub/CDN + CA bundle)
    bool isAllowedGitHubHttpsUrl(const std::string& url, std::string& reasonOut, bool allowLocalhostForTests = false);
    bool validateCaBundlePath(const std::string& caBundlePath, std::string& errorOut);

    // Requisicoes estritas com CURLOPT_SSL_VERIFYPEER=1L, CURLOPT_SSL_VERIFYHOST=2L, CA bundle em ROMFS,
    // redirecionamentos HTTPS validados passo-a-passo e propagacao explicita de cURL/HTTP.
    StrictHttpResult strictGetPage(
        const std::string& url,
        std::string& resBody,
        const std::vector<std::string>& headers = {},
        const std::string& caBundlePath = "romfs:/certs/cacert.pem",
        bool allowLocalhostForTests = false);

    StrictHttpResult strictGetJson(
        const std::string& url,
        nlohmann::ordered_json& resJson,
        const std::vector<std::string>& headers = {},
        const std::string& caBundlePath = "romfs:/certs/cacert.pem",
        bool allowLocalhostForTests = false);

    StrictHttpResult strictHeadContentLength(
        const std::string& url,
        uint64_t& contentLengthOut,
        const std::string& caBundlePath = "romfs:/certs/cacert.pem",
        bool allowLocalhostForTests = false);

    // Baixa asset autenticado para partPath (removendo .part antigo), verifica todas as escritas,
    // flush/fsync/close, tamanho exato e SHA-256 antes de renomear atomicamente para finalPath.
    StrictHttpResult strictDownloadVerifiedAsset(
        const std::string& url,
        const std::string& partPath,
        const std::string& finalPath,
        uint64_t expectedBytes,
        const std::string& expectedSha256Lower,
        const std::string& caBundlePath = "romfs:/certs/cacert.pem",
        bool allowLocalhostForTests = false,
        uint64_t freeSpaceOverrideBytes = 0);

    // APIs legadas mantidas para abas nao-CFW (Homebrews FNS, Cheats, Saves, Nextendo, etc.)
    long downloadFile(const std::string& url, std::vector<std::uint8_t>& res, const std::string& output = "", int api = OFF);
    long downloadFile(const std::string& url, const std::string& output = "", int api = OFF);
    long downloadFileFaster(const nlohmann::ordered_json& json, std::vector<std::uint8_t>& res, const std::string& output = "", int api = OFF);
    long downloadFileFaster(const nlohmann::ordered_json& json, const std::string& output = "", int api = OFF);
    std::vector<std::pair<std::string, std::string>> getLinks(const std::string& url);
    std::vector<std::pair<std::string, std::string>> getLinksFromJson(const nlohmann::ordered_json& json_object);
    std::string fetchTitle(const std::string& url);
    long downloadPage(const std::string& url, std::string& res, const std::vector<std::string>& headers = {}, const std::string& body = "");
    long getRequest(const std::string& url, nlohmann::ordered_json& res, const std::vector<std::string>& headers = {}, const std::string& body = "");
    std::vector<std::pair<std::string, std::string>> getLinksFromGitHubReleases(std::string& url, int max);
}  // namespace download
