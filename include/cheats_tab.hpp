#pragma once

#include <borealis.hpp>
#include <string>

class CheatsTab : public brls::List
{
private:
    void downloadAndInstallCheats(const std::string& label, const std::string& url, bool onlyInstalled);
    void removeAllCheats();

public:
    CheatsTab();
};
