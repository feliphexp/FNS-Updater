#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace safezip {

struct ZipEntryMeta {
    std::string name;
    uint16_t compressionMethod = 0;
    uint32_t crc32 = 0;
    uint64_t compSize = 0;
    uint64_t uncompSize = 0;
    uint64_t localHeaderOffset = 0;
    bool isDirectory = false;
};

struct ZipSummary {
    bool valid = false;
    std::string error;
    uint64_t totalUncompressedBytes = 0;
    std::vector<ZipEntryMeta> entries;
    bool hasPackage3 = false;
    bool hasBootloaderOrPayload = false;
};

struct ExtractCallbacks {
    // Chamado periodicamente: (atual, total, mensagem_fase)
    std::function<void(int current, int total, const std::string& phase)> onProgress;
    // Retorna true se o usuario cancelou
    std::function<bool()> shouldCancel;
    // Opcional: chamado periodicamente para ceder CPU no Switch (svcSleepThread)
    std::function<void()> onYield;
};

struct ExtractResult {
    bool success = false;
    bool cancelled = false;
    long httpLikeError = 0;  // 0 = OK, 415 = ZIP invalido/CRC, 423 = arquivo bloqueado, 507 = sem espaco, 500 = erro generico
    int filesExtracted = 0;
    int filesFailed = 0;
    std::string errorMessage;
};

// Cria todos os diretorios pais sem lancar excecoes (POSIX puro)
bool makeDirs(const std::string& dirPath);

// Remove um diretorio recursivamente de forma iterativa (sem std::filesystem::remove_all, seguro em FAT32/Switch)
bool removeDirIterative(const std::string& dirPath);

// Copia arquivo com buffer de 64 KB (POSIX puro, sem excecoes)
bool copyFileBuffered(const std::string& srcPath, const std::string& dstPath);

// Substitui dstPath de forma atomica (escreve/move via .tmp e troca)
bool moveOrCopyAtomic(const std::string& srcPath, const std::string& dstPath);

// Valida e lista o Central Directory inteiro do ZIP em 1 leitura (O(N), zero seeks aleatorios)
ZipSummary inspectZip(const std::string& zipPath);

// Extrai todas as entradas (ou filtradas por filterFn) verificando CRC32 de cada arquivo
ExtractResult extractZipVerified(
    const std::string& zipPath,
    const std::string& destRoot,
    const ExtractCallbacks& cb,
    std::function<bool(const ZipEntryMeta&)> filterFn = nullptr);

// Fluxo completo e seguro de instalacao de CFW (Kefir / OQB / HATS / CNX):
// 1) Valida ZIP e espaco livre sem tocar no sistema
// 2) Extrai tudo com verificacao CRC32 para /config/fns-updater/staging/
// 3) Normaliza boot (ex: Kefir hekate_ipl_.ini -> hekate_ipl.ini) e audita arquivos criticos
// 4) Aplica arquivos comuns primeiro com progresso arquivo-a-arquivo e faz troca atomica
//    do conjunto de boot (package3 + stratosphere.romfs + fusee.bin + bootloader + payload.bin) junto!
// 5) Audita tamanho exato no disco e faz rollback automatico de /_fns_backup_cfw/ se algo falhar
ExtractResult installCfwPackSafely(
    const std::string& zipPath,
    const std::string& rootPath,
    const std::string& stagingDir,
    const std::string& backupDir,
    const std::string& selfNroPath,
    bool fullClean,
    bool isErista,
    uint64_t freeSpaceBytes,
    const ExtractCallbacks& cb,
    const std::string& logPath = "");

// Restaura o backup salvo em /_fns_backup_cfw/ de volta para a raiz do SD
ExtractResult restoreBackupSafely(
    const std::string& rootPath,
    const std::string& backupDir,
    const ExtractCallbacks& cb);

// Apaga o backup em /_fns_backup_cfw/ com progresso ao vivo e yield de CPU (libera espaco no SD)
ExtractResult deleteBackupSafely(
    const std::string& backupDir,
    const ExtractCallbacks& cb);

// Calcula tamanho total em bytes de uma pasta (iterativo, seguro)
uint64_t calculateDirSizeBytes(const std::string& dirPath);

}  // namespace safezip
