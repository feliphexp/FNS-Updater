#pragma once

#include <borealis.hpp>
#include <json.hpp>
#include <string>

#include "migration_types.hpp"

class AmsTab : public brls::List
{
private:
    brls::ListItem* listItem = nullptr;
    brls::Label* description = nullptr;
    bool erista = false;
    bool loaded = false;

    void RenderActiveTransactionSection();
    void CreateAuthenticatedPackItems(const std::string& apiUrl, migration::PackKind kind, const std::string& packLabel, int maxItems);
    void CreateStagedFrames(const migration::PackOperationDescriptor& descriptor);

public:
    AmsTab(const nlohmann::json& nxlinks, const bool erista = true);
    void willAppear(bool resetState = false) override;
};
