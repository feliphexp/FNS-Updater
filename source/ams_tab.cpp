#include "ams_tab.hpp"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>

#include "boot_profiles.hpp"
#include "confirm_page.hpp"
#include "constants.hpp"
#include "current_cfw.hpp"
#include "download.hpp"
#include "extract.hpp"
#include "fs.hpp"
#include "list_download_tab_confirmation.hpp"
#include "migration_tx.hpp"
#include "utils.hpp"
#include "worker_page.hpp"

namespace i18n = brls::i18n;
using namespace i18n::literals;

namespace {

std::string emummcFriendlyName(migration::EmummcType t)
{
    switch (t) {
        case migration::EmummcType::FileBased:    return "emuMMC por arquivos";
        case migration::EmummcType::PartitionRaw: return "emuMMC por partição";
        case migration::EmummcType::None:         return "Sem emuMMC ativa";
        default:                                  return "Desconhecida";
    }
}

}  // namespace

AmsTab::AmsTab(const nlohmann::json& nxlinks, const bool erista) : brls::List()
{
    (void)nxlinks;
    this->erista = erista;

    migration::PreflightInfo pre = migration::collectPreflightInfo(ROOT_PATH, FNS_RECOVERY_ROMFS_PATH);

    std::string batStr = pre.batteryKnown
        ? fmt::format("{}% ({})", pre.batteryPercent, pre.chargerConnected ? "carregando" : "bateria")
        : "Desconhecida";

    std::string gateStr = (!pre.hasRecoveryPayloadInRomfs && !pre.hasRecoveryPayloadOnSd)
        ? "Aplicação bloqueada (fns_recovery.bin pendente de build devkitARM + validação em console)"
        : (!pre.hardwareValidated
            ? "Aplicação bloqueada (validação em hardware real Erista/Mariko pendente)"
            : "Aplicação liberada via Hekate → Payloads → fns_recovery.bin");

    this->description = new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        fmt::format(
            "Migração Segura FNS-Pack ↔ CNX ↔ Kefir (emuMMC existente • TLS + SHA-256 + PK31/fusee + Recuperação Hekate)\n"
            "• HOS: {}  |  AMS: {}  |  Pacote: {}\n"
            "• Modelo: {}  |  {}  |  Energia: {}\n"
            "• Status do Gate: {}",
            pre.hosVersionStr,
            pre.amsVersionStr,
            pre.detectedPack,
            pre.productModelStr,
            emummcFriendlyName(pre.emummc.type),
            batStr,
            gateStr),
        true);
    this->addView(this->description);
}

void AmsTab::willAppear(bool resetState)
{
    brls::List::willAppear(resetState);
    if (this->loaded) return;
    this->loaded = true;

    // Secao 0: Estado explicito da transacao ativa (Preparado / Pronto p/ testar / Confirmado / Restaurado / Pendente)
    this->RenderActiveTransactionSection();

    // Secao 1: FNS Pack Oficial (feliphexp/FNS-Pack) — destaque no topo com selecao autenticada estrita
    this->addView(new brls::Header("\u2605 FNS Pack Oficial (feliphexp/FNS-Pack) — Seleção Autenticada"));
    this->addView(new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        "Pacote oficial da FNS Oficial (Atmosphère 1.12.3 + splash IA 'FNS Pack' + Hekate PT-BR + CardsNX + 90DNS Tester + anti-ban emuMMC). Exige release estável, asset exato FNS-Pack-<versão>.zip e SHA-256 validado.",
        true));
    this->CreateAuthenticatedPackItems(FNS_PACK_RELEASES_URL, migration::PackKind::FNSPack, "FNS-Pack", 5);

    // Secao 2: Kefir (rashevskyv/kefir) — selecao autenticada estrita
    this->addView(new brls::Header("Kefir (rashevskyv/kefir) — Seleção Autenticada"));
    this->addView(new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        "Consulta TLS estrita (CA em ROMFS) exigindo release estável, asset exato kefir<tag>.zip, digest SHA-256 e perfil verificado.",
        true));
    this->CreateAuthenticatedPackItems(KEFIR_RELEASES_URL, migration::PackKind::Kefir, "Kefir", 5);

    // Secao 2: CNX Pack (CostelaCNX/CNX) — selecao autenticada estrita
    this->addView(new brls::Header("CNX Pack (CostelaCNX/CNX) — Seleção Autenticada"));
    this->addView(new brls::Label(
        brls::LabelStyle::DESCRIPTION,
        "Consulta TLS estrita (CA em ROMFS) exigindo release estável, asset exato CNX.<tag>.zip, digest SHA-256 e perfil verificado.",
        true));
    this->CreateAuthenticatedPackItems(CNX_RELEASES_URL, migration::PackKind::CNX, "CNX", 5);

    // Secao 3: Aviso de escopo (caminhos legados OQB/HATS desabilitados para evitar bypass sem verificacao)
    this->addView(new brls::Header("Outros Pacotes (Fora do Escopo de Migração Segura)"));
    brls::ListItem* scopeInfo = new brls::ListItem(
        "Oh! Qué Bacán / HATS Pack — Indisponível no fluxo legado",
        "O fluxo seguro suporta somente FNS-Pack, CNX e Kefir estáveis com emuMMC, validação PK31/fusee e recuperação offline pelo Hekate.");
    scopeInfo->setValue("Bloqueado");
    scopeInfo->setHeight(LISTITEM_HEIGHT + 24);
    scopeInfo->getClickEvent()->subscribe([](brls::View* view) {
        util::showDialogBoxInfo(
            "Para proteger seu console contra erros 'Incorrect fusee version!' e 'Unknown pkg1 version', "
            "caminhos legados sem verificação TLS/SHA-256/PK31 foram desativados.\n\n"
            "Escopo atual verificado: FNS-Pack 1.0.0-AMS-1.12.3, CNX 23.5.0-3 e Kefir 943 (com emuMMC existente).");
    });
    this->addView(scopeInfo);
}

void AmsTab::RenderActiveTransactionSection()
{
    migration::ActiveTxSummary tx = migration::inspectActiveTransaction(ROOT_PATH, util::getCurrentNroPath());

    this->addView(new brls::Header("Estado da Migração"));

    if (!tx.hasTx) {
        brls::ListItem* idleItem = new brls::ListItem(
            "Nenhuma migração pendente",
            "Selecione um perfil verificado abaixo para preparar (download autenticado + auditoria + backup SHA-256).");
        idleItem->setValue("Pronto");
        idleItem->setHeight(LISTITEM_HEIGHT + 16);
        this->addView(idleItem);
        return;
    }

    std::string phaseLabel = migration::phaseToDisplayPtBr(tx.phase);
    brls::ListItem* statusItem = new brls::ListItem(
        fmt::format("Estado: {} — {}", phaseLabel, tx.targetDisplayName.empty() ? tx.txId : tx.targetDisplayName),
        fmt::format("ID: {} | Plano: {} | Backup: {} ({:.1f} MB)",
            tx.txId,
            tx.planValid ? "OK" : "INVÁLIDO",
            tx.backupValid ? "SHA-256 OK" : "Verificar",
            static_cast<double>(tx.txBackupBytes) / 1048576.0));
    statusItem->setValue(phaseLabel);
    statusItem->setHeight(LISTITEM_HEIGHT + 24);
    statusItem->getClickEvent()->subscribe([tx](brls::View* view) {
        util::showDialogBoxInfo(fmt::format(
            "Transação: {}\nEstado: {}\nPerfil: {}\nJournal: {} (seq={})\nPlano: {}\nBackup: {}\n\n{}",
            tx.txId,
            migration::phaseToDisplayPtBr(tx.phase),
            tx.profileId.empty() ? "N/A" : tx.profileId,
            tx.journalValid ? "Válido (A/B)" : "Inválido",
            tx.journal.seq,
            tx.planValid ? "Válido" : "Inválido",
            tx.backupValid ? "Válido (SHA-256)" : "Pendente/Inválido",
            tx.lastErrorMessage.empty() ? "Sem erros registrados." : ("Detalhe: " + tx.lastErrorMessage)));
    });
    this->addView(statusItem);

    // Acoes especificas para cada um dos 5 estados distintos!
    if (tx.phase == migration::MigrationPhase::PreparedForApply) {
        brls::ListItem* cancelBtn = new brls::ListItem(
            "Cancelar Preparação (Descartar Temporários)",
            "Nenhum arquivo ativo do microSD foi modificado. Remove staging, ZIP e backup desta preparação.");
        cancelBtn->setValue("Cancelar");
        cancelBtn->setHeight(LISTITEM_HEIGHT + 18);
        cancelBtn->getClickEvent()->subscribe([tx](brls::View* view) {
            brls::Dialog* dlg = new brls::Dialog(
                "Deseja cancelar a preparação '" + tx.txId + "' e descartar os arquivos temporários?\n\n"
                "Seu pacote ativo não foi alterado.");
            dlg->addButton("Não", [dlg](brls::View* v) { dlg->close(); });
            dlg->addButton("Sim, descartar", [dlg, tx](brls::View* v) {
                dlg->close([tx]() {
                    migration::MigrationResult r = migration::cancelPreparedTransaction(ROOT_PATH, tx.txId);
                    util::showDialogBoxInfo(r.summary + (r.detail.empty() ? "" : ("\n\n" + r.detail)));
                });
            });
            dlg->setCancelable(true);
            dlg->open();
        });
        this->addView(cancelBtn);
    }
    else if (tx.phase == migration::MigrationPhase::ReadyToTest) {
        // Confirmacao explicita apos conferir 'E' na versao do sistema e dados acessiveis
        brls::ListItem* confirmBtn = new brls::ListItem(
            "\u2605 Confirmar Troca (Após testar emuMMC)",
            "Confirma somente após iniciar no pacote esperado, conferir o 'E' na versão do sistema e verificar seus dados.");
        confirmBtn->setValue("Confirmar");
        confirmBtn->setHeight(LISTITEM_HEIGHT + 22);
        confirmBtn->getClickEvent()->subscribe([tx](brls::View* view) {
            brls::Dialog* dlg = new brls::Dialog(
                "Antes de confirmar a troca para " + tx.targetDisplayName + ", confirme os 3 itens:\n\n"
                "1. Você iniciou pela entrada '[FNS - Testar emuMMC]' no Hekate.\n"
                "2. Em Configurações → Console, a versão exibe o 'E' no final (emuMMC).\n"
                "3. Seus jogos, saves e álbum estão acessíveis normalmente.\n\n"
                "Deseja confirmar a troca agora?");
            dlg->addButton("Ainda não", [dlg](brls::View* v) { dlg->close(); });
            dlg->addButton("Sim, conferi o 'E' e dados", [dlg, tx](brls::View* v) {
                dlg->close([tx]() {
                    migration::PreflightInfo cur = migration::collectPreflightInfo(ROOT_PATH, FNS_RECOVERY_ROMFS_PATH);
                    migration::MigrationResult r = migration::confirmTransaction(ROOT_PATH, tx.txId, cur, true);
                    util::showDialogBoxInfo(fmt::format(
                        "[{}] {}\n\n{}\n\n{}",
                        r.ok ? "OK" : r.errorCode,
                        r.summary,
                        r.detail,
                        r.recommendedAction));
                });
            });
            dlg->setCancelable(true);
            dlg->open();
        });
        this->addView(confirmBtn);

        // Botao de reiniciar para teste SOMENTE disponivel em ReadyToTest (destino verificado!)
        brls::ListItem* rebootTestBtn = new brls::ListItem(
            "Reiniciar no Hekate para Testar emuMMC",
            "No Hekate, abra More Configs → [FNS - Testar emuMMC]. (Destino já auditado por SHA-256)");
        rebootTestBtn->setValue("Reiniciar");
        rebootTestBtn->setHeight(LISTITEM_HEIGHT + 18);
        rebootTestBtn->getClickEvent()->subscribe([this](brls::View* view) {
            brls::StagedAppletFrame* sf = new brls::StagedAppletFrame();
            sf->setTitle("Reiniciar para Teste");
            sf->addStage(new ConfirmPage(
                sf,
                "Pressione 'Continuar' para reiniciar no Hekate.\n\n"
                "• No menu do Hekate, acesse: More Configs → [FNS - Testar emuMMC]\n"
                "• Se houver qualquer problema, acesse: Payloads → fns_recovery.bin para restaurar.\n"
                "• Nota: em Erista V1 sem modchip, após desligamento completo pode ser necessário injetor RCM.",
                false, true, this->erista, false, true));
            brls::Application::pushView(sf);
        });
        this->addView(rebootTestBtn);
    }

    if (tx.phase == migration::MigrationPhase::ReadyToTest ||
        tx.phase == migration::MigrationPhase::RestorePending) {
        brls::ListItem* restoreBtn = new brls::ListItem(
            tx.phase == migration::MigrationPhase::RestorePending
                ? "\uE150 RESTAURAÇÃO PENDENTE — Restaurar Pacote Anterior"
                : "Restaurar Pacote Anterior (Voltar ao Backup Verificado)",
            "Restauração idempotente com revalidação SHA-256 de todos os arquivos e flags boot2.flag.");
        restoreBtn->setValue("Restaurar");
        restoreBtn->setHeight(LISTITEM_HEIGHT + 22);
        restoreBtn->getClickEvent()->subscribe([tx](brls::View* view) {
            auto resPtr = std::make_shared<migration::MigrationResult>();
            brls::StagedAppletFrame* sf = new brls::StagedAppletFrame();
            sf->setTitle("Restauração Idempotente");
            sf->addStage(new ConfirmPage(
                sf,
                "Deseja restaurar integralmente o pacote anterior da transação " + tx.txId + "?\n\n"
                "• Repõe originais, arquivos removidos e flags boot2.flag quarentenadas\n"
                "• Remove arquivos criados apenas pela migração\n"
                "• Preserva alterações conflitantes do usuário para inspeção\n"
                "• Revalida todos os hashes SHA-256 antes de marcar 'Pacote anterior restaurado'"));
            sf->addStage(new WorkerPage(
                sf,
                "Restaurando e verificando SHA-256…",
                [tx, resPtr]() {
                    *resPtr = extract::restoreCfwTransaction(tx.txId);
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
        this->addView(restoreBtn);
    }
}

void AmsTab::CreateAuthenticatedPackItems(const std::string& apiUrl, migration::PackKind kind, const std::string& packLabel, int maxItems)
{
    nlohmann::ordered_json releases;
    download::StrictHttpResult httpRes = download::strictGetJson(
        apiUrl,
        releases,
        {"accept: application/vnd.github.v3+json"},
        FNS_CA_BUNDLE_PATH);

    if (!httpRes.ok) {
        if (httpRes.httpCode == 404 && kind == migration::PackKind::FNSPack) {
            brls::ListItem* pendingItem = new brls::ListItem(
                "FNS-Pack — Nenhuma release publicada ainda no GitHub",
                "Publique uma release estável em github.com/feliphexp/FNS-Pack (ex: FNS-Pack-1.0.0-AMS-1.12.3.zip) para listar aqui.");
            pendingItem->setValue("Aguardando");
            pendingItem->setHeight(LISTITEM_HEIGHT + 24);
            pendingItem->getClickEvent()->subscribe([](brls::View* view) {
                util::showDialogBoxInfo(
                    "O repositório github.com/feliphexp/FNS-Pack ainda não possui uma release publicada.\n\n"
                    "Assim que você publicar uma tag/release pelo GitHub Actions do FNS-Pack "
                    "(FNS-Pack-1.0.0-AMS-1.12.3.zip ou FNS-Pack-1.0.0.zip), ela aparecerá automaticamente aqui "
                    "com validação TLS + SHA-256 + PK31/fusee.");
            });
            this->addView(pendingItem);
            return;
        }
        brls::ListItem* errItem = new brls::ListItem(
            fmt::format("\uE150 Falha TLS/API ao consultar {}", packLabel),
            fmt::format("[{}] {}", httpRes.errorCode, httpRes.errorMessage));
        errItem->setValue(httpRes.httpCode > 0 ? fmt::format("HTTP {}", httpRes.httpCode) : "Bloqueado");
        errItem->setHeight(LISTITEM_HEIGHT + 24);
        errItem->getClickEvent()->subscribe([httpRes, packLabel](brls::View* view) {
            util::showDialogBoxInfo(fmt::format(
                "Falha autenticada ao consultar {}:\n\n"
                "• Código: {}\n• HTTP: {} | cURL: {}\n• Detalhe: {}\n\n"
                "Por segurança, o FNS-Updater não faz tentativa insegura sem verificação TLS/CA.",
                packLabel, httpRes.errorCode, httpRes.httpCode, httpRes.curlCode, httpRes.errorMessage));
        });
        this->addView(errItem);
        return;
    }

    int count = 0;
    if (releases.is_array()) {
        for (const auto& rel : releases) {
            migration::PackOperationDescriptor desc = migration::matchGithubReleaseToDescriptor(kind, rel);
            if (desc.tag.empty() && desc.displayName.empty()) continue;

            std::string title = desc.supported
                ? fmt::format("\u2605 {} ({}) — Verificado", desc.displayName, desc.assetName)
                : fmt::format("{} [Bloqueado]", desc.displayName.empty() ? (packLabel + " " + desc.tag) : desc.displayName);

            std::string subtitle = desc.supported
                ? fmt::format("Perfil: {} | SHA-256: {}… | Rota: pkg3 + emummcforce=1",
                    desc.bootProfileId, desc.expectedSha256.substr(0, 12))
                : desc.blockReason;

            brls::ListItem* item = new brls::ListItem(title, subtitle);
            item->setValue(desc.supported
                ? fmt::format("{} MB", static_cast<int>(desc.expectedBytes / 1048576ULL))
                : "Bloqueado");
            item->setHeight(LISTITEM_HEIGHT + 22);

            item->getClickEvent()->subscribe([this, desc](brls::View* view) {
                if (!desc.supported) {
                    util::showDialogBoxInfo(
                        "Seleção bloqueada por segurança:\n\n" + desc.blockReason +
                        "\n\nApenas releases estáveis com asset exato, digest SHA-256 da API e perfil verificado são aceitas.");
                    return;
                }
                this->CreateStagedFrames(desc);
            });

            this->addView(item);
            count++;
            if (count >= maxItems) break;
        }
    }

    if (count == 0) {
        brls::Label* notFound = new brls::Label(brls::LabelStyle::SMALL, "Nenhuma release encontrada na API autenticada.", true);
        notFound->setHorizontalAlign(NVG_ALIGN_CENTER);
        this->addView(notFound);
    }
}

void AmsTab::CreateStagedFrames(const migration::PackOperationDescriptor& descriptor)
{
    const migration::BootProfile* profile = migration::findVerifiedProfileById(descriptor.bootProfileId);
    if (!profile) {
        util::showDialogBoxInfo("Perfil de boot não encontrado: " + descriptor.bootProfileId);
        return;
    }

    migration::PreflightInfo preInfo = migration::collectPreflightInfo(ROOT_PATH, FNS_RECOVERY_ROMFS_PATH);
    migration::PreflightCheckResult preCheck = migration::evaluatePreflight(preInfo, *profile, false);

    if (!preCheck.canPrepare) {
        util::showDialogBoxInfo(fmt::format(
            "Migração bloqueada na pré-verificação [{}]:\n\n{}\n\nAção recomendada:\n{}",
            preCheck.errorCode,
            preCheck.reason,
            preCheck.recommendedAction));
        return;
    }

    // Passa o MESMO PackOperationDescriptor imutavel do clique ate o download, staging, PK31 e plano!
    auto txResultPtr = std::make_shared<migration::MigrationResult>();

    brls::StagedAppletFrame* stagedFrame = new brls::StagedAppletFrame();
    stagedFrame->setTitle("Preparar Migração: " + descriptor.displayName);

    std::string warnBlock;
    for (const auto& w : preCheck.warnings) {
        warnBlock += "• Aviso: " + w + "\n";
    }
    if (!preCheck.canApply) {
        warnBlock += "• Gate de Aplicação: " + preCheck.reason + "\n";
    }

    std::string prepConfirmMsg = fmt::format(
        "Preparar migração verificada para {}?\n\n"
        "• Repositório: {} | Tag: {}\n"
        "• Asset exato: {} ({} MB)\n"
        "• SHA-256 esperado: {}…\n"
        "• Perfil: {} (pkg3 + emummcforce=1)\n"
        "• Cartão ativo: NÃO será modificado nesta etapa (pode cancelar com [B]).\n\n{}",
        descriptor.displayName,
        descriptor.repo,
        descriptor.tag,
        descriptor.assetName,
        static_cast<int>(descriptor.expectedBytes / 1048576ULL),
        descriptor.expectedSha256.substr(0, 16),
        descriptor.bootProfileId,
        warnBlock);

    stagedFrame->addStage(new ConfirmPage(stagedFrame, prepConfirmMsg));

    stagedFrame->addStage(new WorkerPage(
        stagedFrame,
        "Preparando migração (TLS + SHA-256 + PK31 + Backup)…",
        [descriptor, txResultPtr]() {
            *txResultPtr = extract::prepareCfwMigration(descriptor);
        },
        false,
        txResultPtr));

    // Estagio final: exibe estado explicito "Preparado para aplicar" (SEM botao de reiniciar para teste!)
    stagedFrame->addStage(new ConfirmPage(
        stagedFrame,
        "",
        true,
        false,
        this->erista,
        false,
        false,
        [txResultPtr, descriptor]() {
            return fmt::format(
                "Estado: {}\n"
                "Transação: {}\n"
                "Pacote: {} ({})\n\n"
                "{}\n\n"
                "Próximo passo:\n{}\n\n"
                "Log detalhado: {}",
                migration::phaseToDisplayPtBr(txResultPtr->resultingPhase),
                txResultPtr->txId,
                descriptor.displayName,
                descriptor.bootProfileId,
                txResultPtr->detail,
                txResultPtr->recommendedAction,
                txResultPtr->logPath);
        }));

    brls::Application::pushView(stagedFrame);
}
