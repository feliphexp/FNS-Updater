#pragma once

#include <borealis.hpp>
#include <chrono>
#include <functional>
#include <string>

class ConfirmPage : public brls::View
{
private:
    brls::Button* button = nullptr;
    brls::Label* label = nullptr;
    brls::Image* icon = nullptr;
    std::chrono::system_clock::time_point start = std::chrono::high_resolution_clock::now();
    bool done = false;
    bool reboot = false;
    bool erista = true;
    bool rebootVerifiedGate = true;
    std::function<std::string()> dynamicTextFn;
    bool dynamicTextApplied = false;

public:
    ConfirmPage(
        brls::StagedAppletFrame* frame,
        const std::string& text,
        bool done = false,
        bool reboot = false,
        bool erista = true,
        const bool& isUpdating = false,
        bool rebootVerified = true,
        std::function<std::string()> dynamicText = nullptr);
    ~ConfirmPage();

    void draw(NVGcontext* vg, int x, int y, unsigned width, unsigned height, brls::Style* style, brls::FrameContext* ctx) override;
    void layout(NVGcontext* vg, brls::Style* style, brls::FontStash* stash) override;
    brls::View* getDefaultFocus() override;
};