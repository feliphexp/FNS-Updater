#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "boot_profiles.hpp"
#include "migration_types.hpp"

namespace migration {

struct ActiveTxSummary {
    bool hasTx = false;
    std::string txId;
    std::string txDir;
    MigrationPhase phase = MigrationPhase::None;
    bool planValid = false;
    bool backupValid = false;
    bool journalValid = false;
    bool hasLegacyBackup = false;
    uint64_t txBackupBytes = 0;
    uint64_t legacyBackupBytes = 0;
    std::string targetDisplayName;
    std::string profileId;
    std::string lastErrorCode;
    std::string lastErrorMessage;
    MigrationPlan plan;
    JournalState journal;
};

// Gera um ID unico de transacao (ex: tx_<epoch>_<tag>)
std::string generateTxId(PackKind kind, const std::string& tag);

// Caminhos padrao dentro de rootPath
std::string getTxRootDir(const std::string& rootPath);
std::string getTxDir(const std::string& rootPath, const std::string& txId);
std::string getActiveTxFilePath(const std::string& rootPath);
std::string getStructuredLogPath(const std::string& rootPath);

// Le o estado atual da transacao pendente/mais recente (validando journal A/B + plan.tsv + backup)
ActiveTxSummary inspectActiveTransaction(const std::string& rootPath, const std::string& selfNroPath = "");

// Le o journal mais recente valido entre journal_a.json e journal_b.json (checando seq e SHA-256)
bool loadLatestValidJournal(const std::string& txDir, JournalState& out, std::string& errOut);

// Grava o proximo estado do journal alternando entre journal_a.json (seq par) e journal_b.json (seq impar)
// com checksum SHA-256, fsync e rename atomico.
bool writeNextJournalGeneration(
    const std::string& txDir,
    JournalState& state,
    std::string& errOut,
    const FaultInjector& faults = FaultInjector{});

// Carrega e valida plan.tsv + plan.json verificando o SHA-256 esperado pelo journal
bool loadVerifiedPlan(
    const std::string& txDir,
    const std::string& expectedPlanSha256,
    MigrationPlan& planOut,
    std::string& errOut);

// FASE DE PREPARACAO (nao altera nenhum arquivo ativo do SD!):
// 1. Verifica preflight, unicidade de transacao pendente e espaco livre
// 2. Se localVerifiedZipPath estiver vazio, baixa via HTTPS estrito (TLS + CA + digest SHA-256) para tx/download.part -> tx/package.zip
//    Se localVerifiedZipPath for informado (ex: testes offline), valida tamanho + SHA-256 e copia para tx/package.zip
// 3. Inspeciona ZIP estritamente (caminhos, symlinks, colisoes case-insensitive, duplicatas, limites, caminhos protegidos)
// 4. Extrai para tx/staging/ com CRC32
// 5. Valida PK31/FSS0, par fusee.bin/package3 e bloqueia mistura 8GB/padrao
// 6. Constroi plano completo (incluindo quarentena preservando boot2.flag) + tira backup verificado em tx/backup/
// 7. Grava plan.tsv, plan.json e journal_a.json (PreparedForApply) + instala copia do recuperador se disponivel
MigrationResult prepareMigration(
    const std::string& rootPath,
    const PackOperationDescriptor& descriptor,
    const PreflightInfo& preflight,
    const std::string& selfNroPath,
    const ProgressCallbacks& cb,
    uint64_t freeSpaceBytes = 0,
    const std::string& caBundlePath = "romfs:/certs/cacert.pem",
    const std::string& localVerifiedZipPath = "",
    bool allowLocalhostForTests = false,
    const FaultInjector& faults = FaultInjector{});

// Cancela e limpa uma transacao que ainda NAO tocou no cartao ativo (somente Preparing ou PreparedForApply)
MigrationResult cancelPreparedTransaction(const std::string& rootPath, const std::string& txId);

// FASE DE APLICACAO RETOMAVEL (bloqueada em producao enquanto gate de hardware/recuperador estiver ativo!):
// Valida plano, allowlist e backup antes de tocar no SD; grava intencao no journal A/B + fsync antes de cada arquivo;
// verifica SHA-256 reaberto no destino; grava INI de teste por ultimo; audita boot final; restaura em caso de falha.
MigrationResult applyTransaction(
    const std::string& rootPath,
    const std::string& txId,
    const PreflightInfo& preflight,
    const std::string& selfNroPath,
    const ProgressCallbacks& cb,
    const FaultInjector& faults = FaultInjector{});

// RESTAURACAO IDEMPOTENTE:
// Valida plano e allowlist tambem na restauracao; restaura originais/deletados/quarentenados (com boot2.flag);
// remove arquivos criados apenas pela operacao; detecta e preserva alteracoes conflitantes do usuario em tx/conflicts/;
// revalida TODOS os hashes antes de marcar Restored. Pode ser interrompida e executada multiplas vezes com seguranca.
MigrationResult restoreTransaction(
    const std::string& rootPath,
    const std::string& txId,
    const std::string& selfNroPath,
    const ProgressCallbacks& cb,
    const FaultInjector& faults = FaultInjector{});

// CONFIRMACAO POS-TESTE:
// Confirma somente apos iniciar no pacote esperado e na mesma emuMMC, com confirmacao explicita do usuario
// apos conferir o 'E' na versao do sistema e a acessibilidade dos dados.
MigrationResult confirmTransaction(
    const std::string& rootPath,
    const std::string& txId,
    const PreflightInfo& currentPreflight,
    bool userConfirmedEmuMmcAndData);

// EXCLUSAO SEGURA DE BACKUP DA TRANSACAO:
// Permitida SOMENTE quando a transacao esta em estado terminal verificado (Confirmed ou Restored)
// e com confirmacao explicita do usuario. Nunca apaga o backup legado /_fns_backup_cfw/.
MigrationResult deleteTransactionBackup(
    const std::string& rootPath,
    const std::string& txId,
    bool explicitUserConfirmation,
    const ProgressCallbacks& cb);

// Grava relatorio estruturado em /config/fns-updater/last_update.log (sem credenciais nem dados pessoais)
void writeStructuredDiagnosticLog(
    const std::string& rootPath,
    const MigrationPlan* plan,
    const PreflightInfo* preflight,
    const MigrationResult& result,
    const std::vector<std::string>& extraLines = {});

}  // namespace migration
