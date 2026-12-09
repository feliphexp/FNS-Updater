#include "credits_tab.hpp"
#include "constants.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

CreditsTab::CreditsTab()
{
    // Agradecimento Especial no topo
    this->addView(new brls::Header("menus/credits/special_thanks_title"_i18n));
    brls::Label* thanks = new brls::Label(
        brls::LabelStyle::REGULAR,
        "menus/credits/special_thanks_text"_i18n,
        true);
    this->addView(thanks);

    // Creditos principais
    this->addView(new brls::Header("menus/credits/title_credits"_i18n));
    brls::Label* credits = new brls::Label(
        brls::LabelStyle::SMALL,
        fmt::format("menus/credits/credits_text"_i18n, APP_FULL_NAME),
        true);
    this->addView(credits);

    // Homebrews FNS Oficial no GitHub
    this->addView(new brls::Header("menus/credits/title_beta"_i18n));
    brls::Label* beta = new brls::Label(
        brls::LabelStyle::SMALL,
        "menus/credits/beta_text"_i18n,
        true);
    this->addView(beta);
}
