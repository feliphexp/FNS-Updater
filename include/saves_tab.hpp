#pragma once

#include <borealis.hpp>
#include <string>
#include <vector>

struct SaveEntry
{
    std::string titleId;
    std::string gameName;
    std::string saveTitle;
    std::string description;
    std::string author;
    std::string url;
    bool installed = false;
};

class SavesTab : public brls::List
{
private:
    std::vector<SaveEntry> allSaves;
    bool catalogLoaded = false;

    void ensureCatalogLoaded();
    void openSearchPopup();
    void openInstalledPopup();
    void openBrowseLetterPopup(char fromLetter, char toLetter);
    void downloadSave(const SaveEntry& entry);
    brls::ListItem* createSaveItem(const SaveEntry& entry);

public:
    SavesTab();
};
