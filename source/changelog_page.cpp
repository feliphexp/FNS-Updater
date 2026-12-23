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

    verTitles.push_back("v3.5.0 — Integração Nativa com FNS-Pack");
    changes.push_back(
        "\u2605 Suporte oficial ao FNS-Pack (feliphexp/FNS-Pack) em destaque no topo da aba Pacotes CFW com seleção autenticada TLS + SHA-256 + PK31/fusee.\n"
        "\u2605 Detecção automática do FNS-Pack instalado no painel inicial (lendo /config/fns-pack/manifest.json e bootlogo_fns.bmp).\n"
        "\u2605 Perfis verificados fns-pack-1.0.0-ams-1.12.3-pkg3 e fns-pack-1.0.0-pkg3 com proteção total do executável FNS-Updater, emuMMC, saves e bootloader.\n"
        "\u2605 Compatibilidade completa com CardsNX, NXToggle, 90DNS Tester e tema Midnight Violet do FNS-Pack.");

    verTitles.push_back("v3.5.1 — AudioRouter-NX nos Homebrews FNS");
    changes.push_back(
        "\u2605 Adicionado o overlay AudioRouter-NX (feliphexp/AudioRouter-NX) na aba 'Homebrews FNS' com instalação atômica em 1 clique para /switch/.overlays/AudioRouter-NX.ovl.\n"
        "\u2605 Mixer independente (Jogo vs BGM/sys-tune), Ducking Auto, roteamento de saída em 1 clique, perfis de EQ e Modo Noite.");

    verTitles.push_back("v3.5.2 — InputTest-Pro nos Homebrews FNS");
    changes.push_back(
        "\u2605 Adicionado o InputTest-Pro (feliphexp/InputTest-Pro) na aba 'Homebrews FNS' com instalação atômica em 1 clique do app (/switch/InputTest-Pro/InputTest-Pro.nro) + companion overlay (/switch/.overlays/InputTest-Pro.ovl).\n"
        "\u2605 Calibrador completo de Deadzone, Drift, Snapback, Circularidade 360°, HD Rumble e Polling HID (P95/P99) com exportação atômica em /config/inputtest-pro/.");

    verTitles.push_back("v3.5.3 — VoltLab-NX nos Homebrews FNS");
    changes.push_back(
        "\u2605 Adicionado o VoltLab-NX (feliphexp/VoltLab-NX) na aba 'Homebrews FNS' com instalação atômica em 1 clique da suíte completa: App Borealis (/switch/VoltLab-NX/VoltLab-NX.nro), Overlay Tesla (/switch/.overlays/VoltLab-NX.ovl) e Sysmodule ChargeGuard-NX (/atmosphere/contents/010000000000BA77/).\n"
        "\u2605 Diagnóstico completo de bateria (BattHealth-Lab), analisador de carregador USB-C PD (VoltCheck-NX), limitador de carga com Pausa Térmica e Top-Up 100% (ChargeGuard-NX) e calibrador com gráfico de descarga (BattCalib-Helper).");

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
