#include "tools_tab.hpp"

#include <filesystem>
#include <fstream>

#include "boot_profiles.hpp"
#include "changelog_page.hpp"
#include "icons_page.hpp"
#include "confirm_page.hpp"
#include "extract.hpp"
#include "fs.hpp"
#include "migration_tx.hpp"
#include "net_page.hpp"
#include "utils.hpp"
#include "worker_page.hpp"
#include "download.hpp"
#include "progress_event.hpp"
#include "safe_zip.hpp"
#include "version.hpp"

#include <chrono>
#include <memory>

namespace i18n = brls::i18n;
using namespace i18n::literals;
using json = nlohmann::json;

namespace {
    constexpr const char AppVersion[] = FNS_APP_VERSION;
}

ToolsTab::ToolsTab(const std::string& tag, bool erista) : brls::List()
{
    // Ferramenta de diagnostico / teste de corrupcao do cartao microSD
    brls::ListItem* sdTest = new brls::ListItem(
        "menus/tools/sd_test"_i18n,
        "menus/tools/sd_test_desc"_i18n);
    sdTest->setValue("32 MB");
    sdTest->setHeight(LISTITEM_HEIGHT + 20);
    sdTest->getClickEvent()->subscribe([](brls::View* view) {
        auto resultPtr = std::make_shared<std::string>();
        brls::StagedAppletFrame* stagedFrame = new brls::StagedAppletFrame();
        stagedFrame->setTitle("menus/tools/sd_test"_i18n);

        stagedFrame->addStage(new ConfirmPage(
            stagedFrame,
            "menus/tools/sd_test_confirm"_i18n));

        stagedFrame->addStage(new WorkerPage(
            stagedFrame,
            "Testando leitura, escrita e integridade do microSD…",
            [resultPtr]() {
                *resultPtr = util::runSdCardHealthTest();
            }));

        class SdReportPage : public brls::List
        {
        private:
            std::shared_ptr<std::string> report;
            brls::Label* label = nullptr;
            bool populated = false;

        public:
            SdReportPage(std::shared_ptr<std::string> rep) : brls::List(), report(rep)
            {
                this->label = new brls::Label(brls::LabelStyle::REGULAR, "", true);
                this->addView(this->label);

                brls::ListItem* backItem = new brls::ListItem("menus/common/back"_i18n);
                backItem->setHeight(LISTITEM_HEIGHT);
                backItem->getClickEvent()->subscribe([](brls::View* view) {
                    brls::Application::popView();
                });
                this->addView(backItem);
            }

            void willAppear(bool resetState = false) override
            {
                brls::List::willAppear(resetState);
                if (!populated && report) {
                    this->label->setText(*report);
                    populated = true;
                }
            }
        };

        stagedFrame->addStage(new SdReportPage(resultPtr));

        brls::Application::pushView(stagedFrame);
    });
    this->addView(sdTest);

    // Gerenciador de Sysmodules (ligar / desligar boot2.flag)
    brls::ListItem* sysmodBtn = new brls::ListItem(
        "\u2605 Gerenciador de Sysmodules (Ligar / Desligar)",
        "Ative ou desative módulos de sistema em /atmosphere/contents/ (boot2.flag)");
    sysmodBtn->setValue("Abrir");
    sysmodBtn->setHeight(LISTITEM_HEIGHT + 20);
    sysmodBtn->getClickEvent()->subscribe([](brls::View* view) {
        brls::List* list = new brls::List();
        std::error_code ec;
        const std::string contentsDir = util::getContentsPath();
        int count = 0;

        auto friendlySysmodName = [](const std::string& tid, const std::string& folderPath) -> std::string {
            std::string tbPath = folderPath + "/toolbox.json";
            std::error_code tec;
            if (std::filesystem::exists(tbPath, tec)) {
                nlohmann::json tb = fs::parseJsonFile(tbPath);
                if (tb.is_object() && tb.contains("name") && tb["name"].is_string()) {
                    return tb["name"].get<std::string>() + " (" + tid + ")";
                }
            }
            std::string u = util::upperCase(tid);
            if (u == "010000000000BD00") return "MissionControl (" + u + ")";
            if (u == "420000000007E51A") return "nx-ovlloader / Tesla (" + u + ")";
            if (u == "00FF0000636C6BFF") return "sys-clk (" + u + ")";
            if (u == "420000000000000E") return "sys-ftpd-light (" + u + ")";
            if (u == "0100000000000352") return "emuiibo (" + u + ")";
            if (u == "00FF0000A53BB665") return "sys-con (" + u + ")";
            if (u == "4200000000000010") return "ldn_mitm (" + u + ")";
            if (u == "0100000000000F12") return "SaltyNX (" + u + ")";
            if (u == "420000000000000B") return "sys-patch (" + u + ")";
            return "Sysmodule " + u;
        };

        if (std::filesystem::exists(contentsDir, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(contentsDir, ec)) {
                if (!entry.is_directory(ec)) continue;
                std::string folderPath = entry.path().string();
                std::string tid = entry.path().filename().string();

                bool isSysmodule = std::filesystem::exists(folderPath + "/exefs.nsp", ec) ||
                                   std::filesystem::exists(folderPath + "/toolbox.json", ec);
                if (!isSysmodule) continue;

                std::string flagDir  = folderPath + "/flags";
                std::string flagFile = flagDir + "/boot2.flag";
                bool enabled = std::filesystem::exists(flagFile, ec);

                brls::ListItem* item = new brls::ListItem(friendlySysmodName(tid, folderPath));
                item->setValue(enabled ? "\u2605 Ativo" : "Desativado");
                item->setHeight(LISTITEM_HEIGHT);
                item->getClickEvent()->subscribe([item, flagDir, flagFile](brls::View* v) {
                    std::error_code fec;
                    if (std::filesystem::exists(flagFile, fec)) {
                        std::filesystem::remove(flagFile, fec);
                        item->setValue("Desativado");
                    }
                    else {
                        fs::createTree(flagDir + "/");
                        std::ofstream f(flagFile);
                        f.close();
                        item->setValue("\u2605 Ativo");
                    }
                });
                list->addView(item);
                count++;
            }
        }

        if (count == 0) {
            brls::Label* empty = new brls::Label(brls::LabelStyle::REGULAR, "Nenhum sysmodule encontrado em /atmosphere/contents/.", true);
            empty->setHorizontalAlign(NVG_ALIGN_CENTER);
            list->addView(empty);
        }

        brls::AppletFrame* popup = new brls::AppletFrame(true, true);
        popup->setContentView(list);
        brls::PopupFrame::open(fmt::format("Sysmodules ({}) — Reinicie após alterar", count), popup, "", "");
    });
    this->addView(sysmodBtn);

    // Estado da Migracao Segura e Backups Verificados (/config/fns-updater/tx/) + Backup Legado (/_fns_backup_cfw/)
    migration::ActiveTxSummary txSum = migration::inspectActiveTransaction(ROOT_PATH, util::getCurrentNroPath());

    brls::ListItem* txStatusBtn = new brls::ListItem(
        "\u2605 Estado da Migração & Recuperação (SHA-256)",
        txSum.hasTx
            ? fmt::format("ID: {} | Estado: {} | Backup: {:.1f} MB",
                txSum.txId,
                migration::phaseToDisplayPtBr(txSum.phase),
                static_cast<double>(txSum.txBackupBytes) / 1048576.0)
            : "Nenhuma transação em /config/fns-updater/tx/. Recuperação offline disponível via Hekate → Payloads → fns_recovery.bin.");
    txStatusBtn->setValue(txSum.hasTx ? migration::phaseToDisplayPtBr(txSum.phase) : "Sem pendência");
    txStatusBtn->setHeight(LISTITEM_HEIGHT + 24);
    txStatusBtn->getClickEvent()->subscribe([txSum](brls::View* view) {
        if (!txSum.hasTx) {
            util::showDialogBoxInfo(
                "Nenhuma transação registrada em /config/fns-updater/tx/.\n\n"
                "Fluxo seguro:\n"
                "1. Preparar no FNS-Updater (download TLS + SHA-256 + PK31 + backup)\n"
                "2. Abrir Hekate → Payloads → fns_recovery.bin para aplicar ou restaurar\n"
                "3. Iniciar emuMMC em More Configs → [FNS - Testar emuMMC]\n"
                "4. Conferir o 'E' na versão do sistema e confirmar no FNS-Updater.");
            return;
        }
        util::showDialogBoxInfo(fmt::format(
            "Transação: {}\nEstado: {}\nPacote: {}\nPerfil: {}\nJournal A/B: {} (seq={})\nPlano: {}\nBackup: {} ({:.1f} MB)\n\n"
            "• Para restaurar com Atmosphère indisponível: Hekate → Payloads → fns_recovery.bin\n{}",
            txSum.txId,
            migration::phaseToDisplayPtBr(txSum.phase),
            txSum.targetDisplayName.empty() ? "N/A" : txSum.targetDisplayName,
            txSum.profileId.empty() ? "N/A" : txSum.profileId,
            txSum.journalValid ? "Válido" : "Inválido",
            txSum.journal.seq,
            txSum.planValid ? "Válido" : "Inválido",
            txSum.backupValid ? "SHA-256 OK" : "Pendente/Inválido",
            static_cast<double>(txSum.txBackupBytes) / 1048576.0,
            txSum.lastErrorMessage.empty() ? "" : ("\nÚltimo detalhe: " + txSum.lastErrorMessage)));
    });
    this->addView(txStatusBtn);

    // Restaurar transacao ativa (mesmo motor idempotente com verificacao SHA-256!)
    if (txSum.hasTx &&
        (txSum.phase == migration::MigrationPhase::ReadyToTest ||
         txSum.phase == migration::MigrationPhase::RestorePending)) {
        brls::ListItem* restoreTxBtn = new brls::ListItem(
            "\u2605 Restaurar Pacote Anterior (Transação Verificada)",
            "Restaura originais, módulos quarentenados (com boot2.flag) e revalida todos os SHA-256.");
        restoreTxBtn->setValue("Restaurar");
        restoreTxBtn->setHeight(LISTITEM_HEIGHT + 20);
        restoreTxBtn->getClickEvent()->subscribe([txSum](brls::View* view) {
            auto resPtr = std::make_shared<migration::MigrationResult>();
            brls::StagedAppletFrame* sf = new brls::StagedAppletFrame();
            sf->setTitle("Restauração Verificada");
            sf->addStage(new ConfirmPage(
                sf,
                "Restaurar o pacote anterior da transação " + txSum.txId + "?\n\n"
                "• Revalida todos os hashes SHA-256 antes de marcar 'Pacote anterior restaurado'\n"
                "• Preserva jogos, saves, emuMMC e alterações conflitantes do usuário."));
            sf->addStage(new WorkerPage(
                sf,
                "Restaurando e verificando SHA-256…",
                [txSum, resPtr]() {
                    *resPtr = extract::restoreCfwTransaction(txSum.txId);
                },
                true,
                resPtr));
            sf->addStage(new ConfirmPage(
                sf,
                "",
                true,
                false,
                true,
                false,
                false,
                [resPtr]() {
                    return fmt::format("{}\n\n{}\n\n{}", resPtr->summary, resPtr->detail, resPtr->recommendedAction);
                }));
            brls::Application::pushView(sf);
        });
        this->addView(restoreTxBtn);
    }

    // Apagar backup da transacao SOMENTE quando encerrada em estado verificado (Confirmed ou Restored) + confirmacao explicita
    if (txSum.hasTx && txSum.txBackupBytes > 0) {
        bool canDeleteTxBak = (txSum.phase == migration::MigrationPhase::Confirmed ||
                               txSum.phase == migration::MigrationPhase::Restored);
        double txMb = static_cast<double>(txSum.txBackupBytes) / 1048576.0;
        brls::ListItem* deleteTxBakBtn = new brls::ListItem(
            "Apagar Backup da Transação (Liberar Espaço)",
            canDeleteTxBak
                ? fmt::format("Transação encerrada ({}). Remove backup/staging de {} ({:.1f} MB).",
                    migration::phaseToDisplayPtBr(txSum.phase), txSum.txId, txMb)
                : fmt::format("Bloqueado no estado '{}': só permitido após 'Troca confirmada' ou 'Pacote anterior restaurado'.",
                    migration::phaseToDisplayPtBr(txSum.phase)));
        deleteTxBakBtn->setValue(canDeleteTxBak ? fmt::format("{:.1f} MB", txMb) : "Bloqueado");
        deleteTxBakBtn->setHeight(LISTITEM_HEIGHT + 22);
        deleteTxBakBtn->getClickEvent()->subscribe([txSum, canDeleteTxBak, txMb](brls::View* view) {
            if (!canDeleteTxBak) {
                util::showDialogBoxInfo(
                    "Exclusão de backup bloqueada por segurança.\n\n"
                    "Só é permitido apagar o backup após encerrar a transação em um estado verificado "
                    "('Troca confirmada' ou 'Pacote anterior restaurado').");
                return;
            }
            auto resPtr = std::make_shared<migration::MigrationResult>();
            brls::StagedAppletFrame* sf = new brls::StagedAppletFrame();
            sf->setTitle("Apagar Backup da Transação");
            sf->addStage(new ConfirmPage(
                sf,
                fmt::format(
                    "Confirma explicitamente apagar o backup da transação {} ({:.1f} MB)?\n\n"
                    "• Estado atual verificado: {}\n"
                    "• Não apaga jogos, saves, emuMMC nem o backup legado /_fns_backup_cfw/.",
                    txSum.txId, txMb, migration::phaseToDisplayPtBr(txSum.phase))));
            sf->addStage(new WorkerPage(
                sf,
                "Apagando backup da transação…",
                [txSum, resPtr]() {
                    *resPtr = extract::deleteCfwTransactionBackup(txSum.txId, true);
                },
                false,
                resPtr));
            sf->addStage(new ConfirmPage(
                sf,
                "",
                true,
                false,
                true,
                false,
                false,
                [resPtr]() { return resPtr->summary + "\n\n" + resPtr->detail; }));
            brls::Application::pushView(sf);
        });
        this->addView(deleteTxBakBtn);
    }

    // Backup Legado (/_fns_backup_cfw/) — preservado separadamente com identificacao clara de limitacoes!
    if (txSum.hasLegacyBackup) {
        double legMb = static_cast<double>(txSum.legacyBackupBytes) / 1048576.0;
        brls::ListItem* legacyBakBtn = new brls::ListItem(
            "Backup Legado (/_fns_backup_cfw/) — Preservado",
            fmt::format("Cópia legada ({:.1f} MB) sem manifesto SHA-256 nem journal. Nunca é apagada automaticamente.", legMb));
        legacyBakBtn->setValue("Legado");
        legacyBakBtn->setHeight(LISTITEM_HEIGHT + 22);
        legacyBakBtn->getClickEvent()->subscribe([legMb](brls::View* view) {
            util::showDialogBoxInfo(fmt::format(
                "Backup Legado encontrado em /_fns_backup_cfw/ ({:.1f} MB).\n\n"
                "Limitações conhecidas desta cópia legada:\n"
                "• Foi criada antes da migração transacional (sem plano nem verificação SHA-256).\n"
                "• Pode não conter flags boot2.flag originais.\n"
                "• O FNS-Updater preserva essa pasta intacta e não a apaga automaticamente em novas operações.",
                legMb));
        });
        this->addView(legacyBakBtn);
    }

    // Log de auditoria da ultima atualizacao de pacote CFW
    brls::ListItem* lastLogBtn = new brls::ListItem(
        "Ver Log Estruturado de Migração CFW",
        "Mostra ID da transação, tag, asset, hashes esperados/observados, HOS e diagnóstico (/config/fns-updater/last_update.log)");
    lastLogBtn->setValue("Abrir");
    lastLogBtn->setHeight(LISTITEM_HEIGHT + 20);
    lastLogBtn->getClickEvent()->subscribe([](brls::View* view) {
        const std::string logPath = fmt::format(CONFIG_PATH, BASE_FOLDER_NAME) + "last_update.log";
        std::ifstream f(logPath);
        if (!f.is_open()) {
            util::showDialogBoxInfo("Nenhum log de atualização encontrado ainda.");
            return;
        }
        std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (content.size() > 3500) {
            content = "...(inicio omitido)...\n" + content.substr(content.size() - 3500);
        }
        brls::List* list = new brls::List();
        brls::Label* lbl = new brls::Label(brls::LabelStyle::SMALL, content, true);
        list->addView(lbl);
        brls::AppletFrame* popup = new brls::AppletFrame(true, true);
        popup->setContentView(list);
        brls::PopupFrame::open("Auditoria da Última Atualização", popup, "", "");
    });
    this->addView(lastLogBtn);

    brls::ListItem* netSettings = new brls::ListItem("menus/tools/internet_settings"_i18n);
    netSettings->getClickEvent()->subscribe([](brls::View* view) {
        brls::PopupFrame::open("menus/tools/internet_settings"_i18n, new NetPage(), "", "");
    });
    netSettings->setHeight(LISTITEM_HEIGHT);

    brls::ListItem* browser = new brls::ListItem("menus/tools/browser"_i18n);
    browser->getClickEvent()->subscribe([](brls::View* view) {
        std::string url;
        if (brls::Swkbd::openForText([&url](std::string text) { url = text; }, "cheatslips.com e-mail", "", 64, "https://duckduckgo.com", 0, "Submit", "https://website.tld")) {
            std::string error = "";
            int at = appletGetAppletType();
            if (at == AppletType_Application) {    // Running as a title
                WebCommonConfig conf;
                WebCommonReply out;
                Result rc = webPageCreate(&conf, url.c_str());
                if (R_FAILED(rc))
                    error += "\uE016 Error starting Browser\n\uE016 Lookup error code for more info " + rc;
                webConfigSetJsExtension(&conf, true);
                webConfigSetPageCache(&conf, true);
                webConfigSetBootLoadingIcon(&conf, true);
                webConfigSetWhitelist(&conf, ".*");
                rc = webConfigShow(&conf, &out);
                if (R_FAILED(rc))
                    error += "\uE016 Error starting Browser\n\uE016 Lookup error code for more info " + rc;
            }
            else {  // Running under applet
                error += "\uE016 Running in applet mode/through a forwarder.\n\uE016 Please launch hbmenu by holding [R] on a game";
            }
            if (!error.empty()) {
                util::showDialogBoxInfo(error);
            }
        }
    });
    browser->setHeight(LISTITEM_HEIGHT);

    brls::ListItem* cleanUp = new brls::ListItem("menus/tools/clean_up"_i18n);
    cleanUp->getClickEvent()->subscribe([](brls::View* view) {
        util::cleanFiles();
        util::showDialogBoxInfo("menus/common/all_done"_i18n);
    });
    cleanUp->setHeight(LISTITEM_HEIGHT);

    brls::ListItem* motd = new brls::ListItem("menus/tools/motd_label"_i18n);

    bool bAlwaysShow;
	std::string sMOTD = util::getMOTD(bAlwaysShow);
    motd->getClickEvent()->subscribe([sMOTD](brls::View* view) {
      util::showDialogBoxInfo(sMOTD);
    });
    motd->setHeight(LISTITEM_HEIGHT);

    brls::ListItem* changelog = new brls::ListItem(fmt::format("{} no homebrew", "menus/changelog/changelog"_i18n));
    changelog->getClickEvent()->subscribe([](brls::View* view) {
        brls::PopupFrame::open(fmt::format("{} no homebrew", "menus/changelog/changelog"_i18n), new ChangelogPage(), "", "");
    });
    changelog->setHeight(LISTITEM_HEIGHT);

    this->addView(netSettings);
    this->addView(browser);
    this->addView(cleanUp);
    if (sMOTD != "")
	    this->addView(motd);
    this->addView(changelog);

    if (DEBUG)
    {
        brls::ListItem* icons = new brls::ListItem("\uE150 Icones");
        icons->getClickEvent()->subscribe([](brls::View* view) {
            brls::PopupFrame::open("Icones", new IconsPage(), "", "");
        });
        icons->setHeight(LISTITEM_HEIGHT);
        this->addView(icons);

        brls::ListItem* test = new brls::ListItem("\uE150 Versão?");
        test->getClickEvent()->subscribe([](brls::View* view) {

			std::string src = FNS_APP_VERSION;
            std::string trg = "";

			for (char c : src) {
				if (std::isdigit(c)) trg += c;
			}
			
            util::showDialogBoxInfo(fmt::format("Versão por extenso: {}\nVersão calculada: {}", src, trg));
        });
        test->setHeight(LISTITEM_HEIGHT);
        this->addView(test);

        brls::ListItem* json = new brls::ListItem("\uE150 JSON");
        json->getClickEvent()->subscribe([](brls::View* view) {

			nlohmann::ordered_json json;
			download::getRequest("https://raw.githubusercontent.com/gamemoddesignbr/gmpack/main/latest/pegascape/json_file2.json", json, {"accept: application/vnd.github.v3+json"});

/*
			std::vector<std::string> filesList{};
			std::vector<std::string> foldersList{};
			json.at("files").get_to(filesList);
			json.at("dirs").get_to(foldersList);
			std::string tmp = "";
			for (const auto& item : filesList)
			{
				tmp = fmt::format("{}{}\n", tmp, item);
			}
            util::showDialogBoxInfo(fmt::format("Arquivos:\n{}", tmp));
*/

			brls::StagedAppletFrame* stagedFrame = new brls::StagedAppletFrame();
			stagedFrame->setTitle("TESTE TITLE");
			stagedFrame->addStage(new ConfirmPage(stagedFrame, "CONFIRMAR"));
			stagedFrame->addStage(new WorkerPage(stagedFrame, "menus/common/downloading"_i18n, [json]() { util::downloadArchive(json, contentType::ams_cfw); }));
			stagedFrame->addStage(new ConfirmPage(stagedFrame, "FINAL"));
			brls::Application::pushView(stagedFrame);




        });
        json->setHeight(LISTITEM_HEIGHT);
        this->addView(json);
    }
}
