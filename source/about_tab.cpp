#include "about_tab.hpp"

#include <switch.h>
#include <sys/statvfs.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "constants.hpp"
#include "current_cfw.hpp"
#include "extract.hpp"
#include "fns_theme.hpp"
#include "fs.hpp"
#include "utils.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

namespace {
    std::string detectInstalledPack()
    {
        std::error_code ec;

        // 1. Verifica Kefir
        if (std::filesystem::exists("/switch/kefir-updater", ec) || std::filesystem::exists("/kefir_version", ec)) {
            std::string ver = util::readFile("/kefir_version");
            ver = util::trim(ver);
            return ver.empty() ? "Kefir Pack" : ("Kefir " + ver);
        }

        // 2. Verifica hekate_ipl.ini para identificar CNX, OQB, Kefir, GNX ou HATS
        if (std::filesystem::exists(PACK_FILE, ec)) {
            std::ifstream f(PACK_FILE);
            std::string line;
            while (std::getline(f, line)) {
                std::string upper = util::upperCase(line);
                if (upper.find("KEFIR") != std::string::npos) {
                    return "Kefir Pack";
                }
                if (upper.find("OQB") != std::string::npos || upper.find("BACAN") != std::string::npos) {
                    return "Oh! Qué Bacán (OQB)";
                }
                if (upper.find("GMPACK") != std::string::npos || upper.find("CNX") != std::string::npos) {
                    std::string gm = util::getGMPackVersion();
                    return gm.empty() ? "CNX Pack" : gm;
                }
                if (upper.find("GNX") != std::string::npos || upper.find("GOMANX") != std::string::npos) {
                    return "GNX (GomaNX)";
                }
                if (upper.find("HATS") != std::string::npos) {
                    return "HATS Pack";
                }
            }
        }

        if (std::filesystem::exists("/switch/OQB-updater", ec)) {
            return "Oh! Qué Bacán (OQB)";
        }

        return "Atmosphère / Custom";
    }

    std::string detectProductModel()
    {
        SetSysProductModel model = SetSysProductModel_Invalid;
        if (R_SUCCEEDED(setsysGetProductModel(&model))) {
            switch (model) {
                case SetSysProductModel_Nx:     return "Switch V1 (Erista)";
                case SetSysProductModel_Copper: return "Switch V1 Dev (Erista)";
                case SetSysProductModel_Iowa:   return "Switch V2 (Mariko)";
                case SetSysProductModel_Hoag:   return "Switch Lite (Mariko)";
                case SetSysProductModel_Aula:   return "Switch OLED (Mariko)";
                default: break;
            }
        }
        return util::isErista() ? "Switch Erista" : "Switch Mariko";
    }

    std::pair<std::string, std::string> detectEmummcDetails()
    {
        std::error_code ec;
        if (!std::filesystem::exists(AMS_EMUNAND_FILE, ec)) {
            return {"Não configurada", "Rodando sem emuMMC"};
        }

        std::ifstream f(AMS_EMUNAND_FILE);
        std::string line;
        bool enabled = false;
        bool isFileBased = false;
        std::string sector = "";
        while (std::getline(f, line)) {
            if (line.find("enabled=1") != std::string::npos) enabled = true;
            if (line.find("nintendo_path=emuMMC/SD") != std::string::npos || line.find("path=emuMMC/SD") != std::string::npos) {
                isFileBased = true;
            }
            if (line.rfind("sector=", 0) == 0) {
                sector = line.substr(7);
                util::trim(sector);
            }
        }

        if (!enabled) {
            return {"Desativada", "emummc.ini (enabled=0)"};
        }
        if (isFileBased) {
            return {"Ativa (Arquivos SD)", "emuMMC baseada em arquivos"};
        }
        return {"Ativa (Partição RAW)", sector.empty() ? "Partição oculta no microSD" : ("Setor: " + sector)};
    }

    std::pair<std::string, std::string> detectBatteryInfo()
    {
        u32 charge = 0;
        PsmChargerType charger = PsmChargerType_Unconnected;
        if (R_SUCCEEDED(psmInitialize())) {
            psmGetBatteryChargePercentage(&charge);
            psmGetChargerType(&charger);
            psmExit();
            std::string status = (charger == PsmChargerType_Unconnected) ? "Usando bateria" : "Carregando (USB/Dock)";
            return {fmt::format("{}%", charge), status};
        }
        return {"N/A", "Indisponível"};
    }

    std::string detectLocalIp()
    {
        u32 ip = 0;
        if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
            Result rc = nifmGetCurrentIpAddress(&ip);
            nifmExit();
            if (R_SUCCEEDED(rc) && ip != 0) {
                return fmt::format("{}.{}.{}.{}",
                    ip & 0xFF,
                    (ip >> 8) & 0xFF,
                    (ip >> 16) & 0xFF,
                    (ip >> 24) & 0xFF);
            }
        }
        return "Desconectado";
    }
}  // namespace

AboutTab::AboutTab()
{
    // 1. Firmware / HOS
    SetSysFirmwareVersion ver;
    std::string fwStr = R_SUCCEEDED(setsysGetFirmwareVersion(&ver)) ? ver.display_version : "N/A";

    // 2. CFW e NAND ativa
    std::string amsInfo = (CurrentCfw::running_cfw == CFW::ams) ? CurrentCfw::getAmsInfo() : "Outros";
    bool runningEmu = (amsInfo.find("emu") != std::string::npos);
    std::string activeNand = runningEmu ? "emuNAND ativa" : "sysNAND ativa";
    std::string cfwName = (CurrentCfw::running_cfw == CFW::ams) ? ("Atmosphère " + amsInfo) : "Outro CFW";

    // 3. Pacote e Modelo
    std::string packName = detectInstalledPack();
    std::string modelName = detectProductModel();

    // 4. Cartao microSD (Total, Livre e % usado)
    double freeGB = 0.0, totalGB = 0.0;
    float usedRatio = 0.0f;
    struct statvfs st;
    if (statvfs("/", &st) == 0 && st.f_blocks > 0) {
        totalGB = (static_cast<double>(st.f_blocks) * static_cast<double>(st.f_frsize)) / 1073741824.0;
        freeGB  = (static_cast<double>(st.f_bavail) * static_cast<double>(st.f_frsize)) / 1073741824.0;
        usedRatio = static_cast<float>(std::max(0.0, std::min(1.0, (totalGB - freeGB) / totalGB)));
    }
    else {
        s64 freeStorage = 0;
        if (R_SUCCEEDED(fs::getFreeStorageSD(freeStorage))) {
            freeGB = static_cast<double>(freeStorage) / 1073741824.0;
        }
    }
    std::string sdPill = fmt::format("{:.2f} GB livres", freeGB);
    std::string sdMain = (totalGB > 0.1)
        ? fmt::format("{:.1f} GB livres / {:.1f} GB", freeGB, totalGB)
        : fmt::format("{:.2f} GB livres", freeGB);
    std::string sdSub = (totalGB > 0.1)
        ? fmt::format("{:.0f}% em uso no cartão microSD", usedRatio * 100.0f)
        : "Espaço disponível no microSD";

    // 5. emuNAND, Bateria, IP, Jogos e Modo de Execucao
    auto emuDetails = detectEmummcDetails();
    auto batteryInfo = detectBatteryInfo();
    std::string ipStr = detectLocalIp();
    size_t installedGames = extract::getInstalledTitlesNs().size();
    bool isAppletMode = util::isApplet();

    // Hero Card roxo no topo
    this->addView(new FnsHeroCard(fwStr, amsInfo, modelName, sdPill));

    // Dashboard completa do Switch (8 cards em grade 2x4)
    this->addView(new brls::Header("Dashboard do Nintendo Switch"));

    std::vector<DashboardMetric> metrics = {
        {"VERSÃO DO SISTEMA (HOS)", "FW " + fwStr, activeNand, -1.0f},
        {"TIPO DO DESBLOQUEIO (CFW)", cfwName, isAppletMode ? "Modo Applet (use [R] p/ Full RAM)" : "Modo Full RAM (Title Override)", -1.0f},
        {"PACOTE DE DESBLOQUEIO", packName, "Detectado automaticamente no SD", -1.0f},
        {"MODELO DO CONSOLE", modelName, util::isErista() ? "Chip Tegra X1 (RCM)" : "Chip Tegra X1+ (Modchip)", -1.0f},
        {"CARTÃO DE MEMÓRIA (microSD)", sdMain, sdSub, (totalGB > 0.1) ? usedRatio : -1.0f},
        {"CONFIGURAÇÃO emuNAND", emuDetails.first, emuDetails.second, -1.0f},
        {"BATERIA & JOGOS", fmt::format("{} • {} jogos", batteryInfo.first, installedGames), batteryInfo.second, -1.0f},
        {"REDE WI-FI & CAPTURA", "IP: " + ipStr, "Print e Gravação de Vídeo: Ativos", -1.0f}
    };

    this->addView(new FnsDashboardGrid(metrics));

    // Licenca e avisos abaixo
    brls::Label* copyright = new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        fmt::format("menus/about/copyright"_i18n, APP_FULL_NAME, APP_SHORT_NAME, "2026", BRAND_FULL_NAME),
        true);
    copyright->setHorizontalAlign(NVG_ALIGN_CENTER);
    this->addView(copyright);

    this->addView(new brls::Header("menus/about/disclaimers_header"_i18n));
    brls::Label* links = new brls::Label(
        brls::LabelStyle::SMALL,
        fmt::format("menus/about/disclaimers"_i18n, BRAND_ARTICLE, BRAND_FULL_NAME, BRAND_FACEBOOK_GROUP),
        true);
    this->addView(links);
}
