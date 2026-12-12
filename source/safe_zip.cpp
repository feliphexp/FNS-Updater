#include "safe_zip.hpp"

#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>
#include <unordered_map>
#include <unordered_set>

#include "crypto_sha256.hpp"

#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define MKDIR_CALL(p) _mkdir(p)
#define FSEEKO_CALL(f, o, w) _fseeki64(f, static_cast<__int64>(o), w)
#define FTELLO_CALL(f) static_cast<int64_t>(_ftelli64(f))
#define FSYNC_FILE(fp) (_commit(_fileno(fp)) == 0)
#else
#define MKDIR_CALL(p) mkdir(p, 0777)
#define FSEEKO_CALL(f, o, w) fseeko(f, static_cast<off_t>(o), w)
#define FTELLO_CALL(f) static_cast<int64_t>(ftello(f))
#define FSYNC_FILE(fp) (fsync(fileno(fp)) == 0)
#endif

namespace safezip {

namespace {

constexpr size_t IO_CHUNK_SIZE = 64 * 1024;  // 64 KB: rapido no microSD e leve em RAM (inclusive Applet Mode)

inline uint16_t readU16(const uint8_t* p)
{
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t readU32(const uint8_t* p)
{
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

inline uint64_t readU64(const uint8_t* p)
{
    return static_cast<uint64_t>(readU32(p)) |
           (static_cast<uint64_t>(readU32(p + 4)) << 32);
}

bool pathExists(const std::string& p)
{
    struct stat st{};
    return stat(p.c_str(), &st) == 0;
}

bool isDir(const std::string& p)
{
    struct stat st{};
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

std::string joinPath(const std::string& base, const std::string& rel)
{
    std::string b = base;
    while (b.size() > 1 && b.back() == '/') b.pop_back();
    std::string r = rel;
    std::replace(r.begin(), r.end(), '\\', '/');
    while (!r.empty() && r.front() == '/') r.erase(r.begin());
    if (b.empty() || b == "/") return "/" + r;
    if (r.empty()) return b;
    return b + "/" + r;
}

std::string parentDirOf(const std::string& p)
{
    size_t pos = p.find_last_of('/');
    if (pos == std::string::npos || pos == 0) return "";
    return p.substr(0, pos);
}

std::string toLowerAscii(std::string s)
{
    for (char& c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

bool flushSyncAndClose(FILE* fp, bool simulateSyncFail = false)
{
    if (!fp) return false;
    bool flushOk = (fflush(fp) == 0);
    bool syncOk = (!simulateSyncFail) && FSYNC_FILE(fp);
    bool errFlag = (ferror(fp) != 0);
    bool closeOk = (fclose(fp) == 0);
    return flushOk && syncOk && !errFlag && closeOk;
}

bool makeDirsCached(const std::string& dirPath, std::unordered_set<std::string>& cache)
{
    if (dirPath.empty() || dirPath == "/") return true;
    if (cache.find(dirPath) != cache.end()) return true;

    std::string clean = dirPath;
    std::replace(clean.begin(), clean.end(), '\\', '/');
    while (clean.size() > 1 && clean.back() == '/') clean.pop_back();
    if (clean.empty() || clean == "/") return true;

    if (cache.find(clean) != cache.end()) return true;

    std::string cur;
    size_t i = 0;
#ifdef _WIN32
    if (clean.size() >= 2 && clean[1] == ':') {
        cur = clean.substr(0, 2);
        i = 2;
    }
#endif
    if (i < clean.size() && clean[i] == '/') {
        cur.push_back('/');
        i++;
    }

    while (i < clean.size()) {
        size_t next = clean.find('/', i);
        if (next == std::string::npos) next = clean.size();
        if (next > i) {
            if (!cur.empty() && cur.back() != '/') cur.push_back('/');
            cur.append(clean.data() + i, next - i);
            if (cache.find(cur) == cache.end()) {
                if (!isDir(cur)) {
                    if (MKDIR_CALL(cur.c_str()) != 0 && errno != EEXIST) {
                        if (!isDir(cur)) return false;
                    }
                }
                cache.insert(cur);
            }
        }
        i = next + 1;
    }
    return true;
}

bool extractSingleEntry(
    FILE* zipFp,
    const ZipEntryMeta& entry,
    const std::string& destPath,
    std::vector<uint8_t>& inBuf,
    std::vector<uint8_t>& outBuf,
    const ExtractCallbacks& cb,
    std::string& errOut)
{
    if (FSEEKO_CALL(zipFp, static_cast<int64_t>(entry.localHeaderOffset), SEEK_SET) != 0) {
        errOut = "Falha no seek do arquivo: " + entry.name;
        return false;
    }

    uint8_t lfh[30];
    if (fread(lfh, 1, 30, zipFp) != 30) {
        errOut = "Cabecalho local truncado: " + entry.name;
        return false;
    }
    if (readU32(lfh) != 0x04034b50u) {
        errOut = "Assinatura local invalida: " + entry.name;
        return false;
    }

    uint16_t lfhNameLen = readU16(lfh + 26);
    uint16_t lfhExtraLen = readU16(lfh + 28);
    int64_t dataOffset = static_cast<int64_t>(entry.localHeaderOffset) + 30 + lfhNameLen + lfhExtraLen;
    if (FSEEKO_CALL(zipFp, dataOffset, SEEK_SET) != 0) {
        errOut = "Falha no seek de dados: " + entry.name;
        return false;
    }

    FILE* outFp = fopen(destPath.c_str(), "wb");
    if (!outFp) {
        std::remove(destPath.c_str());
        outFp = fopen(destPath.c_str(), "wb");
    }
    if (!outFp) {
        errOut = "Nao foi possivel criar: " + destPath;
        return false;
    }

    uLong calcCrc = crc32(0L, Z_NULL, 0);
    bool ok = true;
    uint64_t totalWritten = 0;
    uint64_t bytesSinceYield = 0;

    if (entry.compressionMethod == 0) {
        uint64_t remaining = entry.uncompSize;
        while (remaining > 0) {
            if (cb.shouldCancel && cb.shouldCancel()) {
                ok = false;
                errOut = "Cancelado pelo usuario";
                break;
            }
            size_t toRead = static_cast<size_t>(std::min<uint64_t>(remaining, inBuf.size()));
            size_t got = fread(inBuf.data(), 1, toRead, zipFp);
            if (got != toRead) {
                ok = false;
                errOut = "EOF inesperado ao ler: " + entry.name;
                break;
            }
            if (fwrite(inBuf.data(), 1, got, outFp) != got) {
                ok = false;
                errOut = "Erro de escrita no microSD: " + destPath;
                break;
            }
            calcCrc = crc32(calcCrc, inBuf.data(), static_cast<uInt>(got));
            remaining -= got;
            totalWritten += got;
            bytesSinceYield += got;
            if (bytesSinceYield >= 512 * 1024) {
                bytesSinceYield = 0;
                if (cb.onYield) cb.onYield();
            }
        }
    }
    else if (entry.compressionMethod == 8) {
        z_stream strm{};
        if (inflateInit2(&strm, -MAX_WBITS) != Z_OK) {
            fclose(outFp);
            std::remove(destPath.c_str());
            errOut = "Falha inflateInit2";
            return false;
        }

        uint64_t compRemaining = entry.compSize;
        int zret = Z_OK;

        while (zret != Z_STREAM_END) {
            if (cb.shouldCancel && cb.shouldCancel()) {
                ok = false;
                errOut = "Cancelado pelo usuario";
                break;
            }

            if (strm.avail_in == 0) {
                if (compRemaining == 0) {
                    if (entry.uncompSize == 0) break;
                    ok = false;
                    errOut = "Fluxo DEFLATE incompleto: " + entry.name;
                    break;
                }
                size_t toRead = static_cast<size_t>(std::min<uint64_t>(compRemaining, inBuf.size()));
                size_t got = fread(inBuf.data(), 1, toRead, zipFp);
                if (got == 0) {
                    ok = false;
                    errOut = "Erro de leitura no ZIP: " + entry.name;
                    break;
                }
                compRemaining -= got;
                strm.next_in = inBuf.data();
                strm.avail_in = static_cast<uInt>(got);
            }

            strm.next_out = outBuf.data();
            strm.avail_out = static_cast<uInt>(outBuf.size());

            zret = inflate(&strm, Z_NO_FLUSH);
            if (zret != Z_OK && zret != Z_STREAM_END && zret != Z_BUF_ERROR) {
                ok = false;
                errOut = "ZIP corrompido (inflate erro " + std::to_string(zret) + "): " + entry.name;
                break;
            }

            size_t produced = outBuf.size() - strm.avail_out;
            if (produced > 0) {
                if (totalWritten + produced > entry.uncompSize) {
                    ok = false;
                    errOut = "Tamanho descomprimido excede cabecalho do ZIP: " + entry.name;
                    break;
                }
                if (fwrite(outBuf.data(), 1, produced, outFp) != produced) {
                    ok = false;
                    errOut = "Erro de escrita no microSD: " + destPath;
                    break;
                }
                calcCrc = crc32(calcCrc, outBuf.data(), static_cast<uInt>(produced));
                totalWritten += produced;
                bytesSinceYield += produced;
                if (bytesSinceYield >= 512 * 1024) {
                    bytesSinceYield = 0;
                    if (cb.onYield) cb.onYield();
                }
            }

            if (zret == Z_BUF_ERROR && strm.avail_in == 0 && compRemaining == 0) {
                break;
            }
        }

        inflateEnd(&strm);
    }
    else {
        ok = false;
        errOut = "Metodo de compressao nao suportado (" + std::to_string(entry.compressionMethod) + "): " + entry.name;
    }

    if (!flushSyncAndClose(outFp, false)) {
        ok = false;
        if (errOut.empty()) errOut = "Falha ao sincronizar/fechar arquivo extraido: " + destPath;
    }

    if (ok && totalWritten != entry.uncompSize) {
        ok = false;
        errOut = "Tamanho extraido diverge do cabecalho ZIP: " + entry.name;
    }

    if (ok && static_cast<uint32_t>(calcCrc) != entry.crc32) {
        ok = false;
        errOut = "CRC32 invalido (arquivo corrompido): " + entry.name;
    }

    if (!ok) {
        std::remove(destPath.c_str());
    }
    return ok;
}

void collectFilesIterative(
    const std::string& baseDir,
    std::vector<std::string>& outRelFiles,
    const ExtractCallbacks& cb)
{
    std::vector<std::string> dirQueue;
    dirQueue.push_back("");

    while (!dirQueue.empty()) {
        std::string relPrefix = dirQueue.back();
        dirQueue.pop_back();

        std::string fullDir = relPrefix.empty() ? baseDir : joinPath(baseDir, relPrefix);
        DIR* dir = opendir(fullDir.c_str());
        if (!dir) continue;

        struct dirent* ent = nullptr;
        while ((ent = readdir(dir)) != nullptr) {
            if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) continue;
            std::string rel = relPrefix.empty() ? std::string(ent->d_name) : (relPrefix + "/" + ent->d_name);
            std::string full = joinPath(baseDir, rel);
            if (isDir(full)) {
                dirQueue.push_back(rel);
            }
            else {
                outRelFiles.push_back(rel);
            }
        }
        closedir(dir);

        if (cb.onYield) cb.onYield();
    }
}

bool moveOrCopyAtomicCached(const std::string& srcPath, const std::string& dstPath, std::unordered_set<std::string>& dirCache)
{
    std::string parent = parentDirOf(dstPath);
    if (!parent.empty() && !makeDirsCached(parent, dirCache)) {
        return false;
    }

    std::string tmpDst = dstPath + ".fnstmp";
    std::remove(tmpDst.c_str());

    bool stagedAtDst = (std::rename(srcPath.c_str(), tmpDst.c_str()) == 0);
    if (!stagedAtDst) {
        stagedAtDst = copyFileBuffered(srcPath, tmpDst);
        if (stagedAtDst) {
            std::remove(srcPath.c_str());
        }
    }
    if (!stagedAtDst) return false;

    if (std::rename(tmpDst.c_str(), dstPath.c_str()) == 0) {
        return true;
    }
    // Em FAT32/Windows rename sobre destino existente pode exigir unlink primeiro
    std::string backupSwap = dstPath + ".fnsold";
    std::remove(backupSwap.c_str());
    bool hadDst = pathExists(dstPath);
    if (hadDst && std::rename(dstPath.c_str(), backupSwap.c_str()) != 0) {
        std::remove(tmpDst.c_str());
        return false;
    }
    if (std::rename(tmpDst.c_str(), dstPath.c_str()) == 0) {
        if (hadDst) std::remove(backupSwap.c_str());
        return true;
    }
    // Restaura destino original se a troca falhou
    if (hadDst) {
        std::rename(backupSwap.c_str(), dstPath.c_str());
    }
    std::remove(tmpDst.c_str());
    return false;
}

}  // namespace

bool normalizeZipRelativePath(const std::string& raw, std::string& normOut, bool& isDirOut, std::string& reasonOut)
{
    normOut.clear();
    isDirOut = false;

    if (raw.empty()) {
        reasonOut = "Entrada ZIP com nome vazio.";
        return false;
    }

    for (unsigned char c : raw) {
        if (c == 0 || c < 0x20) {
            reasonOut = "Entrada ZIP contém caractere de controle ou NUL.";
            return false;
        }
    }

    std::string s = raw;
    std::replace(s.begin(), s.end(), '\\', '/');

    if (s.front() == '/') {
        reasonOut = "Caminho absoluto rejeitado no ZIP: " + raw;
        return false;
    }
    if (s.size() >= 2 && s[1] == ':') {
        reasonOut = "Caminho com letra de unidade rejeitado no ZIP: " + raw;
        return false;
    }

    isDirOut = (!s.empty() && s.back() == '/');
    while (!s.empty() && s.back() == '/') s.pop_back();
    if (s.empty()) {
        reasonOut = "Entrada ZIP aponta apenas para raiz.";
        return false;
    }

    std::vector<std::string> parts;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t slash = s.find('/', pos);
        if (slash == std::string::npos) slash = s.size();
        std::string seg = s.substr(pos, slash - pos);
        if (seg.empty()) {
            reasonOut = "Caminho ZIP com barras duplicadas rejeitado: " + raw;
            return false;
        }
        if (seg == "." || seg == "..") {
            reasonOut = "Travessia de diretório rejeitada no ZIP: " + raw;
            return false;
        }
        parts.push_back(seg);
        if (slash == s.size()) break;
        pos = slash + 1;
    }

    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) normOut.push_back('/');
        normOut += parts[i];
    }
    if (isDirOut) normOut.push_back('/');
    return true;
}

bool makeDirs(const std::string& dirPath)
{
    std::unordered_set<std::string> cache;
    return makeDirsCached(dirPath, cache);
}

bool removeDirIterativeYield(const std::string& dirPath, const std::function<void()>& onYield)
{
    if (!pathExists(dirPath)) return true;
    if (!isDir(dirPath)) {
        return std::remove(dirPath.c_str()) == 0;
    }

    std::vector<std::string> scanStack;
    std::vector<std::string> dirsPostOrder;
    scanStack.push_back(dirPath);
    int ops = 0;

    while (!scanStack.empty()) {
        std::string current = scanStack.back();
        scanStack.pop_back();
        dirsPostOrder.push_back(current);

        DIR* dir = opendir(current.c_str());
        if (!dir) continue;

        std::vector<std::string> filesToDelete;
        struct dirent* ent = nullptr;
        while ((ent = readdir(dir)) != nullptr) {
            if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) continue;
            std::string child = joinPath(current, ent->d_name);
            if (isDir(child)) {
                scanStack.push_back(child);
            }
            else {
                filesToDelete.push_back(child);
            }
        }
        closedir(dir);

        for (const auto& f : filesToDelete) {
            std::remove(f.c_str());
            if ((++ops & 15) == 0 && onYield) onYield();
        }
        if (onYield) onYield();
    }

    for (auto it = dirsPostOrder.rbegin(); it != dirsPostOrder.rend(); ++it) {
        rmdir(it->c_str());
        if ((++ops & 15) == 0 && onYield) onYield();
    }
    return !pathExists(dirPath);
}

bool removeDirIterative(const std::string& dirPath)
{
    return removeDirIterativeYield(dirPath, nullptr);
}

bool copyFileBuffered(const std::string& srcPath, const std::string& dstPath)
{
    std::string parent = parentDirOf(dstPath);
    if (!parent.empty() && !makeDirs(parent)) return false;

    FILE* in = fopen(srcPath.c_str(), "rb");
    if (!in) return false;

    FILE* out = fopen(dstPath.c_str(), "wb");
    if (!out) {
        fclose(in);
        return false;
    }

    std::vector<uint8_t> buf(IO_CHUNK_SIZE);
    bool ok = true;
    while (true) {
        size_t got = fread(buf.data(), 1, buf.size(), in);
        if (got > 0) {
            if (fwrite(buf.data(), 1, got, out) != got) {
                ok = false;
                break;
            }
        }
        if (got < buf.size()) {
            if (ferror(in)) ok = false;
            break;
        }
    }

    bool syncOk = flushSyncAndClose(out, false);
    fclose(in);
    if (!ok || !syncOk) {
        std::remove(dstPath.c_str());
        return false;
    }
    return true;
}

bool copyFileVerifiedSha256(
    const std::string& srcPath,
    const std::string& dstPath,
    const std::string& expectedSha256,
    std::string& observedSha256Out,
    std::string& errorOut,
    bool simulatePartialWrite,
    bool simulateSyncFail,
    bool simulateRenameFail)
{
    observedSha256Out.clear();
    errorOut.clear();

    std::string parent = parentDirOf(dstPath);
    if (!parent.empty() && !makeDirs(parent)) {
        errorOut = "Falha ao criar diretório pai para: " + dstPath;
        return false;
    }

    std::string tmpDst = dstPath + ".fnstmp";
    std::remove(tmpDst.c_str());

    FILE* in = fopen(srcPath.c_str(), "rb");
    if (!in) {
        errorOut = "Falha ao abrir origem: " + srcPath;
        return false;
    }

    FILE* out = fopen(tmpDst.c_str(), "wb");
    if (!out) {
        fclose(in);
        errorOut = "Falha ao criar temporário: " + tmpDst;
        return false;
    }

    std::vector<uint8_t> buf(IO_CHUNK_SIZE);
    bool ok = true;

    while (true) {
        size_t got = fread(buf.data(), 1, buf.size(), in);
        if (got > 0) {
            if (simulatePartialWrite) {
                size_t half = got > 1 ? (got / 2) : 0;
                if (half > 0) fwrite(buf.data(), 1, half, out);
                ok = false;
                errorOut = "Escrita parcial simulada/detectada em: " + tmpDst;
                break;
            }
            if (fwrite(buf.data(), 1, got, out) != got) {
                ok = false;
                errorOut = "Falha de escrita (fwrite) em: " + tmpDst;
                break;
            }
        }
        if (got < buf.size()) {
            if (ferror(in)) {
                ok = false;
                errorOut = "Erro de leitura em: " + srcPath;
            }
            break;
        }
    }

    bool syncOk = flushSyncAndClose(out, simulateSyncFail);
    fclose(in);

    if (!ok) {
        std::remove(tmpDst.c_str());
        return false;
    }
    if (!syncOk) {
        std::remove(tmpDst.c_str());
        errorOut = "Falha de sincronização (fflush/fsync/fclose) em: " + tmpDst;
        return false;
    }

    if (simulateRenameFail) {
        std::remove(tmpDst.c_str());
        errorOut = "Falha de rename atômico simulada para: " + dstPath;
        return false;
    }

    // Troca segura via rename preservando destino antigo em caso de falha de rename
    std::string oldBackup = dstPath + ".fnsold";
    std::remove(oldBackup.c_str());
    bool hadDst = pathExists(dstPath);
    if (std::rename(tmpDst.c_str(), dstPath.c_str()) != 0) {
        if (hadDst && std::rename(dstPath.c_str(), oldBackup.c_str()) != 0) {
            std::remove(tmpDst.c_str());
            errorOut = "Falha ao mover destino existente antes da troca: " + dstPath;
            return false;
        }
        if (std::rename(tmpDst.c_str(), dstPath.c_str()) != 0) {
            if (hadDst) std::rename(oldBackup.c_str(), dstPath.c_str());
            std::remove(tmpDst.c_str());
            errorOut = "Falha ao renomear temporário para destino final: " + dstPath;
            return false;
        }
        if (hadDst) std::remove(oldBackup.c_str());
    }

    // Reabre o destino FINAL no disco e recalcula SHA-256 apos a sincronizacao!
    if (!crypto::sha256FileHex(dstPath, observedSha256Out)) {
        errorOut = "Falha ao reabrir e recalcular SHA-256 no destino final: " + dstPath;
        return false;
    }
    if (!expectedSha256.empty() && observedSha256Out != crypto::toLowerHex(expectedSha256)) {
        errorOut = "SHA-256 no destino final (" + observedSha256Out +
                   ") difere do esperado (" + expectedSha256 + ") em: " + dstPath;
        return false;
    }

    return true;
}

bool writeBytesVerifiedAtomic(
    const std::string& dstPath,
    const uint8_t* data,
    size_t len,
    std::string& observedSha256Out,
    std::string& errorOut,
    bool simulatePartialWrite,
    bool simulateSyncFail,
    bool simulateRenameFail)
{
    observedSha256Out.clear();
    errorOut.clear();

    std::string parent = parentDirOf(dstPath);
    if (!parent.empty() && !makeDirs(parent)) {
        errorOut = "Falha ao criar diretório pai para: " + dstPath;
        return false;
    }

    std::string expectedSha = crypto::sha256BytesHex(data, len);
    std::string tmpDst = dstPath + ".fnstmp";
    std::remove(tmpDst.c_str());

    FILE* out = fopen(tmpDst.c_str(), "wb");
    if (!out) {
        errorOut = "Falha ao criar temporário: " + tmpDst;
        return false;
    }

    bool writeOk = true;
    if (len > 0) {
        if (simulatePartialWrite) {
            if (len > 1) fwrite(data, 1, len / 2, out);
            writeOk = false;
            errorOut = "Escrita parcial simulada em: " + tmpDst;
        }
        else if (fwrite(data, 1, len, out) != len) {
            writeOk = false;
            errorOut = "Erro de escrita (fwrite) em: " + tmpDst;
        }
    }

    bool syncOk = flushSyncAndClose(out, simulateSyncFail);
    if (!writeOk) {
        std::remove(tmpDst.c_str());
        return false;
    }
    if (!syncOk) {
        std::remove(tmpDst.c_str());
        errorOut = "Falha de sincronização (fflush/fsync/fclose) em: " + tmpDst;
        return false;
    }

    if (simulateRenameFail) {
        std::remove(tmpDst.c_str());
        errorOut = "Falha de rename atômico simulada para: " + dstPath;
        return false;
    }

    std::string oldBackup = dstPath + ".fnsold";
    std::remove(oldBackup.c_str());
    bool hadDst = pathExists(dstPath);
    if (std::rename(tmpDst.c_str(), dstPath.c_str()) != 0) {
        if (hadDst && std::rename(dstPath.c_str(), oldBackup.c_str()) != 0) {
            std::remove(tmpDst.c_str());
            errorOut = "Falha ao substituir destino existente: " + dstPath;
            return false;
        }
        if (std::rename(tmpDst.c_str(), dstPath.c_str()) != 0) {
            if (hadDst) std::rename(oldBackup.c_str(), dstPath.c_str());
            std::remove(tmpDst.c_str());
            errorOut = "Falha no rename final para: " + dstPath;
            return false;
        }
        if (hadDst) std::remove(oldBackup.c_str());
    }

    if (!crypto::sha256FileHex(dstPath, observedSha256Out) || observedSha256Out != expectedSha) {
        errorOut = "Verificação SHA-256 pós-escrita falhou em: " + dstPath;
        return false;
    }
    return true;
}

bool moveOrCopyAtomic(const std::string& srcPath, const std::string& dstPath)
{
    std::unordered_set<std::string> cache;
    return moveOrCopyAtomicCached(srcPath, dstPath, cache);
}

ZipSummary inspectZip(const std::string& zipPath, const ZipInspectOptions& opts)
{
    ZipSummary summary;

    FILE* fp = fopen(zipPath.c_str(), "rb");
    if (!fp) {
        summary.errorCode = "ZIP_OPEN_FAILED";
        summary.error = "Nao foi possivel abrir o arquivo ZIP.";
        return summary;
    }

    if (FSEEKO_CALL(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        summary.errorCode = "ZIP_SEEK_FAILED";
        summary.error = "Erro ao ler tamanho do ZIP.";
        return summary;
    }
    int64_t fileSize = FTELLO_CALL(fp);
    if (fileSize < 22) {
        fclose(fp);
        summary.errorCode = "ZIP_INVALID";
        summary.error = "Arquivo ZIP incompleto ou invalido.";
        return summary;
    }

    int64_t searchLen = std::min<int64_t>(fileSize, 65557);
    int64_t searchStart = fileSize - searchLen;
    if (FSEEKO_CALL(fp, searchStart, SEEK_SET) != 0) {
        fclose(fp);
        summary.errorCode = "ZIP_SEEK_FAILED";
        summary.error = "Erro ao buscar EOCD do ZIP.";
        return summary;
    }

    std::vector<uint8_t> tail(static_cast<size_t>(searchLen));
    if (fread(tail.data(), 1, tail.size(), fp) != tail.size()) {
        fclose(fp);
        summary.errorCode = "ZIP_READ_FAILED";
        summary.error = "Erro ao ler final do ZIP.";
        return summary;
    }

    int64_t eocdIdx = -1;
    for (int64_t i = static_cast<int64_t>(tail.size()) - 22; i >= 0; --i) {
        if (tail[i] == 0x50 && tail[i + 1] == 0x4B && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
            uint16_t commentLen = readU16(&tail[i + 20]);
            if (i + 22 + commentLen == static_cast<int64_t>(tail.size())) {
                eocdIdx = i;
                break;
            }
        }
    }

    if (eocdIdx < 0) {
        fclose(fp);
        summary.errorCode = "ZIP_EOCD_MISSING";
        summary.error = "Assinatura EOCD nao encontrada (ZIP corrompido ou download interrompido).";
        return summary;
    }

    uint64_t totalEntries = readU16(&tail[eocdIdx + 10]);
    uint64_t cdSize = readU32(&tail[eocdIdx + 12]);
    uint64_t cdOffset = readU32(&tail[eocdIdx + 16]);

    if (totalEntries == 0xFFFFu || cdSize == 0xFFFFFFFFu || cdOffset == 0xFFFFFFFFu) {
        if (eocdIdx >= 20 && readU32(&tail[eocdIdx - 20]) == 0x07064b50u) {
            uint64_t z64EocdOff = readU64(&tail[eocdIdx - 12]);
            uint8_t z64[56];
            if (FSEEKO_CALL(fp, static_cast<int64_t>(z64EocdOff), SEEK_SET) == 0 &&
                fread(z64, 1, 56, fp) == 56 &&
                readU32(z64) == 0x06064b50u) {
                totalEntries = readU64(z64 + 32);
                cdSize = readU64(z64 + 40);
                cdOffset = readU64(z64 + 48);
            }
        }
    }

    if (totalEntries == 0 || totalEntries > opts.maxEntries ||
        cdSize == 0 || cdOffset + cdSize > static_cast<uint64_t>(fileSize) || cdSize > 32 * 1024 * 1024) {
        fclose(fp);
        summary.errorCode = "ZIP_CD_INVALID";
        summary.error = "Diretorio central do ZIP invalido ou excede limite de entradas.";
        return summary;
    }

    std::vector<uint8_t> cd(static_cast<size_t>(cdSize));
    if (FSEEKO_CALL(fp, static_cast<int64_t>(cdOffset), SEEK_SET) != 0 ||
        fread(cd.data(), 1, cd.size(), fp) != cd.size()) {
        fclose(fp);
        summary.errorCode = "ZIP_CD_READ_FAILED";
        summary.error = "Erro ao ler diretorio central do ZIP.";
        return summary;
    }
    fclose(fp);

    summary.entries.reserve(static_cast<size_t>(totalEntries));
    std::unordered_map<std::string, std::string> seenLowerPaths;
    std::unordered_map<std::string, bool> seenIsDir;

    size_t pos = 0;
    while (pos + 46 <= cd.size()) {
        if (readU32(&cd[pos]) != 0x02014b50u) break;

        ZipEntryMeta m;
        m.versionMadeBy = readU16(&cd[pos + 4]);
        m.compressionMethod = readU16(&cd[pos + 10]);
        m.crc32 = readU32(&cd[pos + 16]);
        m.compSize = readU32(&cd[pos + 20]);
        m.uncompSize = readU32(&cd[pos + 24]);
        uint16_t nameLen = readU16(&cd[pos + 28]);
        uint16_t extraLen = readU16(&cd[pos + 30]);
        uint16_t commentLen = readU16(&cd[pos + 32]);
        m.externalAttrs = readU32(&cd[pos + 38]);
        m.localHeaderOffset = readU32(&cd[pos + 42]);

        if (pos + 46 + nameLen + extraLen + commentLen > cd.size()) {
            summary.errorCode = "ZIP_CD_TRUNCATED";
            summary.error = "Entrada truncada no diretorio central do ZIP.";
            return summary;
        }

        std::string rawName(reinterpret_cast<const char*>(&cd[pos + 46]), nameLen);

        if (m.uncompSize == 0xFFFFFFFFu || m.compSize == 0xFFFFFFFFu || m.localHeaderOffset == 0xFFFFFFFFu) {
            size_t exPos = pos + 46 + nameLen;
            size_t exEnd = exPos + extraLen;
            while (exPos + 4 <= exEnd) {
                uint16_t hid = readU16(&cd[exPos]);
                uint16_t hsz = readU16(&cd[exPos + 2]);
                exPos += 4;
                if (exPos + hsz > exEnd) break;
                if (hid == 0x0001u) {
                    size_t f = exPos;
                    if (m.uncompSize == 0xFFFFFFFFu && f + 8 <= exPos + hsz) {
                        m.uncompSize = readU64(&cd[f]);
                        f += 8;
                    }
                    if (m.compSize == 0xFFFFFFFFu && f + 8 <= exPos + hsz) {
                        m.compSize = readU64(&cd[f]);
                        f += 8;
                    }
                    if (m.localHeaderOffset == 0xFFFFFFFFu && f + 8 <= exPos + hsz) {
                        m.localHeaderOffset = readU64(&cd[f]);
                        f += 8;
                    }
                    break;
                }
                exPos += hsz;
            }
        }

        // Detecta symlinks POSIX (versionMadeBy host == 3 UNIX ou atributos POSIX S_IFLNK = 0120000)
        uint16_t unixMode = static_cast<uint16_t>((m.externalAttrs >> 16) & 0xFFFFu);
        uint16_t fileType = static_cast<uint16_t>(unixMode & 0170000u);
        if (fileType == 0120000u) {
            m.isSymlink = true;
            if (opts.strictMode) {
                summary.errorCode = "ZIP_SYMLINK_REJECTED";
                summary.error = "Link simbólico rejeitado no ZIP: " + rawName;
                return summary;
            }
            pos += 46 + nameLen + extraLen + commentLen;
            continue;
        }

        std::string normName;
        bool isDirEntry = false;
        std::string pathReason;
        if (!normalizeZipRelativePath(rawName, normName, isDirEntry, pathReason)) {
            if (opts.strictMode) {
                summary.errorCode = "ZIP_UNSAFE_PATH";
                summary.error = pathReason;
                return summary;
            }
            pos += 46 + nameLen + extraLen + commentLen;
            continue;
        }

        m.name = normName;
        m.isDirectory = isDirEntry;

        // Remove barra final para checar colisoes sem distincao de maiusculas (FAT32!) e duplicatas
        std::string keyNoSlash = m.name;
        if (!keyNoSlash.empty() && keyNoSlash.back() == '/') keyNoSlash.pop_back();
        std::string lowerKey = toLowerAscii(keyNoSlash);

        if (opts.strictMode) {
            auto it = seenLowerPaths.find(lowerKey);
            if (it != seenLowerPaths.end()) {
                bool prevDir = seenIsDir[lowerKey];
                if (it->second == keyNoSlash && prevDir == m.isDirectory) {
                    summary.errorCode = "ZIP_DUPLICATE_ENTRY";
                    summary.error = "Entrada duplicada rejeitada no ZIP: " + m.name;
                    return summary;
                }
                else {
                    summary.errorCode = "ZIP_CASE_COLLISION";
                    summary.error = "Colisão de nome (case-insensitive FAT32) rejeitada no ZIP: '" +
                                    it->second + "' vs '" + keyNoSlash + "'";
                    return summary;
                }
            }
            seenLowerPaths[lowerKey] = keyNoSlash;
            seenIsDir[lowerKey] = m.isDirectory;

            if (!m.isDirectory) {
                if (m.compressionMethod != 0 && m.compressionMethod != 8) {
                    summary.errorCode = "ZIP_UNSUPPORTED_METHOD";
                    summary.error = "Método de compressão não suportado em " + m.name;
                    return summary;
                }
                if (m.uncompSize > opts.maxSingleFileBytes) {
                    summary.errorCode = "ZIP_FILE_TOO_LARGE";
                    summary.error = "Arquivo excede o limite máximo permitido: " + m.name;
                    return summary;
                }
                if (m.localHeaderOffset + 30 > static_cast<uint64_t>(fileSize)) {
                    summary.errorCode = "ZIP_BAD_OFFSET";
                    summary.error = "Offset local fora dos limites do arquivo ZIP: " + m.name;
                    return summary;
                }
            }

            if (opts.pathPolicy) {
                std::string policyReason;
                if (!opts.pathPolicy(keyNoSlash, m.isDirectory, policyReason)) {
                    summary.errorCode = "ZIP_PROTECTED_PATH_VIOLATION";
                    summary.error = policyReason.empty() ? ("Caminho rejeitado pela política: " + m.name) : policyReason;
                    return summary;
                }
            }
        }

        if (lowerKey == "atmosphere/package3") summary.hasPackage3 = true;
        if (lowerKey == "payload.bin" || lowerKey == "bootloader/hekate_ipl.ini" ||
            lowerKey == "bootloader/update.bin" || lowerKey == "fusee.bin" ||
            lowerKey.rfind("hekate_ctcaer", 0) == 0) {
            summary.hasBootloaderOrPayload = true;
        }
        if (!m.isDirectory) {
            if (m.uncompSize > summary.largestFileBytes) summary.largestFileBytes = m.uncompSize;
            summary.totalUncompressedBytes += m.uncompSize;
            if (opts.strictMode && summary.totalUncompressedBytes > opts.maxTotalUncompressedBytes) {
                summary.errorCode = "ZIP_TOTAL_TOO_LARGE";
                summary.error = "Tamanho descomprimido total do ZIP excede o limite de segurança.";
                return summary;
            }
        }

        summary.entries.push_back(std::move(m));
        pos += 46 + nameLen + extraLen + commentLen;
    }

    if (summary.entries.empty()) {
        summary.errorCode = "ZIP_EMPTY";
        summary.error = "ZIP vazio ou sem entradas validas.";
        return summary;
    }

    summary.valid = true;
    return summary;
}

ExtractResult extractZipVerified(
    const std::string& zipPath,
    const std::string& destRoot,
    const ExtractCallbacks& cb,
    std::function<bool(const ZipEntryMeta&)> filterFn,
    const ZipInspectOptions& opts)
{
    ExtractResult res;

    if (cb.onProgress) cb.onProgress(0, 1, "Validando ZIP…");
    ZipSummary summary = inspectZip(zipPath, opts);
    if (!summary.valid) {
        res.httpLikeError = 415;
        res.errorCode = summary.errorCode;
        res.errorMessage = summary.error;
        return res;
    }

    FILE* fp = fopen(zipPath.c_str(), "rb");
    if (!fp) {
        res.httpLikeError = 415;
        res.errorCode = "ZIP_OPEN_FAILED";
        res.errorMessage = "Nao foi possivel reabrir o ZIP.";
        return res;
    }

    std::unordered_set<std::string> dirCache;
    if (!makeDirsCached(destRoot, dirCache)) {
        fclose(fp);
        res.httpLikeError = 423;
        res.errorCode = "IO_MKDIR_FAILED";
        res.errorMessage = "Nao foi possivel criar diretório destino: " + destRoot;
        return res;
    }

    std::vector<uint8_t> inBuf(IO_CHUNK_SIZE);
    std::vector<uint8_t> outBuf(IO_CHUNK_SIZE);

    const int total = static_cast<int>(summary.entries.size());
    int idx = 0;

    for (const auto& entry : summary.entries) {
        if (cb.shouldCancel && cb.shouldCancel()) {
            res.cancelled = true;
            break;
        }

        idx++;
        if (filterFn && !filterFn(entry)) {
            if (cb.onProgress && (idx % 8 == 0 || idx == total)) {
                cb.onProgress(idx, total, "Extraindo…");
            }
            continue;
        }

        std::string destPath = joinPath(destRoot, entry.name);
        if (entry.isDirectory) {
            if (!makeDirsCached(destPath, dirCache)) {
                res.filesFailed++;
                if (res.errorMessage.empty()) res.errorMessage = "Falha ao criar diretório: " + destPath;
            }
        }
        else {
            std::string parent = parentDirOf(destPath);
            if (!parent.empty() && !makeDirsCached(parent, dirCache)) {
                res.filesFailed++;
                if (res.errorMessage.empty()) res.errorMessage = "Falha ao criar diretório pai: " + parent;
                continue;
            }

            std::string entryErr;
            if (extractSingleEntry(fp, entry, destPath, inBuf, outBuf, cb, entryErr)) {
                res.filesExtracted++;
            }
            else {
                if (cb.shouldCancel && cb.shouldCancel()) {
                    res.cancelled = true;
                    break;
                }
                res.filesFailed++;
                if (res.errorMessage.empty()) res.errorMessage = entryErr;
            }
        }

        if (cb.onProgress) {
            cb.onProgress(idx, total, "Extraindo…");
        }
        if ((idx & 7) == 0 && cb.onYield) {
            cb.onYield();
        }
    }

    fclose(fp);

    if (res.cancelled) {
        res.success = false;
        res.errorCode = "USER_CANCELLED";
        return res;
    }

    if (res.filesFailed > 0) {
        res.success = false;
        res.httpLikeError = 415;
        res.errorCode = "ZIP_EXTRACT_FAILED";
        return res;
    }

    res.success = true;
    return res;
}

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
    const std::string& logPath)
{
    (void)zipPath;
    (void)rootPath;
    (void)stagingDir;
    (void)backupDir;
    (void)selfNroPath;
    (void)fullClean;
    (void)isErista;
    (void)freeSpaceBytes;
    (void)cb;
    (void)logPath;

    // Caminho legado desativado por seguranca: nenhuma instalacao direta de CFW pode
    // contornar autenticacao TLS/SHA-256, validacao PK31/fusee, quarentena segura e recuperacao offline.
    ExtractResult res;
    res.success = false;
    res.httpLikeError = 423;
    res.errorCode = "LEGACY_CFW_PATH_DISABLED";
    res.errorMessage =
        "O instalador legado direto de CFW foi bloqueado por segurança. "
        "Use o fluxo transacional verificado (migração CNX ↔ Kefir) com validação PK31/fusee e recuperação pelo Hekate.";
    return res;
}

ExtractResult restoreBackupSafely(
    const std::string& rootPath,
    const std::string& backupDir,
    const ExtractCallbacks& cb)
{
    ExtractResult res;
    if (!isDir(backupDir)) {
        res.httpLikeError = 404;
        res.errorCode = "BACKUP_NOT_FOUND";
        res.errorMessage = "Nenhum backup legado encontrado em " + backupDir;
        return res;
    }

    if (cb.onProgress) cb.onProgress(1, 100, "Lendo backup legado…");
    std::vector<std::string> files;
    collectFilesIterative(backupDir, files, cb);
    if (files.empty()) {
        res.httpLikeError = 404;
        res.errorCode = "BACKUP_EMPTY";
        res.errorMessage = "A pasta de backup legado está vazia.";
        return res;
    }

    const int total = static_cast<int>(files.size());
    int restored = 0;

    for (const auto& rel : files) {
        restored++;
        std::string src = joinPath(backupDir, rel);
        std::string dst = joinPath(rootPath, rel);
        std::string expectedSha;
        std::string observedSha;
        std::string err;
        if (crypto::sha256FileHex(src, expectedSha) &&
            copyFileVerifiedSha256(src, dst, expectedSha, observedSha, err)) {
            res.filesExtracted++;
        }
        else {
            res.filesFailed++;
            if (res.errorMessage.empty()) res.errorMessage = err;
        }
        if (cb.onProgress) {
            cb.onProgress(restored, total, "Restaurando backup legado…");
        }
        if ((restored & 7) == 0 && cb.onYield) cb.onYield();
    }

    res.success = (res.filesExtracted > 0 && res.filesFailed == 0);
    if (!res.success && res.errorCode.empty()) {
        res.httpLikeError = 500;
        res.errorCode = "RESTORE_INCOMPLETE";
    }
    return res;
}

ExtractResult deleteBackupSafely(
    const std::string& backupDir,
    const ExtractCallbacks& cb)
{
    ExtractResult res;
    if (!pathExists(backupDir)) {
        res.success = true;
        return res;
    }

    if (cb.onProgress) cb.onProgress(0, 100, "Calculando arquivos do backup…");

    std::vector<std::string> scanStack;
    std::vector<std::string> dirsPostOrder;
    std::vector<std::string> allFiles;
    scanStack.push_back(backupDir);

    while (!scanStack.empty()) {
        std::string current = scanStack.back();
        scanStack.pop_back();
        dirsPostOrder.push_back(current);

        DIR* dir = opendir(current.c_str());
        if (!dir) continue;

        struct dirent* ent = nullptr;
        while ((ent = readdir(dir)) != nullptr) {
            if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) continue;
            std::string child = joinPath(current, ent->d_name);
            if (isDir(child)) {
                scanStack.push_back(child);
            }
            else {
                allFiles.push_back(child);
            }
        }
        closedir(dir);
        if (cb.onYield) cb.onYield();
    }

    const int total = std::max(1, static_cast<int>(allFiles.size() + dirsPostOrder.size()));
    int done = 0;

    for (const auto& f : allFiles) {
        if (std::remove(f.c_str()) == 0) {
            res.filesExtracted++;
        }
        else {
            res.filesFailed++;
        }
        done++;
        if (cb.onProgress && (done % 8 == 0 || done == total)) {
            cb.onProgress(done, total, "Apagando backup…");
        }
        if ((done & 15) == 0 && cb.onYield) cb.onYield();
    }

    for (auto it = dirsPostOrder.rbegin(); it != dirsPostOrder.rend(); ++it) {
        rmdir(it->c_str());
        done++;
        if (cb.onProgress && (done % 8 == 0 || done == total)) {
            cb.onProgress(done, total, "Removendo pastas do backup…");
        }
        if ((done & 15) == 0 && cb.onYield) cb.onYield();
    }

    res.success = !pathExists(backupDir);
    if (!res.success) {
        res.httpLikeError = 500;
        res.errorCode = "BACKUP_DELETE_INCOMPLETE";
        res.errorMessage = "Alguns arquivos em " + backupDir + " não puderam ser apagados.";
    }
    return res;
}

uint64_t calculateDirSizeBytes(const std::string& dirPath)
{
    if (!isDir(dirPath)) return 0;
    uint64_t total = 0;
    std::vector<std::string> stack;
    stack.push_back(dirPath);

    while (!stack.empty()) {
        std::string cur = stack.back();
        stack.pop_back();
        DIR* dir = opendir(cur.c_str());
        if (!dir) continue;
        struct dirent* ent = nullptr;
        while ((ent = readdir(dir)) != nullptr) {
            if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) continue;
            std::string child = joinPath(cur, ent->d_name);
            struct stat st{};
            if (stat(child.c_str(), &st) == 0) {
                if (S_ISDIR(st.st_mode)) {
                    stack.push_back(child);
                }
                else {
                    total += static_cast<uint64_t>(st.st_size);
                }
            }
        }
        closedir(dir);
    }
    return total;
}

}  // namespace safezip
