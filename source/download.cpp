#include "download.hpp"

#include <curl/curl.h>
#include <errno.h>
#include <math.h>
#include <mbedtls/base64.h>
#include <switch.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <regex>
#include <string>
#include <thread>

#include "crypto_sha256.hpp"
#include "fs.hpp"
#include "progress_event.hpp"
#include "utils.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

constexpr const char API_AGENT[] = "FNS-Updater";
constexpr int _1MiB = 0x100000;

using json = nlohmann::json;

namespace download {

    namespace {

        std::chrono::_V2::steady_clock::time_point time_old;
        double dlold;

        typedef struct
        {
            char* memory;
            size_t size;
        } MemoryStruct_t;

        typedef struct
        {
            u_int8_t* data;
            size_t data_size;
            u_int64_t offset;
            FILE* out;
            Aes128CtrContext* aes;
        } ntwrk_struct_t;

        static size_t WriteMemoryCallback(void* contents, size_t size, size_t num_files, void* userp)
        {
            if (ProgressEvent::instance().getInterupt()) {
                return 0;
            }
            ntwrk_struct_t* data_struct = (ntwrk_struct_t*)userp;
            size_t realsize = size * num_files;

            if (realsize + data_struct->offset >= data_struct->data_size) {
                if (data_struct->out) {
                    fwrite(data_struct->data, data_struct->offset, 1, data_struct->out);
                    data_struct->offset = 0;
                }
                else {
                    return 0;
                }
            }

            if (data_struct->aes)
                aes128CtrCrypt(data_struct->aes, &data_struct->data[data_struct->offset], contents, realsize);
            else
                memcpy(&data_struct->data[data_struct->offset], contents, realsize);

            data_struct->offset += realsize;
            data_struct->data[data_struct->offset] = 0;
            return realsize;
        }

        int download_progress(void* p, double dltotal, double dlnow, double ultotal, double ulnow)
        {
            if (ProgressEvent::instance().getInterupt()) return 1;
            if (dltotal <= 0.0) return 0;

            double fractionDownloaded = dlnow / dltotal;
            int counter = (int)(fractionDownloaded * ProgressEvent::instance().getMax());  //20 is the number of increments
            ProgressEvent::instance().setStep(std::min(ProgressEvent::instance().getMax() - 1, counter));
            ProgressEvent::instance().setNow(dlnow);
            ProgressEvent::instance().setTotalCount(dltotal);
            auto time_now = std::chrono::steady_clock::now();
            double elasped_time = ((std::chrono::duration<double>)(time_now - time_old)).count();
            if (elasped_time > 1.2f) {
                ProgressEvent::instance().setSpeed((dlnow - dlold) / elasped_time);
                dlold = dlnow;
                time_old = time_now;
            }
            return 0;
        }

        struct MemoryStruct
        {
            char* memory;
            size_t size;
        };

        static size_t WriteMemoryCallback2(void* contents, size_t size, size_t nmemb, void* userp)
        {
            size_t realsize = size * nmemb;
            struct MemoryStruct* mem = (struct MemoryStruct*)userp;

            char* ptr = static_cast<char*>(realloc(mem->memory, mem->size + realsize + 1));
            if (ptr == NULL) {
                /* out of memory! */
                return 0;
            }

            mem->memory = ptr;
            memcpy(&(mem->memory[mem->size]), contents, realsize);
            mem->size += realsize;
            mem->memory[mem->size] = 0;

            return realsize;
        }

        bool checkSize(CURL* curl, const std::string& url)
        {
            curl_off_t dl = 0;
            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_USERAGENT, API_AGENT);
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
            curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 6L);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            if (curl_easy_perform(curl) == CURLE_OK) {
                auto res = curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &dl);
                if (!res && dl > 0) {
                    s64 freeStorage;
                    if (R_SUCCEEDED(fs::getFreeStorageSD(freeStorage)) && dl * 1.1 > freeStorage) {
                        return false;
                    }
                }
            }
            // Limpa timeouts curtos do HEAD antes do GET
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 0L);
            return true;
        }

        std::string mega_id(std::string url)
        {
            auto len = url.length();

            if (len < 52)
                throw std::invalid_argument("Invalid URL.");

            bool old_link = url.find("#!") < len;

            /* Start from the last '/' and add 2 characters if old link format starting with '#!' */
            auto init_pos = url.find_last_of('/') + (old_link ? 2 : 0) + 1;

            /* End with the last '#' or "!" if its the old link format */
            auto end_pos = url.find_last_of(old_link ? '!' : '#');

            /* Finally crop the url */
            std::string id = url.substr(init_pos, end_pos - init_pos);

            if (id.length() != 8)
                throw std::invalid_argument("Invalid URL ID.");

            return id;
        }

        std::string mega_url(std::string url)
        {
            std::string id = mega_id(url);

            json request = json::array({{
                {"a", "g"},
                {"g", 1},
                {"p", id},
            }});

            std::string body = request.dump();
            std::string output;

            auto curl = curl_easy_init();
            curl_easy_setopt(curl, CURLOPT_URL, "https://g.api.mega.co.nz/cs");
            curl_easy_setopt(curl, CURLOPT_POST, 1L);
            curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &output);
            curl_easy_setopt(curl, CURLOPT_USERAGENT, API_AGENT);
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
            curl_easy_setopt(
                curl,
                CURLOPT_WRITEFUNCTION,
                +[](void* buffer, size_t size, size_t nmemb, void* userp) -> size_t {
                    std::string* output = reinterpret_cast<std::string*>(userp);
                    size_t actual_size = size * nmemb;
                    output->append(reinterpret_cast<char*>(buffer), actual_size);
                    return actual_size;
                });

            curl_easy_perform(curl);

            json response = json::parse(output);

            curl_easy_cleanup(curl);

            s64 freeStorage;
            s64 fileSize = response[0]["s"];
            if (R_SUCCEEDED(fs::getFreeStorageSD(freeStorage)) && fileSize * 1.1 > freeStorage)
                return "";

            return response[0]["g"];
        }

        std::string mega_node_key(std::string url)
        {
            /* Check if old link format */
            auto len = url.length();

            if (len < 52)
                throw std::invalid_argument("Invalid URL.");

            bool old_link = url.find("#!") < len;

            /* End with the last '#' or "!" if its the old link format */
            auto end_pos = url.find_last_of(old_link ? '!' : '#') + 1;

            /* Crop the URL to get the file key */
            std::string key = url.substr(end_pos, len - end_pos);

            /* Replace URL characters with B64 characters */
            std::replace(key.begin(), key.end(), '_', '/');
            std::replace(key.begin(), key.end(), '-', '+');

            /* Add padding */
            auto key_len = key.length();
            unsigned pad = 4 - key_len % 4;
            key.append(pad, '=');

            /* The encoded key should have 44 characters to produce a 32 byte node key */
            if (key.length() != 44)
                throw std::invalid_argument("Invalid URL key.");

            std::string decoded(key.size() * 3 / 4, 0);
            size_t olen = 0;

            mbedtls_base64_decode(
                reinterpret_cast<unsigned char*>(decoded.data()),
                decoded.size(),
                &olen,
                reinterpret_cast<const unsigned char*>(key.c_str()),
                key.size());

            /**
             * The encoded base64 is (usually?) 43 characters long. With padding it goes
             * to 44. When we calculate the decoded size, we need to allocate 33 bytes.
             * But the last encoded character is padding, and combined with the last 
             * valid character, it should produce a 32 byte node key.
             */
            decoded.resize(olen);
            if (decoded.size() != 32)
                throw std::invalid_argument("Invalid node key.");

            return decoded;
        }

        std::string mega_key(const std::string& node_key)
        {
            std::string key(16, 0);

            reinterpret_cast<uint64_t*>(key.data())[0] =
                reinterpret_cast<const uint64_t*>(node_key.data())[0] ^
                reinterpret_cast<const uint64_t*>(node_key.data())[2];
            reinterpret_cast<uint64_t*>(key.data())[1] =
                reinterpret_cast<const uint64_t*>(node_key.data())[1] ^
                reinterpret_cast<const uint64_t*>(node_key.data())[3];

            return key;
        }

        std::string mega_iv(const std::string& node_key)
        {
            std::string iv(16, 0);
            reinterpret_cast<uint64_t*>(iv.data())[0] =
                reinterpret_cast<const uint64_t*>(node_key.data())[2];

            return iv;
        }
    }  // namespace

    long downloadFile(const std::string& url, const std::string& output, int api)
    {
        std::vector<std::uint8_t> dummy;
        return downloadFile(url, dummy, output, api);
    }

    long downloadFile(const std::string& url, std::vector<std::uint8_t>& res, const std::string& output, int api)
    {
        const char* out = output.c_str();
        CURL* curl = curl_easy_init();
        ntwrk_struct_t chunk = {0};
        long status_code = 0;
        time_old = std::chrono::steady_clock::now();
        dlold = 0.0f;
        bool can_download = true;
        bool is_mega = (url.find("mega.nz") != std::string::npos);
        std::string real_url = is_mega ? mega_url(url) : url;

        if (is_mega) {
            std::string node_key = mega_node_key(url);
            std::string key = mega_key(node_key);
            std::string iv = mega_iv(node_key);

            chunk.aes = static_cast<Aes128CtrContext*>(malloc(sizeof(Aes128CtrContext)));
            aes128CtrContextCreate(chunk.aes, key.c_str(), iv.c_str());
        }

        if (curl) {
            FILE* fp = (*out != 0) ? fopen(out, "wb") : nullptr;
            if (fp || *out == 0) {
                chunk.data = static_cast<u_int8_t*>(malloc(_1MiB));
                chunk.data_size = _1MiB;
                chunk.out = fp;

                if (*out != 0) {
                    can_download = is_mega ? !real_url.empty() : checkSize(curl, url);
                }

                if (can_download && chunk.data != nullptr) {
                    curl_easy_setopt(curl, CURLOPT_URL, real_url.c_str());
                    curl_easy_setopt(curl, CURLOPT_USERAGENT, API_AGENT);
                    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
                    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
                    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
                    curl_easy_setopt(curl, CURLOPT_NOBODY, 0L);
                    curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
                    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
                    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
                    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 20L);
                    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
                    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteMemoryCallback);
                    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &chunk);
                    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
                    curl_easy_setopt(curl, CURLOPT_PROGRESSFUNCTION, download_progress);

                    CURLcode perfRes = curl_easy_perform(curl);
                    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);
                    if (perfRes != CURLE_OK && !ProgressEvent::instance().getInterupt() && status_code < 400) {
                        status_code = 504;
                    }

                    if (fp && chunk.offset && perfRes == CURLE_OK)
                        fwrite(chunk.data, 1, chunk.offset, fp);
                }
                else if (!can_download) {
                    status_code = 507;
                }
            }
            else {
                // Arquivo destino bloqueado/em uso ou erro de escrita no SD
                status_code = 423;
            }
            curl_easy_cleanup(curl);
        }
        else {
            status_code = 500;
        }

        if (chunk.out) {
            fclose(chunk.out);
        }

        if (!can_download) {
            res = {};
        }
        else if (*out == 0 && chunk.data != nullptr) {
            res.assign(chunk.data, chunk.data + chunk.offset);
        }

        free(chunk.data);
        free(chunk.aes);

        return status_code;
    }

    long downloadFileFaster(const nlohmann::ordered_json& json, const std::string& output, int api)
    {
        std::vector<std::uint8_t> dummy;
        return downloadFile(json, dummy, output, api);
    }

    long downloadFileFaster(const nlohmann::ordered_json& json, std::vector<std::uint8_t>& res, const std::string& output, int api)
    {
/*        const char* out = output.c_str();
        CURL* curl = curl_easy_init();
        ntwrk_struct_t chunk = {0};
        long status_code = 0;
        time_old = std::chrono::steady_clock::now();
        dlold = 0.0f;
        bool can_download = true;
        bool is_mega = (url.find("mega.nz") != std::string::npos);
        std::string real_url = is_mega ? mega_url(url) : url;

        if (is_mega) {
            std::string node_key = mega_node_key(url);
            std::string key = mega_key(node_key);
            std::string iv = mega_iv(node_key);

            chunk.aes = static_cast<Aes128CtrContext*>(malloc(sizeof(Aes128CtrContext)));
            aes128CtrContextCreate(chunk.aes, key.c_str(), iv.c_str());
        }

        if (curl) {
            FILE* fp = (*out != 0) ? fopen(out, "wb") : nullptr;
            if (fp || *out == 0) {
                chunk.data = static_cast<u_int8_t*>(malloc(_1MiB));
                chunk.data_size = _1MiB;
                chunk.out = fp;

                if (*out != 0) {
                    can_download = is_mega ? !real_url.empty() : checkSize(curl, url);
                }

                if (can_download && chunk.data != nullptr) {
                    curl_easy_setopt(curl, CURLOPT_URL, real_url.c_str());
                    curl_easy_setopt(curl, CURLOPT_USERAGENT, API_AGENT);
                    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
                    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
                    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
                    curl_easy_setopt(curl, CURLOPT_NOBODY, 0L);
                    curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
                    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
                    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
                    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 20L);
                    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
                    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, WriteMemoryCallback);
                    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &chunk);
                    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
                    curl_easy_setopt(curl, CURLOPT_PROGRESSFUNCTION, download_progress);

                    CURLcode perfRes = curl_easy_perform(curl);
                    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);
                    if (perfRes != CURLE_OK && !ProgressEvent::instance().getInterupt() && status_code < 400) {
                        status_code = 504;
                    }

                    if (fp && chunk.offset && perfRes == CURLE_OK)
                        fwrite(chunk.data, 1, chunk.offset, fp);
                }
                else if (!can_download) {
                    status_code = 507;
                }
            }
            else {
                // Arquivo destino bloqueado/em uso ou erro de escrita no SD
                status_code = 423;
            }
            curl_easy_cleanup(curl);
        }
        else {
            status_code = 500;
        }

        if (chunk.out) {
            fclose(chunk.out);
        }

        if (!can_download) {
            res = {};
        }
        else if (*out == 0 && chunk.data != nullptr) {
            res.assign(chunk.data, chunk.data + chunk.offset);
        }

        free(chunk.data);
        free(chunk.aes);

        return status_code;
*/
    }

    std::string fetchTitle(const std::string& url)
    {
        CURL* curl_handle;
        struct MemoryStruct chunk;

        chunk.memory = static_cast<char*>(malloc(1)); /* will be grown as needed by the realloc above */
        chunk.size = 0;                               /* no data at this point */
        chunk.memory[0] = 0;

        curl_handle = curl_easy_init();
        if (!curl_handle) {
            free(chunk.memory);
            return "-1";
        }
        curl_easy_setopt(curl_handle, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl_handle, CURLOPT_WRITEFUNCTION, WriteMemoryCallback2);
        curl_easy_setopt(curl_handle, CURLOPT_WRITEDATA, (void*)&chunk);
        curl_easy_setopt(curl_handle, CURLOPT_USERAGENT, API_AGENT);
        curl_easy_setopt(curl_handle, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl_handle, CURLOPT_CONNECTTIMEOUT, 8L);
        curl_easy_setopt(curl_handle, CURLOPT_TIMEOUT, 15L);
        curl_easy_setopt(curl_handle, CURLOPT_NOSIGNAL, 1L);

        curl_easy_setopt(curl_handle, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_perform(curl_handle);

        /* check for errors */
        std::string ver = "-1";
        std::string s = std::string(chunk.memory);
        std::regex rgx("<title>.+</title>");
        std::smatch match;
        if (std::regex_search(s, match, rgx)) {
            ver = match[0].str().substr(match[0].str().find(" ") + 1, 5);
        }
        curl_easy_cleanup(curl_handle);
        free(chunk.memory);

        return ver;
    }

    long downloadPage(const std::string& url, std::string& res, const std::vector<std::string>& headers, const std::string& body)
    {
        CURL* curl_handle;
        struct MemoryStruct chunk;
        struct curl_slist* list = NULL;
        long status_code = 0;

        chunk.memory = static_cast<char*>(malloc(1)); /* will be grown as needed by the realloc above */
        chunk.size = 0;                               /* no data at this point */
        chunk.memory[0] = 0;

        curl_handle = curl_easy_init();
        if (!curl_handle) {
            free(chunk.memory);
            return 0;
        }
        curl_easy_setopt(curl_handle, CURLOPT_URL, url.c_str());
        if (!headers.empty()) {
            for (auto& h : headers) {
                list = curl_slist_append(list, h.c_str());
            }
            curl_easy_setopt(curl_handle, CURLOPT_HTTPHEADER, list);
        }
        if (body != "") {
            curl_easy_setopt(curl_handle, CURLOPT_POSTFIELDS, body.c_str());
        }

        curl_easy_setopt(curl_handle, CURLOPT_WRITEFUNCTION, WriteMemoryCallback2);
        curl_easy_setopt(curl_handle, CURLOPT_WRITEDATA, (void*)&chunk);
        curl_easy_setopt(curl_handle, CURLOPT_USERAGENT, API_AGENT);
        curl_easy_setopt(curl_handle, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl_handle, CURLOPT_CONNECTTIMEOUT, 8L);
        curl_easy_setopt(curl_handle, CURLOPT_TIMEOUT, 15L);
        curl_easy_setopt(curl_handle, CURLOPT_NOSIGNAL, 1L);

        curl_easy_setopt(curl_handle, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_perform(curl_handle);
        curl_easy_getinfo(curl_handle, CURLINFO_RESPONSE_CODE, &status_code);
        if (list) curl_slist_free_all(list);
        curl_easy_cleanup(curl_handle);
        res = std::string(chunk.memory);
        free(chunk.memory);

        return status_code;
    }

    long getRequest(const std::string& url, nlohmann::ordered_json& res, const std::vector<std::string>& headers, const std::string& body)
    {
        std::string request;
        long status_code = downloadPage(url, request, headers, body);

        if (json::accept(request))
            res = nlohmann::ordered_json::parse(request);
        else
            res = nlohmann::ordered_json::object();

        return status_code;
    }

    std::vector<std::pair<std::string, std::string>> getLinks(const std::string& url)
    {
        nlohmann::ordered_json request;
        getRequest(url, request);

        std::vector<std::pair<std::string, std::string>> res;
        for (auto it = request.begin(); it != request.end(); ++it) {
            res.push_back(std::make_pair(it.key(), it.value()));
        }
        return res;
    }

    std::vector<std::pair<std::string, std::string>> getLinksFromJson(const nlohmann::ordered_json& json_object)
    {
        std::vector<std::pair<std::string, std::string>> res;
        for (auto it = json_object.begin(); it != json_object.end(); ++it) {
            res.push_back(std::make_pair(it.key(), it.value()));
        }
        return res;
    }

/*
GMPACK METHODS
*/
    std::vector<std::pair<std::string, std::string>> getLinksFromGitHubReleases(std::string& url, int max)
    {
        std::vector<std::pair<std::string, std::string>> res;
        nlohmann::ordered_json json;
        getRequest(url, json, {"accept: application/vnd.github.v3+json"});

        if (!json.is_array()) {
            return res;
        }

        int i = 0;
        for (const auto& rel : json) {
            try {
                if (!rel.is_object()) continue;
                if (!rel.contains("assets") || !rel["assets"].is_array() || rel["assets"].empty()) continue;

                const auto& asset = rel["assets"][0];
                if (!asset.is_object() || !asset.contains("browser_download_url") || !asset["browser_download_url"].is_string()) continue;

                std::string relName = (rel.contains("name") && rel["name"].is_string() && !rel["name"].get<std::string>().empty())
                    ? rel["name"].get<std::string>()
                    : (rel.contains("tag_name") && rel["tag_name"].is_string() ? rel["tag_name"].get<std::string>() : "Firmware");

                int64_t sizeBytes = (asset.contains("size") && asset["size"].is_number()) ? asset["size"].get<int64_t>() : 0;
                std::string tmpName = fmt::format("{} ({}MB)", relName, static_cast<int>(sizeBytes / 1048576));
                std::string tmpURL = asset["browser_download_url"].get<std::string>();

                res.push_back(std::make_pair(tmpName, tmpURL));
                i++;
                if (i >= max)
                    return res;
            }
            catch (...) {
                continue;
            }
        }
        return res;
    }

    namespace {
        std::string toLowerAsciiStr(std::string s)
        {
            for (char& c : s) {
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            }
            return s;
        }

        std::string trimAsciiStr(const std::string& s)
        {
            size_t b = 0;
            while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) b++;
            size_t e = s.size();
            while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) e--;
            return s.substr(b, e - b);
        }

        bool isValidHostLabelChars(const std::string& h)
        {
            if (h.empty() || h.front() == '.' || h.back() == '.') return false;
            bool prevDot = false;
            for (char c : h) {
                bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
                if (!ok) return false;
                if (c == '.' && prevDot) return false;
                prevDot = (c == '.');
            }
            return true;
        }

        std::string extractOrigin(const std::string& url)
        {
            size_t schemeEnd = url.find("://");
            if (schemeEnd == std::string::npos) return "";
            size_t hostStart = schemeEnd + 3;
            size_t pathStart = url.find('/', hostStart);
            if (pathStart == std::string::npos) return url;
            return url.substr(0, pathStart);
        }

        std::string resolveRedirectUrl(const std::string& currentUrl, const std::string& locationRaw)
        {
            std::string loc = trimAsciiStr(locationRaw);
            if (loc.empty()) return "";
            if (loc.rfind("//", 0) == 0) {
                return "https:" + loc;
            }
            if (loc.find("://") != std::string::npos) {
                return loc;
            }
            std::string origin = extractOrigin(currentUrl);
            if (origin.empty()) return "";
            if (!loc.empty() && loc.front() == '/') {
                return origin + loc;
            }
            size_t lastSlash = currentUrl.find_last_of('/');
            if (lastSlash != std::string::npos && lastSlash > currentUrl.find("://") + 2) {
                return currentUrl.substr(0, lastSlash + 1) + loc;
            }
            return origin + "/" + loc;
        }

        struct RedirectHeaderCtx {
            std::string location;
            int64_t contentLength = -1;
        };

        size_t StrictHeaderCallback(char* buffer, size_t size, size_t nitems, void* userdata)
        {
            size_t total = size * nitems;
            auto* ctx = static_cast<RedirectHeaderCtx*>(userdata);
            if (!ctx || !buffer || total == 0) return total;

            std::string line(buffer, total);
            size_t colon = line.find(':');
            if (colon != std::string::npos) {
                std::string key = toLowerAsciiStr(trimAsciiStr(line.substr(0, colon)));
                std::string val = trimAsciiStr(line.substr(colon + 1));
                if (key == "location") {
                    ctx->location = val;
                }
                else if (key == "content-length") {
                    try {
                        ctx->contentLength = std::stoll(val);
                    }
                    catch (...) {
                    }
                }
            }
            return total;
        }

        size_t StrictStringWriteCallback(void* contents, size_t size, size_t nmemb, void* userp)
        {
            if (ProgressEvent::instance().getInterupt()) return 0;
            size_t realsize = size * nmemb;
            auto* out = static_cast<std::string*>(userp);
            if (!out) return 0;
            // Limita resposta JSON/texto de API a 8 MB para proteger heap do Switch
            if (out->size() + realsize > 8U * 1024U * 1024U) return 0;
            out->append(static_cast<const char*>(contents), realsize);
            return realsize;
        }

        struct StrictFileStreamCtx {
            FILE* fp = nullptr;
            uint8_t* buf = nullptr;
            size_t bufCap = 0;
            size_t bufUsed = 0;
            uint64_t bytesWritten = 0;
            uint64_t maxAllowedBytes = 0;
            crypto::Sha256 sha;
            bool ioError = false;
            bool sizeOverflow = false;
            bool cancelled = false;
            int lastErrno = 0;
        };

        bool flushStrictStreamBuffer(StrictFileStreamCtx* ctx)
        {
            if (!ctx || !ctx->fp) return false;
            if (ctx->bufUsed == 0) return true;
            size_t written = fwrite(ctx->buf, 1, ctx->bufUsed, ctx->fp);
            if (written != ctx->bufUsed || ferror(ctx->fp)) {
                ctx->ioError = true;
                ctx->lastErrno = errno;
                return false;
            }
            ctx->bufUsed = 0;
            return true;
        }

        size_t StrictFileWriteCallback(void* contents, size_t size, size_t nmemb, void* userp)
        {
            auto* ctx = static_cast<StrictFileStreamCtx*>(userp);
            if (!ctx || !ctx->fp || !ctx->buf) return 0;
            if (ProgressEvent::instance().getInterupt()) {
                ctx->cancelled = true;
                return 0;
            }

            size_t realsize = size * nmemb;
            if (realsize == 0) return 0;

            if (ctx->maxAllowedBytes > 0 && ctx->bytesWritten + realsize > ctx->maxAllowedBytes) {
                ctx->sizeOverflow = true;
                return 0;
            }

            const uint8_t* src = static_cast<const uint8_t*>(contents);
            ctx->sha.update(src, realsize);
            ctx->bytesWritten += realsize;

            size_t remaining = realsize;
            size_t offset = 0;
            while (remaining > 0) {
                size_t space = ctx->bufCap - ctx->bufUsed;
                if (space == 0) {
                    if (!flushStrictStreamBuffer(ctx)) return 0;
                    space = ctx->bufCap;
                }
                size_t take = std::min(remaining, space);
                std::memcpy(ctx->buf + ctx->bufUsed, src + offset, take);
                ctx->bufUsed += take;
                offset += take;
                remaining -= take;
                if (ctx->bufUsed == ctx->bufCap) {
                    if (!flushStrictStreamBuffer(ctx)) return 0;
                }
            }
            return realsize;
        }

        void classifyCurlError(CURLcode rc, const char* errbuf, StrictHttpResult& res)
        {
            res.curlCode = static_cast<int>(rc);
            std::string detail = (errbuf && errbuf[0] != '\0') ? std::string(errbuf) : std::string(curl_easy_strerror(rc));
            std::string lower = toLowerAsciiStr(detail);

            if (rc == CURLE_SSL_CACERT_BADFILE) {
                res.errorCode = "TLS_CA_UNAVAILABLE";
                res.errorMessage = "Bundle CA indisponível ou inválido (" + detail + ")";
            }
            else if (rc == CURLE_PEER_FAILED_VERIFICATION || rc == CURLE_SSL_CERTPROBLEM ||
                     rc == CURLE_SSL_CONNECT_ERROR || rc == CURLE_SSL_CIPHER ||
                     rc == CURLE_SSL_ISSUER_ERROR || rc == CURLE_SSL_PINNEDPUBKEYNOTMATCH) {
                if (lower.find("subject") != std::string::npos ||
                    lower.find("hostname") != std::string::npos ||
                    lower.find("common name") != std::string::npos ||
                    lower.find("altname") != std::string::npos ||
                    lower.find("match") != std::string::npos) {
                    res.errorCode = "TLS_HOSTNAME_MISMATCH";
                    res.errorMessage = "Hostname do certificado TLS incompatível (" + detail + ")";
                }
                else {
                    res.errorCode = "TLS_CERT_INVALID";
                    res.errorMessage = "Certificado TLS inválido ou não confiável (" + detail + ")";
                }
            }
            else if (rc == CURLE_OPERATION_TIMEDOUT || rc == CURLE_PARTIAL_FILE ||
                     rc == CURLE_RECV_ERROR || rc == CURLE_GOT_NOTHING ||
                     rc == CURLE_COULDNT_CONNECT || rc == CURLE_COULDNT_RESOLVE_HOST) {
                res.errorCode = "NETWORK_INTERRUPTED";
                res.errorMessage = "Conexão interrompida ou tempo esgotado (" + detail + ")";
            }
            else {
                res.errorCode = "CURL_ERROR";
                res.errorMessage = "Erro cURL #" + std::to_string(static_cast<int>(rc)) + ": " + detail;
            }
        }
    }  // namespace

    bool isAllowedGitHubHttpsUrl(const std::string& url, std::string& reasonOut, bool allowLocalhostForTests)
    {
        if (url.size() < 9 || toLowerAsciiStr(url.substr(0, 8)) != "https://") {
            reasonOut = "Apenas URLs HTTPS são permitidas no fluxo de pacotes CFW.";
            return false;
        }
        size_t hostStart = 8;
        size_t pathStart = url.find('/', hostStart);
        std::string authority = (pathStart == std::string::npos)
            ? url.substr(hostStart)
            : url.substr(hostStart, pathStart - hostStart);

        if (authority.empty()) {
            reasonOut = "URL sem host.";
            return false;
        }
        if (authority.find('@') != std::string::npos) {
            reasonOut = "URL com credenciais/userinfo (@) rejeitada por segurança.";
            return false;
        }

        std::string host = authority;
        std::string port;
        size_t colon = authority.rfind(':');
        if (colon != std::string::npos) {
            host = authority.substr(0, colon);
            port = authority.substr(colon + 1);
            if (port.empty()) {
                reasonOut = "Porta inválida na URL.";
                return false;
            }
            for (char c : port) {
                if (c < '0' || c > '9') {
                    reasonOut = "Porta não numérica na URL.";
                    return false;
                }
            }
        }

        host = toLowerAsciiStr(host);
        if (allowLocalhostForTests && (host == "127.0.0.1" || host == "localhost")) {
            return true;
        }

        if (!port.empty() && port != "443") {
            reasonOut = "Apenas a porta HTTPS padrão (443) é permitida para GitHub/CDN.";
            return false;
        }

        if (!isValidHostLabelChars(host)) {
            reasonOut = "Hostname inválido na URL: " + host;
            return false;
        }

        if (host == "api.github.com" ||
            host == "github.com" ||
            host == "objects.githubusercontent.com" ||
            host == "release-assets.githubusercontent.com" ||
            host == "codeload.github.com") {
            return true;
        }

        const std::string suffix = ".githubusercontent.com";
        if (host.size() > suffix.size() &&
            host.compare(host.size() - suffix.size(), suffix.size(), suffix) == 0) {
            return true;
        }

        reasonOut = "Host não autorizado no fluxo de pacotes CFW: " + host;
        return false;
    }

    bool validateCaBundlePath(const std::string& caBundlePath, std::string& errorOut)
    {
        if (caBundlePath.empty()) {
            errorOut = "Caminho do bundle CA não configurado.";
            return false;
        }
        FILE* fp = fopen(caBundlePath.c_str(), "rb");
        if (!fp) {
            errorOut = "Bundle CA ausente ou ilegível em: " + caBundlePath;
            return false;
        }
        char probe[4096];
        size_t got = fread(probe, 1, sizeof(probe) - 1, fp);
        fclose(fp);
        if (got == 0) {
            errorOut = "Bundle CA vazio em: " + caBundlePath;
            return false;
        }
        probe[got] = '\0';
        if (std::strstr(probe, "-----BEGIN CERTIFICATE-----") == nullptr) {
            errorOut = "Bundle CA sem certificados PEM válidos em: " + caBundlePath;
            return false;
        }
        return true;
    }

    StrictHttpResult strictGetPage(
        const std::string& url,
        std::string& resBody,
        const std::vector<std::string>& headers,
        const std::string& caBundlePath,
        bool allowLocalhostForTests)
    {
        StrictHttpResult res;
        resBody.clear();

        std::string caErr;
        if (!validateCaBundlePath(caBundlePath, caErr)) {
            res.errorCode = "TLS_CA_UNAVAILABLE";
            res.errorMessage = caErr;
            return res;
        }

        std::string currentUrl = url;
        std::string urlErr;
        if (!isAllowedGitHubHttpsUrl(currentUrl, urlErr, allowLocalhostForTests)) {
            res.errorCode = "URL_NOT_ALLOWED";
            res.errorMessage = urlErr;
            return res;
        }

        constexpr int MAX_REDIRECTS = 6;
        for (int hop = 0; hop <= MAX_REDIRECTS; ++hop) {
            CURL* curl = curl_easy_init();
            if (!curl) {
                res.errorCode = "CURL_INIT_FAILED";
                res.errorMessage = "Falha ao inicializar libcurl.";
                return res;
            }

            std::string bodyChunk;
            RedirectHeaderCtx hdrCtx;
            char errbuf[CURL_ERROR_SIZE] = {0};
            struct curl_slist* hdrList = nullptr;
            for (const auto& h : headers) {
                hdrList = curl_slist_append(hdrList, h.c_str());
            }

            curl_easy_setopt(curl, CURLOPT_URL, currentUrl.c_str());
            if (hdrList) curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdrList);
            curl_easy_setopt(curl, CURLOPT_USERAGENT, API_AGENT);
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
            curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
            curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
            curl_easy_setopt(curl, CURLOPT_CAINFO, caBundlePath.c_str());
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 25L);
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, StrictStringWriteCallback);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &bodyChunk);
            curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, StrictHeaderCallback);
            curl_easy_setopt(curl, CURLOPT_HEADERDATA, &hdrCtx);

            CURLcode rc = curl_easy_perform(curl);
            long status = 0;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
            res.httpCode = status;
            res.effectiveUrl = currentUrl;

            if (hdrList) curl_slist_free_all(hdrList);
            curl_easy_cleanup(curl);

            if (ProgressEvent::instance().getInterupt()) {
                res.cancelled = true;
                res.errorCode = "USER_CANCELLED";
                res.errorMessage = "Operação cancelada pelo usuário.";
                return res;
            }

            if (rc != CURLE_OK) {
                classifyCurlError(rc, errbuf, res);
                return res;
            }

            if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
                if (hop == MAX_REDIRECTS) {
                    res.errorCode = "REDIRECT_LIMIT_EXCEEDED";
                    res.errorMessage = "Limite de redirecionamentos HTTPS excedido.";
                    return res;
                }
                std::string nextUrl = resolveRedirectUrl(currentUrl, hdrCtx.location);
                std::string redirErr;
                if (nextUrl.empty() || !isAllowedGitHubHttpsUrl(nextUrl, redirErr, allowLocalhostForTests)) {
                    res.errorCode = "REDIRECT_NOT_ALLOWED";
                    res.errorMessage = "Redirecionamento bloqueado: " + (redirErr.empty() ? "Location ausente" : redirErr);
                    return res;
                }
                currentUrl = nextUrl;
                continue;
            }

            if (status < 200 || status >= 300) {
                res.errorCode = "HTTP_ERROR";
                res.errorMessage = "Servidor retornou HTTP " + std::to_string(status);
                return res;
            }

            resBody = std::move(bodyChunk);
            res.bytesWritten = resBody.size();
            res.ok = true;
            return res;
        }

        res.errorCode = "REDIRECT_LIMIT_EXCEEDED";
        res.errorMessage = "Limite de redirecionamentos excedido.";
        return res;
    }

    StrictHttpResult strictGetJson(
        const std::string& url,
        nlohmann::ordered_json& resJson,
        const std::vector<std::string>& headers,
        const std::string& caBundlePath,
        bool allowLocalhostForTests)
    {
        resJson = nlohmann::ordered_json();
        std::string body;
        StrictHttpResult res = strictGetPage(url, body, headers, caBundlePath, allowLocalhostForTests);
        if (!res.ok) return res;

        if (!json::accept(body)) {
            res.ok = false;
            res.errorCode = "JSON_PARSE_ERROR";
            res.errorMessage = "Resposta JSON inválida da API do GitHub.";
            return res;
        }

        try {
            resJson = nlohmann::ordered_json::parse(body);
        }
        catch (const std::exception& e) {
            res.ok = false;
            res.errorCode = "JSON_PARSE_ERROR";
            res.errorMessage = std::string("Falha ao interpretar JSON: ") + e.what();
        }
        return res;
    }

    StrictHttpResult strictHeadContentLength(
        const std::string& url,
        uint64_t& contentLengthOut,
        const std::string& caBundlePath,
        bool allowLocalhostForTests)
    {
        StrictHttpResult res;
        contentLengthOut = 0;

        std::string caErr;
        if (!validateCaBundlePath(caBundlePath, caErr)) {
            res.errorCode = "TLS_CA_UNAVAILABLE";
            res.errorMessage = caErr;
            return res;
        }

        std::string currentUrl = url;
        std::string urlErr;
        if (!isAllowedGitHubHttpsUrl(currentUrl, urlErr, allowLocalhostForTests)) {
            res.errorCode = "URL_NOT_ALLOWED";
            res.errorMessage = urlErr;
            return res;
        }

        constexpr int MAX_REDIRECTS = 6;
        for (int hop = 0; hop <= MAX_REDIRECTS; ++hop) {
            CURL* curl = curl_easy_init();
            if (!curl) {
                res.errorCode = "CURL_INIT_FAILED";
                res.errorMessage = "Falha ao inicializar libcurl.";
                return res;
            }

            RedirectHeaderCtx hdrCtx;
            char errbuf[CURL_ERROR_SIZE] = {0};

            curl_easy_setopt(curl, CURLOPT_URL, currentUrl.c_str());
            curl_easy_setopt(curl, CURLOPT_USERAGENT, API_AGENT);
            curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
            curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
            curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
            curl_easy_setopt(curl, CURLOPT_CAINFO, caBundlePath.c_str());
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
            curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, StrictHeaderCallback);
            curl_easy_setopt(curl, CURLOPT_HEADERDATA, &hdrCtx);

            CURLcode rc = curl_easy_perform(curl);
            long status = 0;
            curl_off_t cl = -1;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
            curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &cl);
            res.httpCode = status;
            res.effectiveUrl = currentUrl;
            curl_easy_cleanup(curl);

            if (rc != CURLE_OK) {
                classifyCurlError(rc, errbuf, res);
                return res;
            }

            if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
                if (hop == MAX_REDIRECTS) {
                    res.errorCode = "REDIRECT_LIMIT_EXCEEDED";
                    res.errorMessage = "Limite de redirecionamentos HTTPS excedido em HEAD.";
                    return res;
                }
                std::string nextUrl = resolveRedirectUrl(currentUrl, hdrCtx.location);
                std::string redirErr;
                if (nextUrl.empty() || !isAllowedGitHubHttpsUrl(nextUrl, redirErr, allowLocalhostForTests)) {
                    res.errorCode = "REDIRECT_NOT_ALLOWED";
                    res.errorMessage = "Redirecionamento bloqueado em HEAD: " + redirErr;
                    return res;
                }
                currentUrl = nextUrl;
                continue;
            }

            if (status < 200 || status >= 300) {
                res.errorCode = "HTTP_ERROR";
                res.errorMessage = "HEAD retornou HTTP " + std::to_string(status);
                return res;
            }

            if (cl > 0) contentLengthOut = static_cast<uint64_t>(cl);
            else if (hdrCtx.contentLength > 0) contentLengthOut = static_cast<uint64_t>(hdrCtx.contentLength);
            res.ok = true;
            return res;
        }
        return res;
    }

    StrictHttpResult strictDownloadVerifiedAsset(
        const std::string& url,
        const std::string& partPath,
        const std::string& finalPath,
        uint64_t expectedBytes,
        const std::string& expectedSha256Lower,
        const std::string& caBundlePath,
        bool allowLocalhostForTests,
        uint64_t freeSpaceOverrideBytes)
    {
        StrictHttpResult res;

        // 1. Sempre descarta qualquer .part antigo ou ZIP antigo desta transacao antes de iniciar
        if (!partPath.empty()) std::remove(partPath.c_str());
        if (!finalPath.empty()) std::remove(finalPath.c_str());

        if (expectedBytes == 0 || !crypto::isValidSha256Hex(expectedSha256Lower)) {
            res.errorCode = "DIGEST_MISSING";
            res.errorMessage = "Descritor de download sem tamanho ou SHA-256 válido.";
            return res;
        }

        std::string caErr;
        if (!validateCaBundlePath(caBundlePath, caErr)) {
            res.errorCode = "TLS_CA_UNAVAILABLE";
            res.errorMessage = caErr;
            return res;
        }

        std::string currentUrl = url;
        std::string urlErr;
        if (!isAllowedGitHubHttpsUrl(currentUrl, urlErr, allowLocalhostForTests)) {
            res.errorCode = "URL_NOT_ALLOWED";
            res.errorMessage = urlErr;
            return res;
        }

        // Verifica espaco livre minimo (ZIP + margem para extracao/backup/temporarios)
        uint64_t freeBytes = freeSpaceOverrideBytes;
        if (freeBytes == 0) {
            s64 sdFree = 0;
            if (R_SUCCEEDED(fs::getFreeStorageSD(sdFree)) && sdFree > 0) {
                freeBytes = static_cast<uint64_t>(sdFree);
            }
        }
        uint64_t minRequired = expectedBytes + (64ULL * 1024ULL * 1024ULL);
        if (freeBytes > 0 && freeBytes < minRequired) {
            res.errorCode = "SD_NO_SPACE";
            res.errorMessage = "Espaço insuficiente no microSD para baixar o pacote verificado.";
            return res;
        }

        constexpr int MAX_REDIRECTS = 6;
        for (int hop = 0; hop <= MAX_REDIRECTS; ++hop) {
            // Limpa .part a cada tentativa/hop para jamais concatenar dados parciais
            std::remove(partPath.c_str());

            CURL* curl = curl_easy_init();
            if (!curl) {
                res.errorCode = "CURL_INIT_FAILED";
                res.errorMessage = "Falha ao inicializar libcurl.";
                return res;
            }

            // Primeiro testa se e redirect ou corpo direto; abrimos partPath antes do perform
            FILE* fp = fopen(partPath.c_str(), "wb");
            if (!fp) {
                curl_easy_cleanup(curl);
                res.errorCode = "IO_WRITE_ERROR";
                res.errorMessage = "Não foi possível criar arquivo temporário .part em: " + partPath;
                return res;
            }

            constexpr size_t STREAM_BUF_SIZE = 128 * 1024;
            std::vector<uint8_t> streamBuf(STREAM_BUF_SIZE);
            StrictFileStreamCtx streamCtx;
            streamCtx.fp = fp;
            streamCtx.buf = streamBuf.data();
            streamCtx.bufCap = streamBuf.size();
            streamCtx.maxAllowedBytes = expectedBytes + 1024ULL * 1024ULL;  // Margem de deteccao de excesso

            RedirectHeaderCtx hdrCtx;
            char errbuf[CURL_ERROR_SIZE] = {0};
            time_old = std::chrono::steady_clock::now();
            dlold = 0.0;

            curl_easy_setopt(curl, CURLOPT_URL, currentUrl.c_str());
            curl_easy_setopt(curl, CURLOPT_USERAGENT, API_AGENT);
            curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
            curl_easy_setopt(curl, CURLOPT_PROTOCOLS, CURLPROTO_HTTPS);
            curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, CURLPROTO_HTTPS);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
            curl_easy_setopt(curl, CURLOPT_CAINFO, caBundlePath.c_str());
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 12L);
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 25L);
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, StrictFileWriteCallback);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &streamCtx);
            curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, StrictHeaderCallback);
            curl_easy_setopt(curl, CURLOPT_HEADERDATA, &hdrCtx);
            curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
            curl_easy_setopt(curl, CURLOPT_PROGRESSFUNCTION, download_progress);

            CURLcode rc = curl_easy_perform(curl);
            long status = 0;
            curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
            res.httpCode = status;
            res.effectiveUrl = currentUrl;
            curl_easy_cleanup(curl);

            // Descarrega buffer final, verifica fflush, fsync e fclose obrigatoriamente!
            bool flushOk = (!streamCtx.ioError && !streamCtx.cancelled && !streamCtx.sizeOverflow && rc == CURLE_OK)
                ? flushStrictStreamBuffer(&streamCtx)
                : false;
            bool fflushOk = (fflush(fp) == 0);
            bool fsyncOk = (fsync(fileno(fp)) == 0);
            bool ferrorFlag = (ferror(fp) != 0);
            bool closeOk = (fclose(fp) == 0);
            fp = nullptr;

            // Trata redirecionamentos HTTPS validando estritamente cada destino
            if (rc == CURLE_OK && (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)) {
                std::remove(partPath.c_str());
                if (hop == MAX_REDIRECTS) {
                    res.errorCode = "REDIRECT_LIMIT_EXCEEDED";
                    res.errorMessage = "Limite de redirecionamentos HTTPS excedido durante download.";
                    return res;
                }
                std::string nextUrl = resolveRedirectUrl(currentUrl, hdrCtx.location);
                std::string redirErr;
                if (nextUrl.empty() || !isAllowedGitHubHttpsUrl(nextUrl, redirErr, allowLocalhostForTests)) {
                    res.errorCode = "REDIRECT_NOT_ALLOWED";
                    res.errorMessage = "Redirecionamento bloqueado: " + (redirErr.empty() ? "Location ausente" : redirErr);
                    return res;
                }
                currentUrl = nextUrl;
                continue;
            }

            if (streamCtx.cancelled || ProgressEvent::instance().getInterupt()) {
                std::remove(partPath.c_str());
                res.cancelled = true;
                res.errorCode = "USER_CANCELLED";
                res.errorMessage = "Download cancelado pelo usuário.";
                return res;
            }

            if (streamCtx.sizeOverflow) {
                std::remove(partPath.c_str());
                res.bytesWritten = streamCtx.bytesWritten;
                res.errorCode = "SIZE_MISMATCH";
                res.errorMessage = "Tamanho recebido excedeu o esperado pela API autenticada.";
                return res;
            }

            if (streamCtx.ioError || (rc == CURLE_OK && (!flushOk || !fflushOk || !fsyncOk || ferrorFlag || !closeOk))) {
                std::remove(partPath.c_str());
                res.bytesWritten = streamCtx.bytesWritten;
                res.errorCode = "IO_WRITE_ERROR";
                res.errorMessage = "Falha de escrita/sincronização no microSD ao gravar .part (errno=" +
                                   std::to_string(streamCtx.lastErrno ? streamCtx.lastErrno : errno) + ").";
                return res;
            }

            if (rc != CURLE_OK) {
                std::remove(partPath.c_str());
                res.bytesWritten = streamCtx.bytesWritten;
                classifyCurlError(rc, errbuf, res);
                return res;
            }

            if (status != 200) {
                std::remove(partPath.c_str());
                res.bytesWritten = streamCtx.bytesWritten;
                res.errorCode = "HTTP_ERROR";
                res.errorMessage = "Download retornou HTTP " + std::to_string(status) + " (esperado 200).";
                return res;
            }

            res.bytesWritten = streamCtx.bytesWritten;
            res.observedSha256 = streamCtx.sha.finishHex();

            if (streamCtx.bytesWritten != expectedBytes) {
                std::remove(partPath.c_str());
                res.errorCode = "SIZE_MISMATCH";
                res.errorMessage = "Tamanho baixado (" + std::to_string(streamCtx.bytesWritten) +
                                   " B) difere do esperado (" + std::to_string(expectedBytes) + " B).";
                return res;
            }

            if (res.observedSha256 != crypto::toLowerHex(expectedSha256Lower)) {
                std::remove(partPath.c_str());
                res.errorCode = "DIGEST_MISMATCH";
                res.errorMessage = "SHA-256 do ZIP baixado (" + res.observedSha256 +
                                   ") difere do digest autenticado (" + expectedSha256Lower + ").";
                return res;
            }

            if (std::rename(partPath.c_str(), finalPath.c_str()) != 0) {
                std::remove(partPath.c_str());
                res.errorCode = "IO_RENAME_ERROR";
                res.errorMessage = "Falha ao promover .part verificado para " + finalPath;
                return res;
            }

            res.ok = true;
            return res;
        }

        std::remove(partPath.c_str());
        res.errorCode = "REDIRECT_LIMIT_EXCEEDED";
        res.errorMessage = "Limite de redirecionamentos excedido.";
        return res;
    }
}  // namespace download;