#include "confirm_page.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

#include "fs.hpp"
#include "main_frame.hpp"
#include "utils.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;
ConfirmPage::ConfirmPage(
    brls::StagedAppletFrame* frame,
    const std::string& text,
    bool done,
    bool reboot,
    bool erista,
    const bool& isUpdating,
    bool rebootVerified,
    std::function<std::string()> dynamicText)
    : done(done), reboot(reboot), erista(erista), rebootVerifiedGate(rebootVerified), dynamicTextFn(std::move(dynamicText))
{
    this->icon = (new brls::Image("romfs:/gui_icon.png"));

    this->button = (new brls::Button(brls::ButtonStyle::REGULAR))->setLabel(done ? "menus/common/back"_i18n : "menus/common/continue"_i18n);
    this->button->setParent(this);
    this->button->getClickEvent()->subscribe([frame, this, isUpdating](View* view) {
        if (!frame->isLastStage()) {
            frame->nextStage();
        }
        else if (isUpdating && std::filesystem::exists(util::getCurrentNroPath() + ".new")) {
            std::string nroPath = util::getCurrentNroPath();
            std::string tmpPath = nroPath + ".new";
            std::error_code ec;
            auto tmpSize = std::filesystem::file_size(tmpPath, ec);

            if (!ec && tmpSize > 500000) {
                // Usa app-forwarder.nro embutido no romfs para trocar o .nro apos encerrar o app (zero lock!)
                const std::string cfgDir = "/config/fns-updater/";
                const std::string fwdPath = cfgDir + "app-forwarder.nro";
                const std::string confPath = cfgDir + "update.conf";

                fs::createTree(cfgDir);
                fs::copyFile(ROMFS_FORWARDER, fwdPath);

                std::ofstream conf(confPath, std::ofstream::out | std::ofstream::trunc);
                if (conf.is_open()) {
                    conf << "SRC=" << tmpPath << "\n";
                    conf << "DST=" << nroPath << "\n";
                    conf.close();
                }

                std::string sdmcFwd = "sdmc:" + fwdPath;
                std::string arg = "\"" + sdmcFwd + "\"";
                envSetNextLoad(sdmcFwd.c_str(), arg.c_str());
                brls::Application::quit();
            }
            else {
                std::remove(tmpPath.c_str());
                util::showDialogBoxInfo("Erro: o arquivo baixado está incompleto ou inválido. Tente atualizar novamente.");
            }
        }
        else if (this->done) {
            brls::Application::popView();
        }
        else if (this->reboot) {
            // So reinicia para teste se a verificacao do destino passou explicitamente!
            if (!this->rebootVerifiedGate) {
                util::showDialogBoxInfo("Reinício para teste bloqueado: a verificação final do destino ainda não foi concluída.");
                return;
            }
            if (this->erista) {
                if (std::filesystem::exists(UPDATE_BIN_PATH)) {
                    util::rebootToPayload(UPDATE_BIN_PATH);
                }
                else if (std::filesystem::exists(REBOOT_PAYLOAD_PATH)) {
                    util::rebootToPayload(REBOOT_PAYLOAD_PATH);
                }
                else if (std::filesystem::exists(MARIKO_PAYLOAD_PATH)) {
                    util::rebootToPayload(MARIKO_PAYLOAD_PATH);
                }
                else {
                    util::shutDown(true);
                }
            }
            else {
                // Em Mariko/OLED/Lite nunca substitui /payload.bin: reinicia para o Hekate ja preservado
                util::shutDown(true);
            }
        }
    });

    this->label = new brls::Label(brls::LabelStyle::DIALOG, text, true);
    this->label->setHorizontalAlign(NVG_ALIGN_CENTER);
    this->label->setParent(this);

    if (this->done || this->reboot || isUpdating) {
        this->registerAction("", brls::Key::B, [this] { return true; });
    }
}

void ConfirmPage::draw(NVGcontext* vg, int x, int y, unsigned width, unsigned height, brls::Style* style, brls::FrameContext* ctx)
{
    if (this->dynamicTextFn && !this->dynamicTextApplied) {
        this->dynamicTextApplied = true;
        this->label->setText(this->dynamicTextFn());
        this->label->invalidate(true);
    }
    if (!this->done) {
        auto end = std::chrono::high_resolution_clock::now();
        auto missing = std::max(1l - std::chrono::duration_cast<std::chrono::seconds>(end - start).count(), 0l);
        auto text = std::string("menus/common/continue"_i18n);
        if (missing > 0) {
            this->button->setLabel(text + " (" + std::to_string(missing) + ")");
            this->button->setState(brls::ButtonState::DISABLED);
        }
        else {
            this->button->setLabel(text);
            this->button->setState(brls::ButtonState::ENABLED);
        }
        this->button->invalidate();
    }
    else {
        this->button->setState(brls::ButtonState::ENABLED);
    }
    this->icon->frame(ctx);
    this->label->frame(ctx);
    this->button->frame(ctx);
}

brls::View* ConfirmPage::getDefaultFocus()
{
    return this->button;
}

void ConfirmPage::layout(NVGcontext* vg, brls::Style* style, brls::FontStash* stash)
{
    //page icon
    this->icon->setWidth(52);
    this->icon->setHeight(52);
    this->icon->setBoundaries(style->AppletFrame.imageLeftPadding, style->AppletFrame.imageTopPadding, style->AppletFrame.imageSize, style->AppletFrame.imageSize);
    this->icon->invalidate(true);

    this->label->setWidth(this->width);
    this->label->invalidate(true);
    // this->label->setBackground(brls::ViewBackground::DEBUG);
    this->label->setBoundaries(
        this->x + this->width / 2 - this->label->getWidth() / 2,
        this->y + (this->height - this->label->getHeight() - this->y - style->CrashFrame.buttonHeight) / 2,
        this->label->getWidth(),
        this->label->getHeight());

    this->button->setBoundaries(
        this->x + this->width / 2 - style->CrashFrame.buttonWidth / 2,
        //this->y + (this->height - style->CrashFrame.buttonHeight * 3),
		this->y + (this->height - (style->CrashFrame.buttonHeight * 1.25)),
        style->CrashFrame.buttonWidth,
        style->CrashFrame.buttonHeight);
    this->button->invalidate();

    start = std::chrono::high_resolution_clock::now() + std::chrono::milliseconds(150);
}

ConfirmPage::~ConfirmPage()
{
    delete this->icon;
    delete this->label;
    delete this->button;
}