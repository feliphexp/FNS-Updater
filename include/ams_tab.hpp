#pragma once

#include <borealis.hpp>
#include <json.hpp>
#include <string>

class AmsTab : public brls::List
{
private:
    brls::ListItem* listItem;
    brls::Label* description;
    bool erista;
    bool loaded = false;
    void CreateStagedFrames(const std::string& text, const std::string& url, const int& size, const std::string& pack, const std::string& body, const std::string& operation, bool erista, bool cleanInstall = false);
    void CreateGithubPackItems(const std::string& apiUrl, const std::string& packName, int maxItems, bool oneZipPerRelease, const std::string& ignoreTag = "");

public:
    AmsTab(const nlohmann::json& nxlinks, const bool erista = true);
    void willAppear(bool resetState = false) override;
};
