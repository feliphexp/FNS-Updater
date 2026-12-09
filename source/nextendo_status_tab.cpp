#include "nextendo_status_tab.hpp"

#include <algorithm>
#include <chrono>
#include <json.hpp>
#include <set>
#include <vector>

#include "constants.hpp"
#include "download.hpp"
#include "extract.hpp"
#include "utils.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

namespace {
    struct NextendoGameStatus
    {
        std::string name;
        int players = 0;
        bool installed = false;
    };
}  // namespace

NextendoStatusTab::NextendoStatusTab() : brls::List()
{
    brls::Label* intro = new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        "menus/nextendo_status/description"_i18n,
        true);
    this->addView(intro);
}

void NextendoStatusTab::willAppear(bool resetState)
{
    brls::List::willAppear(resetState);
    if (this->loaded) return;
    this->loaded = true;
    this->fetchAndRenderStatus();
}

void NextendoStatusTab::fetchAndRenderStatus()
{
    // Carrega Title IDs instalados para marcar jogos que voce ja tem no Switch
    std::set<std::string> installedSet;
    for (const auto& tid : extract::getInstalledTitlesNs()) {
        installedSet.insert(util::upperCase(tid));
    }

    auto t0 = std::chrono::steady_clock::now();
    nlohmann::ordered_json data;
    long statusCode = download::getRequest(NEXTENDO_STATUS_API, data);
    auto t1 = std::chrono::steady_clock::now();
    int latencyMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());

    bool serverOnline = (statusCode >= 200 && statusCode < 400 && data.is_object() && data.contains("jeux") && data["jeux"].is_array());

    std::vector<NextendoGameStatus> activeGames;
    std::vector<NextendoGameStatus> idleGames;
    int totalPlayers = 0;

    if (serverOnline) {
        for (const auto& g : data["jeux"]) {
            try {
                if (!g.is_object() || !g.contains("nom") || !g["nom"].is_string()) continue;
                NextendoGameStatus item;
                item.name = g["nom"].get<std::string>();
                item.players = (g.contains("joueurs") && g["joueurs"].is_number()) ? g["joueurs"].get<int>() : 0;
                item.installed = false;

                if (g.contains("titres") && g["titres"].is_array()) {
                    for (const auto& t : g["titres"]) {
                        if (t.is_string() && installedSet.find(util::upperCase(t.get<std::string>())) != installedSet.end()) {
                            item.installed = true;
                            break;
                        }
                    }
                }

                totalPlayers += item.players;
                if (item.players > 0) {
                    activeGames.push_back(item);
                }
                else {
                    idleGames.push_back(item);
                }
            }
            catch (...) {
                continue;
            }
        }

        std::sort(activeGames.begin(), activeGames.end(), [](const NextendoGameStatus& a, const NextendoGameStatus& b) {
            return a.players > b.players;
        });
    }

    // Cabecalho de resumo ao vivo
    this->addView(new brls::Header("menus/nextendo_status/summary_header"_i18n));

    brls::ListItem* statusSummary = new brls::ListItem(
        serverOnline ? "\u2605 Servidores Nextendo: ONLINE" : "\uE150 Servidores Nextendo: OFFLINE / Sem resposta",
        serverOnline
            ? fmt::format("Latência: {} ms • {} servidor(es) suportado(s) • {} jogo(s) com players agora",
                  latencyMs, activeGames.size() + idleGames.size(), activeGames.size())
            : "Não foi possível consultar nextendo.network/api/online-counts. Verifique sua conexão.");
    statusSummary->setValue(serverOnline ? fmt::format("{} players online", totalPlayers) : "Offline");
    statusSummary->setHeight(LISTITEM_HEIGHT + 22);
    statusSummary->getClickEvent()->subscribe([this](brls::View* view) {
        // Recarrega via popup rapido ao vivo
        brls::List* freshList = new brls::List();
        auto rt0 = std::chrono::steady_clock::now();
        nlohmann::ordered_json fresh;
        long code = download::getRequest(NEXTENDO_STATUS_API, fresh);
        auto rt1 = std::chrono::steady_clock::now();
        int ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(rt1 - rt0).count());

        if (code >= 200 && code < 400 && fresh.is_object() && fresh.contains("jeux") && fresh["jeux"].is_array()) {
            int tot = 0;
            for (const auto& g : fresh["jeux"]) {
                if (!g.is_object() || !g.contains("nom") || !g["nom"].is_string()) continue;
                int p = (g.contains("joueurs") && g["joueurs"].is_number()) ? g["joueurs"].get<int>() : 0;
                tot += p;
                if (p > 0) {
                    brls::ListItem* gi = new brls::ListItem("\u2605 " + g["nom"].get<std::string>());
                    gi->setValue(fmt::format("{} online", p));
                    gi->setHeight(LISTITEM_HEIGHT);
                    freshList->addView(gi);
                }
            }
            if (tot == 0) {
                brls::Label* lbl = new brls::Label(brls::LabelStyle::REGULAR, "Servidores ONLINE, mas nenhum jogador ativo neste instante.", true);
                lbl->setHorizontalAlign(NVG_ALIGN_CENTER);
                freshList->addView(lbl);
            }
            brls::AppletFrame* pop = new brls::AppletFrame(true, true);
            pop->setContentView(freshList);
            brls::PopupFrame::open(fmt::format("Nextendo Ao Vivo — {} players ({} ms)", tot, ms), pop, "", "");
        }
        else {
            util::showDialogBoxInfo("Não foi possível atualizar o status do Nextendo agora.");
        }
    });
    this->addView(statusSummary);

    if (!serverOnline) return;

    // Secao 1: Jogos com Players Online Agora
    this->addView(new brls::Header(fmt::format("Jogos com Players Online Agora ({})", activeGames.size())));

    if (activeGames.empty()) {
        brls::Label* noneLbl = new brls::Label(brls::LabelStyle::SMALL, "Nenhum jogador online no momento.", true);
        noneLbl->setHorizontalAlign(NVG_ALIGN_CENTER);
        this->addView(noneLbl);
    }
    else {
        for (const auto& g : activeGames) {
            std::string title = g.installed ? ("\u2605 " + g.name + " [Instalado]") : ("\u2605 " + g.name);
            brls::ListItem* item = new brls::ListItem(title);
            item->setValue(fmt::format("{} online", g.players));
            item->setHeight(LISTITEM_HEIGHT);
            this->addView(item);
        }
    }

    // Secao 2: Demais Servidores Ativos (0 players)
    if (!idleGames.empty()) {
        this->addView(new brls::Header(fmt::format("Outros Servidores Suportados ({})", idleGames.size())));
        for (const auto& g : idleGames) {
            std::string title = g.installed ? (g.name + " [Instalado]") : g.name;
            brls::ListItem* item = new brls::ListItem(title);
            item->setValue("0 online");
            item->setHeight(LISTITEM_HEIGHT);
            this->addView(item);
        }
    }
}
