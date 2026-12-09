#include "utils.hpp"

#include <switch.h>
#include <curl/curl.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

#include "unistd.h"
#include "reboot_payload.h"

#include "fs.hpp"

#include "current_cfw.hpp"
#include "download.hpp"
#include "extract.hpp"
#include "main_frame.hpp"
#include "progress_event.hpp"
#include "constants.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

namespace util {

    bool isArchive(const std::string& path)
    {
        if (std::filesystem::exists(path)) {
            std::ifstream is(path, std::ifstream::binary);
            char zip_signature[4] = {0x50, 0x4B, 0x03, 0x04};  // zip signature header PK\3\4
            char signature[4];
            is.read(signature, 4);
            if (is.good() && std::equal(std::begin(signature), std::end(signature), std::begin(zip_signature), std::end(zip_signature))) {
                return true;
            }
        }
        return false;
    }

    void downloadArchive(const std::string& url, contentType type)
    {
        long status_code;
        downloadArchive(url, type, status_code);
    }

    void downloadArchive(const std::string& url, contentType type, long& status_code)
    {
        fs::createTree(fmt::format(DOWNLOAD_PATH, BASE_FOLDER_NAME));
        switch (type) {
            case contentType::fw:
                status_code = download::downloadFile(url, fmt::format(FIRMWARE_FILENAME, BASE_FOLDER_NAME), OFF);
                break;
            case contentType::app:
                status_code = download::downloadFile(url, fmt::format(APP_FILENAME, BASE_FOLDER_NAME), OFF);
                break;
            case contentType::ams_cfw:
                status_code = download::downloadFile(url, fmt::format(AMS_FILENAME, BASE_FOLDER_NAME), OFF);
                break;
            case contentType::translations:
                status_code = download::downloadFile(url, fmt::format(TRANSLATIONS_ZIP_PATH, BASE_FOLDER_NAME), OFF);
                break;
            case contentType::modifications:
                status_code = download::downloadFile(url, fmt::format(MODIFICATIONS_ZIP_PATH, BASE_FOLDER_NAME), OFF);
                break;
            case contentType::homebrew:
                status_code = download::downloadFile(url, fmt::format(HOMEBREW_ZIP_PATH, BASE_FOLDER_NAME), OFF);
                break;
            default:
                break;
        }
        ProgressEvent::instance().setStatusCode(status_code);
    }

    void downloadArchiveFaster(const nlohmann::ordered_json& json, contentType type)
    {
        long status_code;
        downloadArchiveFaster(json, type, status_code);
    }

    void downloadArchiveFaster(const nlohmann::ordered_json& json, contentType type, long& status_code)
    {
        fs::createTree(fmt::format(DOWNLOAD_PATH, BASE_FOLDER_NAME));
        switch (type) {
            case contentType::fw:
                //status_code = download::downloadFileFaster(json, fmt::format(FIRMWARE_FILENAME, BASE_FOLDER_NAME), OFF);
                break;
            case contentType::ams_cfw:
                status_code = download::downloadFileFaster(json, CFW_ROOT_PATH, OFF);
                break;
            default:
                break;
        }
        ProgressEvent::instance().setStatusCode(status_code);
    }

    void showDialogBoxInfo(const std::string& text)
    {
        brls::Dialog* dialog;
        dialog = new brls::Dialog(text);
        brls::GenericEvent::Callback callback = [dialog](brls::View* view) {
            dialog->close();
        };
        dialog->addButton("menus/common/ok"_i18n, callback);
        dialog->setCancelable(true);
        dialog->open();
    }

    int showDialogBoxBlocking(const std::string& text, const std::string& opt)
    {
        int result = -1;
        brls::Dialog* dialog = new brls::Dialog(text);
        brls::GenericEvent::Callback callback = [dialog, &result](brls::View* view) {
            result = 0;
            dialog->close();
        };
        dialog->addButton(opt, callback);
        dialog->setCancelable(false);
        dialog->open();
        while (result == -1) {
            std::this_thread::sleep_for(std::chrono::microseconds(10));
        }
        std::this_thread::sleep_for(std::chrono::microseconds(800000));
        return result;
    }

    int showDialogBoxBlocking(const std::string& text, const std::string& opt1, const std::string& opt2)
    {
        int result = -1;
        brls::Dialog* dialog = new brls::Dialog(text);
        brls::GenericEvent::Callback callback1 = [dialog, &result](brls::View* view) {
            result = 0;
            dialog->close();
        };
        brls::GenericEvent::Callback callback2 = [dialog, &result](brls::View* view) {
            result = 1;
            dialog->close();
        };
        dialog->addButton(opt1, callback1);
        dialog->addButton(opt2, callback2);
        dialog->setCancelable(false);
        dialog->open();
        while (result == -1) {
            std::this_thread::sleep_for(std::chrono::microseconds(10));
        }
        std::this_thread::sleep_for(std::chrono::microseconds(800000));
        return result;
    }

    void crashIfNotArchive(contentType type)
    {
        std::string filename;
        switch (type) {
            case contentType::fw:
                filename = fmt::format(FIRMWARE_FILENAME, BASE_FOLDER_NAME);
                break;
            case contentType::app:
                filename = fmt::format(APP_FILENAME, BASE_FOLDER_NAME);
                break;
            case contentType::ams_cfw:
                filename = fmt::format(AMS_FILENAME, BASE_FOLDER_NAME);
                break;
            case contentType::homebrew:
                filename = fmt::format(HOMEBREW_ZIP_PATH, BASE_FOLDER_NAME);
                break;
            default:
                return;
        }
        if (!isArchive(filename)) {
            brls::Application::crash("menus/utils/not_an_archive"_i18n);
        }
    }

    void extractArchive(contentType type, bool fullClean)
    {
        chdir(ROOT_PATH);
        std::string checkFile;
        switch (type) {
            case contentType::fw:       checkFile = fmt::format(FIRMWARE_FILENAME, BASE_FOLDER_NAME); break;
            case contentType::app:      checkFile = fmt::format(APP_FILENAME, BASE_FOLDER_NAME); break;
            case contentType::ams_cfw:  checkFile = fmt::format(AMS_FILENAME, BASE_FOLDER_NAME); break;
            case contentType::homebrew: checkFile = fmt::format(HOMEBREW_ZIP_PATH, BASE_FOLDER_NAME); break;
            default: break;
        }
        if (!checkFile.empty() && !isArchive(checkFile)) {
            ProgressEvent::instance().setStatusCode(415);
            return;
        }
        switch (type) {
            case contentType::fw: {
                std::error_code ec;
                if (std::filesystem::exists(FIRMWARE_PATH, ec)) std::filesystem::remove_all(FIRMWARE_PATH, ec);
                fs::createTree(FIRMWARE_PATH);
                extract::extract(fmt::format(FIRMWARE_FILENAME, BASE_FOLDER_NAME), FIRMWARE_PATH);

                //removing firmware temporary zip file.
                std::filesystem::remove(fmt::format(FW_ZIP_PATH, BASE_FOLDER_NAME), ec);
                break;
            }
            case contentType::app: {
                std::error_code ec;
                extract::extract(fmt::format(APP_FILENAME, BASE_FOLDER_NAME), fmt::format(CONFIG_PATH, BASE_FOLDER_NAME));
                fs::copyFile(ROMFS_FORWARDER, fmt::format(FORWARDER_PATH, BASE_FOLDER_NAME));

                //creting the star file
                createStarFile();

                //removing update temporary zip file.
                std::filesystem::remove(fmt::format(APP_ZIP_PATH, BASE_FOLDER_NAME), ec);

                createForwarderConfig();
                envSetNextLoad(fmt::format(FORWARDER_PATH, BASE_FOLDER_NAME).c_str(), fmt::format("\"{}\"", fmt::format(FORWARDER_PATH, BASE_FOLDER_NAME)).c_str());
                romfsExit();
                brls::Application::quit();
                break;
            }
            case contentType::ams_cfw: {
                std::error_code ec;
                std::filesystem::remove(CLEAN_INSTALL_FLAG, ec);

                int overwriteInis = 1;

                // Para SwitchPresence-Sys se estiver rodando para evitar arquivo bloqueado em /atmosphere/contents/
                if (R_SUCCEEDED(pmshellInitialize())) {
                    pmshellTerminateProgram(0x0100F54013370000ULL);
                    pmshellExit();
                    svcSleepThread(200000000ULL);
                }

                if (fullClean)
                {
                    cleanCfwDirectories();
                }
                else
                {
                    removeSysmodulesFlags(AMS_CONTENTS);
                    removeFileWildCardFromDirectory(ROOT_PATH, "hekate_ctcaer_");
                }

                // Extrai o novo pacote (Kefir, Oh! Que Bacan, HATS ou CNX) diretamente na raiz do microSD
                extract::extract(fmt::format(AMS_FILENAME, BASE_FOLDER_NAME), ROOT_PATH, overwriteInis);

                // Em consoles Mariko/OLED/Lite, garante que /payload.bin esteja atualizado com o novo Hekate
                if (!isErista() && std::filesystem::exists(UPDATE_BIN_PATH, ec)) {
                    fs::copyFile(UPDATE_BIN_PATH, MARIKO_PAYLOAD_PATH);
                }

                // Remove o arquivo zip temporario
                std::filesystem::remove(fmt::format(AMS_ZIP_PATH, BASE_FOLDER_NAME), ec);
                break;
            }
            case contentType::translations:
                extract::extract(fmt::format(TRANSLATIONS_ZIP_PATH, BASE_FOLDER_NAME), AMS_CONTENTS);
                break;
            case contentType::modifications:
                extract::extract(fmt::format(MODIFICATIONS_ZIP_PATH, BASE_FOLDER_NAME), AMS_CONTENTS);
                break;
            case contentType::homebrew: {
                std::error_code ec;
                extract::extract(fmt::format(HOMEBREW_ZIP_PATH, BASE_FOLDER_NAME), ROOT_PATH, 1);
                std::filesystem::remove(fmt::format(HOMEBREW_ZIP_PATH, BASE_FOLDER_NAME), ec);
                break;
            }

            default:
                break;
        }
        if (type == contentType::ams_cfw)
            fs::copyFiles(fmt::format(COPY_FILES_TXT, BASE_FOLDER_NAME));
    }

    std::string formatListItemTitle(const std::string& str, size_t maxScore)
    {
        size_t score = 0;
        for (size_t i = 0; i < str.length(); i++) {
            score += std::isupper(str[i]) ? 4 : 3;
            if (score > maxScore) {
                return str.substr(0, i - 1) + "\u2026";
            }
        }
        return str;
    }

    std::string formatApplicationId(u64 ApplicationId)
    {
        return fmt::format("{:016X}", ApplicationId);
    }

    void shutDown(bool reboot)
    {
        spsmInitialize();
        spsmShutdown(reboot);
    }

    void rebootToPayload(const std::string& path)
    {
        reboot_to_payload(path.c_str(), CurrentCfw::running_cfw != CFW::ams);
    }

    std::string getLatestTag()
    {
        // Usa redirect de /releases/latest (zero rate-limit da API do GitHub e ~10x mais rapido!)
        CURL* curl = curl_easy_init();
        if (!curl) return "";

        std::string url = fmt::format("https://github.com/{}/FNS-Updater/releases/latest", GITHUB_USER);
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "FNS-Updater");
        curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 8L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);

        CURLcode res = curl_easy_perform(curl);
        char* effectiveUrl = nullptr;
        std::string tag = "";
        if (res == CURLE_OK && curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &effectiveUrl) == CURLE_OK && effectiveUrl != nullptr) {
            std::string eff(effectiveUrl);
            size_t pos = eff.find("/tag/");
            if (pos != std::string::npos) {
                tag = eff.substr(pos + 5);
            }
        }
        curl_easy_cleanup(curl);

        // Fallback para API do GitHub se o redirect HEAD nao retornar tag no Switch
        if (tag.empty()) {
            nlohmann::ordered_json rel;
            download::getRequest(fmt::format(APP_INFO, GITHUB_USER), rel, {"accept: application/vnd.github.v3+json"});
            if (rel.is_object() && rel.contains("tag_name") && rel["tag_name"].is_string()) {
                tag = rel["tag_name"].get<std::string>();
            }
        }
        return tag;
    }

    std::string downloadFileToString(const std::string& url)
    {
        std::vector<uint8_t> bytes;
        download::downloadFile(url, bytes);
        std::string str(bytes.begin(), bytes.end());
        return str;
    }

    void saveToFile(const std::string& text, const std::string& path)
    {
        std::ofstream file(path);
        file << text << std::endl;
    }

    std::string readFile(const std::string& path)
    {
        std::string text = "";
        std::ifstream file(path);
        if (file.good()) {
            file >> text;
        }
        return text;
    }

    bool isErista()
    {
        SetSysProductModel model;
        setsysGetProductModel(&model);
        return (model == SetSysProductModel_Nx || model == SetSysProductModel_Copper);
    }

    void removeSysmodulesFlags(const std::string& directory)
    {
        std::error_code ec;
        if (!std::filesystem::exists(directory, ec)) return;
        for (const auto& e : std::filesystem::recursive_directory_iterator(directory, std::filesystem::directory_options::skip_permission_denied, ec)) {
            if (e.path().string().find("boot2.flag") != std::string::npos) {
                std::filesystem::remove(e.path(), ec);
            }
        }
    }
    
    std::string lowerCase(const std::string& str)
    {
        std::string res = str;
        std::for_each(res.begin(), res.end(), [](char& c) {
            c = std::tolower(c);
        });
        return res;
    }

    std::string upperCase(const std::string& str)
    {
        std::string res = str;
        std::for_each(res.begin(), res.end(), [](char& c) {
            c = std::toupper(c);
        });
        return res;
    }

    std::string getErrorMessage(long status_code)
    {
        std::string res;
        switch (status_code) {
            case 415:
                res = "415: Arquivo baixado inválido ou corrompido (não é ZIP)";
                break;
            case 423:
                res = "423: Arquivo bloqueado/em uso no microSD (pare o sysmodule ou tente novamente)";
                break;
            case 500:
                res = fmt::format("{0:}: Internal Server Error", status_code);
                break;
            case 503:
                res = fmt::format("{0:}: Service Temporarily Unavailable", status_code);
                break;
            case 504:
                res = "504: Tempo esgotado / falha na conexão Wi-Fi";
                break;
            case 507:
                res = "507: Espaço livre insuficiente no cartão microSD";
                break;
            default:
                res = fmt::format("error: {0:}", status_code);
                break;
        }
        return res;
    }

    bool isApplet()
    {
        AppletType at = appletGetAppletType();
        return at != AppletType_Application && at != AppletType_SystemApplication;
    }

    std::set<std::string> getExistingCheatsTids()
    {
        std::string path = getContentsPath();
        std::set<std::string> res;
        for (const auto& entry : std::filesystem::directory_iterator(path)) {
            std::string cheatsPath = entry.path().string() + "/cheats";
            if (std::filesystem::exists(cheatsPath)) {
                res.insert(util::upperCase(cheatsPath.substr(cheatsPath.length() - 7 - 16, 16)));
            }
        }
        return res;
    }

    std::string getContentsPath()
    {
        std::string path;
        switch (CurrentCfw::running_cfw) {
            case CFW::ams:
                path = std::string(AMS_PATH) + std::string(CONTENTS_PATH);
                break;
            case CFW::rnx:
                path = std::string(REINX_PATH) + std::string(CONTENTS_PATH);
                break;
            case CFW::sxos:
                path = std::string(SXOS_PATH) + std::string(TITLES_PATH);
                break;
        }
        return path;
    }

    bool getBoolValue(const nlohmann::json& jsonFile, const std::string& key)
    {
        /* try { return jsonFile.at(key); }
    catch (nlohmann::json::out_of_range& e) { return false; } */
        return (jsonFile.find(key) != jsonFile.end()) ? jsonFile.at(key).get<bool>() : false;
    }

    const nlohmann::ordered_json getValueFromKey(const nlohmann::ordered_json& jsonFile, const std::string& key)
    {
        return (jsonFile.find(key) != jsonFile.end()) ? jsonFile.at(key) : nlohmann::ordered_json::object();
    }

/*
MY METHODS
*/

    void writeLog(std::string line)
    {
        std::ofstream logFile;
        logFile.open(fmt::format(LOG_FILE, BASE_FOLDER_NAME), std::ofstream::out | std::ofstream::app);
        if (logFile.is_open()) {
            logFile << line << std::endl;
        }
        logFile.close();
    }

    std::string getGMPackVersion()
    {
        std::ifstream file(PACK_FILE);
        std::string line;

        if (file.is_open())
        {
            while (std::getline(file, line)) {
                if(line.find("{GMPACK", 0) != std::string::npos)
                {
                    line = util::trim(line);
                    line = line.substr(1, line.size() - 2);
                    break;
                }
                else
                    line = "";
            }
            file.close();
        }
        return line;
    }

    void doDelete(std::vector<std::string> folders)
    {
        if (!folders.empty())
        {
            ProgressEvent::instance().setTotalSteps(folders.size());
            ProgressEvent::instance().setStep(0);

            int index;
            std::string tmpFolder;
            std::string path = getContentsPath();

            for (std::string f : folders) {
                tmpFolder = f + "/";
                std::filesystem::remove_all(path + tmpFolder);
                index = tmpFolder.find_last_of("/");
                tmpFolder = tmpFolder.substr(0, index);

                while(tmpFolder.find_last_of("/") != std::string::npos)
                {
                    index = tmpFolder.find_last_of("/");
                    tmpFolder = tmpFolder.substr(0, index);

                    if (std::filesystem::exists(path + tmpFolder))
                    {
                        if (std::filesystem::is_empty(path + tmpFolder))
                            std::filesystem::remove_all(path + tmpFolder);
                    }
                }

                ProgressEvent::instance().incrementStep(1);
            }
        }
    }


    bool wasMOTDAlreadyDisplayed()
    {
        std::string hiddenFileLine;

        bool bAlwaysShow = false;

        std::string MOTDLine = getMOTD(bAlwaysShow);
        if (MOTDLine != "")
        {
            if (bAlwaysShow)
                return false;

            //getting only the first line of the MOTD
            std::string firstLine;
            size_t pos_end;

            if ((pos_end = MOTDLine.find("\n", 0)) != std::string::npos)
                firstLine = MOTDLine.substr(0, pos_end);
            else
                firstLine = MOTDLine;

            std::ifstream MOTDFile;
            MOTDFile.open(fmt::format(HIDDEN_APG_FILE, BASE_FOLDER_NAME, BASE_FOLDER_NAME));
            if (MOTDFile.is_open()) {
                getline(MOTDFile, hiddenFileLine);
            }
            MOTDFile.close();
            return (hiddenFileLine == firstLine);
        }
        else
            return true;
    }

    std::string getMOTD(bool& bAlwaysShow)
    {
        // Evita 3 downloads redundantes de nx-links no startup
        bAlwaysShow = false;
        return "";
    }

    void createForwarderConfig()
    {
        std::ofstream file;
        file.open(fmt::format(FORWARDER_CONF, BASE_FOLDER_NAME), std::ofstream::out | std::ofstream::trunc);
        if (file.is_open()) {
            file << fmt::format("PATH=/switch/{}-updater/", BASE_FOLDER_NAME) << std::endl;
            file << fmt::format("FULL_PATH=/switch/{}-updater/{}-updater.nro", BASE_FOLDER_NAME, BASE_FOLDER_NAME) << std::endl;
            file << fmt::format("CONFIG_PATH=/config/{}-updater/switch/{}-updater/{}-updater.nro", BASE_FOLDER_NAME, BASE_FOLDER_NAME, BASE_FOLDER_NAME) << std::endl;
            file << fmt::format("PREFIX=/switch/{}-updater/{}-updater-v", BASE_FOLDER_NAME, BASE_FOLDER_NAME) << std::endl;
            file << fmt::format("FORWARDER_PATH=/config/{}-updater/app-forwarder.nro", BASE_FOLDER_NAME) << std::endl;
            file << fmt::format("CONFIG_SWITCH=/config/{}-updater/switch/", BASE_FOLDER_NAME) << std::endl;
            file << fmt::format("HIDDEN_FILE=/config/{}-updater/.{}-updater", BASE_FOLDER_NAME, BASE_FOLDER_NAME) << std::endl;
        }
        file.close();
    }

    std::string readConfFile(const std::string& fileName, const std::string& section)
    {
        std::ifstream file(fileName.c_str());
        std::string line;

        if (file.is_open())
        {
            size_t pos_char;
            while (std::getline(file, line)) {
                if ((pos_char = line.find(section + "=", 0)) != std::string::npos)
                {
                    line = line.substr((pos_char + section.size() + 1), line.size() - (section.size() + 1));
                    break;
                }
                else
                    line = "";
            }
            file.close();
        }
        return line;
    }

    void cleanFiles()
    {
        std::filesystem::remove(fmt::format(AMS_ZIP_PATH, BASE_FOLDER_NAME));
        std::filesystem::remove(fmt::format(APP_ZIP_PATH, BASE_FOLDER_NAME));
        std::filesystem::remove(fmt::format(FW_ZIP_PATH, BASE_FOLDER_NAME));
        std::filesystem::remove(fmt::format(TRANSLATIONS_ZIP_PATH, BASE_FOLDER_NAME));
        std::filesystem::remove(fmt::format(MODIFICATIONS_ZIP_PATH, BASE_FOLDER_NAME));
        std::filesystem::remove(fmt::format(HOMEBREW_ZIP_PATH, BASE_FOLDER_NAME));
        std::filesystem::remove(fmt::format(LOG_FILE, BASE_FOLDER_NAME));
        std::filesystem::remove(fmt::format(FORWARDER_CONF, BASE_FOLDER_NAME));
        std::filesystem::remove(CLEAN_INSTALL_FLAG);
        fs::removeDir(CFW_ROOT_PATH);
        fs::removeDir(fmt::format(AMS_DIRECTORY_PATH, BASE_FOLDER_NAME));
        fs::removeDir(fmt::format(SEPT_DIRECTORY_PATH, BASE_FOLDER_NAME));
        fs::removeDir(FW_DIRECTORY_PATH);
    }

    void createStarFile()
    {
        std::ofstream starFile(fmt::format(APG_STAR_FILE, BASE_FOLDER_NAME, BASE_FOLDER_NAME));
    }

    bool getLatestCFWPack(std::string& url, std::string& packName, std::string& packURL, int& packSize, std::string& packBody)
    {
        nlohmann::ordered_json json;
        download::getRequest(url, json, {"accept: application/vnd.github.v3+json"});
        if (json.find("name") != json.end())
            packName = json["name"];
        else
            return false;
        
        if (json.find("body") != json.end())
            packBody = json["body"];
        else
            return false;

        json = getValueFromKey(json, "assets");
        if (!json.empty())
        {
            packURL = json[0]["browser_download_url"];
            packSize = json[0]["size"];
        }
        else
            return false;

        return true;
    }

    std::string getNANDType(const std::string& NAND)
    {
        std::string type = "";
        if (NAND.find("emu", 0) != std::string::npos)
        {
            if (std::filesystem::exists(AMS_EMUNAND_FILE))
            {
                std::ifstream fEmuFile(AMS_EMUNAND_FILE);
                std::string line;

                if (fEmuFile.is_open())
                {
                    while (std::getline(fEmuFile, line)) {
                        if(line.find("nintendo_path=emuMMC/SD", 0) != std::string::npos)
                        {
                            type = " em arquivos)";
                            break;
                        }
                        else
                            type = " em partição)";
                    }
                    fEmuFile.close();
                }
            }
        }
        return NAND + type;
    }

    // trim from end of string (right)
    inline std::string& rtrim(std::string& s)
    {
        const char* t = "\t\n\r\f\v";
        s.erase(s.find_last_not_of(t) + 1);
        return s;
    }

    // trim from beginning of string (left)
    inline std::string& ltrim(std::string& s)
    {
        const char* t = "\t\n\r\f\v";
        s.erase(0, s.find_first_not_of(t));
        return s;
    }

    // trim from both ends of string (right then left)
    inline std::string& trim(std::string& s)
    {
        return ltrim(rtrim(s));
    }

    void removeFileWildCardFromDirectory(const std::string& directory, const std::string& fileWildCard)
    {
        std::error_code ec;
        if (!std::filesystem::exists(directory, ec)) return;
        for (const auto& e : std::filesystem::directory_iterator(directory, std::filesystem::directory_options::skip_permission_denied, ec)) {
            if (e.path().string().find(fileWildCard) != std::string::npos) {
                std::filesystem::remove(e.path(), ec);
            }
        }
    }

    bool getGithubJSONBody(std::string url, std::string& packBody)
    {
        nlohmann::ordered_json json;
        download::getRequest(url, json, {"accept: application/vnd.github.v3+json"});

        if (json.find("body") != json.end())
            packBody = json["body"];
        else
            return false;

        return true;
    }

    void createCleanInstallFile()
    {
        std::ofstream file;
        file.open(CLEAN_INSTALL_FLAG, std::ofstream::out | std::ofstream::trunc);
        if (file.is_open())
            file << BASE_FOLDER_NAME << "-updater";
        file.close();
    }

    void cleanCfwDirectories()
    {
        // Limpeza segura para migracao entre pacotes (ex: CNX -> Kefir / OQB)
        // Preserva: /emuMMC, /Nintendo, /backup, /JKSV, /switch/* (exceto .overlays), /retroarch, /config
        std::error_code ec;
        const std::vector<std::string> dirsToClean = {
            "/atmosphere",
            "/bootloader",
            "/sept",
            "/switch/.overlays"
        };

        for (const auto& dir : dirsToClean) {
            if (std::filesystem::exists(dir, ec)) {
                std::filesystem::remove_all(dir, ec);
            }
        }

        // Remove payloads antigos soltos na raiz (preserva /payload.bin)
        removeFileWildCardFromDirectory(ROOT_PATH, "hekate_ctcaer_");
        std::filesystem::remove("/fusee.bin", ec);
        std::filesystem::remove("/hbmenu.nro", ec);
    }

    bool deleteThemeFolders()
    {
        std::string tmp;
        tmp = fmt::format("{}{}", AMS_CONTENTS, "0100000000001000");
        std::filesystem::remove_all(tmp.c_str());

        tmp = fmt::format("{}{}", AMS_CONTENTS, "0100000000001007");
        std::filesystem::remove_all(tmp.c_str());

        tmp = fmt::format("{}{}", AMS_CONTENTS, "0100000000001013");
        std::filesystem::remove_all(tmp.c_str());

        return true;
    }

    static std::string g_currentNroPath = "/switch/FNS-Updater/FNS-Updater.nro";

    void setCurrentNroPath(const std::string& path)
    {
        std::string p = path;
        if (p.rfind("sdmc:/", 0) == 0) {
            p = p.substr(5);  // "sdmc:/switch/..." -> "/switch/..."
        }
        if (!p.empty() && p[0] == '/' && p.size() > 4 && p.substr(p.size() - 4) == ".nro") {
            g_currentNroPath = p;
        }
    }

    std::string getCurrentNroPath()
    {
        return g_currentNroPath;
    }

    std::string runSdCardHealthTest()
    {
        constexpr int TOTAL_BLOCKS_MB = 32;
        constexpr size_t BLOCK_SIZE = 1024 * 1024;  // 1 MB por bloco
        const std::string testFile = fmt::format(DOWNLOAD_PATH, BASE_FOLDER_NAME) + "sd_health_test.bin";

        fs::createTree(fmt::format(DOWNLOAD_PATH, BASE_FOLDER_NAME));

        // 32 passos escrita + 32 passos leitura + 4 passos verificacao de pastas = 68 passos
        ProgressEvent::instance().setTotalSteps(TOTAL_BLOCKS_MB * 2 + 4);
        ProgressEvent::instance().setStep(0);

        s64 freeBytes = 0;
        double freeGB = 0.0;
        if (R_SUCCEEDED(fs::getFreeStorageSD(freeBytes))) {
            freeGB = static_cast<double>(freeBytes) / 1073741824.0;
            if (freeBytes < static_cast<s64>(TOTAL_BLOCKS_MB + 16) * static_cast<s64>(BLOCK_SIZE)) {
                ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
                return "ERRO: Espaço livre insuficiente no microSD (mínimo 48 MB livres para executar o teste).";
            }
        }

        std::vector<uint8_t> writeBuf(BLOCK_SIZE);
        std::vector<uint8_t> readBuf(BLOCK_SIZE);

        int writeErrors = 0;
        int readErrors = 0;
        int corruptBlocks = 0;

        // Fase 1: Escrita de 32 MB com padrao unico por bloco (detecta cartao falso / bad blocks)
        auto tWriteStart = std::chrono::steady_clock::now();
        FILE* fp = fopen(testFile.c_str(), "wb");
        if (!fp) {
            ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
            return "FALHA CRÍTICA: Não foi possível criar o arquivo de teste no microSD!\nO cartão pode estar corrompido, protegido contra gravação ou com defeito.";
        }

        for (int b = 0; b < TOTAL_BLOCKS_MB; b++) {
            if (ProgressEvent::instance().getInterupt()) break;
            uint32_t seed = 0x5A3C19F0u ^ static_cast<uint32_t>(b * 2654435761u);
            uint32_t* ptr = reinterpret_cast<uint32_t*>(writeBuf.data());
            for (size_t i = 0; i < BLOCK_SIZE / 4; i++) {
                seed ^= seed << 13;
                seed ^= seed >> 17;
                seed ^= seed << 5;
                ptr[i] = seed;
            }
            if (fwrite(writeBuf.data(), 1, BLOCK_SIZE, fp) != BLOCK_SIZE) {
                writeErrors++;
                break;
            }
            ProgressEvent::instance().incrementStep(1);
        }
        fflush(fp);
        fclose(fp);
        auto tWriteEnd = std::chrono::steady_clock::now();
        double writeSecs = std::max(0.01, std::chrono::duration<double>(tWriteEnd - tWriteStart).count());
        double writeMBs = static_cast<double>(TOTAL_BLOCKS_MB) / writeSecs;

        // Fase 2: Leitura e comparacao byte a byte dos 32 MB
        auto tReadStart = std::chrono::steady_clock::now();
        fp = fopen(testFile.c_str(), "rb");
        if (!fp) {
            readErrors++;
        }
        else {
            for (int b = 0; b < TOTAL_BLOCKS_MB; b++) {
                if (ProgressEvent::instance().getInterupt()) break;
                if (fread(readBuf.data(), 1, BLOCK_SIZE, fp) != BLOCK_SIZE) {
                    readErrors++;
                    break;
                }
                uint32_t seed = 0x5A3C19F0u ^ static_cast<uint32_t>(b * 2654435761u);
                uint32_t* expected = reinterpret_cast<uint32_t*>(writeBuf.data());
                for (size_t i = 0; i < BLOCK_SIZE / 4; i++) {
                    seed ^= seed << 13;
                    seed ^= seed >> 17;
                    seed ^= seed << 5;
                    expected[i] = seed;
                }
                if (memcmp(writeBuf.data(), readBuf.data(), BLOCK_SIZE) != 0) {
                    corruptBlocks++;
                }
                ProgressEvent::instance().incrementStep(1);
            }
            fclose(fp);
        }
        auto tReadEnd = std::chrono::steady_clock::now();
        double readSecs = std::max(0.01, std::chrono::duration<double>(tReadEnd - tReadStart).count());
        double readMBs = static_cast<double>(TOTAL_BLOCKS_MB) / readSecs;

        // Remove arquivo de teste
        std::error_code ec;
        std::filesystem::remove(testFile, ec);

        // Fase 3: Verificacao de leitura de pastas criticas do sistema
        int dirErrors = 0;
        const char* criticalDirs[4] = {"/atmosphere", "/bootloader", "/switch", "/emuMMC"};
        for (int i = 0; i < 4; i++) {
            std::error_code dec;
            if (std::filesystem::exists(criticalDirs[i], dec)) {
                int count = 0;
                for (auto it = std::filesystem::directory_iterator(criticalDirs[i], dec); it != std::filesystem::directory_iterator(); it.increment(dec)) {
                    if (dec) {
                        dirErrors++;
                        break;
                    }
                    if (++count >= 50) break;
                }
            }
            if (dec) dirErrors++;
            ProgressEvent::instance().incrementStep(1);
        }

        ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());

        bool healthy = (writeErrors == 0 && readErrors == 0 && corruptBlocks == 0 && dirErrors == 0);
        std::string statusTitle = healthy
            ? "\u2605 RESULTADO: CARTÃO microSD SAUDÁVEL!"
            : "\uE150 ALERTA: POSSÍVEL CORRUPÇÃO DETECTADA!";

        return fmt::format(
            "{}\n\n"
            "• Teste de dados (32 MB): {} blocos corrompidos\n"
            "• Erros de escrita: {}  |  Erros de leitura: {}\n"
            "• Velocidade de escrita: {:.1f} MB/s\n"
            "• Velocidade de leitura: {:.1f} MB/s\n"
            "• Integridade das pastas do sistema: {}\n"
            "• Espaço livre atual: {:.2f} GB",
            statusTitle,
            corruptBlocks,
            writeErrors,
            readErrors,
            writeMBs,
            readMBs,
            dirErrors == 0 ? "OK (0 erros de I/O)" : fmt::format("{} erro(s) de leitura!", dirErrors),
            freeGB);
    }
}  // namespace util