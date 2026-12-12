#include "about_tab.hpp"

#include <switch.h>
#include <sys/statvfs.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <json.hpp>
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

        if (std::filesystem::exists(FNS_PACK_MANIFEST_PATH, ec)) {
            std::ifstream mf(FNS_PACK_MANIFEST_PATH);
            if (mf.is_open()) {
                nlohmann::json j = nlohmann::json::parse(mf, nullptr, false);
                if (!j.is_discarded() && j.contains("pack_version") && j["pack_version"].is_string()) {
                    std::string ver = j["pack_version"].get<std::string>();
                    ver = util::trim(ver);
                    if (!ver.empty()) {
                        size_t dashPos = ver.find("-AMS-");
                        if (dashPos != std::string::npos) {
                            ver = ver.substr(0, dashPos);
                        }
                        return "FNS-Pack " + ver;
                    }
                }
            }
            return "FNS-Pack";
        }
        if (std::filesystem::exists("/bootloader/res/bootlogo_fns.bmp", ec)) {
            return "FNS-Pack";
        }

        if (std::filesystem::exists("/switch/kefir-updater", ec) || std::filesystem::exists("/kefir_version", ec)) {
            std::string ver = util::readFile("/kefir_version");
            ver = util::trim(ver);
            return ver.empty() ? "Kefir Pack" : ("Kefir " + ver);
        }

        if (std::filesystem::exists(PACK_FILE, ec)) {
            std::ifstream f(PACK_FILE);
            std::string line;
            while (std::getline(f, line)) {
                std::string upper = util::upperCase(line);
                if (upper.find("FNS - CFW") != std::string::npos || upper.find("FNS-PACK") != std::string::npos) return "FNS-Pack";
                if (upper.find("KEFIR") != std::string::npos) return "Kefir Pack";
                if (upper.find("OQB") != std::string::npos || upper.find("BACAN") != std::string::npos) return "Oh! Qué Bacán";
                if (upper.find("GMPACK") != std::string::npos || upper.find("CNX") != std::string::npos) {
                    std::string gm = util::getGMPackVersion();
                    return gm.empty() ? "CNX Pack" : gm;
                }
                if (upper.find("GNX") != std::string::npos || upper.find("GOMANX") != std::string::npos) return "GNX Pack";
                if (upper.find("HATS") != std::string::npos) return "HATS Pack";
            }
        }

        if (std::filesystem::exists("/switch/OQB-updater", ec)) return "Oh! Qué Bacán";
        return "Atmosphère";
    }

    std::string detectProductModel()
    {
        SetSysProductModel model = SetSysProductModel_Invalid;
        if (R_SUCCEEDED(setsysGetProductModel(&model))) {
            switch (model) {
                case SetSysProductModel_Nx:     return "Switch V1 (Erista)";
                case SetSysProductModel_Copper: return "Switch V1 Dev";
                case SetSysProductModel_Iowa:   return "Switch V2 (Mariko)";
                case SetSysProductModel_Hoag:   return "Switch Lite";
                case SetSysProductModel_Aula:   return "Switch OLED";
                default: break;
            }
        }
        return util::isErista() ? "Switch Erista" : "Switch Mariko";
    }

    std::pair<std::string, std::string> detectSerialInfo()
    {
        SetSysSerialNumber serial = {};
        if (R_SUCCEEDED(setsysGetSerialNumber(&serial)) && serial.number[0] != '\0') {
            std::string sn(serial.number);
            bool isBlank = (sn.find("0000000") != std::string::npos || sn.rfind("XAW0000", 0) == 0);
            if (isBlank) {
                return {sn, "Oculto (Exosphere)"};
            }
            // Mascara parcialmente o meio por privacidade ao gravar/tirar print, mantendo visivel que esta ativo
            std::string displaySn = (sn.size() >= 10) ? (sn.substr(0, 6) + "****" + sn.substr(sn.size() - 2)) : sn;
            return {displaySn, "Visível (Nextendo OK)"};
        }
        return {"Oculto", "Exosphere ativo"};
    }

    std::pair<std::string, std::string> detectDnsMitmStatus()
    {
        std::error_code ec;
        bool hasHosts = std::filesystem::exists("/atmosphere/hosts/emummc.txt", ec) ||
                        std::filesystem::exists("/atmosphere/hosts/default.txt", ec) ||
                        std::filesystem::exists("/atmosphere/hosts/sysmmc.txt", ec);

        bool explicitlyDisabled = false;
        std::ifstream f("/atmosphere/config/system_settings.ini");
        if (f.is_open()) {
            std::string line;
            while (std::getline(f, line)) {
                std::string compact = line;
                compact.erase(std::remove_if(compact.begin(), compact.end(), ::isspace), compact.end());
                if (compact == "enable_dns_mitm=u8!0x0") {
                    explicitlyDisabled = true;
                }
            }
        }

        if (explicitlyDisabled) {
            return {"Desativado!", "system_settings.ini = 0"};
        }
        if (hasHosts) {
            return {"Ativo (Protegido)", "hosts configurados"};
        }
        return {"Padrão AMS", "Sem hosts customizados"};
    }

    std::string detectEmummcShort()
    {
        std::error_code ec;
        if (!std::filesystem::exists(AMS_EMUNAND_FILE, ec)) return "Sem emuMMC";

        std::ifstream f(AMS_EMUNAND_FILE);
        std::string line;
        bool enabled = false;
        bool isFileBased = false;
        while (std::getline(f, line)) {
            if (line.find("enabled=1") != std::string::npos) enabled = true;
            if (line.find("nintendo_path=emuMMC/SD") != std::string::npos || line.find("path=emuMMC/SD") != std::string::npos) {
                isFileBased = true;
            }
        }
        if (!enabled) return "emuMMC Off";
        return isFileBased ? "emuMMC: Arquivos SD" : "emuMMC: Partição RAW";
    }

    std::pair<std::string, std::string> detectTempAndBattery()
    {
        u32 charge = 0;
        bool charging = false;
        if (R_SUCCEEDED(psmInitialize())) {
            PsmChargerType charger = PsmChargerType_Unconnected;
            psmGetBatteryChargePercentage(&charge);
            psmGetChargerType(&charger);
            charging = (charger != PsmChargerType_Unconnected);
            psmExit();
        }

        int tempC = -1;
        if (R_SUCCEEDED(tsInitialize())) {
            s32 milliC = 0;
            if (R_SUCCEEDED(tsGetTemperatureMilliC(TsLocation_Internal, &milliC)) && milliC > 0) {
                tempC = static_cast<int>(milliC / 1000);
            }
            else {
                s32 degC = 0;
                if (R_SUCCEEDED(tsGetTemperature(TsLocation_Internal, &degC)) && degC > 0) {
                    tempC = static_cast<int>(degC);
                }
            }
            tsExit();
        }
        if (tempC < 0 && R_SUCCEEDED(tcInitialize())) {
            s32 skinMilliC = 0;
            if (R_SUCCEEDED(tcGetSkinTemperatureMilliC(&skinMilliC)) && skinMilliC > 0) {
                tempC = static_cast<int>(skinMilliC / 1000);
            }
            tcExit();
        }

        std::string val = (tempC > 0)
            ? fmt::format("{}°C • {}%", tempC, charge)
            : fmt::format("{}%", charge);
        std::string sub = charging ? "SoC • Carregando" : "SoC • Na bateria";
        return {val, sub};
    }

    int countCrashReports()
    {
        int count = 0;
        std::error_code ec;
        const std::string dir = "/atmosphere/crash_reports";
        if (std::filesystem::exists(dir, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                std::string p = entry.path().string();
                if (p.size() > 4 && p.substr(p.size() - 4) == ".log") {
                    count++;
                }
            }
        }
        return count;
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
    SetSysFirmwareVersion ver;
    std::string fwStr = R_SUCCEEDED(setsysGetFirmwareVersion(&ver)) ? ver.display_version : "N/A";

    std::string amsInfo = (CurrentCfw::running_cfw == CFW::ams) ? CurrentCfw::getAmsInfo() : "Outros";
    bool runningEmu = (amsInfo.find("emu") != std::string::npos);
    std::string activeNand = runningEmu ? "emuNAND ativa" : "sysNAND ativa";

    std::string amsShort = amsInfo;
    size_t parenPos = amsShort.find('(');
    if (parenPos != std::string::npos) {
        amsShort = amsShort.substr(0, parenPos);
        util::trim(amsShort);
    }

    std::string packName = detectInstalledPack();
    std::string modelName = detectProductModel();
    auto serialInfo = detectSerialInfo();
    auto dnsInfo = detectDnsMitmStatus();
    auto tempBatInfo = detectTempAndBattery();
    std::string emuShort = detectEmummcShort();
    std::string ipStr = detectLocalIp();
    size_t installedGames = extract::getInstalledTitlesNs().size();
    int crashes = countCrashReports();
    bool isAppletMode = util::isApplet();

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

    UnifiedDashboardData dash;
    dash.sdFreeGB = freeGB;
    dash.sdTotalGB = totalGB;
    dash.sdUsedRatio = usedRatio;
    dash.metrics = {
        {"SISTEMA (HOS)", "FW " + fwStr, activeNand},
        {"DESBLOQUEIO", "AMS " + amsShort, isAppletMode ? "Applet Mode" : "Full RAM (Title)"},
        {"PACOTE & MODELO", packName, modelName},
        {"NÚMERO DE SÉRIE", serialInfo.first, serialInfo.second},
        {"PROTEÇÃO DNS.MITM", dnsInfo.first, dnsInfo.second},
        {"TEMP. & BATERIA", tempBatInfo.first, tempBatInfo.second},
        {"REDE WI-FI", ipStr, (ipStr == "Desconectado") ? "Sem conexão" : "Conectado (LAN)"},
        {"BIBLIOTECA", fmt::format("{} jogos", installedGames), emuShort},
        {"CRASH REPORTS", crashes == 0 ? "0 crashes" : fmt::format("{} crash(es)", crashes), crashes == 0 ? "Sistema saudável" : "Abra o FNS-Doctor!"}
    };

    this->addView(new FnsUnifiedDashboard(dash));

    // Atalho rapido para o FNS-Doctor caso haja crash reports e o FNS-Doctor esteja instalado
    std::error_code ec;
    const std::string doctorPath = "/switch/FNS-Doctor/FNS-Doctor.nro";
    if (crashes > 0 && std::filesystem::exists(doctorPath, ec)) {
        brls::ListItem* openDoctor = new brls::ListItem(
            fmt::format("\uE150 Abrir FNS-Doctor ({} crash report(s) encontrado(s))", crashes),
            "Diagnostique rapidamente os crashes do Atmosphère com o FNS-Doctor");
        openDoctor->setValue("Abrir");
        openDoctor->setHeight(LISTITEM_HEIGHT + 16);
        openDoctor->getClickEvent()->subscribe([doctorPath](brls::View* view) {
            std::string sdmcPath = "sdmc:" + doctorPath;
            std::string arg = "\"" + sdmcPath + "\"";
            envSetNextLoad(sdmcPath.c_str(), arg.c_str());
            brls::Application::quit();
        });
        this->addView(openDoctor);
    }
}
