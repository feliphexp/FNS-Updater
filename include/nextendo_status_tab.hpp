#pragma once

#include <borealis.hpp>
#include <string>

class NextendoStatusTab : public brls::List
{
private:
    bool loaded = false;
    void fetchAndRenderStatus();

public:
    NextendoStatusTab();
    void willAppear(bool resetState = false) override;
};
