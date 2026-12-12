#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace safezip {

struct ZipEntryMeta {
    std::string name;
    uint16_t versionMadeBy = 0;
    uint16_t compressionMethod = 0;
    uint32_t crc32 = 0;
    uint32_t externalAttrs = 0;
    uint64_t compSize = 0;
    uint64_t uncompSize = 0;
    uint64_t localHeaderOffset = 0;
    bool isDirectory = false;
    bool isSymlink = false;
};

struct ZipInspectOptions {
    bool strictMode = false;  // When true: reject any unsafe path, symlink, duplicate, case collision, or limit violation
    uint64_t maxSingleFileBytes = 256ULL * 1024ULL * 1024ULL;
    uint64_t maxTotalUncompressedBytes = 1536ULL * 1024ULL * 1024ULL;
    uint32_t maxEntries = 32768;
    // Optional validator invoked on every normalized relative entry path (return false + reason to reject)
    std::function<bool(const std::string& normPath, bool isDir, std::string& reasonOut)> pathPolicy;
};

struct ZipSummary {
    bool valid = false;
    std::string errorCode;
    std::string error;
    uint64_t totalUncompressedBytes = 0;
    uint64_t largestFileBytes = 0;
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
    std::string errorCode;
    std::string errorMessage;
};

// Normaliza e valida um caminho relativo do ZIP (rejeita absoluto, drive, '..', '.', '//', NUL)
bool normalizeZipRelativePath(const std::string& raw, std::string& normOut, bool& isDirOut, std::string& reasonOut);

// Cria todos os diretorios pais sem lancar excecoes (POSIX puro)
bool makeDirs(const std::string& dirPath);

// Remove um diretorio recursivamente de forma iterativa (sem std::filesystem::remove_all, seguro em FAT32/Switch)
bool removeDirIterative(const std::string& dirPath);
bool removeDirIterativeYield(const std::string& dirPath, const std::function<void()>& onYield);

// Copia arquivo com buffer de 64 KB verificando fwrite, fflush, fsync e fclose
bool copyFileBuffered(const std::string& srcPath, const std::string& dstPath);

// Copia via .fnstmp + fflush + fsync + fclose + rename, e reabre dstPath para conferir SHA-256 no destino final!
bool copyFileVerifiedSha256(
    const std::string& srcPath,
    const std::string& dstPath,
    const std::string& expectedSha256,
    std::string& observedSha256Out,
    std::string& errorOut,
    bool simulatePartialWrite = false,
    bool simulateSyncFail = false,
    bool simulateRenameFail = false);

// Escreve buffer em memoria para dstPath via .fnstmp + fflush + fsync + fclose + rename + verificacao SHA-256
bool writeBytesVerifiedAtomic(
    const std::string& dstPath,
    const uint8_t* data,
    size_t len,
    std::string& observedSha256Out,
    std::string& errorOut,
    bool simulatePartialWrite = false,
    bool simulateSyncFail = false,
    bool simulateRenameFail = false);

// Substitui dstPath de forma atomica (escreve/move via .fnstmp com fsync e troca)
bool moveOrCopyAtomic(const std::string& srcPath, const std::string& dstPath);

// Valida e lista o Central Directory inteiro do ZIP em 1 leitura (O(N), zero seeks aleatorios)
ZipSummary inspectZip(const std::string& zipPath, const ZipInspectOptions& opts = ZipInspectOptions{});

// Extrai todas as entradas (ou filtradas por filterFn) verificando CRC32, fsync e fechamento de cada arquivo
ExtractResult extractZipVerified(
    const std::string& zipPath,
    const std::string& destRoot,
    const ExtractCallbacks& cb,
    std::function<bool(const ZipEntryMeta&)> filterFn = nullptr,
    const ZipInspectOptions& opts = ZipInspectOptions{});

// Caminho legado bloqueado para migracao CNX/Kefir (exige pipeline autenticado e transacional em migration_tx)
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

// Restaura o backup legado salvo em /_fns_backup_cfw/ de volta para a raiz do SD
ExtractResult restoreBackupSafely(
    const std::string& rootPath,
    const std::string& backupDir,
    const ExtractCallbacks& cb);

// Apaga o backup em backupDir com progresso ao vivo e yield de CPU
ExtractResult deleteBackupSafely(
    const std::string& backupDir,
    const ExtractCallbacks& cb);

// Calcula tamanho total em bytes de uma pasta (iterativo, seguro)
uint64_t calculateDirSizeBytes(const std::string& dirPath);

}  // namespace safezip
