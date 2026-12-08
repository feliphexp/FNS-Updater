#pragma once

#include <borealis.hpp>
#include <string>
#include <vector>

class FnsPurpleTheme : public brls::Theme
{
public:
    FnsPurpleTheme();
};

class FnsStyle : public brls::HorizonStyle
{
public:
    FnsStyle();
};

class FnsPurpleBackground : public brls::Background
{
public:
    FnsPurpleBackground() = default;
    void preFrame() override {}
    void postFrame() override {}
    void draw(NVGcontext* vg, int x, int y, unsigned width, unsigned height, brls::Style* style, brls::FrameContext* ctx) override;
};

class FnsHeroCard : public brls::View
{
private:
    int iconImage = 0;
    std::string fwVersion;
    std::string cfwInfo;
    std::string hardwareRev;
    std::string sdFreeText;

public:
    FnsHeroCard(const std::string& fwVersion, const std::string& cfwInfo, const std::string& hardwareRev, const std::string& sdFreeText);
    ~FnsHeroCard();

    void draw(NVGcontext* vg, int x, int y, unsigned width, unsigned height, brls::Style* style, brls::FrameContext* ctx) override;
    void layout(NVGcontext* vg, brls::Style* style, brls::FontStash* stash) override;
};

struct DashboardMetric
{
    std::string label;
    std::string value;
    std::string subValue;
    float progress = -1.0f;  // 0.0..1.0 para exibir barra de uso (ex: cartao microSD)
};

class FnsDashboardGrid : public brls::View
{
private:
    std::vector<DashboardMetric> metrics;

public:
    FnsDashboardGrid(const std::vector<DashboardMetric>& metrics);
    void draw(NVGcontext* vg, int x, int y, unsigned width, unsigned height, brls::Style* style, brls::FrameContext* ctx) override;
    void layout(NVGcontext* vg, brls::Style* style, brls::FontStash* stash) override;
};
