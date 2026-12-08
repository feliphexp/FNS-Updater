#include "about_tab.hpp"

#include <switch.h>
#include <cmath>
#include <string>

#include "constants.hpp"
#include "current_cfw.hpp"
#include "fns_theme.hpp"
#include "fs.hpp"
#include "utils.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

AboutTab::AboutTab()
{
    // Coleta informacoes reais do console para o Hero Card
    SetSysFirmwareVersion ver;
    std::string fwStr = R_SUCCEEDED(setsysGetFirmwareVersion(&ver)) ? ver.display_version : "N/A";

    std::string cfwStr = (CurrentCfw::running_cfw == CFW::ams) ? CurrentCfw::getAmsInfo() : "Outros";
    std::string hwStr = util::isErista() ? "Erista (V1)" : "Mariko / OLED / Lite";

    s64 freeStorage = 0;
    std::string sdStr = "N/A";
    if (R_SUCCEEDED(fs::getFreeStorageSD(freeStorage))) {
        double gb = std::floor((static_cast<double>(freeStorage) / 1073741824.0) * 100.0) / 100.0;
        sdStr = fmt::format("{:.2f} GB livres", gb);
    }

    // Hero Card roxo moderno com logo IA e status do console
    this->addView(new FnsHeroCard(fwStr, cfwStr, hwStr, sdStr));

    // Licenca e criador
    brls::Label* copyright = new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        fmt::format("menus/about/copyright"_i18n, APP_FULL_NAME, APP_SHORT_NAME, "2026", BRAND_FULL_NAME),
        true);
    copyright->setHorizontalAlign(NVG_ALIGN_CENTER);
    this->addView(copyright);

    // Avisos e informacoes
    this->addView(new brls::Header("menus/about/disclaimers_header"_i18n));
    brls::Label* links = new brls::Label(
        brls::LabelStyle::SMALL,
        fmt::format("menus/about/disclaimers"_i18n, BRAND_ARTICLE, BRAND_FULL_NAME, BRAND_FACEBOOK_GROUP),
        true);
    this->addView(links);
}
