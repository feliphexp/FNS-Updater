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
    brls::Label* kefirDesc = new brls::Label(brls::LabelStyle::DESCRIPTION, "menus/ams_update/kefir_label"_i18n, true);
    this->addView(kefirDesc);
    this->CreateKefirItems();

    // Secao 2: Oh! Que Bacan (ohquebacan/OQB-HATS-PACK)
    this->addView(new brls::Header("menus/ams_update/oqb_header"_i18n));
    brls::Label* oqbDesc = new brls::Label(brls::LabelStyle::DESCRIPTION, "menus/ams_update/oqb_label"_i18n, true);
    this->addView(oqbDesc);
    this->CreateOqbItems();
}

void AmsTab::CreateKefirItems()
{
    std::string operation = fmt::format("menus/main/getting"_i18n, "Kefir");
    nlohmann::ordered_json releases;
    download::getRequest(KEFIR_RELEASES_URL, releases, {"accept: application/vnd.github.v3+json"});

    int count = 0;
    if (releases.is_array() && !releases.empty()) {
        for (const auto& rel : releases) {
            if (!rel.contains("assets") || !rel["assets"].is_array()) continue;

            std::string tag = rel.contains("tag_name") && rel["tag_name"].is_string() ? rel["tag_name"].get<std::string>() : "";
            std::string relName = rel.contains("name") && rel["name"].is_string() && !rel["name"].get<std::string>().empty()
                ? rel["name"].get<std::string>()
                : ("Kefir " + tag);
            std::string body = rel.contains("body") && rel["body"].is_string() ? rel["body"].get<std::string>() : "";

            for (const auto& asset : rel["assets"]) {
                if (!asset.contains("name") || !asset.contains("browser_download_url")) continue;
                std::string assetName = asset["name"].get<std::string>();
                if (!endsWithZip(assetName)) continue;

                std::string url = asset["browser_download_url"].get<std::string>();
                int64_t sizeBytes = asset.contains("size") ? asset["size"].get<int64_t>() : 0;
                int sizeMB = static_cast<int>(sizeBytes / 1048576);

                std::string label = (count == 0)
                    ? fmt::format("\u2605 {} ({})", relName, stripZipExt(assetName))
                    : fmt::format("{} ({})", relName, stripZipExt(assetName));

                listItem = new brls::ListItem(label);
                listItem->setValue(fmt::format("{} MB", sizeMB));
                listItem->setHeight(LISTITEM_HEIGHT);
                listItem->getClickEvent()->subscribe([this, relName, url, sizeMB, body, operation](brls::View* view) {
                    if (!erista && !std::filesystem::exists(MARIKO_PAYLOAD_PATH)) {
                        brls::Application::crash("menus/errors/mariko_payload_missing"_i18n);
                    }
                    else {
                        CreateStagedFrames("menus/common/download"_i18n + relName, url, sizeMB, "Kefir", body, operation, erista);
                    }
                });
                this->addView(listItem);
                count++;
                break;  // Um .zip principal por release do Kefir
            }
        }
    }

    if (count == 0) {
        brls::Label* notFound = new brls::Label(brls::LabelStyle::SMALL, "menus/main/links_not_found"_i18n, true);
        notFound->setHorizontalAlign(NVG_ALIGN_CENTER);
        this->addView(notFound);
    }
}

void AmsTab::CreateOqbItems()
{
    std::string operation = fmt::format("menus/main/getting"_i18n, "Oh! Qué Bacán");
    nlohmann::ordered_json releases;
    download::getRequest(OQB_RELEASES_URL, releases, {"accept: application/vnd.github.v3+json"});

    int count = 0;
    if (releases.is_array() && !releases.empty()) {
        for (const auto& rel : releases) {
            std::string tag = rel.contains("tag_name") && rel["tag_name"].is_string() ? rel["tag_name"].get<std::string>() : "";
            // Ignora a release de apps avulsos (apps-pack)
            if (util::lowerCase(tag) == "apps-pack") continue;
            if (!rel.contains("assets") || !rel["assets"].is_array()) continue;

            std::string relName = rel.contains("name") && rel["name"].is_string() && !rel["name"].get<std::string>().empty()
                ? rel["name"].get<std::string>()
                : tag;
            std::string body = rel.contains("body") && rel["body"].is_string() ? rel["body"].get<std::string>() : "";

            for (const auto& asset : rel["assets"]) {
                if (!asset.contains("name") || !asset.contains("browser_download_url")) continue;
                std::string assetName = asset["name"].get<std::string>();
                if (!endsWithZip(assetName)) continue;

                std::string url = asset["browser_download_url"].get<std::string>();
                int64_t sizeBytes = asset.contains("size") ? asset["size"].get<int64_t>() : 0;
                int sizeMB = static_cast<int>(sizeBytes / 1048576);

                std::string cleanAsset = stripZipExt(assetName);
                std::string label = (count == 0)
                    ? fmt::format("\u2605 {} — {}", relName, cleanAsset)
                    : fmt::format("{} — {}", relName, cleanAsset);

                listItem = new brls::ListItem(label);
                listItem->setValue(fmt::format("{} MB", sizeMB));
                listItem->setHeight(LISTITEM_HEIGHT);
                listItem->getClickEvent()->subscribe([this, cleanAsset, url, sizeMB, body, operation](brls::View* view) {
                    if (!erista && !std::filesystem::exists(MARIKO_PAYLOAD_PATH)) {
                        brls::Application::crash("menus/errors/mariko_payload_missing"_i18n);
                    }
                    else {
                        CreateStagedFrames("menus/common/download"_i18n + cleanAsset, url, sizeMB, "Oh! Qué Bacán", body, operation, erista);
                    }
                });
                this->addView(listItem);
                count++;
                if (count >= 12) break;
            }
            if (count >= 12) break;
        }
    }

    if (count == 0) {
        brls::Label* notFound = new brls::Label(brls::LabelStyle::SMALL, "menus/main/links_not_found"_i18n, true);
        notFound->setHorizontalAlign(NVG_ALIGN_CENTER);
        this->addView(notFound);
    }
}

void AmsTab::CreateStagedFrames(const std::string& text, const std::string& url, const int& size, const std::string& pack, const std::string& body, const std::string& operation, bool erista)
{
    brls::StagedAppletFrame* stagedFrame = new brls::StagedAppletFrame();
    stagedFrame->setTitle(operation);

    if ((body != "") && (util::upperCase(body).find("[PROBLEMAS CONHECIDOS]", 0) != std::string::npos))
        stagedFrame->addStage(new ListDownloadConfirmationPage(stagedFrame, DialogType::warning, "menus/main/download_time_warning"_i18n, pack, body, true));
    else
        stagedFrame->addStage(new ListDownloadConfirmationPage(stagedFrame, DialogType::warning, "menus/main/download_time_warning"_i18n, pack, body, false));

    stagedFrame->addStage(new WorkerPage(stagedFrame, "menus/common/downloading"_i18n, [url]() { util::downloadArchive(url, contentType::ams_cfw); }));
    stagedFrame->addStage(new WorkerPage(stagedFrame, "menus/common/extracting"_i18n, []() { util::extractArchive(contentType::ams_cfw); }));
    stagedFrame->addStage(new ConfirmPage(stagedFrame, "menus/ams_update/reboot_rcm"_i18n, false, true, erista));
    brls::Application::pushView(stagedFrame);
}
