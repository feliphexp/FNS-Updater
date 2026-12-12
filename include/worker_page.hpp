#pragma once

#include <atomic>
#include <borealis.hpp>
#include <functional>
#include <memory>
#include <string>
#include <thread>

#include "migration_types.hpp"

typedef std::function<void()> worker_func_t;

class WorkerPage : public brls::View
{
private:
    brls::ProgressDisplay* progressDisp = nullptr;
    brls::StagedAppletFrame* frame;
    brls::Button* button;
    brls::Label* label;
    std::string text;
    std::string lastLabelText;
    int progressValue = 0;
    bool workStarted = false;
    bool draw_page = true;
    bool allowCancel = true;
    std::atomic<bool> workDone{false};
    brls::Image* icon = nullptr;
    std::thread* workerThread = nullptr;
    worker_func_t workerFunc;
    std::shared_ptr<migration::MigrationResult> explicitResult;

public:
    WorkerPage(
        brls::StagedAppletFrame* frame,
        const std::string& text,
        worker_func_t worker_func,
        const bool& isUpdating = false,
        std::shared_ptr<migration::MigrationResult> explicitTxResult = nullptr);
    ~WorkerPage();

    void draw(NVGcontext* vg, int x, int y, unsigned width, unsigned height, brls::Style* style, brls::FrameContext* ctx) override;
    void layout(NVGcontext* vg, brls::Style* style, brls::FontStash* stash) override;
    void doWork();
    brls::View* getDefaultFocus() override;
};
