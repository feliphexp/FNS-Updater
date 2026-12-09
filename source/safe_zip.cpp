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
#include <unordered_set>

#ifdef _WIN32
#include <direct.h>
#define MKDIR_CALL(p) _mkdir(p)
#define FSEEKO_CALL(f, o, w) _fseeki64(f, static_cast<__int64>(o), w)
#define FTELLO_CALL(f) static_cast<int64_t>(_ftelli64(f))
#else
#define MKDIR_CALL(p) mkdir(p, 0777)
#define FSEEKO_CALL(f, o, w) fseeko(f, static_cast<off_t>(o), w)
#define FTELLO_CALL(f) static_cast<int64_t>(ftello(f))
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

void appendLog(const std::string& logPath, const std::string& msg)
{
    if (logPath.empty()) return;
    FILE* f = fopen(logPath.c_str(), "ab");
    if (f) {
        fwrite(msg.data(), 1, msg.size(), f);
        fwrite("\n", 1, 1, f);
        fflush(f);
        fclose(f);
    }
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

int64_t getFileSize(const std::string& p)
{
    struct stat st{};
    if (stat(p.c_str(), &st) != 0 || S_ISDIR(st.st_mode)) return -1;
    return static_cast<int64_t>(st.st_size);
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

bool isSafeRelativePath(const std::string& name)
{
    if (name.empty()) return false;
    if (name.front() == '/' || name.front() == '\\') return false;
    if (name.find("..") != std::string::npos) {
        // Verifica componente ".." real (nao apenas dois pontos no nome do arquivo)
        size_t start = 0;
        while (start < name.size()) {
            size_t end = name.find('/', start);
            if (end == std::string::npos) end = name.size();
            if (end - start == 2 && name[start] == '.' && name[start + 1] == '.') {
                return false;
            }
            start = end + 1;
        }
    }
    return true;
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
                        // Se havia um arquivo com o mesmo nome, nao tenta sobrescrever aqui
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
    uint64_t bytesSinceYield = 0;

    if (entry.compressionMethod == 0) {
        // STORE (sem compressao)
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
            bytesSinceYield += got;
            if (bytesSinceYield >= 512 * 1024) {
                bytesSinceYield = 0;
                if (cb.onYield) cb.onYield();
            }
        }
    }
    else if (entry.compressionMethod == 8) {
        // DEFLATE (raw deflate via zlib)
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
                    // Fim do fluxo comprimido antes de Z_STREAM_END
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
                if (fwrite(outBuf.data(), 1, produced, outFp) != produced) {
                    ok = false;
                    errOut = "Erro de escrita no microSD: " + destPath;
                    break;
                }
                calcCrc = crc32(calcCrc, outBuf.data(), static_cast<uInt>(produced));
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

    fflush(outFp);
    fclose(outFp);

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
        closedir(dir);  // Fecha o handle ANTES de abrir o proximo diretorio!

        if (cb.onYield) cb.onYield();
    }
}

bool shouldPreserveExisting(const std::string& relPath, const std::string& selfNroPath)
{
    std::string lower = toLowerAscii(relPath);
    if (lower == "switch/tinfoil/credentials.json" ||
        lower == "switch/tinfoil/gdrive.token" ||
        lower == "switch/tinfoil/locations.conf" ||
        lower == "switch/tinfoil/options.json" ||
        lower.find("switch/tinfoil/themes") != std::string::npos) {
        return true;
    }
    if (!selfNroPath.empty()) {
        std::string normSelf = selfNroPath;
        std::replace(normSelf.begin(), normSelf.end(), '\\', '/');
        while (!normSelf.empty() && normSelf.front() == '/') normSelf.erase(normSelf.begin());
        if (toLowerAscii(normSelf) == lower) {
            return true;
        }
    }
    return false;
}

void disableOldSysmoduleFlags(const std::string& rootPath)
{
    std::string contentsDir = joinPath(rootPath, "atmosphere/contents");
    DIR* dir = opendir(contentsDir.c_str());
    if (!dir) return;

    std::vector<std::string> tids;
    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) continue;
        tids.emplace_back(ent->d_name);
    }
    closedir(dir);

    for (const auto& tid : tids) {
        std::string flagPath = joinPath(contentsDir, tid + "/flags/boot2.flag");
        if (pathExists(flagPath)) {
            std::remove(flagPath.c_str());
        }
    }
}

}  // namespace

bool makeDirs(const std::string& dirPath)
{
    std::unordered_set<std::string> cache;
    return makeDirsCached(dirPath, cache);
}

bool removeDirIterative(const std::string& dirPath)
{
    if (!pathExists(dirPath)) return true;
    if (!isDir(dirPath)) {
        return std::remove(dirPath.c_str()) == 0;
    }

    // Pilha explicita (evita estourar stack de 128 KB no Switch e nunca deixa multiplos DIR* abertos!)
    std::vector<std::string> scanStack;
    std::vector<std::string> dirsPostOrder;
    scanStack.push_back(dirPath);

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
        closedir(dir);  // Fecha o handle ANTES de descer ou deletar!

        for (const auto& f : filesToDelete) {
            std::remove(f.c_str());
        }
    }

    for (auto it = dirsPostOrder.rbegin(); it != dirsPostOrder.rend(); ++it) {
        rmdir(it->c_str());
    }
    return !pathExists(dirPath);
}

bool copyFileBuffered(const std::string& srcPath, const std::string& dstPath)
{
    std::string parent = parentDirOf(dstPath);
    if (!parent.empty()) makeDirs(parent);

    FILE* in = fopen(srcPath.c_str(), "rb");
    if (!in) return false;

    FILE* out = fopen(dstPath.c_str(), "wb");
    if (!out) {
        std::remove(dstPath.c_str());
        out = fopen(dstPath.c_str(), "wb");
    }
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

    fflush(out);
    fclose(out);
    fclose(in);
    if (!ok) {
        std::remove(dstPath.c_str());
    }
    return ok;
}

bool moveOrCopyAtomic(const std::string& srcPath, const std::string& dstPath)
{
    std::string parent = parentDirOf(dstPath);
    if (!parent.empty()) makeDirs(parent);

    // 1) Tenta rename direto via temporario no destino (se ja existir destino, troca sem deixar buraco)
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

    std::remove(dstPath.c_str());
    if (std::rename(tmpDst.c_str(), dstPath.c_str()) == 0) {
        return true;
    }

    // Fallback se destino ainda estiver travado por algo
    bool copied = copyFileBuffered(tmpDst, dstPath);
    std::remove(tmpDst.c_str());
    return copied;
}

ZipSummary inspectZip(const std::string& zipPath)
{
    ZipSummary summary;

    FILE* fp = fopen(zipPath.c_str(), "rb");
    if (!fp) {
        summary.error = "Nao foi possivel abrir o arquivo ZIP.";
        return summary;
    }

    if (FSEEKO_CALL(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        summary.error = "Erro ao ler tamanho do ZIP.";
        return summary;
    }
    int64_t fileSize = FTELLO_CALL(fp);
    if (fileSize < 22) {
        fclose(fp);
        summary.error = "Arquivo ZIP incompleto ou invalido.";
        return summary;
    }

    // Procura EOCD (PK\x05\x06) nos ultimos 65557 bytes
    int64_t searchLen = std::min<int64_t>(fileSize, 65557);
    int64_t searchStart = fileSize - searchLen;
    if (FSEEKO_CALL(fp, searchStart, SEEK_SET) != 0) {
        fclose(fp);
        summary.error = "Erro ao buscar EOCD do ZIP.";
        return summary;
    }

    std::vector<uint8_t> tail(static_cast<size_t>(searchLen));
    if (fread(tail.data(), 1, tail.size(), fp) != tail.size()) {
        fclose(fp);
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
        summary.error = "Assinatura EOCD nao encontrada (ZIP corrompido ou download interrompido).";
        return summary;
    }

    uint64_t totalEntries = readU16(&tail[eocdIdx + 10]);
    uint64_t cdSize = readU32(&tail[eocdIdx + 12]);
    uint64_t cdOffset = readU32(&tail[eocdIdx + 16]);

    // Suporte a ZIP64 caso algum campo seja 0xFFFF / 0xFFFFFFFF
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

    if (totalEntries == 0 || cdSize == 0 || cdOffset + cdSize > static_cast<uint64_t>(fileSize) || cdSize > 32 * 1024 * 1024) {
        fclose(fp);
        summary.error = "Diretorio central do ZIP invalido.";
        return summary;
    }

    std::vector<uint8_t> cd(static_cast<size_t>(cdSize));
    if (FSEEKO_CALL(fp, static_cast<int64_t>(cdOffset), SEEK_SET) != 0 ||
        fread(cd.data(), 1, cd.size(), fp) != cd.size()) {
        fclose(fp);
        summary.error = "Erro ao ler diretorio central do ZIP.";
        return summary;
    }
    fclose(fp);

    summary.entries.reserve(static_cast<size_t>(totalEntries));
    size_t pos = 0;
    while (pos + 46 <= cd.size()) {
        if (readU32(&cd[pos]) != 0x02014b50u) break;

        ZipEntryMeta m;
        m.compressionMethod = readU16(&cd[pos + 10]);
        m.crc32 = readU32(&cd[pos + 16]);
        m.compSize = readU32(&cd[pos + 20]);
        m.uncompSize = readU32(&cd[pos + 24]);
        uint16_t nameLen = readU16(&cd[pos + 28]);
        uint16_t extraLen = readU16(&cd[pos + 30]);
        uint16_t commentLen = readU16(&cd[pos + 32]);
        m.localHeaderOffset = readU32(&cd[pos + 42]);

        if (pos + 46 + nameLen + extraLen + commentLen > cd.size()) break;

        m.name.assign(reinterpret_cast<const char*>(&cd[pos + 46]), nameLen);
        std::replace(m.name.begin(), m.name.end(), '\\', '/');

        // Parse ZIP64 extra field se necessario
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

        m.isDirectory = (!m.name.empty() && m.name.back() == '/');
        if (isSafeRelativePath(m.name)) {
            std::string lower = toLowerAscii(m.name);
            if (lower == "atmosphere/package3") summary.hasPackage3 = true;
            if (lower == "payload.bin" || lower == "bootloader/hekate_ipl.ini" ||
                lower == "bootloader/update.bin" || lower == "fusee.bin" ||
                lower.rfind("hekate_ctcaer", 0) == 0) {
                summary.hasBootloaderOrPayload = true;
            }
            if (!m.isDirectory) {
                summary.totalUncompressedBytes += m.uncompSize;
            }
            summary.entries.push_back(std::move(m));
        }

        pos += 46 + nameLen + extraLen + commentLen;
    }

    if (summary.entries.empty()) {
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
    std::function<bool(const ZipEntryMeta&)> filterFn)
{
    ExtractResult res;

    if (cb.onProgress) cb.onProgress(0, 1, "Validando ZIP…");
    ZipSummary summary = inspectZip(zipPath);
    if (!summary.valid) {
        res.httpLikeError = 415;
        res.errorMessage = summary.error;
        return res;
    }

    FILE* fp = fopen(zipPath.c_str(), "rb");
    if (!fp) {
        res.httpLikeError = 415;
        res.errorMessage = "Nao foi possivel reabrir o ZIP.";
        return res;
    }

    std::unordered_set<std::string> dirCache;
    makeDirsCached(destRoot, dirCache);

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
            makeDirsCached(destPath, dirCache);
        }
        else {
            std::string parent = parentDirOf(destPath);
            if (!parent.empty()) makeDirsCached(parent, dirCache);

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
        return res;
    }

    if (res.filesExtracted == 0 && res.filesFailed > 0) {
        res.success = false;
        res.httpLikeError = 415;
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
    ExtractResult res;
    if (!logPath.empty()) std::remove(logPath.c_str());
    appendLog(logPath, "=== FNS Safe CFW Install Start ===");
    appendLog(logPath, fullClean ? "Mode: CLEAN_INSTALL" : "Mode: NORMAL_UPDATE");

    // FASE 1: Valida o ZIP completo em RAM ANTES de mexer em qualquer arquivo do Switch!
    if (cb.onProgress) cb.onProgress(0, 100, "1/4 Validando pacote ZIP…");
    ZipSummary summary = inspectZip(zipPath);
    if (!summary.valid) {
        appendLog(logPath, "FAIL inspectZip: " + summary.error);
        res.httpLikeError = 415;
        res.errorMessage = summary.error;
        return res;
    }

    appendLog(logPath, "Entries: " + std::to_string(summary.entries.size()) +
              " | UncompBytes: " + std::to_string(summary.totalUncompressedBytes));

    if (!summary.hasPackage3) {
        appendLog(logPath, "FAIL: ZIP nao contem atmosphere/package3");
        res.httpLikeError = 415;
        res.errorMessage = "O pacote baixado nao contem atmosphere/package3 (arquivo invalido).";
        return res;
    }

    // Garante espaco suficiente para extrair em staging com folga de 64 MB
    uint64_t requiredBytes = summary.totalUncompressedBytes + (64ULL * 1024ULL * 1024ULL);
    if (freeSpaceBytes > 0 && freeSpaceBytes < requiredBytes) {
        appendLog(logPath, "FAIL: Sem espaco livre suficiente no SD");
        res.httpLikeError = 507;
        res.errorMessage = "Espaco insuficiente no microSD para extracao segura.";
        return res;
    }

    // FASE 2: Extrai TODOS os arquivos para staging isolado com verificacao CRC32
    if (cb.onProgress) cb.onProgress(0, static_cast<int>(summary.entries.size()), "2/4 Preparando pasta segura…");
    removeDirIterative(stagingDir);
    if (!makeDirs(stagingDir)) {
        appendLog(logPath, "FAIL: Nao foi possivel criar pasta staging");
        res.httpLikeError = 423;
        res.errorMessage = "Nao foi possivel criar a pasta temporaria de extracao.";
        return res;
    }

    FILE* fp = fopen(zipPath.c_str(), "rb");
    if (!fp) {
        res.httpLikeError = 415;
        res.errorMessage = "Nao foi possivel abrir o ZIP.";
        return res;
    }

    std::unordered_set<std::string> dirCache;
    makeDirsCached(stagingDir, dirCache);
    std::vector<uint8_t> inBuf(IO_CHUNK_SIZE);
    std::vector<uint8_t> outBuf(IO_CHUNK_SIZE);

    const int totalEntries = static_cast<int>(summary.entries.size());
    int idx = 0;

    for (const auto& entry : summary.entries) {
        if (cb.shouldCancel && cb.shouldCancel()) {
            res.cancelled = true;
            break;
        }
        idx++;

        std::string stagedPath = joinPath(stagingDir, entry.name);
        if (entry.isDirectory) {
            makeDirsCached(stagedPath, dirCache);
        }
        else {
            std::string parent = parentDirOf(stagedPath);
            if (!parent.empty()) makeDirsCached(parent, dirCache);

            std::string entryErr;
            if (extractSingleEntry(fp, entry, stagedPath, inBuf, outBuf, cb, entryErr)) {
                res.filesExtracted++;
            }
            else {
                if (cb.shouldCancel && cb.shouldCancel()) {
                    res.cancelled = true;
                    break;
                }
                appendLog(logPath, "EXTRACT ERROR: " + entryErr);
                res.filesFailed++;
                if (res.errorMessage.empty()) res.errorMessage = entryErr;
            }
        }

        if (cb.onProgress) {
            cb.onProgress(idx, totalEntries, "2/4 Extraindo (CRC32)…");
        }
        if ((idx & 7) == 0 && cb.onYield) {
            cb.onYield();
        }
    }
    fclose(fp);

    if (res.cancelled) {
        appendLog(logPath, "CANCELLED during staging — system untouched!");
        removeDirIterative(stagingDir);
        return res;
    }

    // FASE 3: Auditoria obrigatoria do staging ANTES de tocar no sistema real!
    if (cb.onProgress) cb.onProgress(0, 100, "3/4 Verificando arquivos críticos…");
    std::string stagedPkg3 = joinPath(stagingDir, "atmosphere/package3");
    int64_t pkg3Size = getFileSize(stagedPkg3);
    appendLog(logPath, "Staged package3 size: " + std::to_string(pkg3Size));

    if (pkg3Size < 500 * 1024) {
        appendLog(logPath, "ABORT: staged package3 ausente/invalido — sistema real preservado!");
        removeDirIterative(stagingDir);
        res.success = false;
        res.httpLikeError = 415;
        res.errorMessage = "Falha na verificacao de atmosphere/package3. Seu sistema atual nao foi alterado.";
        return res;
    }

    if (res.filesFailed > 0) {
        appendLog(logPath, "ABORT: " + std::to_string(res.filesFailed) + " arquivos falharam CRC32 — sistema real preservado!");
        removeDirIterative(stagingDir);
        res.success = false;
        res.httpLikeError = 415;
        return res;
    }

    // FASE 4: Aplicacao segura com backup instantaneo (O(1) rename — NUNCA remove_all("/atmosphere")!)
    if (cb.onProgress) cb.onProgress(0, 100, "4/4 Criando backup seguro…");
    appendLog(logPath, "Phase 4: Backup & Atomic Apply");

    // Remove backup de instalacoes anteriores e cria novo
    removeDirIterative(backupDir);
    makeDirs(backupDir);
    makeDirs(joinPath(backupDir, "atmosphere/contents"));

    // Desativa boot2.flag de todos os sysmodules antigos (zero lock, impede crash na versao nova)
    disableOldSysmoduleFlags(rootPath);

    if (fullClean) {
        // Move pastas antigas para backup via rename() O(1) instantaneo (nao trava fs.mitm/qlaunch!)
        auto moveToBackupIfExists = [&](const std::string& relDir) {
            std::string src = joinPath(rootPath, relDir);
            std::string dst = joinPath(backupDir, relDir);
            if (!pathExists(src)) return;
            std::string p = parentDirOf(dst);
            if (!p.empty()) makeDirs(p);
            if (std::rename(src.c_str(), dst.c_str()) != 0) {
                appendLog(logPath, "Rename busy (skipped safely): " + src);
            }
            else {
                appendLog(logPath, "Backed up (O1): " + src);
            }
        };

        moveToBackupIfExists("bootloader");
        moveToBackupIfExists("sept");
        moveToBackupIfExists("switch/.overlays");
        moveToBackupIfExists("atmosphere/kips");
        moveToBackupIfExists("atmosphere/exefs_patches");
        moveToBackupIfExists("atmosphere/kip_patches");
        moveToBackupIfExists("atmosphere/config");
        moveToBackupIfExists("atmosphere/hosts");
        moveToBackupIfExists("atmosphere/fatal_errors");
        moveToBackupIfExists("atmosphere/erpt_reports");

        // Move cada pasta dentro de /atmosphere/contents/<TID> individualmente via rename() O(1).
        // Se algum modulo/CardsNX estiver montado (EBUSY), nao trava e apenas desativa!
        std::string liveContents = joinPath(rootPath, "atmosphere/contents");
        if (isDir(liveContents)) {
            DIR* cdir = opendir(liveContents.c_str());
            std::vector<std::string> tids;
            if (cdir) {
                struct dirent* ent = nullptr;
                while ((ent = readdir(cdir)) != nullptr) {
                    if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) continue;
                    tids.emplace_back(ent->d_name);
                }
                closedir(cdir);
            }
            for (const auto& tid : tids) {
                std::string srcTid = joinPath(liveContents, tid);
                std::string dstTid = joinPath(backupDir, "atmosphere/contents/" + tid);
                if (std::rename(srcTid.c_str(), dstTid.c_str()) != 0) {
                    appendLog(logPath, "Content busy (kept/disabled safely): " + tid);
                }
            }
        }

        // Move payloads soltos antigos hekate_ctcaer_*.bin e fusee.bin para backup (preserva /payload.bin ate a troca!)
        DIR* rdir = opendir(rootPath.c_str());
        if (rdir) {
            std::vector<std::string> oldRootBins;
            struct dirent* ent = nullptr;
            while ((ent = readdir(rdir)) != nullptr) {
                std::string nm(ent->d_name);
                if (nm.rfind("hekate_ctcaer_", 0) == 0 || nm == "fusee.bin") {
                    oldRootBins.push_back(nm);
                }
            }
            closedir(rdir);
            for (const auto& nm : oldRootBins) {
                std::rename(joinPath(rootPath, nm).c_str(), joinPath(backupDir, nm).c_str());
            }
        }
    }

    if (cb.onYield) cb.onYield();

    // Tenta mover /bootloader e /switch/.overlays inteiros em O(1) se o destino estiver livre!
    auto fastMoveWholeDir = [&](const std::string& relDir) {
        std::string stagedSub = joinPath(stagingDir, relDir);
        std::string liveSub = joinPath(rootPath, relDir);
        if (isDir(stagedSub) && !pathExists(liveSub)) {
            std::string p = parentDirOf(liveSub);
            if (!p.empty()) makeDirs(p);
            if (std::rename(stagedSub.c_str(), liveSub.c_str()) == 0) {
                appendLog(logPath, "Fast-moved dir O(1): " + relDir);
            }
        }
    };
    fastMoveWholeDir("bootloader");
    fastMoveWholeDir("switch/.overlays");

    // Coleta todos os arquivos restantes no staging (iterativo, 1 DIR* por vez) e move atomicamente para "/"
    std::vector<std::string> stagedFiles;
    collectFilesIterative(stagingDir, stagedFiles, cb);

    const int totalToApply = std::max(1, static_cast<int>(stagedFiles.size()));
    int applied = 0;
    std::string hekateCandidate;

    for (const auto& rel : stagedFiles) {
        applied++;
        if (shouldPreserveExisting(rel, selfNroPath)) {
            continue;
        }

        std::string srcFile = joinPath(stagingDir, rel);
        std::string dstFile = joinPath(rootPath, rel);

        if (!moveOrCopyAtomic(srcFile, dstFile)) {
            appendLog(logPath, "WARN: could not overwrite: " + dstFile);
        }
        else if (rel.rfind("hekate_ctcaer", 0) == 0) {
            hekateCandidate = dstFile;
        }

        if (cb.onProgress && (applied % 4 == 0 || applied == totalToApply)) {
            cb.onProgress(applied, totalToApply, "4/4 Aplicando pacote…");
        }
        if ((applied & 7) == 0 && cb.onYield) {
            cb.onYield();
        }
    }

    // Garante /bootloader/update.bin e /payload.bin atualizados (especialmente Mariko/OLED/Lite!)
    std::string updateBin = joinPath(rootPath, "bootloader/update.bin");
    std::string payloadBin = joinPath(rootPath, "payload.bin");

    if (!hekateCandidate.empty() && !pathExists(updateBin)) {
        copyFileBuffered(hekateCandidate, updateBin);
    }

    if (!isErista) {
        // Se o pacote ja colocou um /payload.bin valido (>50 KB), mantem; se nao, copia update.bin!
        if (getFileSize(payloadBin) < 50 * 1024 && getFileSize(updateBin) >= 50 * 1024) {
            std::string tmpPay = payloadBin + ".fnstmp";
            if (copyFileBuffered(updateBin, tmpPay)) {
                std::remove(payloadBin.c_str());
                std::rename(tmpPay.c_str(), payloadBin.c_str());
            }
        }
    }

    // VERIFICACAO FINAL DE INTEGRIDADE DE BOOT!
    int64_t finalPkg3 = getFileSize(joinPath(rootPath, "atmosphere/package3"));
    bool bootOk = (finalPkg3 >= 500 * 1024);
    appendLog(logPath, "Final live package3 size: " + std::to_string(finalPkg3));
    appendLog(logPath, "Final live payload.bin size: " + std::to_string(getFileSize(payloadBin)));

    if (!bootOk) {
        // Rollback automatico de emergencia para nunca deixar o console sem boot!
        appendLog(logPath, "CRITICAL: package3 ausente apos apply! Executando rollback...");
        std::string bakBoot = joinPath(backupDir, "bootloader");
        std::string liveBoot = joinPath(rootPath, "bootloader");
        if (isDir(bakBoot) && !isDir(liveBoot)) {
            std::rename(bakBoot.c_str(), liveBoot.c_str());
        }
        removeDirIterative(stagingDir);
        res.success = false;
        res.httpLikeError = 500;
        res.errorMessage = "Erro critico ao aplicar package3. Backup preservado em /_fns_backup_cfw/.";
        return res;
    }

    // Limpa staging e ZIP temporario
    if (cb.onProgress) cb.onProgress(totalToApply, totalToApply, "Finalizando…");
    removeDirIterative(stagingDir);
    std::remove(zipPath.c_str());

    appendLog(logPath, "=== FNS Safe CFW Install SUCCESS ===");
    res.success = true;
    return res;
}

}  // namespace safezip
