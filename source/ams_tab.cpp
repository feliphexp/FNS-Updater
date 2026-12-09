#include "ams_tab.hpp"

#include <algorithm>
#include <filesystem>
#include <string>

#include "confirm_page.hpp"
#include "constants.hpp"
#include "current_cfw.hpp"
#include "dialogue_page.hpp"
#include "download.hpp"
#include "extract.hpp"
#include "fs.hpp"
#include "list_download_tab_confirmation.hpp"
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

    std::string stripZipExt(const std::string& s)
    {
        if (endsWithZip(s)) return s.substr(0, s.size() - 4);
        return s;
    }
}  // namespace

AmsTab::AmsTab(const nlohmann::json& nxlinks, const bool erista) : brls::List()
{
    this->erista = erista;

    std::string packVersion = util::getGMPackVersion();
    std::string sNANDType = util::getNANDType(CurrentCfw::getAmsInfo());

    this->description = new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        fmt::format("menus/ams_update/pack_label"_i18n, APP_FULL_NAME, BRAND_ARTICLE, BRAND_FULL_NAME) + "\n" +
        fmt::format("menus/ams_update/current_ams"_i18n, (packVersion != "" ? packVersion + " | " : "")) +
        (CurrentCfw::running_cfw == CFW::ams ? "AMS " + sNANDType : "Outros") +
        (erista ? "\n" + "menus/ams_update/erista_rev"_i18n : "\n" + "menus/ams_update/mariko_rev"_i18n),
        true);
    this->addView(this->description);
}

void AmsTab::willAppear(bool resetState)
{
    brls::List::willAppear(resetState);
    if (this->loaded) return;
    this->loaded = true;

    // Secao 1: Kefir (rashevskyv/kefir)
    this->addView(new brls::Header("menus/ams_update/kefir_header"_i18n));
    this->addView(new brls::Label(brls::LabelStyle::DESCRIPTION, "menus/ams_update/kefir_label"_i18n, true));
    this->CreateGithubPackItems(KEFIR_RELEASES_URL, "Kefir", 5, true);

    // Secao 2: Oh! Que Bacan (ohquebacan/OQB-HATS-PACK)
    this->addView(new brls::Header("menus/ams_update/oqb_header"_i18n));
    this->addView(new brls::Label(brls::LabelStyle::DESCRIPTION, "menus/ams_update/oqb_label"_i18n, true));
    this->CreateGithubPackItems(OQB_RELEASES_URL, "Oh! Qué Bacán", 8, false, "apps-pack");

    // Secao 3: HATS Pack (sthetix/HATS)
    this->addView(new brls::Header("menus/ams_update/hats_header"_i18n));
    this->addView(new brls::Label(brls::LabelStyle::DESCRIPTION, "menus/ams_update/hats_label"_i18n, true));
    this->CreateGithubPackItems(HATS_RELEASES_URL, "HATS Pack", 5, true);

    // Secao 4: CNX Pack (CostelaCNX/CNX)
    this->addView(new brls::Header("menus/ams_update/cnx_header"_i18n));
    this->addView(new brls::Label(brls::LabelStyle::DESCRIPTION, "menus/ams_update/cnx_label"_i18n, true));
    this->CreateGithubPackItems(CNX_RELEASES_URL, "CNX Pack", 5, true);
}

void AmsTab::CreateGithubPackItems(const std::string& apiUrl, const std::string& packName, int maxItems, bool oneZipPerRelease, const std::string& ignoreTag)
{
    std::string operation = fmt::format("menus/main/getting"_i18n, packName);
    nlohmann::ordered_json releases;
    download::getRequest(apiUrl, releases, {"accept: application/vnd.github.v3+json"});

    int count = 0;
    if (releases.is_array() && !releases.empty()) {
        for (const auto& rel : releases) {
            try {
                if (!rel.is_object() || !rel.contains("assets") || !rel["assets"].is_array()) continue;

                std::string tag = (rel.contains("tag_name") && rel["tag_name"].is_string()) ? rel["tag_name"].get<std::string>() : "";
                if (!ignoreTag.empty() && util::lowerCase(tag) == util::lowerCase(ignoreTag)) continue;

                std::string relName = (rel.contains("name") && rel["name"].is_string() && !rel["name"].get<std::string>().empty())
                    ? rel["name"].get<std::string>()
                    : (packName + " " + tag);
                std::string body = (rel.contains("body") && rel["body"].is_string()) ? rel["body"].get<std::string>() : "";

                for (const auto& asset : rel["assets"]) {
                    if (!asset.is_object() || !asset.contains("name") || !asset.contains("browser_download_url")) continue;
                    std::string assetName = asset["name"].get<std::string>();
                    if (!endsWithZip(assetName)) continue;

                    std::string url = asset["browser_download_url"].get<std::string>();
                    int64_t sizeBytes = (asset.contains("size") && asset["size"].is_number()) ? asset["size"].get<int64_t>() : 0;
                    int sizeMB = static_cast<int>(sizeBytes / 1048576);

                    std::string cleanAsset = stripZipExt(assetName);
                    std::string label = oneZipPerRelease
                        ? fmt::format("{}{} ({})", (count == 0 ? "\u2605 " : ""), relName, cleanAsset)
                        : fmt::format("{}{} — {}", (count == 0 ? "\u2605 " : ""), relName, cleanAsset);

                    listItem = new brls::ListItem(label);
                    listItem->setValue(fmt::format("{} MB", sizeMB));
                    listItem->setHeight(LISTITEM_HEIGHT);
                    listItem->getClickEvent()->subscribe([this, relName, url, sizeMB, packName, body, operation](brls::View* view) {
                        if (!erista && !std::filesystem::exists(MARIKO_PAYLOAD_PATH)) {
                            brls::Application::crash("menus/errors/mariko_payload_missing"_i18n);
                        }
                        else {
                            // Pergunta o modo de instalacao NA THREAD PRINCIPAL e aguarda close() terminar via callback!
                            brls::Dialog* modeDlg = new brls::Dialog(
                                fmt::format(
                                    "Escolha o modo de instalação para {} ({}):\n\n"
                                    "• Atualização Normal: atualiza o pacote mantendo seus overlays e módulos.\n"
                                    "• Instalação Limpa (Recomendado ao trocar de pacote): limpa /atmosphere, /bootloader e /switch/.overlays, preservando jogos, emuNAND, saves e /config.",
                                    packName, relName));
                            modeDlg->addButton("Atualização Normal", [this, modeDlg, relName, url, sizeMB, packName, body, operation](brls::View* v) {
                                modeDlg->close([this, relName, url, sizeMB, packName, body, operation]() {
                                    CreateStagedFrames("menus/common/download"_i18n + relName, url, sizeMB, packName, body, operation, erista, false);
                                });
                            });
                            modeDlg->addButton("Instalação Limpa", [this, modeDlg, relName, url, sizeMB, packName, body, operation](brls::View* v) {
                                modeDlg->close([this, relName, url, sizeMB, packName, body, operation]() {
                                    brls::Dialog* confirmClean = new brls::Dialog("menus/utils/clean_install_confirm"_i18n);
                                    confirmClean->addButton("menus/common/no"_i18n, [confirmClean](brls::View* v2) {
                                        confirmClean->close();
                                    });
                                    confirmClean->addButton("menus/common/yes"_i18n, [this, confirmClean, relName, url, sizeMB, packName, body, operation](brls::View* v2) {
                                        confirmClean->close([this, relName, url, sizeMB, packName, body, operation]() {
                                            CreateStagedFrames("menus/common/download"_i18n + relName, url, sizeMB, packName, body, operation, erista, true);
                                        });
                                    });
                                    confirmClean->setCancelable(true);
                                    confirmClean->open();
                                });
                            });
                            modeDlg->setCancelable(true);
                            modeDlg->open();
                        }
                    });
                    this->addView(listItem);
                    count++;
                    if (oneZipPerRelease || count >= maxItems) break;
                }
                if (count >= maxItems) break;
            }
            catch (...) {
                continue;
            }
        }
    }

    if (count == 0) {
        brls::Label* notFound = new brls::Label(brls::LabelStyle::SMALL, "menus/main/links_not_found"_i18n, true);
        notFound->setHorizontalAlign(NVG_ALIGN_CENTER);
        this->addView(notFound);
    }
}

void AmsTab::CreateStagedFrames(const std::string& text, const std::string& url, const int& size, const std::string& pack, const std::string& body, const std::string& operation, bool erista, bool cleanInstall)
{
    brls::StagedAppletFrame* stagedFrame = new brls::StagedAppletFrame();
    stagedFrame->setTitle(operation);

    if ((body != "") && (util::upperCase(body).find("[PROBLEMAS CONHECIDOS]", 0) != std::string::npos))
        stagedFrame->addStage(new ListDownloadConfirmationPage(stagedFrame, DialogType::warning, "menus/main/download_time_warning"_i18n, pack, body, true));
    else
        stagedFrame->addStage(new ListDownloadConfirmationPage(stagedFrame, DialogType::warning, "menus/main/download_time_warning"_i18n, pack, body, false));

    stagedFrame->addStage(new WorkerPage(stagedFrame, "menus/common/downloading"_i18n, [url]() { util::downloadArchive(url, contentType::ams_cfw); }));
    stagedFrame->addStage(new WorkerPage(stagedFrame, "menus/common/extracting"_i18n, [cleanInstall]() { util::extractArchive(contentType::ams_cfw, cleanInstall); }));
    stagedFrame->addStage(new ConfirmPage(
        stagedFrame,
        fmt::format(
            "{} instalado e verificado (CRC32 + boot OK) com sucesso!\n\n"
            "• atmosphere/package3, fusee.bin e bootloader sincronizados\n"
            "• Backup do pacote anterior salvo em /_fns_backup_cfw/\n"
            "  (após testar e confirmar que tudo funcionou, você pode apagar o backup em Ferramentas)\n\n"
            "Pressione 'Continuar' para reiniciar o console no novo pacote.",
            pack),
        false, true, erista));
    brls::Application::pushView(stagedFrame);
}
