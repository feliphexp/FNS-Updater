#include "extract.hpp"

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

#include "boot_profiles.hpp"
#include "current_cfw.hpp"
#include "download.hpp"
#include "fs.hpp"
#include "main_frame.hpp"
#include "migration_tx.hpp"
#include "progress_event.hpp"
#include "safe_zip.hpp"
#include "utils.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

namespace extract {

    namespace {
        safezip::ExtractCallbacks makeSwitchCallbacks()
        {
            safezip::ExtractCallbacks cb;
            cb.onProgress = [](int current, int total, const std::string& phase) {
                ProgressEvent::instance().setTotalCount(0);
                ProgressEvent::instance().setTotalSteps(total > 0 ? total : 1);
                ProgressEvent::instance().setStep(current);
                if (!phase.empty()) {
                    ProgressEvent::instance().setPhaseText(phase);
                }
            };
            cb.shouldCancel = []() -> bool {
                return ProgressEvent::instance().getInterupt();
            };
            cb.onYield = []() {
                svcSleepThread(500000ULL);  // 0.5 ms yield: mantem UI Borealis e botoes 100% responsivos
            };
            return cb;
        }
        migration::ProgressCallbacks makeMigrationCallbacks()
        {
            migration::ProgressCallbacks cb;
            cb.onProgress = [](int current, int total, const std::string& phase) {
                ProgressEvent::instance().setTotalCount(0);
                ProgressEvent::instance().setTotalSteps(total > 0 ? total : 1);
                ProgressEvent::instance().setStep(current);
                if (!phase.empty()) {
                    ProgressEvent::instance().setPhaseText(phase);
                }
            };
            cb.shouldCancel = []() -> bool {
                return ProgressEvent::instance().getInterupt();
            };
            cb.onYield = []() {
                svcSleepThread(500000ULL);
            };
            return cb;
        }
    }  // namespace

    migration::MigrationResult prepareCfwMigration(const migration::PackOperationDescriptor& descriptor)
    {
        s64 freeStorage = 0;
        uint64_t freeBytes = 0;
        if (R_SUCCEEDED(fs::getFreeStorageSD(freeStorage)) && freeStorage > 0) {
            freeBytes = static_cast<uint64_t>(freeStorage);
        }

        migration::PreflightInfo preflight = migration::collectPreflightInfo(ROOT_PATH, FNS_RECOVERY_ROMFS_PATH);
        auto cb = makeMigrationCallbacks();
        migration::MigrationResult res = migration::prepareMigration(
            ROOT_PATH,
            descriptor,
            preflight,
            util::getCurrentNroPath(),
            cb,
            freeBytes,
            FNS_CA_BUNDLE_PATH);

        if (!res.ok && !res.cancelled) {
            ProgressEvent::instance().setErrorDetail(res.summary + "\n" + res.detail);
            ProgressEvent::instance().setStatusCode(res.httpStatus > 399 ? res.httpStatus : 500);
        }
        ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
        return res;
    }

    migration::MigrationResult restoreCfwTransaction(const std::string& txId)
    {
        auto cb = makeMigrationCallbacks();
        migration::MigrationResult res = migration::restoreTransaction(
            ROOT_PATH,
            txId,
            util::getCurrentNroPath(),
            cb);
        if (!res.ok) {
            ProgressEvent::instance().setErrorDetail(res.summary + "\n" + res.detail);
            ProgressEvent::instance().setStatusCode(500);
        }
        ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
        return res;
    }

    migration::MigrationResult deleteCfwTransactionBackup(const std::string& txId, bool explicitUserConfirmation)
    {
        auto cb = makeMigrationCallbacks();
        migration::MigrationResult res = migration::deleteTransactionBackup(
            ROOT_PATH,
            txId,
            explicitUserConfirmation,
            cb);
        if (!res.ok) {
            ProgressEvent::instance().setErrorDetail(res.summary + "\n" + res.detail);
            ProgressEvent::instance().setStatusCode(423);
        }
        ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
        return res;
    }

    void installCfwPack(const std::string& zipPath, bool fullClean, bool isErista)
    {
        (void)zipPath;
        (void)fullClean;
        (void)isErista;
        // Caminho legado bloqueado por seguranca: exige descritor autenticado e fluxo transacional.
        ProgressEvent::instance().setErrorDetail(
            "O caminho legado de instalação direta de CFW foi bloqueado por segurança. "
            "Use a migração autenticada CNX ↔ Kefir com validação PK31/fusee e recuperação pelo Hekate.");
        ProgressEvent::instance().setStatusCode(423);
        ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
    }

    void restoreCfwBackup()
    {
        auto cb = makeSwitchCallbacks();
        safezip::ExtractResult res = safezip::restoreBackupSafely(ROOT_PATH, "/_fns_backup_cfw", cb);
        if (!res.success) {
            if (!res.errorMessage.empty()) {
                ProgressEvent::instance().setErrorDetail(res.errorMessage);
            }
            ProgressEvent::instance().setStatusCode(res.httpLikeError > 0 ? res.httpLikeError : 500);
        }
        ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
    }

    void deleteCfwBackup()
    {
        auto cb = makeSwitchCallbacks();
        safezip::ExtractResult res = safezip::deleteBackupSafely("/_fns_backup_cfw", cb);
        if (!res.success) {
            if (!res.errorMessage.empty()) {
                ProgressEvent::instance().setErrorDetail(res.errorMessage);
            }
            ProgressEvent::instance().setStatusCode(res.httpLikeError > 0 ? res.httpLikeError : 500);
        }
        ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
    }

    void extract(const std::string& filename, const std::string& workingPath, int overwriteInis, std::function<void()> func)
    {
        (void)func;
        safezip::makeDirs(workingPath);

        std::set<std::string> ignoreList = fs::readLineByLine(fmt::format(FILES_IGNORE, BASE_FOLDER_NAME));
        auto cb = makeSwitchCallbacks();

        std::string selfNorm = util::getCurrentNroPath();
        while (!selfNorm.empty() && selfNorm.front() == '/') selfNorm.erase(selfNorm.begin());

        auto filter = [&](const safezip::ZipEntryMeta& entry) -> bool {
            if (entry.isDirectory) return true;
            std::string lower = util::lowerCase(entry.name);

            // Nunca sobrescreve o proprio FNS-Updater em execucao
            if (workingPath == "/" && lower == util::lowerCase(selfNorm)) return false;

            if (workingPath == "/" &&
                (lower == "switch/tinfoil/credentials.json" ||
                 lower == "switch/tinfoil/gdrive.token" ||
                 lower == "switch/tinfoil/locations.conf" ||
                 lower == "switch/tinfoil/options.json" ||
                 lower.find("switch/tinfoil/themes") != std::string::npos)) {
                return false;
            }

            bool isIni = (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".ini");
            bool isIgnored = (std::find_if(ignoreList.begin(), ignoreList.end(), [&entry](const std::string& ignored) {
                if (ignored.empty()) return false;
                size_t pos = ("/" + entry.name).find(ignored);
                return (pos == 0 || pos == 1);
            }) != ignoreList.end());

            if ((overwriteInis == 0 && isIni) || isIgnored) {
                std::error_code ec;
                std::string dest = (workingPath == "/") ? ("/" + entry.name) : (workingPath + "/" + entry.name);
                if (std::filesystem::exists(dest, ec)) return false;
            }
            return true;
        };

        safezip::ExtractResult res = safezip::extractZipVerified(filename, workingPath, cb, filter);
        if (!res.success && !res.cancelled) {
            if (!res.errorMessage.empty()) {
                ProgressEvent::instance().setErrorDetail(res.errorMessage);
            }
            ProgressEvent::instance().setStatusCode(res.httpLikeError > 0 ? res.httpLikeError : 500);
        }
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

        safezip::makeDirs(AMS_PATH);
        auto cb = makeSwitchCallbacks();

        auto filter = [&](const safezip::ZipEntryMeta& entry) -> bool {
            if (entry.isDirectory) return false;
            if (!onlyInstalled) return true;
            if (entry.name.size() >= 25 && entry.name.rfind("contents/", 0) == 0) {
                std::string tid = util::upperCase(entry.name.substr(9, 16));
                return installedSet.find(tid) != installedSet.end();
            }
            return false;
        };

        safezip::ExtractResult res = safezip::extractZipVerified(filename, AMS_PATH, cb, filter);
        ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
        return res.filesExtracted;
    }
}  // namespace extract