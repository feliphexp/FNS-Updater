#include "extract.hpp"

#include <unzip.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <ranges>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "current_cfw.hpp"
#include "download.hpp"
#include "fs.hpp"
#include "main_frame.hpp"
#include "progress_event.hpp"
#include "utils.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

namespace extract {

    namespace {
        constexpr size_t EXTRACT_BUF_SIZE = 256 * 1024;  // 256 KB buffer para extracao rapida no microSD

        std::string normalizePath(std::string base, const std::string& rel)
        {
            if (base.empty()) base = "/";
            if (base.back() != '/') base.push_back('/');
            std::string cleanRel = rel;
            std::replace(cleanRel.begin(), cleanRel.end(), '\\', '/');
            while (!cleanRel.empty() && cleanRel.front() == '/') {
                cleanRel.erase(cleanRel.begin());
            }
            return base + cleanRel;
        }

        bool extractCurrentZipFileToDisk(unzFile zf, const std::string& destPath, std::vector<char>& ioBuf)
        {
            size_t slash = destPath.find_last_of('/');
            if (slash != std::string::npos && slash > 0) {
                fs::createTree(destPath.substr(0, slash + 1));
            }

            if (unzOpenCurrentFile(zf) != UNZ_OK) {
                return false;
            }

            FILE* fp = fopen(destPath.c_str(), "wb");
            if (!fp) {
                // Tenta remover se o arquivo antigo estiver somente leitura
                std::remove(destPath.c_str());
                fp = fopen(destPath.c_str(), "wb");
            }

            if (!fp) {
                unzCloseCurrentFile(zf);
                return false;
            }

            bool ok = true;
            while (true) {
                if (ProgressEvent::instance().getInterupt()) {
                    ok = false;
                    break;
                }
                int bytesRead = unzReadCurrentFile(zf, ioBuf.data(), static_cast<unsigned int>(ioBuf.size()));
                if (bytesRead < 0) {
                    ok = false;
                    break;
                }
                if (bytesRead == 0) {
                    break;
                }
                if (fwrite(ioBuf.data(), 1, static_cast<size_t>(bytesRead), fp) != static_cast<size_t>(bytesRead)) {
                    ok = false;
                    break;
                }
            }

            fclose(fp);
            unzCloseCurrentFile(zf);
            return ok;
        }
    }  // namespace

    void extract(const std::string& filename, const std::string& workingPath, int overwriteInis, std::function<void()> func)
    {
        (void)func;
        std::error_code ec;
        if (!std::filesystem::exists(workingPath, ec)) {
            fs::createTree(workingPath);
        }
        chdir(workingPath.c_str());

        unzFile zf = unzOpen64(filename.c_str());
        if (!zf) {
            ProgressEvent::instance().setStatusCode(415);
            ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
            return;
        }

        unz_global_info64 gi{};
        int totalEntries = 1;
        if (unzGetGlobalInfo64(zf, &gi) == UNZ_OK && gi.number_entry > 0) {
            totalEntries = static_cast<int>(gi.number_entry);
        }

        // Checa espaco livre percorrendo rapidamente o diretorio central (O(N), instantaneo)
        s64 uncompressedSize = 0;
        if (unzGoToFirstFile(zf) == UNZ_OK) {
            do {
                unz_file_info64 fi{};
                if (unzGetCurrentFileInfo64(zf, &fi, nullptr, 0, nullptr, 0, nullptr, 0) == UNZ_OK) {
                    uncompressedSize += static_cast<s64>(fi.uncompressed_size);
                }
            } while (unzGoToNextFile(zf) == UNZ_OK);
        }

        s64 freeStorage = 0;
        if (R_SUCCEEDED(fs::getFreeStorageSD(freeStorage)) && uncompressedSize > 0 && uncompressedSize * 1.1 > freeStorage) {
            unzClose(zf);
            ProgressEvent::instance().setStatusCode(507);
            ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
            return;
        }

        ProgressEvent::instance().setTotalCount(0);
        ProgressEvent::instance().setTotalSteps(totalEntries);
        ProgressEvent::instance().setStep(0);

        std::set<std::string> ignoreList = fs::readLineByLine(fmt::format(FILES_IGNORE, BASE_FOLDER_NAME));
        std::vector<char> ioBuf(EXTRACT_BUF_SIZE);
        char nameBuf[512];

        if (unzGoToFirstFile(zf) == UNZ_OK) {
            do {
                if (ProgressEvent::instance().getInterupt()) {
                    break;
                }

                unz_file_info64 fi{};
                memset(nameBuf, 0, sizeof(nameBuf));
                if (unzGetCurrentFileInfo64(zf, &fi, nameBuf, sizeof(nameBuf) - 1, nullptr, 0, nullptr, 0) != UNZ_OK) {
                    ProgressEvent::instance().incrementStep(1);
                    continue;
                }

                std::string entryName(nameBuf);
                std::replace(entryName.begin(), entryName.end(), '\\', '/');
                if (entryName.empty()) {
                    ProgressEvent::instance().incrementStep(1);
                    continue;
                }

                // Entrada de diretorio: apenas cria a pasta
                if (entryName.back() == '/') {
                    fs::createTree(normalizePath(workingPath, entryName));
                    ProgressEvent::instance().incrementStep(1);
                    continue;
                }

                std::string destPath = normalizePath(workingPath, entryName);
                bool isIni = (entryName.size() >= 4 && entryName.substr(entryName.size() - 4) == ".ini");
                bool isIgnored = (std::find_if(ignoreList.begin(), ignoreList.end(), [&entryName](const std::string& ignored) {
                    if (ignored.empty()) return false;
                    size_t pos = ("/" + entryName).find(ignored);
                    return (pos == 0 || pos == 1);
                }) != ignoreList.end());

                if ((overwriteInis == 0 && isIni) || isIgnored) {
                    if (!std::filesystem::exists(destPath, ec)) {
                        extractCurrentZipFileToDisk(zf, destPath, ioBuf);
                    }
                }
                else if (entryName == "atmosphere/stratosphere.romfs" || entryName == "atmosphere/package3") {
                    // Extrai diretamente no caminho oficial (sem .apg legado do CNX) para evitar 'Incorrect fusee version!'
                    std::filesystem::remove(destPath, ec);
                    extractCurrentZipFileToDisk(zf, destPath, ioBuf);
                }
                else if ((workingPath == "/") &&
                         (entryName == "switch/tinfoil/credentials.json" ||
                          entryName == "switch/tinfoil/gdrive.token" ||
                          entryName == "switch/tinfoil/locations.conf" ||
                          entryName == "switch/tinfoil/options.json" ||
                          entryName.find("switch/tinfoil/themes") != std::string::npos)) {
                    // Preserva credenciais/temas do Tinfoil
                }
                else {
                    extractCurrentZipFileToDisk(zf, destPath, ioBuf);
                    if (entryName.rfind("hekate_ctcaer", 0) == 0) {
                        fs::copyFile(destPath, UPDATE_BIN_PATH);
                    }
                }

                ProgressEvent::instance().incrementStep(1);
            } while (unzGoToNextFile(zf) == UNZ_OK);
        }

        unzClose(zf);
        ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
    }

    std::vector<std::string> getInstalledTitlesNs()
    {
        std::vector<std::string> titles;
        constexpr s32 MAX_RECORDS = 2048;
        std::vector<NsApplicationRecord> records(MAX_RECORDS);
        s32 recordCount = 0;

        if (R_SUCCEEDED(nsListApplicationRecord(records.data(), MAX_RECORDS, 0, &recordCount))) {
            titles.reserve(recordCount);
            for (s32 i = 0; i < recordCount; i++) {
                if (records[i].application_id != 0) {
                    titles.push_back(util::formatApplicationId(records[i].application_id));
                }
            }
        }
        std::sort(titles.begin(), titles.end());
        return titles;
    }

    std::vector<std::string> excludeTitles(const std::string& path, const std::vector<std::string>& listedTitles)
    {
        std::vector<std::string> titles;
        std::ifstream file(path);
        std::string name;

        if (file.is_open()) {
            std::string line;
            while (std::getline(file, line)) {
                std::transform(line.begin(), line.end(), line.begin(), ::toupper);
                for (size_t i = 0; i < listedTitles.size(); i++) {
                    if (line == listedTitles[i]) {
                        titles.push_back(line);
                        break;
                    }
                }
            }
        }

        std::sort(titles.begin(), titles.end());

        std::vector<std::string> diff;
        std::set_difference(listedTitles.begin(), listedTitles.end(), titles.begin(), titles.end(),
                            std::inserter(diff, diff.begin()));
        return diff;
    }

    int computeOffset(CFW cfw)
    {
        switch (cfw) {
            case CFW::ams:
                std::filesystem::create_directory(AMS_PATH);
                std::filesystem::create_directory(AMS_CONTENTS);
                chdir(AMS_PATH);
                return std::string(CONTENTS_PATH).length();
                break;
            case CFW::rnx:
                std::filesystem::create_directory(REINX_PATH);
                std::filesystem::create_directory(REINX_CONTENTS);
                chdir(REINX_PATH);
                return std::string(CONTENTS_PATH).length();
                break;
            case CFW::sxos:
                std::filesystem::create_directory(SXOS_PATH);
                std::filesystem::create_directory(SXOS_TITLES);
                chdir(SXOS_PATH);
                return std::string(TITLES_PATH).length();
                break;
        }
        return 0;
    }

    bool isBID(const std::string& bid)
    {
        for (char const& c : bid) {
            if (!isxdigit(c)) return false;
        }
        return true;
    }

    void writeTitlesToFile(const std::set<std::string>& titles, const std::string& path)
    {
        std::ofstream updatedTitlesFile;
        std::set<std::string>::iterator it = titles.begin();
        updatedTitlesFile.open(path, std::ofstream::out | std::ofstream::trunc);
        if (updatedTitlesFile.is_open()) {
            while (it != titles.end()) {
                updatedTitlesFile << (*it) << std::endl;
                it++;
            }
            updatedTitlesFile.close();
        }
    }

    int extractCheats(const std::string& filename, bool onlyInstalled)
    {
        std::set<std::string> installedSet;
        if (onlyInstalled) {
            std::vector<std::string> tids = getInstalledTitlesNs();
            for (const auto& t : tids) {
                installedSet.insert(util::upperCase(t));
            }
        }

        std::error_code ec;
        if (!std::filesystem::exists(AMS_PATH, ec)) {
            fs::createTree(AMS_PATH);
        }
        chdir(AMS_PATH);

        unzFile zf = unzOpen64(filename.c_str());
        if (!zf) {
            ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
            return 0;
        }

        unz_global_info64 gi{};
        int totalEntries = 1;
        if (unzGetGlobalInfo64(zf, &gi) == UNZ_OK && gi.number_entry > 0) {
            totalEntries = static_cast<int>(gi.number_entry);
        }

        ProgressEvent::instance().setTotalCount(0);
        ProgressEvent::instance().setTotalSteps(totalEntries);
        ProgressEvent::instance().setStep(0);

        std::vector<char> ioBuf(EXTRACT_BUF_SIZE);
        char nameBuf[512];
        int extractedCount = 0;

        if (unzGoToFirstFile(zf) == UNZ_OK) {
            do {
                if (ProgressEvent::instance().getInterupt()) {
                    break;
                }

                unz_file_info64 fi{};
                memset(nameBuf, 0, sizeof(nameBuf));
                if (unzGetCurrentFileInfo64(zf, &fi, nameBuf, sizeof(nameBuf) - 1, nullptr, 0, nullptr, 0) != UNZ_OK) {
                    ProgressEvent::instance().incrementStep(1);
                    continue;
                }

                std::string entryName(nameBuf);
                std::replace(entryName.begin(), entryName.end(), '\\', '/');
                if (entryName.empty() || entryName.back() == '/') {
                    ProgressEvent::instance().incrementStep(1);
                    continue;
                }

                bool shouldExtract = !onlyInstalled;
                if (onlyInstalled && entryName.size() >= 25 && entryName.rfind("contents/", 0) == 0) {
                    std::string tid = util::upperCase(entryName.substr(9, 16));
                    if (installedSet.find(tid) != installedSet.end()) {
                        shouldExtract = true;
                    }
                }

                if (shouldExtract) {
                    std::string destPath = normalizePath(AMS_PATH, entryName);
                    if (extractCurrentZipFileToDisk(zf, destPath, ioBuf)) {
                        if (entryName.size() > 4 && entryName.substr(entryName.size() - 4) == ".txt") {
                            extractedCount++;
                        }
                    }
                }
                ProgressEvent::instance().incrementStep(1);
            } while (unzGoToNextFile(zf) == UNZ_OK);
        }

        unzClose(zf);
        ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
        return extractedCount;
    }
}  // namespace extract