#include "fns_homebrews_tab.hpp"

#include <switch.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <json.hpp>
#include <sstream>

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
            false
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
        // Carregamento instantaneo (0 chamadas HTTP no startup, zero rate-limit!)
        // Os links /releases/latest/download/ sempre baixam a versao mais recente do GitHub.
        std::string versionTag = "Mais recente";
        std::string downloadUrl = fmt::format(
            "https://github.com/{}/{}/releases/latest/download/{}",
            GITHUB_USER, hb.repoName, hb.fallbackAsset);
        std::string releaseBody = hb.description;
        bool isZip = false;

        std::string expectedPath1 = fmt::format("{}{}/{}", SWITCH_DIR_PATH, hb.folderName, hb.nroFilename);
        std::string expectedPath2 = fmt::format("{}{}", SWITCH_DIR_PATH, hb.nroFilename);
        bool installed = std::filesystem::exists(expectedPath1) || std::filesystem::exists(expectedPath2);

        std::string title = fmt::format("{}{}",
            installed ? "\u2605 " : "",
            hb.displayName);

        brls::ListItem* item = new brls::ListItem(title, hb.description);
        item->setValue(installed ? "menus/fns_homebrews/installed"_i18n : "menus/fns_homebrews/download"_i18n);
        item->setHeight(LISTITEM_HEIGHT + 22);
        item->getClickEvent()->subscribe([this, hb, versionTag, downloadUrl, releaseBody, isZip](brls::View* view) {
            this->installHomebrew(hb.displayName, versionTag, downloadUrl, releaseBody, hb.folderName, hb.nroFilename, isZip);
        });

        this->addView(item);
    }

    // SwitchPresence Completo (Sysmodule Perfil Discord + Overlay Tesla/Ultrahand)
    std::error_code spec;
    bool spInstalled = std::filesystem::exists("/switch/.overlays/SwitchPresence-OVL.ovl", spec) &&
                       std::filesystem::exists("/atmosphere/contents/0100F54013370000/exefs.nsp", spec);
    brls::ListItem* spItem = new brls::ListItem(
        fmt::format("{}SwitchPresence (Perfil Discord via CardsNX)", spInstalled ? "\u2605 " : ""),
        "Instala Sysmodule + Overlay: mostra 'Jogando <Jogo>' no seu perfil do Discord automaticamente");
    spItem->setValue(spInstalled ? "menus/fns_homebrews/installed"_i18n : "menus/fns_homebrews/download"_i18n);
    spItem->setHeight(LISTITEM_HEIGHT + 22);
    spItem->getClickEvent()->subscribe([](brls::View* view) {
        brls::StagedAppletFrame* stagedFrame = new brls::StagedAppletFrame();
        stagedFrame->setTitle("Baixando SwitchPresence Completo");

        stagedFrame->addStage(new ConfirmPage(
            stagedFrame,
            "Deseja instalar o SwitchPresence Completo (100% no Switch)?\n\n"
            "• Sysmodule: /atmosphere/contents/0100F54013370000/exefs.nsp\n"
            "• Auto-boot: /atmosphere/contents/0100F54013370000/flags/boot2.flag\n"
            "• Overlay:   /switch/.overlays/SwitchPresence-OVL.ovl\n"
            "• Config:    /config/SwitchPresence-OVL/config.ini\n\n"
            "Puxa automaticamente sua conta do CardsNX — zero configuração manual!"));

        stagedFrame->addStage(new WorkerPage(
            stagedFrame,
            "menus/common/downloading"_i18n,
            []() {
                fs::createTree("/switch/.overlays/");
                fs::createTree("/config/SwitchPresence-OVL/");
                fs::createTree("/atmosphere/contents/0100F54013370000/flags/");

                const std::string base = fmt::format(
                    "https://github.com/{}/SwitchPresence-OVL/releases/latest/download/",
                    GITHUB_USER);

                auto downloadSafe = [](const std::string& url, const std::string& finalPath) -> long {
                    std::string tmpPath = finalPath + ".tmp";
                    std::remove(tmpPath.c_str());
                    long code = download::downloadFile(url, tmpPath, OFF);
                    if (code >= 200 && code < 300) {
                        std::remove(finalPath.c_str());
                        if (std::rename(tmpPath.c_str(), finalPath.c_str()) != 0) {
                            fs::copyFile(tmpPath, finalPath);
                            std::remove(tmpPath.c_str());
                        }
                    }
                    else {
                        std::remove(tmpPath.c_str());
                    }
                    return code;
                };

                long status = downloadSafe(base + "SwitchPresence-OVL.ovl",
                                           "/switch/.overlays/SwitchPresence-OVL.ovl");

                if (status >= 200 && status < 300 && !ProgressEvent::instance().getInterupt()) {
                    status = downloadSafe(base + "exefs.nsp",
                                          "/atmosphere/contents/0100F54013370000/exefs.nsp");
                }
                if (status >= 200 && status < 300 && !ProgressEvent::instance().getInterupt()) {
                    downloadSafe(base + "toolbox.json",
                                 "/atmosphere/contents/0100F54013370000/toolbox.json");
                    // Cria boot2.flag para iniciar automaticamente com o Atmosphere
                    std::ofstream bootFlag("/atmosphere/contents/0100F54013370000/flags/boot2.flag", std::ios::binary);
                }

                std::error_code cfgEc;
                if (status >= 200 && status < 300 && !ProgressEvent::instance().getInterupt() &&
                    !std::filesystem::exists("/config/SwitchPresence-OVL/config.ini", cfgEc)) {
                    downloadSafe(base + "config.ini", "/config/SwitchPresence-OVL/config.ini");
                }

                ProgressEvent::instance().setStatusCode(status);
            }));

        stagedFrame->addStage(new ConfirmPage(
            stagedFrame,
            "SwitchPresence (Sysmodule + Overlay) instalado com sucesso!\n\n"
            "Abra o SwitchPresence-OVL (L + D-Pad Baixo + R3) e clique em 'Sysmodule Agora -> Iniciar'\n"
            "(ou reinicie o Switch para iniciar automaticamente).",
            true));

        brls::Application::pushView(stagedFrame);
    });
    this->addView(spItem);

    // AudioRouter-NX (Overlay Tesla/Ultrahand de Mixer, Roteamento de Saida e Modo Noite)
    std::error_code arEc;
    bool arInstalled = std::filesystem::exists("/switch/.overlays/AudioRouter-NX.ovl", arEc);
    brls::ListItem* arItem = new brls::ListItem(
        fmt::format("{}AudioRouter-NX (Mixer & Roteador de Áudio)", arInstalled ? "\u2605 " : ""),
        "Overlay leve em /switch/.overlays/: mixer Jogo vs BGM, roteamento 1 clique, EQ e Modo Noite");
    arItem->setValue(arInstalled ? "menus/fns_homebrews/installed"_i18n : "menus/fns_homebrews/download"_i18n);
    arItem->setHeight(LISTITEM_HEIGHT + 22);
    arItem->getClickEvent()->subscribe([](brls::View* view) {
        brls::StagedAppletFrame* stagedFrame = new brls::StagedAppletFrame();
        stagedFrame->setTitle("Baixando AudioRouter-NX");

        stagedFrame->addStage(new ConfirmPage(
            stagedFrame,
            "Deseja instalar o AudioRouter-NX (Overlay Tesla / Ultrahand)?\n\n"
            "• Overlay: /switch/.overlays/AudioRouter-NX.ovl\n"
            "• Config:  /config/audiorouter-nx/\n\n"
            "Mixer independente (Jogo vs BGM/sys-tune), roteamento de saída em 1 clique, EQ e Modo Noite."));

        stagedFrame->addStage(new WorkerPage(
            stagedFrame,
            "menus/common/downloading"_i18n,
            []() {
                fs::createTree("/switch/.overlays/");
                fs::createTree("/config/audiorouter-nx/");

                const std::string url = fmt::format(
                    "https://github.com/{}/AudioRouter-NX/releases/latest/download/AudioRouter-NX.ovl",
                    GITHUB_USER);
                const std::string finalPath = "/switch/.overlays/AudioRouter-NX.ovl";
                const std::string tmpPath = finalPath + ".tmp";

                std::remove(tmpPath.c_str());
                long status = download::downloadFile(url, tmpPath, OFF);
                if (status >= 200 && status < 300 && !ProgressEvent::instance().getInterupt()) {
                    std::remove(finalPath.c_str());
                    if (std::rename(tmpPath.c_str(), finalPath.c_str()) != 0) {
                        fs::copyFile(tmpPath, finalPath);
                        std::remove(tmpPath.c_str());
                    }
                }
                else {
                    std::remove(tmpPath.c_str());
                }

                ProgressEvent::instance().setStatusCode(status);
            }));

        stagedFrame->addStage(new ConfirmPage(
            stagedFrame,
            "AudioRouter-NX instalado com sucesso em /switch/.overlays/AudioRouter-NX.ovl!\n\n"
            "Abra o Tesla / Ultrahand Overlay (L + D-Pad Baixo + R3) e selecione AudioRouter-NX.",
            true));

        brls::Application::pushView(stagedFrame);
    });
    this->addView(arItem);

    // InputTest-Pro (Calibrador de Deadzone, Drift, Snapback, Circularidade, HD Rumble & Polling HID)
    std::error_code itEc;
    bool itInstalled = std::filesystem::exists("/switch/InputTest-Pro/InputTest-Pro.nro", itEc);
    brls::ListItem* itItem = new brls::ListItem(
        fmt::format("{}InputTest-Pro (Calibrador de Drift, Deadzone & Latência)", itInstalled ? "\u2605 " : ""),
        "Instala App (.nro) + Companion Overlay (.ovl): polar ao vivo, drift, snapback, circularidade, HD Rumble e HID Hz");
    itItem->setValue(itInstalled ? "menus/fns_homebrews/installed"_i18n : "menus/fns_homebrews/download"_i18n);
    itItem->setHeight(LISTITEM_HEIGHT + 22);
    itItem->getClickEvent()->subscribe([](brls::View* view) {
        brls::StagedAppletFrame* stagedFrame = new brls::StagedAppletFrame();
        stagedFrame->setTitle("Baixando InputTest-Pro");

        stagedFrame->addStage(new ConfirmPage(
            stagedFrame,
            "Deseja instalar o InputTest-Pro (App Principal + Companion Overlay)?\n\n"
            "• App:     /switch/InputTest-Pro/InputTest-Pro.nro\n"
            "• Overlay: /switch/.overlays/InputTest-Pro.ovl\n"
            "• Perfis:  /config/inputtest-pro/\n\n"
            "Diagnóstico completo de controles (Joy-Con, Pro, Mission Control e Hall Effect): gráfico polar, drift, snapback, circularidade 360°, HD Rumble e polling HID."));

        stagedFrame->addStage(new WorkerPage(
            stagedFrame,
            "menus/common/downloading"_i18n,
            []() {
                fs::createTree("/switch/InputTest-Pro/");
                fs::createTree("/switch/.overlays/");
                fs::createTree("/config/inputtest-pro/profiles/");
                fs::createTree("/config/inputtest-pro/backups/");

                const std::string base = fmt::format(
                    "https://github.com/{}/InputTest-Pro/releases/latest/download/",
                    GITHUB_USER);

                auto downloadSafe = [](const std::string& url, const std::string& finalPath) -> long {
                    const std::string tmpPath = finalPath + ".tmp";
                    std::remove(tmpPath.c_str());
                    long code = download::downloadFile(url, tmpPath, OFF);
                    if (code >= 200 && code < 300 && !ProgressEvent::instance().getInterupt()) {
                        std::remove(finalPath.c_str());
                        if (std::rename(tmpPath.c_str(), finalPath.c_str()) != 0) {
                            fs::copyFile(tmpPath, finalPath);
                            std::remove(tmpPath.c_str());
                        }
                    }
                    else {
                        std::remove(tmpPath.c_str());
                    }
                    return code;
                };

                long status = downloadSafe(base + "InputTest-Pro.nro",
                                           "/switch/InputTest-Pro/InputTest-Pro.nro");

                if (status >= 200 && status < 300 && !ProgressEvent::instance().getInterupt()) {
                    status = downloadSafe(base + "InputTest-Pro.ovl",
                                          "/switch/.overlays/InputTest-Pro.ovl");
                }

                ProgressEvent::instance().setStatusCode(status);
            }));

        stagedFrame->addStage(new ConfirmPage(
            stagedFrame,
            "InputTest-Pro instalado com sucesso!\n\n"
            "• Abra o InputTest-Pro pelo Homebrew Menu para calibrar e exportar perfis.\n"
            "• Opcional: abra o monitor rápido pelo Tesla / Ultrahand Overlay (L + D-Pad Baixo + R3).",
            true));

        brls::Application::pushView(stagedFrame);
    });
    this->addView(itItem);

    // VoltLab-NX (Suíte Unificada: BattHealth-Lab, VoltCheck-NX, ChargeGuard-NX Sysmodule & BattCalib-Helper)
    std::error_code vlEc;
    bool vlInstalled = std::filesystem::exists("/switch/VoltLab-NX/VoltLab-NX.nro", vlEc) &&
                       std::filesystem::exists("/switch/.overlays/VoltLab-NX.ovl", vlEc) &&
                       std::filesystem::exists("/atmosphere/contents/010000000000BA77/exefs.nsp", vlEc);
    brls::ListItem* vlItem = new brls::ListItem(
        fmt::format("{}VoltLab-NX (Bateria, Carregador PD & ChargeGuard)", vlInstalled ? "\u2605 " : ""),
        "Instala App (.nro) + Overlay (.ovl) + Sysmodule ChargeGuard-NX: saúde real, W/V/mA, limite 80% e calibração");
    vlItem->setValue(vlInstalled ? "menus/fns_homebrews/installed"_i18n : "menus/fns_homebrews/download"_i18n);
    vlItem->setHeight(LISTITEM_HEIGHT + 22);
    vlItem->getClickEvent()->subscribe([](brls::View* view) {
        brls::StagedAppletFrame* stagedFrame = new brls::StagedAppletFrame();
        stagedFrame->setTitle("Baixando VoltLab-NX Completo");

        stagedFrame->addStage(new ConfirmPage(
            stagedFrame,
            "Deseja instalar o VoltLab-NX Completo (App + Overlay + Sysmodule ChargeGuard-NX)?\n\n"
            "• App:       /switch/VoltLab-NX/VoltLab-NX.nro\n"
            "• Overlay:   /switch/.overlays/VoltLab-NX.ovl\n"
            "• Sysmodule: /atmosphere/contents/010000000000BA77/exefs.nsp\n"
            "• Auto-boot: /atmosphere/contents/010000000000BA77/flags/boot2.flag\n"
            "• Config:    /config/voltlab-nx/config.ini\n\n"
            "Inclui VoltCheck-NX (W/V/mA e veredito do carregador), BattHealth-Lab (saúde real e sag), ChargeGuard-NX (limite de carga, pausa térmica e Top-Up 100%) e BattCalib-Helper."));

        stagedFrame->addStage(new WorkerPage(
            stagedFrame,
            "menus/common/downloading"_i18n,
            []() {
                fs::createTree("/switch/VoltLab-NX/");
                fs::createTree("/switch/.overlays/");
                fs::createTree("/atmosphere/contents/010000000000BA77/flags/");
                fs::createTree("/config/voltlab-nx/logs/");

                const std::string base = fmt::format(
                    "https://github.com/{}/VoltLab-NX/releases/latest/download/",
                    GITHUB_USER);

                auto downloadSafe = [](const std::string& url, const std::string& finalPath) -> long {
                    const std::string tmpPath = finalPath + ".tmp";
                    std::remove(tmpPath.c_str());
                    long code = download::downloadFile(url, tmpPath, OFF);
                    if (code >= 200 && code < 300 && !ProgressEvent::instance().getInterupt()) {
                        std::remove(finalPath.c_str());
                        if (std::rename(tmpPath.c_str(), finalPath.c_str()) != 0) {
                            fs::copyFile(tmpPath, finalPath);
                            std::remove(tmpPath.c_str());
                        }
                    }
                    else {
                        std::remove(tmpPath.c_str());
                    }
                    return code;
                };

                long status = downloadSafe(base + "VoltLab-NX.nro",
                                           "/switch/VoltLab-NX/VoltLab-NX.nro");

                if (status >= 200 && status < 300 && !ProgressEvent::instance().getInterupt()) {
                    status = downloadSafe(base + "VoltLab-NX.ovl",
                                          "/switch/.overlays/VoltLab-NX.ovl");
                }
                if (status >= 200 && status < 300 && !ProgressEvent::instance().getInterupt()) {
                    status = downloadSafe(base + "exefs.nsp",
                                          "/atmosphere/contents/010000000000BA77/exefs.nsp");
                }
                if (status >= 200 && status < 300 && !ProgressEvent::instance().getInterupt()) {
                    downloadSafe(base + "toolbox.json",
                                 "/atmosphere/contents/010000000000BA77/toolbox.json");
                    // Cria boot2.flag para iniciar o ChargeGuard-NX automaticamente com o Atmosphere
                    std::ofstream bootFlag("/atmosphere/contents/010000000000BA77/flags/boot2.flag", std::ios::binary);
                }

                std::error_code cfgEc;
                if (status >= 200 && status < 300 && !ProgressEvent::instance().getInterupt() &&
                    !std::filesystem::exists("/config/voltlab-nx/config.ini", cfgEc)) {
                    downloadSafe(base + "config.ini", "/config/voltlab-nx/config.ini");
                }

                ProgressEvent::instance().setStatusCode(status);
            }));

        stagedFrame->addStage(new ConfirmPage(
            stagedFrame,
            "VoltLab-NX instalado com sucesso!\n\n"
            "• Abra o VoltLab-NX pelo Homebrew Menu para diagnósticos completos e calibração.\n"
            "• Abra o VoltLab-NX Overlay pelo Tesla / Ultrahand (L + D-Pad Baixo + R3).\n"
            "• Reinicie o Switch (ou use o Sysmodules Toolbox) para ativar o ChargeGuard-NX em segundo plano.",
            true));

        brls::Application::pushView(stagedFrame);
    });
    this->addView(vlItem);

    // Secao 2: CardsNX (ad3333m/CardsNX) - Menu HOME Customizado
    this->addView(new brls::Header("CardsNX — Menu HOME Customizado (ad3333m/CardsNX)"));

    brls::Label* cardsDesc = new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        "Novo Menu HOME para Switch com capas em cards, Discord, Álbum e Música.\n"
        "A instalação completa coloca cada arquivo automaticamente em /atmosphere/contents/0100000000001000/, /switch/SwitchU/, /switch/NXToggle/ e /switch/CardsNX/.",
        true);
    this->addView(cardsDesc);

    std::error_code ec;
    bool cardsHomeInstalled = std::filesystem::exists("/atmosphere/contents/0100000000001000", ec) &&
                              std::filesystem::exists("/switch/SwitchU", ec);
    bool cardsAppInstalled = std::filesystem::exists("/switch/CardsNX/CardsNX.nro", ec);
    bool nxToggleInstalled = std::filesystem::exists("/switch/NXToggle/NXToggle.nro", ec);

    // 1) CardsNX Completo (CardsNX-full.zip -> raiz "/")
    brls::ListItem* cardsFullItem = new brls::ListItem(
        fmt::format("{}CardsNX Completo (Menu HOME + NXToggle)", cardsHomeInstalled ? "\u2605 " : ""),
        "Extrai CardsNX-full.zip (~90 MB) na raiz do SD colocando cada arquivo na pasta correta");
    cardsFullItem->setValue(cardsHomeInstalled ? "\u2605 Instalado" : "Baixar (~90 MB)");
    cardsFullItem->setHeight(LISTITEM_HEIGHT + 22);
    cardsFullItem->getClickEvent()->subscribe([this](brls::View* view) {
        std::string body =
            "Instalação Completa do CardsNX (ad3333m/CardsNX):\n\n"
            "• /atmosphere/contents/0100000000001000/ (Menu HOME)\n"
            "• /switch/SwitchU/ (arquivos e recursos)\n"
            "• /switch/NXToggle/NXToggle.nro (liga/desliga e temas)\n"
            "• /switch/CardsNX/CardsNX.nro (versão app)\n\n"
            "Após concluir, reinicie o Switch para ativar o CardsNX!";
        this->installHomebrew("CardsNX Completo", "Mais recente", CARDSNX_FULL_ZIP_URL, body, "CardsNX", "CardsNX.nro", true);
    });
    this->addView(cardsFullItem);

    // 2) CardsNX App avulso (CardsNX.nro -> /switch/CardsNX/CardsNX.nro)
    brls::ListItem* cardsAppItem = new brls::ListItem(
        fmt::format("{}CardsNX App (sem alterar o Menu HOME)", cardsAppInstalled ? "\u2605 " : ""),
        "Instala apenas /switch/CardsNX/CardsNX.nro (~27 MB) para abrir pelo Homebrew Menu");
    cardsAppItem->setValue(cardsAppInstalled ? "\u2605 Instalado" : "Baixar (~27 MB)");
    cardsAppItem->setHeight(LISTITEM_HEIGHT + 22);
    cardsAppItem->getClickEvent()->subscribe([this](brls::View* view) {
        this->installHomebrew(
            "CardsNX App",
            "Mais recente",
            CARDSNX_NRO_URL,
            "Instala o CardsNX como aplicativo normal em /switch/CardsNX/CardsNX.nro sem modificar o Menu HOME original.",
            "CardsNX",
            "CardsNX.nro",
            false);
    });
    this->addView(cardsAppItem);

    // 3) NXToggle (NXToggle.nro -> /switch/NXToggle/NXToggle.nro)
    brls::ListItem* nxToggleItem = new brls::ListItem(
        fmt::format("{}NXToggle (Ativar/Desativar e Temas do CardsNX)", nxToggleInstalled ? "\u2605 " : ""),
        "Instala /switch/NXToggle/NXToggle.nro (~10 MB) para gerenciar o CardsNX");
    nxToggleItem->setValue(nxToggleInstalled ? "\u2605 Instalado" : "Baixar (~10 MB)");
    nxToggleItem->setHeight(LISTITEM_HEIGHT + 22);
    nxToggleItem->getClickEvent()->subscribe([this](brls::View* view) {
        this->installHomebrew(
            "NXToggle",
            "Mais recente",
            CARDSNX_TOGGLE_URL,
            "Instala o NXToggle em /switch/NXToggle/NXToggle.nro para ativar/desativar o CardsNX e escolher temas/layouts.",
            "NXToggle",
            "NXToggle.nro",
            false);
    });
    this->addView(nxToggleItem);

    // 4) Restaurar Menu HOME original (remove /atmosphere/contents/0100000000001000)
    brls::ListItem* restoreHomeItem = new brls::ListItem(
        "Restaurar Menu HOME Original (Desativar CardsNX)",
        "Remove /atmosphere/contents/0100000000001000 para voltar ao Menu HOME padrão do Switch");
    restoreHomeItem->setValue("Restaurar");
    restoreHomeItem->setHeight(LISTITEM_HEIGHT + 20);
    restoreHomeItem->getClickEvent()->subscribe([](brls::View* view) {
        brls::Dialog* dialog = new brls::Dialog(
            "Deseja desativar o CardsNX (removendo /atmosphere/contents/0100000000001000)?\n\n"
            "Na próxima reinicialização o Switch voltará ao Menu HOME original.");
        dialog->addButton("menus/common/no"_i18n, [dialog](brls::View* v) { dialog->close(); });
        dialog->addButton("menus/common/yes"_i18n, [dialog](brls::View* v) {
            std::error_code rec;
            std::filesystem::remove_all("/atmosphere/contents/0100000000001000", rec);
            dialog->close([]() {
                util::showDialogBoxInfo("Menu HOME original restaurado!\nReinicie o console para aplicar.");
            });
        });
        dialog->setCancelable(true);
        dialog->open();
    });
    this->addView(restoreHomeItem);

    // Secao 3: Nextendo Network (Prelude-Nextendo)
    this->addView(new brls::Header("Nextendo Network (Prelude-Nextendo)"));

    brls::Label* nextendoDesc = new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        "Cliente oficial Prelude-Nextendo para alternar entre modo Nintendo e Nextendo Network (Save Data Cloud, patches online e serviços comunitários).\n"
        "Instala automaticamente em /switch/Nextendo/nextendo.nro buscando sempre a última release.",
        true);
    this->addView(nextendoDesc);

    bool nextendoInstalled = std::filesystem::exists("/switch/Nextendo/nextendo.nro", ec) ||
                             std::filesystem::exists("/switch/nextendo.nro", ec);

    brls::ListItem* nextendoItem = new brls::ListItem(
        fmt::format("{}Prelude-Nextendo (nextendo.nro)", nextendoInstalled ? "\u2605 " : ""),
        "Baixa sempre a versão mais recente de git.nextendo.network (~25 MB) para /switch/Nextendo/");
    nextendoItem->setValue(nextendoInstalled ? "\u2605 Instalado" : "Baixar (~25 MB)");
    nextendoItem->setHeight(LISTITEM_HEIGHT + 22);
    nextendoItem->getClickEvent()->subscribe([this](brls::View* view) {
        std::string versionTag = "Mais recente";
        std::string downloadUrl = NEXTENDO_FALLBACK_URL;
        std::string releaseBody = "Cliente oficial Prelude-Nextendo instalado em /switch/Nextendo/nextendo.nro.";

        nlohmann::ordered_json rels;
        download::getRequest(NEXTENDO_RELEASES_API, rels);
        if (rels.is_array() && !rels.empty() && rels[0].is_object()) {
            const auto& latest = rels[0];
            if (latest.contains("tag_name") && latest["tag_name"].is_string()) {
                versionTag = latest["tag_name"].get<std::string>();
            }
            if (latest.contains("body") && latest["body"].is_string() && !latest["body"].get<std::string>().empty()) {
                releaseBody = latest["body"].get<std::string>();
            }
            if (latest.contains("assets") && latest["assets"].is_array()) {
                for (const auto& asset : latest["assets"]) {
                    if (asset.contains("name") && asset.contains("browser_download_url") &&
                        asset["name"].is_string() && asset["browser_download_url"].is_string()) {
                        std::string name = util::lowerCase(asset["name"].get<std::string>());
                        if (name.size() >= 4 && name.substr(name.size() - 4) == ".nro") {
                            downloadUrl = asset["browser_download_url"].get<std::string>();
                            break;
                        }
                    }
                }
            }
        }

        this->installHomebrew("Prelude-Nextendo", versionTag, downloadUrl, releaseBody, "Nextendo", "nextendo.nro", false);
    });
    this->addView(nextendoItem);

    // Helper para ler/gravar blank_prodinfo_emummc em /exosphere.ini e garantir dns_mitm
    auto isSerialVisibleForNextendo = []() -> bool {
        std::ifstream f("/exosphere.ini");
        if (!f.is_open()) return true;
        std::string line;
        while (std::getline(f, line)) {
            std::string trimmed = line;
            trimmed.erase(std::remove_if(trimmed.begin(), trimmed.end(), ::isspace), trimmed.end());
            if (trimmed == "blank_prodinfo_emummc=1") return false;
            if (trimmed == "blank_prodinfo_emummc=0") return true;
        }
        return true;
    };

    auto applyNextendoExosphere = [](bool showSerial) {
        std::error_code ec;
        const std::string exoPath = "/exosphere.ini";
        const std::string exoBak  = "/exosphere.ini.fns.bak";

        // Backup unico do exosphere.ini original
        if (std::filesystem::exists(exoPath, ec) && !std::filesystem::exists(exoBak, ec)) {
            fs::copyFile(exoPath, exoBak);
        }

        std::string targetVal = showSerial ? "0" : "1";
        std::vector<std::string> lines;
        bool foundKey = false;
        bool foundSection = false;

        if (std::filesystem::exists(exoPath, ec)) {
            std::ifstream in(exoPath);
            std::string line;
            while (std::getline(in, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                std::string compact = line;
                compact.erase(std::remove_if(compact.begin(), compact.end(), ::isspace), compact.end());
                if (compact == "[exosphere]") {
                    foundSection = true;
                }
                if (compact.rfind("blank_prodinfo_emummc=", 0) == 0) {
                    lines.push_back("blank_prodinfo_emummc=" + targetVal);
                    foundKey = true;
                }
                else {
                    lines.push_back(line);
                }
            }
        }

        if (!foundSection) {
            lines.clear();
            lines.push_back("[exosphere]");
            lines.push_back("debugmode=1");
            lines.push_back("debugmode_user=0");
            lines.push_back("disable_user_exception_handlers=0");
            lines.push_back("enable_user_pmu_access=0");
            lines.push_back("blank_prodinfo_sysmmc=0");
            lines.push_back("blank_prodinfo_emummc=" + targetVal);
            lines.push_back("allow_writing_to_cal_sysmmc=0");
            lines.push_back("log_port=0");
            lines.push_back("log_baud_rate=115200");
            lines.push_back("log_inverted=0");
        }
        else if (!foundKey) {
            lines.push_back("blank_prodinfo_emummc=" + targetVal);
        }

        std::ofstream out(exoPath, std::ofstream::out | std::ofstream::trunc);
        for (const auto& l : lines) {
            out << l << "\n";
        }
        out.close();

        // Garante que dns_mitm esteja habilitado em /atmosphere/config/system_settings.ini quando ativando para Nextendo
        if (showSerial) {
            const std::string cfgDir = "/atmosphere/config/";
            const std::string sysPath = cfgDir + "system_settings.ini";
            fs::createTree(cfgDir);

            std::vector<std::string> sysLines;
            bool hasMitm = false;
            bool hasSection = false;
            if (std::filesystem::exists(sysPath, ec)) {
                std::ifstream sin(sysPath);
                std::string l;
                while (std::getline(sin, l)) {
                    if (!l.empty() && l.back() == '\r') l.pop_back();
                    std::string compact = l;
                    compact.erase(std::remove_if(compact.begin(), compact.end(), ::isspace), compact.end());
                    if (compact == "[atmosphere]") hasSection = true;
                    if (compact.rfind("enable_dns_mitm=", 0) == 0 || compact.rfind(";enable_dns_mitm=", 0) == 0) {
                        sysLines.push_back("enable_dns_mitm = u8!0x1");
                        hasMitm = true;
                    }
                    else {
                        sysLines.push_back(l);
                    }
                }
            }
            if (!hasMitm) {
                if (!hasSection) sysLines.push_back("[atmosphere]");
                sysLines.push_back("enable_dns_mitm = u8!0x1");
            }
            std::ofstream sout(sysPath, std::ofstream::out | std::ofstream::trunc);
            for (const auto& l : sysLines) {
                sout << l << "\n";
            }
            sout.close();
        }
    };

    bool serialVisible = isSerialVisibleForNextendo();
    brls::ListItem* nextendoCfgItem = new brls::ListItem(
        "Configurar Desbloqueio para Nextendo (Nº de Série)",
        "Altera /exosphere.ini (blank_prodinfo_emummc) e ativa DNS.mitm para o Nextendo funcionar");
    nextendoCfgItem->setValue(serialVisible ? "Nº Série: Visível" : "Nº Série: Oculto");
    nextendoCfgItem->setHeight(LISTITEM_HEIGHT + 24);
    nextendoCfgItem->getClickEvent()->subscribe([nextendoCfgItem, isSerialVisibleForNextendo, applyNextendoExosphere](brls::View* view) {
        bool currentlyVisible = isSerialVisibleForNextendo();
        std::string msg = currentlyVisible
            ? "Status atual: Número de Série VISÍVEL (blank_prodinfo_emummc=0 — pronto para Nextendo).\n\nDeseja ocultar novamente o Número de Série (voltar ao padrão) ou manter visível?"
            : "Status atual: Número de Série OCULTO (blank_prodinfo_emummc=1).\n\nPara o Nextendo funcionar, é necessário exibir o Número de Série na emuNAND (com DNS.mitm ativo).\nUm backup será salvo em /exosphere.ini.fns.bak.\n\nEscolha a ação desejada:";

        brls::Dialog* dialog = new brls::Dialog(msg);
        dialog->addButton("Ativar p/ Nextendo (Exibir Nº Série)", [dialog, nextendoCfgItem, applyNextendoExosphere](brls::View* v) {
            applyNextendoExosphere(true);
            nextendoCfgItem->setValue("Nº Série: Visível");
            dialog->close([]() {
                util::showDialogBoxInfo(
                    "Configuração para Nextendo aplicada!\n\n"
                    "• /exosphere.ini -> blank_prodinfo_emummc=0\n"
                    "• /atmosphere/config/system_settings.ini -> DNS.mitm ativado\n"
                    "• Backup salvo em /exosphere.ini.fns.bak\n\n"
                    "Reinicie o Switch para o Número de Série aparecer e depois abra o Prelude-Nextendo!");
            });
        });
        dialog->addButton("Ocultar Nº Série (Padrão)", [dialog, nextendoCfgItem, applyNextendoExosphere](brls::View* v) {
            applyNextendoExosphere(false);
            nextendoCfgItem->setValue("Nº Série: Oculto");
            dialog->close([]() {
                util::showDialogBoxInfo(
                    "Número de Série ocultado novamente!\n\n"
                    "• /exosphere.ini -> blank_prodinfo_emummc=1\n\n"
                    "Reinicie o Switch para aplicar.");
            });
        });
        dialog->setCancelable(true);
        dialog->open();
    });
    this->addView(nextendoCfgItem);

    // Secao 4: Overlays, Sysmodules & Homebrews Essenciais da Comunidade
    this->addView(new brls::Header("Overlays, Sysmodules & Essenciais"));

    brls::Label* essDesc = new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        "Instale em 1 clique os módulos e utilitários essenciais da cena Nintendo Switch diretamente das releases oficiais do GitHub.",
        true);
    this->addView(essDesc);

    struct EssentialEntry
    {
        std::string name;
        std::string desc;
        std::string repo;         // owner/repo
        std::string directAsset;  // vazio = busca primeiro .zip na latest release
        std::string destDir;      // usado se nao for zip (ex: /switch/.overlays/ ou /switch/JKSV/)
        std::string destFile;     // nome final do arquivo ou arquivo de checagem se instalado
        std::string checkPath;
        bool isZip;
    };

    const std::vector<EssentialEntry> essentials = {
        {
            "MissionControl",
            "Use controles de PS4, PS5 e Xbox via Bluetooth no Switch",
            "ndeadly/MissionControl",
            "",
            "/",
            "",
            "/atmosphere/contents/010000000000bd00",
            true
        },
        {
            "Ultrahand Overlay",
            "Menu overlay moderno (L + D-Pad Baixo + R3) em /switch/.overlays/",
            "ppkantorski/Ultrahand-Overlay",
            "ovlmenu.ovl",
            "/switch/.overlays/",
            "ovlmenu.ovl",
            "/switch/.overlays/ovlmenu.ovl",
            false
        },
        {
            "Status Monitor Overlay",
            "Exibe FPS, temperatura CPU/GPU e clocks em tempo real",
            "masagrator/Status-Monitor-Overlay",
            "Status-Monitor-Overlay.zip",
            "/",
            "",
            "/switch/.overlays/Status-Monitor-Overlay.ovl",
            true
        },
        {
            "FPSLocker",
            "Desbloqueie 60 FPS e controle o framerate nos jogos",
            "masagrator/FPSLocker",
            "FPSLocker.ovl",
            "/switch/.overlays/",
            "FPSLocker.ovl",
            "/switch/.overlays/FPSLocker.ovl",
            false
        },
        {
            "sys-patch",
            "Patches automáticos (sigpatches dinâmicos) para qualquer Atmosphère",
            "impeeza/sys-patch",
            "",
            "/",
            "",
            "/atmosphere/contents/420000000000000B",
            true
        },
        {
            "Sphaira",
            "Substituto moderno e rápido para o Homebrew Menu",
            "ITotalJustice/sphaira",
            "sphaira.zip",
            "/",
            "",
            "/switch/sphaira/sphaira.nro",
            true
        },
        {
            "JKSV",
            "Gerenciador de saves oficial (para restaurar os saves da aba Saves)",
            "J-D-K/JKSV",
            "JKSV.nro",
            "/switch/JKSV/",
            "JKSV.nro",
            "/switch/JKSV/JKSV.nro",
            false
        },
        {
            "Breeze",
            "Editor e gerenciador avançado de trapaças (cheats)",
            "tomvita/Breeze-Beta",
            "Breeze.zip",
            "/",
            "",
            "/switch/Breeze/Breeze.nro",
            true
        }
    };

    for (const auto& ess : essentials) {
        bool installed = std::filesystem::exists(ess.checkPath, ec);
        brls::ListItem* essItem = new brls::ListItem(
            fmt::format("{}{}", installed ? "\u2605 " : "", ess.name),
            ess.desc);
        essItem->setValue(installed ? "\u2605 Instalado" : "Baixar");
        essItem->setHeight(LISTITEM_HEIGHT + 22);
        essItem->getClickEvent()->subscribe([this, ess](brls::View* view) {
            std::string url;
            std::string versionTag = "Mais recente";
            std::string body = ess.desc;

            if (!ess.directAsset.empty()) {
                url = fmt::format("https://github.com/{}/releases/latest/download/{}", ess.repo, ess.directAsset);
            }
            else {
                nlohmann::ordered_json rel;
                download::getRequest(
                    fmt::format("https://api.github.com/repos/{}/releases/latest", ess.repo),
                    rel,
                    {"accept: application/vnd.github.v3+json"});
                if (rel.is_object()) {
                    if (rel.contains("tag_name") && rel["tag_name"].is_string()) {
                        versionTag = rel["tag_name"].get<std::string>();
                    }
                    if (rel.contains("assets") && rel["assets"].is_array()) {
                        for (const auto& asset : rel["assets"]) {
                            if (!asset.contains("name") || !asset.contains("browser_download_url")) continue;
                            std::string aname = util::lowerCase(asset["name"].get<std::string>());
                            if (aname.size() >= 4 && aname.substr(aname.size() - 4) == ".zip" && aname.find("debug") == std::string::npos) {
                                url = asset["browser_download_url"].get<std::string>();
                                break;
                            }
                        }
                    }
                }
            }

            if (url.empty()) {
                util::showDialogBoxInfo("Não foi possível obter o link de download do GitHub agora. Tente novamente em alguns minutos.");
                return;
            }

            if (ess.isZip) {
                this->installHomebrew(ess.name, versionTag, url, body, "", "", true);
            }
            else {
                brls::StagedAppletFrame* stagedFrame = new brls::StagedAppletFrame();
                stagedFrame->setTitle(fmt::format("menus/main/getting"_i18n, ess.name));
                stagedFrame->addStage(new ConfirmPage(
                    stagedFrame,
                    fmt::format("Deseja baixar e instalar {} ({})?\n\nDestino: {}{}", ess.name, versionTag, ess.destDir, ess.destFile)));
                std::string dDir = ess.destDir;
                std::string dFile = ess.destDir + ess.destFile;
                stagedFrame->addStage(new WorkerPage(
                    stagedFrame,
                    "menus/common/downloading"_i18n,
                    [url, dDir, dFile]() {
                        fs::createTree(dDir);
                        long status = download::downloadFile(url, dFile, OFF);
                        ProgressEvent::instance().setStatusCode(status);
                    }));
                stagedFrame->addStage(new ConfirmPage(
                    stagedFrame,
                    fmt::format("{} instalado com sucesso em {}{}!", ess.name, ess.destDir, ess.destFile),
                    true));
                brls::Application::pushView(stagedFrame);
            }
        });
        this->addView(essItem);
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
