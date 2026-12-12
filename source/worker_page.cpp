#include "worker_page.hpp"

#include <functional>
#include <string>

#include "constants.hpp"
#include "download.hpp"
#include "extract.hpp"
#include "main_frame.hpp"
#include "progress_event.hpp"
#include "utils.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

WorkerPage::WorkerPage(
    brls::StagedAppletFrame* frame,
    const std::string& text,
    worker_func_t worker_func,
    const bool& isUpdating,
    std::shared_ptr<migration::MigrationResult> explicitTxResult)
    : frame(frame), text(text), allowCancel(!isUpdating), workerFunc(worker_func), explicitResult(std::move(explicitTxResult))
{
    this->icon = (new brls::Image("romfs:/gui_icon.png"));

    this->progressDisp = new brls::ProgressDisplay();
    this->progressDisp->setParent(this);

    this->label = new brls::Label(brls::LabelStyle::DIALOG, text, true);
    this->label->setHorizontalAlign(NVG_ALIGN_CENTER);
    this->label->setParent(this);

    this->button = new brls::Button(brls::ButtonStyle::REGULAR);
    this->button->setParent(this);

    if (this->allowCancel)
    {
        this->registerAction("menus/common/cancel"_i18n, brls::Key::B, [this] {
            ProgressEvent::instance().setInterupt(true);
            return true;
        });
        this->registerAction("", brls::Key::A, [this] { return true; });
        this->registerAction("", brls::Key::PLUS, [this] { return true; });
    }
    else
    {
        this->registerAction("", brls::Key::A, [this] { return true; });
        this->registerAction("", brls::Key::B, [this] { return true; });
        this->registerAction("", brls::Key::PLUS, [this] { return true; });
    }
}

void WorkerPage::draw(NVGcontext* vg, int x, int y, unsigned width, unsigned height, brls::Style* style, brls::FrameContext* ctx)
{
    this->icon->frame(ctx);

    if (this->draw_page) {
        if (!this->workStarted) {
            this->workStarted = true;
            this->workDone.store(false);
            appletSetMediaPlaybackState(true);
            ProgressEvent::instance().reset();
            workerThread = new std::thread(&WorkerPage::doWork, this);
        }
        else if (this->workDone.load()) {
            if (this->workerThread != nullptr) {
                if (this->workerThread->joinable()) {
                    this->workerThread->join();
                }
                delete this->workerThread;
                this->workerThread = nullptr;
            }
            appletSetMediaPlaybackState(false);
            this->draw_page = false;

            // Quando ha resultado explicito de transacao, progresso completo e HTTP < 400 sao insuficientes:
            // exige explicitResult->ok == true para avancar de estagio!
            if (this->explicitResult != nullptr) {
                if (this->explicitResult->cancelled || ProgressEvent::instance().getInterupt()) {
                    brls::Application::popView();
                }
                else if (!this->explicitResult->ok) {
                    std::string msg = fmt::format(
                        "[{}] {}\n\nEstado: {}\n{}\n\nAção recomendada:\n{}\n\nLog: {}",
                        this->explicitResult->errorCode.empty() ? "MIGRATION_ERROR" : this->explicitResult->errorCode,
                        this->explicitResult->summary.empty() ? "Operação interrompida." : this->explicitResult->summary,
                        migration::phaseToDisplayPtBr(this->explicitResult->resultingPhase),
                        this->explicitResult->detail,
                        this->explicitResult->recommendedAction.empty()
                            ? "Consulte /config/fns-updater/last_update.log em Ferramentas."
                            : this->explicitResult->recommendedAction,
                        this->explicitResult->logPath.empty() ? FNS_LAST_UPDATE_LOG : this->explicitResult->logPath);
                    brls::Application::crash(msg);
                }
                else {
                    ProgressEvent::instance().setStatusCode(0);
                    frame->nextStage();
                }
            }
            else if (ProgressEvent::instance().getInterupt()) {
                brls::Application::popView();
            }
            else if (ProgressEvent::instance().getStatusCode() > 399) {
                brls::Application::crash(fmt::format("menus/errors/error_message"_i18n, util::getErrorMessage(ProgressEvent::instance().getStatusCode())));
            }
            else {
                ProgressEvent::instance().setStatusCode(0);
                frame->nextStage();
            }
        }
        else {
            int maxStep = std::max(1, ProgressEvent::instance().getMax());
            int step = std::min(std::max(0, ProgressEvent::instance().getStep()), maxStep);
            this->progressDisp->setProgress(step, maxStep);
            this->progressDisp->frame(ctx);

            std::string newLabel = text;
            std::string phase = ProgressEvent::instance().getPhaseText();
            if (ProgressEvent::instance().getTotal() > 0.0) {
                newLabel = fmt::format("{0} ({1:.1f} MB de {2:.1f} MB - {3:.1f} MB/s)",
                    phase.empty() ? text : phase,
                    ProgressEvent::instance().getNow() / 0x100000,
                    ProgressEvent::instance().getTotal() / 0x100000,
                    ProgressEvent::instance().getSpeed() / 0x100000);
            }
            else if (!phase.empty()) {
                if (maxStep > 1 && step > 0) {
                    newLabel = fmt::format("{0} ({1} / {2})", phase, step, maxStep);
                }
                else {
                    newLabel = phase;
                }
            }
            else if (maxStep > 1 && step > 0) {
                newLabel = fmt::format("{0} ({1} / {2})", text, step, maxStep);
            }

            if (newLabel != this->lastLabelText) {
                this->lastLabelText = newLabel;
                this->label->setText(newLabel);
            }
            this->label->frame(ctx);
        }
    }
}

void WorkerPage::layout(NVGcontext* vg, brls::Style* style, brls::FontStash* stash)
{
    this->icon->setWidth(52);
    this->icon->setHeight(52);
    this->icon->setBoundaries(style->AppletFrame.imageLeftPadding, style->AppletFrame.imageTopPadding, style->AppletFrame.imageSize, style->AppletFrame.imageSize);
    this->icon->invalidate(true);

    this->label->setWidth(roundf((float)this->width * style->CrashFrame.labelWidth));

    this->label->setBoundaries(
        this->x + this->width / 2 - this->label->getWidth() / 2,
        this->y + (this->height - style->AppletFrame.footerHeight) / 2,
        this->label->getWidth(),
        this->label->getHeight());

    this->progressDisp->setBoundaries(
        this->x + this->width / 2 - style->CrashFrame.buttonWidth,
        this->y + this->height / 2,
        style->CrashFrame.buttonWidth * 2,
        style->CrashFrame.buttonHeight);
}

void WorkerPage::doWork()
{
    try {
        if (this->workerFunc)
            this->workerFunc();
    }
    catch (...) {
        if (this->explicitResult != nullptr) {
            this->explicitResult->ok = false;
            this->explicitResult->errorCode = "UNHANDLED_EXCEPTION";
            this->explicitResult->summary = "Exceção interna durante a operação.";
        }
        ProgressEvent::instance().setStatusCode(500);
    }
    ProgressEvent::instance().setStep(ProgressEvent::instance().getMax());
    this->workDone.store(true);
}

brls::View* WorkerPage::getDefaultFocus()
{
    return this->button;
}

WorkerPage::~WorkerPage()
{
    if (this->workerThread != nullptr) {
        ProgressEvent::instance().setInterupt(true);
        if (this->workerThread->joinable()) {
            this->workerThread->join();
        }
        delete this->workerThread;
        this->workerThread = nullptr;
    }
    appletSetMediaPlaybackState(false);
    delete this->icon;
    delete this->progressDisp;
    delete this->label;
    delete this->button;
}
