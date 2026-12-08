#include "changelog_page.hpp"

#include "utils.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

ChangelogPage::ChangelogPage() : AppletFrame(true, true)
{
    this->setTitle("menus/changelog/changelog"_i18n);
    list = new brls::List();

    std::vector<std::string> verTitles;
    std::vector<std::string> changes;

    verTitles.push_back("v1.0.0 — Lançamento FNS Updater");
    changes.push_back(
        "\u2605 Novo design refeito do zero com tema Roxo (Midnight Violet) e fundo em gradiente.\n"
        "\u2605 Nova logo criada com I.A. exclusiva do FNS Updater por FNS Oficial.\n"
        "\u2605 Novo painel inicial (Hero Card) com status do console em tempo real (FW, CFW, Revisão e SD).\n"
        "\u2605 Atualização direta dos pacotes Kefir (rashevskyv/kefir) com changelog e instalação segura.\n"
        "\u2605 Atualização direta dos pacotes Oh! Qué Bacán (OQB-HATS-PACK) com seleção de versões.\n"
        "\u2605 Nova aba exclusiva 'Homebrews FNS' com download e instalação em 1 clique dos projetos de FNS Oficial no GitHub (FNS-TV, FNS-Doctor, FNS-Album, FNS-DVR e FNS-Deck).\n"
        "\u2605 Mantidas todas as funções de Firmware (Daybreak), Traduções, Mods e Ferramentas.");

    for (int i = verTitles.size() - 1; i >= 0; i--) {
        listItem = new brls::ListItem(verTitles[i]);
        std::string change = changes[i];
        listItem->getClickEvent()->subscribe([change](brls::View* view) {
            util::showDialogBoxInfo(change);
        });
        list->addView(listItem);
    }
    this->setContentView(list);
}

void ChangelogPage::ShowChangelogContent(const std::string version, const std::string content)
{
    listItem = new brls::ListItem(version);
    listItem->getClickEvent()->subscribe([version, content](brls::View* view) {
        brls::AppletFrame* appView = new brls::AppletFrame(true, true);
        brls::PopupFrame::open(version, appView, "", "");
    });
    list->addView(listItem);
}
