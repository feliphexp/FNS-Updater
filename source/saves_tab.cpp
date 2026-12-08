#include "saves_tab.hpp"

#include <algorithm>
#include <filesystem>
#include <json.hpp>
#include <set>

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

namespace {
    bool endsWithZip(const std::string& s)
    {
        if (s.size() < 4) return false;
        return util::lowerCase(s.substr(s.size() - 4)) == ".zip";
    }

    std::string sanitizeFolderName(const std::string& name)
    {
        std::string out;
        out.reserve(name.size());
        for (char c : name) {
            if (c == ':' || c == '/' || c == '\\' || c == '?' || c == '*' || c == '"' || c == '<' || c == '>' || c == '|') {
                continue;
            }
            out.push_back(c);
        }
        while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
            out.pop_back();
        }
        return out.empty() ? "SwitchSave" : out;
    }

    std::string extractFilenameFromUrl(const std::string& url)
    {
        size_t pos = url.find_last_of('/');
        if (pos != std::string::npos && pos + 1 < url.size()) {
            return url.substr(pos + 1);
        }
        return "save.zip";
    }
}  // namespace

SavesTab::SavesTab() : brls::List()
{
    brls::Label* desc = new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        "menus/saves/description"_i18n,
        true);
    this->addView(desc);

    this->loadSaves();
}

void SavesTab::loadSaves()
{
    std::set<std::string> installedSet;
    std::vector<std::string> tids = extract::getInstalledTitlesNs();
    for (const auto& t : tids) {
        installedSet.insert(util::upperCase(t));
    }

    nlohmann::ordered_json catalog;
    download::getRequest(SAVES_CATALOG_URL, catalog);

    if (catalog.is_object() && catalog.contains("partidas") && catalog["partidas"].is_array()) {
        for (const auto& item : catalog["partidas"]) {
            try {
                if (!item.is_object()) continue;
                if (!item.contains("juego") || !item["juego"].is_string()) continue;
                if (!item.contains("url") || !item["url"].is_string()) continue;

                std::string url = item["url"].get<std::string>();
                if (!endsWithZip(url)) continue;  // Mantem apenas .zip compativeis diretamente com JKSV

                SaveEntry entry;
                entry.titleId = (item.contains("id") && item["id"].is_string()) ? util::upperCase(item["id"].get<std::string>()) : "";
                entry.gameName = item["juego"].get<std::string>();
                entry.saveTitle = (item.contains("titulo") && item["titulo"].is_string()) ? item["titulo"].get<std::string>() : "Save";
                entry.description = (item.contains("descripcion") && item["descripcion"].is_string()) ? item["descripcion"].get<std::string>() : "";
                entry.author = (item.contains("autor") && item["autor"].is_string()) ? item["autor"].get<std::string>() : "Comunidade";
                entry.url = url;
                entry.installed = (!entry.titleId.empty() && installedSet.find(entry.titleId) != installedSet.end());

                this->allSaves.push_back(entry);
            }
            catch (...) {
                continue;
            }
        }
    }

    if (this->allSaves.empty()) {
        brls::Label* notFound = new brls::Label(brls::LabelStyle::SMALL, "menus/main/links_not_found"_i18n, true);
        notFound->setHorizontalAlign(NVG_ALIGN_CENTER);
        this->addView(notFound);
        return;
    }

    // Botao de pesquisa por nome do jogo
    brls::ListItem* searchItem = new brls::ListItem(
        "menus/saves/search_button"_i18n,
        fmt::format("menus/saves/search_desc"_i18n, this->allSaves.size()));
    searchItem->setValue("Buscar");
    searchItem->setHeight(LISTITEM_HEIGHT + 16);
    searchItem->getClickEvent()->subscribe([this](brls::View* view) {
        this->openSearchPopup();
    });
    this->addView(searchItem);

    // Secao 1: Saves para jogos instalados no console
    std::vector<SaveEntry> installedSaves;
    for (const auto& s : this->allSaves) {
        if (s.installed) installedSaves.push_back(s);
    }

    if (!installedSaves.empty()) {
        this->addView(new brls::Header("menus/saves/installed_header"_i18n));
        for (const auto& s : installedSaves) {
            this->addView(this->createSaveItem(s));
        }
    }

    // Secao 2: Catalogo completo
    this->addView(new brls::Header(fmt::format("menus/saves/all_header"_i18n, this->allSaves.size())));
    for (const auto& s : this->allSaves) {
        this->addView(this->createSaveItem(s));
    }
}

brls::ListItem* SavesTab::createSaveItem(const SaveEntry& entry)
{
    std::string title = fmt::format("{}{}", entry.installed ? "\u2605 " : "", entry.gameName);
    std::string sub = entry.saveTitle;
    if (!entry.author.empty()) {
        sub += " • " + entry.author;
    }

    brls::ListItem* item = new brls::ListItem(title, sub);
    item->setValue(entry.installed ? "Instalado" : "JKSV .zip");
    item->setHeight(LISTITEM_HEIGHT + 22);
    item->getClickEvent()->subscribe([this, entry](brls::View* view) {
        this->downloadSave(entry);
    });
    return item;
}

void SavesTab::openSearchPopup()
{
    std::string query;
    if (!brls::Swkbd::openForText([&query](std::string text) { query = text; }, "Digite o nome do jogo", "", 64, "", 0, "Buscar", "Ex: Mario, Zelda, Pokemon")) {
        return;
    }

    std::string lowerQuery = util::lowerCase(query);
    brls::List* resultsList = new brls::List();
    int found = 0;

    for (const auto& s : this->allSaves) {
        if (lowerQuery.empty() ||
            util::lowerCase(s.gameName).find(lowerQuery) != std::string::npos ||
            util::lowerCase(s.saveTitle).find(lowerQuery) != std::string::npos) {
            resultsList->addView(this->createSaveItem(s));
            found++;
        }
    }

    if (found == 0) {
        brls::Label* emptyLbl = new brls::Label(brls::LabelStyle::REGULAR, fmt::format("Nenhum save encontrado para '{}'.", query), true);
        emptyLbl->setHorizontalAlign(NVG_ALIGN_CENTER);
        resultsList->addView(emptyLbl);
    }

    brls::AppletFrame* popupContent = new brls::AppletFrame(true, true);
    popupContent->setContentView(resultsList);
    brls::PopupFrame::open(fmt::format("Busca: {} ({})", query, found), popupContent, "", "");
}

void SavesTab::downloadSave(const SaveEntry& entry)
{
    std::string safeFolder = sanitizeFolderName(entry.gameName);
    std::string filename = extractFilenameFromUrl(entry.url);
    std::string destDir = std::string(JKSV_DIR_PATH) + safeFolder + "/";
    std::string destFile = destDir + filename;

    std::string confirmText = fmt::format(
        "{}\n{}\n\n{}\n\nAutor: {}\nDestino: {}",
        entry.gameName,
        entry.saveTitle,
        entry.description.empty() ? "Save pronto para restaurar no JKSV." : entry.description,
        entry.author,
        destFile);

    brls::StagedAppletFrame* stagedFrame = new brls::StagedAppletFrame();
    stagedFrame->setTitle(fmt::format("Baixando Save — {}", entry.gameName));

    stagedFrame->addStage(new ConfirmPage(stagedFrame, confirmText));

    std::string url = entry.url;
    stagedFrame->addStage(new WorkerPage(
        stagedFrame,
        "menus/common/downloading"_i18n,
        [url, destDir, destFile]() {
            fs::createTree(destDir);
            long status = download::downloadFile(url, destFile, OFF);
            ProgressEvent::instance().setStatusCode(status);
        }));

    stagedFrame->addStage(new ConfirmPage(
        stagedFrame,
        fmt::format("menus/saves/done_download"_i18n, entry.gameName, destDir),
        true));

    brls::Application::pushView(stagedFrame);
}
