#include "saves_tab.hpp"

#include <algorithm>
#include <cctype>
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
    // Abertura 100% instantanea e leve em RAM: carrega o catalogo sob demanda ao clicar!
    brls::Label* desc = new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        "menus/saves/description"_i18n,
        true);
    this->addView(desc);

    this->addView(new brls::Header("Acesso Rápido (JKSV)"));

    brls::ListItem* installedBtn = new brls::ListItem(
        "\u2605 Saves para meus jogos instalados",
        "Detecta automaticamente os jogos no seu Switch e lista os saves prontos");
    installedBtn->setValue("Abrir");
    installedBtn->setHeight(LISTITEM_HEIGHT + 22);
    installedBtn->getClickEvent()->subscribe([this](brls::View* view) {
        this->openInstalledPopup();
    });
    this->addView(installedBtn);

    brls::ListItem* searchBtn = new brls::ListItem(
        "menus/saves/search_button"_i18n,
        "Digite o nome de qualquer jogo (ex: Mario, Zelda, Pokemon, Kirby)");
    searchBtn->setValue("Buscar");
    searchBtn->setHeight(LISTITEM_HEIGHT + 22);
    searchBtn->getClickEvent()->subscribe([this](brls::View* view) {
        this->openSearchPopup();
    });
    this->addView(searchBtn);

    this->addView(new brls::Header("Navegar no Catálogo Completo (A–Z)"));

    const std::pair<std::string, std::pair<char, char>> ranges[4] = {
        {"Jogos A – F", {'A', 'F'}},
        {"Jogos G – M", {'G', 'M'}},
        {"Jogos N – S", {'N', 'S'}},
        {"Jogos T – Z / 0–9", {'T', 'Z'}}
    };

    for (const auto& r : ranges) {
        brls::ListItem* rangeItem = new brls::ListItem(r.first);
        rangeItem->setValue("JKSV .zip");
        rangeItem->setHeight(LISTITEM_HEIGHT);
        char fromC = r.second.first;
        char toC = r.second.second;
        rangeItem->getClickEvent()->subscribe([this, fromC, toC](brls::View* view) {
            this->openBrowseLetterPopup(fromC, toC);
        });
        this->addView(rangeItem);
    }
}

void SavesTab::ensureCatalogLoaded()
{
    if (this->catalogLoaded) return;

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
                if (!endsWithZip(url)) continue;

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

    if (!this->allSaves.empty()) {
        this->catalogLoaded = true;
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

void SavesTab::openInstalledPopup()
{
    this->ensureCatalogLoaded();
    if (this->allSaves.empty()) {
        util::showDialogBoxInfo("menus/main/links_not_found"_i18n);
        return;
    }

    brls::List* list = new brls::List();
    int found = 0;
    for (const auto& s : this->allSaves) {
        if (s.installed) {
            list->addView(this->createSaveItem(s));
            found++;
        }
    }

    if (found == 0) {
        brls::Label* emptyLbl = new brls::Label(
            brls::LabelStyle::REGULAR,
            "Nenhum save correspondente aos jogos instalados foi encontrado.\nUse a busca ou navegue pelo catálogo A–Z!",
            true);
        emptyLbl->setHorizontalAlign(NVG_ALIGN_CENTER);
        list->addView(emptyLbl);
    }

    brls::AppletFrame* popupContent = new brls::AppletFrame(true, true);
    popupContent->setContentView(list);
    brls::PopupFrame::open(fmt::format("Seus Jogos Instalados ({})", found), popupContent, "", "");
}

void SavesTab::openSearchPopup()
{
    this->ensureCatalogLoaded();
    if (this->allSaves.empty()) {
        util::showDialogBoxInfo("menus/main/links_not_found"_i18n);
        return;
    }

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
            if (found >= 50) break;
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

void SavesTab::openBrowseLetterPopup(char fromLetter, char toLetter)
{
    this->ensureCatalogLoaded();
    if (this->allSaves.empty()) {
        util::showDialogBoxInfo("menus/main/links_not_found"_i18n);
        return;
    }

    brls::List* list = new brls::List();
    int found = 0;

    for (const auto& s : this->allSaves) {
        if (s.gameName.empty()) continue;
        char first = static_cast<char>(std::toupper(static_cast<unsigned char>(s.gameName[0])));
        bool match = (first >= fromLetter && first <= toLetter) || (toLetter == 'Z' && !std::isalpha(static_cast<unsigned char>(first)));
        if (match) {
            list->addView(this->createSaveItem(s));
            found++;
        }
    }

    if (found == 0) {
        brls::Label* emptyLbl = new brls::Label(brls::LabelStyle::REGULAR, "Nenhum save nesta faixa.", true);
        emptyLbl->setHorizontalAlign(NVG_ALIGN_CENTER);
        list->addView(emptyLbl);
    }

    brls::AppletFrame* popupContent = new brls::AppletFrame(true, true);
    popupContent->setContentView(list);
    brls::PopupFrame::open(fmt::format("Saves {}–{} ({})", fromLetter, toLetter, found), popupContent, "", "");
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
