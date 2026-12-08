#pragma once

#include <borealis.hpp>
#include <string>
#include <vector>

struct FnsHomebrewEntry
{
    std::string displayName;
    std::string repoName;
    std::string description;
    std::string folderName;
    std::string nroFilename;
    std::string fallbackAsset;
    bool preferZip;
};

class FnsHomebrewsTab : public brls::List
{
private:
    void populateHomebrews();
    void installHomebrew(
        const std::string& displayName,
        const std::string& versionTag,
        const std::string& url,
        const std::string& body,
        const std::string& folderName,
        const std::string& nroFilename,
        bool isZip);

public:
    FnsHomebrewsTab();
};
