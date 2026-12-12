#pragma once

#include <switch.h>

#include <functional>
#include <set>
#include <string>
#include <vector>

#include "constants.hpp"
#include "migration_types.hpp"

namespace extract {
    static constexpr u32 MaxTitleCount = 64000;
    typedef struct Title
    {
        std::string id;
        std::string name;
        bool operator==(const Title& x) const
        {
            return id == x.id;
        }

        bool operator<(const Title& x) const
        {
            return id < x.id;
        }
    } Title;

    void extract(
        const std::string& filename, const std::string& workingPath = ROOT_PATH, int overwriteInis = 1, std::function<void()> func = []() { return; });
    void installCfwPack(const std::string& zipPath, bool fullClean, bool isErista);
    migration::MigrationResult prepareCfwMigration(const migration::PackOperationDescriptor& descriptor);
    migration::MigrationResult restoreCfwTransaction(const std::string& txId);
    migration::MigrationResult deleteCfwTransactionBackup(const std::string& txId, bool explicitUserConfirmation);
    void restoreCfwBackup();
    void deleteCfwBackup();
    int extractCheats(const std::string& filename, bool onlyInstalled = true);
    std::vector<std::string> getInstalledTitlesNs();
    std::vector<std::string> excludeTitles(const std::string& path, const std::vector<std::string>& listedTitles);
    void writeTitlesToFile(const std::set<std::string>& titles, const std::string& path);
    bool isBID(const std::string& bid);
}  // namespace extract