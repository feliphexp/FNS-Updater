#include "fns_homebrews_tab.hpp"

#include <algorithm>
#include <filesystem>
#include <json.hpp>

#include "confirm_page.hpp"
#include "constants.hpp"
#include "download.hpp"
#include "fs.hpp"
#include "list_download_tab_confirmation.hpp"
#include "progress_event.hpp"
#include "utils.hpp"
#include "worker_page.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

namespace {
    bool endsWithInsensitive(const std::string& str, const std::string& suffix)
    {
        if (str.size() < suffix.size()) return false;
        std::string tail = util::lowerCase(str.substr(str.size() - suffix.size()));
        return tail == util::lowerCase(suffix);
    }

    std::string formatSizeMB(int64_t bytes)
    {
        if (bytes <= 0) return "";
        double mb = static_cast<double>(bytes) / 1048576.0;
        if (mb < 1.0) {
            return fmt::format("{} KB", static_cast<int>(bytes / 1024));
        }
        return fmt::format("{:.1f} MB", mb);
    }
}  // namespace

FnsHomebrewsTab::FnsHomebrewsTab() : brls::List()
{
    brls::Label* intro = new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        "menus/fns_homebrews/description"_i18n,
        true);
    this->addView(intro);

    this->addView(new brls::Header("menus/fns_homebrews/header"_i18n));

    this->populateHomebrews();
}

void FnsHomebrewsTab::populateHomebrews()
{
    const std::vector<FnsHomebrewEntry> catalog = {
        {
            "FNS-TV",
            "FNS-TV",
            "IPTV para Nintendo Switch por FNS Oficial",
            "FNS-TV",
            "FNSTV.nro",
            "FNSTV.nro",
            false
        },
        {
            "FNS-Doctor",
            "FNS-Doctor",
            "Diagnóstico inteligente de crashes Atmosphère + overlay Tesla",
            "FNS-Doctor",
            "FNS-Doctor.nro",
            "FNS-Doctor.nro",
            true
        },
        {
            "FNS-Album",
            "FNS-Album",
            "Servidor Web Local e Galeria Wi-Fi do Álbum do Switch",
            "FNS-Album",
            "FNSAlbum.nro",
            "FNSAlbum.nro",
            false
        },
        {
            "FNS-DVR",
            "fns-dvr",
            "Cliente ONVIF, RTSP, PTZ analógico e DVR Intelbras",
            "fns-dvr",
            "fns-dvr.nro",
            "fns-dvr.nro",
            false
        },
        {
            "FNS-Deck",
            "FNS-Deck",
            "Tradução PT-BR do SwitchDeck para controlar o Macro Deck",
            "FNS-Deck",
            "FNSDeck.nro",
            "FNSDeck.nro",
            false
        }
    };

    for (const auto& hb : catalog) {
        std::string apiUrl = fmt::format(FNS_REPO_LATEST_URL, hb.repoName);
        nlohmann::ordered_json release;
        download::getRequest(apiUrl, release, {"accept: application/vnd.github.v3+json"});

        std::string versionTag = "latest";
        std::string downloadUrl = fmt::format(
            "https://github.com/{}/{}/releases/latest/download/{}",
            GITHUB_USER, hb.repoName, hb.fallbackAsset);
        std::string releaseBody = hb.description;
        int64_t assetSize = 0;
        bool isZip = false;

        if (!release.empty() && release.contains("tag_name") && release["tag_name"].is_string()) {
            versionTag = release["tag_name"].get<std::string>();
            if (release.contains("body") && release["body"].is_string() && !release["body"].get<std::string>().empty()) {
                releaseBody = release["body"].get<std::string>();
            }

            if (release.contains("assets") && release["assets"].is_array()) {
                std::string zipUrl, nroUrl;
                int64_t zipSize = 0, nroSize = 0;

                for (const auto& asset : release["assets"]) {
                    if (!asset.contains("name") || !asset.contains("browser_download_url")) continue;
                    std::string assetName = asset["name"].get<std::string>();
                    std::string assetUrl = asset["browser_download_url"].get<std::string>();
                    int64_t sz = asset.contains("size") ? asset["size"].get<int64_t>() : 0;

                    if (endsWithInsensitive(assetName, "-SD.zip") || endsWithInsensitive(assetName, ".zip")) {
                        if (zipUrl.empty() || endsWithInsensitive(assetName, "-SD.zip")) {
                            zipUrl = assetUrl;
                            zipSize = sz;
                        }
                    }
                    else if (endsWithInsensitive(assetName, ".nro")) {
                        if (nroUrl.empty()) {
                            nroUrl = assetUrl;
                            nroSize = sz;
                        }
                    }
                }

                if (hb.preferZip && !zipUrl.empty()) {
                    downloadUrl = zipUrl;
                    assetSize = zipSize;
                    isZip = true;
                }
                else if (!nroUrl.empty()) {
                    downloadUrl = nroUrl;
                    assetSize = nroSize;
                    isZip = false;
                }
                else if (!zipUrl.empty()) {
                    downloadUrl = zipUrl;
                    assetSize = zipSize;
                    isZip = true;
                }
            }
        }

        std::string expectedPath1 = fmt::format("{}{}/{}", SWITCH_DIR_PATH, hb.folderName, hb.nroFilename);
        std::string expectedPath2 = fmt::format("{}{}", SWITCH_DIR_PATH, hb.nroFilename);
        bool installed = std::filesystem::exists(expectedPath1) || std::filesystem::exists(expectedPath2);

        std::string sizeStr = formatSizeMB(assetSize);
        std::string title = fmt::format("{}{} ({})",
            installed ? "\u2605 " : "",
            hb.displayName,
            versionTag);
        if (!sizeStr.empty()) {
            title += fmt::format(" - {}", sizeStr);
        }

        brls::ListItem* item = new brls::ListItem(title, hb.description);
        item->setValue(installed ? "menus/fns_homebrews/installed"_i18n : "menus/fns_homebrews/download"_i18n);
        item->setHeight(LISTITEM_HEIGHT + 24);
        item->getClickEvent()->subscribe([this, hb, versionTag, downloadUrl, releaseBody, isZip](brls::View* view) {
            this->installHomebrew(hb.displayName, versionTag, downloadUrl, releaseBody, hb.folderName, hb.nroFilename, isZip);
        });

        this->addView(item);
    }
}

void FnsHomebrewsTab::installHomebrew(
    const std::string& displayName,
    const std::string& versionTag,
    const std::string& url,
    const std::string& body,
    const std::string& folderName,
    const std::string& nroFilename,
    bool isZip)
{
    brls::StagedAppletFrame* stagedFrame = new brls::StagedAppletFrame();
    stagedFrame->setTitle(fmt::format("menus/main/getting"_i18n, displayName));

    std::string confirmMsg = fmt::format("menus/fns_homebrews/confirm_install"_i18n, displayName, versionTag);
    stagedFrame->addStage(new ListDownloadConfirmationPage(
        stagedFrame,
        DialogType::updating,
        confirmMsg,
        displayName,
        body,
        false));

    if (isZip) {
        stagedFrame->addStage(new WorkerPage(
            stagedFrame,
            "menus/common/downloading"_i18n,
            [url]() { util::downloadArchive(url, contentType::homebrew); }));
        stagedFrame->addStage(new WorkerPage(
            stagedFrame,
            "menus/common/extracting"_i18n,
            []() { util::extractArchive(contentType::homebrew); }));
    }
    else {
        std::string destDir = fmt::format("{}{}/", SWITCH_DIR_PATH, folderName);
        std::string destFile = destDir + nroFilename;
        stagedFrame->addStage(new WorkerPage(
            stagedFrame,
            "menus/common/downloading"_i18n,
            [url, destDir, destFile]() {
                fs::createTree(destDir);
                long status = download::downloadFile(url, destFile, OFF);
                ProgressEvent::instance().setStatusCode(status);
            }));
    }

    stagedFrame->addStage(new ConfirmPage(
        stagedFrame,
        fmt::format("menus/fns_homebrews/done_install"_i18n, displayName, versionTag),
        true));

    brls::Application::pushView(stagedFrame);
}
