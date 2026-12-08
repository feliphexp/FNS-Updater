#include "cheats_tab.hpp"

#include <filesystem>
#include <string>
#include <vector>

#include "confirm_page.hpp"
#include "constants.hpp"
#include "download.hpp"
#include "extract.hpp"
#include "fs.hpp"
#include "progress_event.hpp"
#include "utils.hpp"
#include "worker_page.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

CheatsTab::CheatsTab() : brls::List()
{
    std::string dbVersion = util::downloadFileToString(CHEATS_DB_VERSION_URL);
    dbVersion = util::trim(dbVersion);
    if (dbVersion.empty() || dbVersion.size() > 32) {
        dbVersion = "Mais recente";
    }

    std::vector<std::string> installed = extract::getInstalledTitlesNs();

    brls::Label* desc = new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        fmt::format("menus/cheats/description"_i18n, dbVersion, installed.size()),
        true);
    this->addView(desc);

    this->addView(new brls::Header("menus/cheats/smart_header"_i18n));

    auto addCheatItem = [this](const std::string& title, const std::string& subtitle, const std::string& badge, const std::string& url, bool onlyInstalled) {
        brls::ListItem* item = new brls::ListItem(title, subtitle);
        item->setValue(badge);
        item->setHeight(LISTITEM_HEIGHT + 24);
        item->getClickEvent()->subscribe([this, title, url, onlyInstalled](brls::View* view) {
            this->downloadAndInstallCheats(title, url, onlyInstalled);
        });
        this->addView(item);
    };

    addCheatItem(
        "\u2605 Trapaças Completas + 60 FPS / Gráficos",
        "Instala trapaças EdiZon/Breeze + mods de 60 FPS e resolução apenas para seus jogos instalados",
        "~4.2 MB",
        CHEATS_DB_COMPLETE_URL,
        true);

    addCheatItem(
        "Trapaças Padrão (EdiZon / Breeze)",
        "Banco oficial switch-cheats-db filtrado apenas para seus jogos instalados",
        "~3.4 MB",
        CHEATS_DB_STANDARD_URL,
        true);

    addCheatItem(
        "Apenas 60 FPS, Resolução e Gráficos",
        "Patches de desempenho e resolução (NX-60FPS-RES-GFX) apenas para seus jogos instalados",
        "~0.9 MB",
        CHEATS_DB_GFX_URL,
        true);

    this->addView(new brls::Header("menus/cheats/manage_header"_i18n));

    brls::ListItem* removeBtn = new brls::ListItem(
        "menus/cheats/remove_all"_i18n,
        "menus/cheats/remove_all_desc"_i18n);
    removeBtn->setValue("Limpar");
    removeBtn->setHeight(LISTITEM_HEIGHT + 20);
    removeBtn->getClickEvent()->subscribe([this](brls::View* view) {
        this->removeAllCheats();
    });
    this->addView(removeBtn);
}

void CheatsTab::downloadAndInstallCheats(const std::string& label, const std::string& url, bool onlyInstalled)
{
    brls::StagedAppletFrame* stagedFrame = new brls::StagedAppletFrame();
    stagedFrame->setTitle("menus/cheats/title"_i18n);

    stagedFrame->addStage(new ConfirmPage(
        stagedFrame,
        fmt::format("menus/cheats/confirm_download"_i18n, label)));

    std::string zipPath = fmt::format(CHEATS_ZIP_PATH, BASE_FOLDER_NAME);

    stagedFrame->addStage(new WorkerPage(
        stagedFrame,
        "menus/common/downloading"_i18n,
        [url, zipPath]() {
            fs::createTree(fmt::format(DOWNLOAD_PATH, BASE_FOLDER_NAME));
            long status = download::downloadFile(url, zipPath, OFF);
            ProgressEvent::instance().setStatusCode(status);
        }));

    stagedFrame->addStage(new WorkerPage(
        stagedFrame,
        "menus/common/extracting"_i18n,
        [zipPath, onlyInstalled]() {
            if (util::isArchive(zipPath)) {
                extract::extractCheats(zipPath, onlyInstalled);
            }
            std::error_code ec;
            std::filesystem::remove(zipPath, ec);
        }));

    stagedFrame->addStage(new ConfirmPage(
        stagedFrame,
        "menus/cheats/done_install"_i18n,
        true));

    brls::Application::pushView(stagedFrame);
}

void CheatsTab::removeAllCheats()
{
    brls::Dialog* dialog = new brls::Dialog("menus/cheats/confirm_remove"_i18n);
    dialog->addButton("menus/common/no"_i18n, [dialog](brls::View* view) {
        dialog->close();
    });
    dialog->addButton("menus/common/yes"_i18n, [dialog](brls::View* view) {
        dialog->close();
        int removed = 0;
        std::error_code ec;
        std::string contentsPath = util::getContentsPath();
        if (std::filesystem::exists(contentsPath, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(contentsPath, ec)) {
                std::string cheatsDir = entry.path().string() + "/cheats";
                if (std::filesystem::exists(cheatsDir, ec)) {
                    std::filesystem::remove_all(cheatsDir, ec);
                    removed++;
                }
            }
        }
        util::showDialogBoxInfo(fmt::format("menus/cheats/removed_done"_i18n, removed));
    });
    dialog->setCancelable(true);
    dialog->open();
}
