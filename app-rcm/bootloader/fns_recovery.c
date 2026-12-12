/*
 * FNS-Updater Offline Hekate Maintenance & Recovery Payload (fns_recovery.bin)
 *
 * Operates completely outside Atmosphere from Hekate -> Payloads.
 * - Preserves payload.bin, boot.dat, boot.ini, bootloader/update.bin, Hekate/Nyx,
 *   bootloader/hekate_ipl.ini, itself, emuMMC/, Nintendo/, JKSV/, FNS-Updater.
 * - Uses dual-generation checksummed journals (journal_a.json / journal_b.json)
 *   and FatFs f_sync() before and after every SD mutation.
 * - Validates plan.tsv SHA-256, profile allowlist, backup SHA-256, and PK31/FSS0
 *   embedded fusee vs external fusee.bin pair before marking ReadyToTest.
 * - Idempotent restore re-verifies every hash and preserves conflicting user edits.
 */

#include "fns_recovery.h"

#include <string.h>
#include <stdio.h>
#include <ctype.h>

#include <gfx_utils.h>
#include <libs/fatfs/ff.h>
#include <mem/heap.h>
#include <storage/nx_sd.h>
#include <utils/btn.h>
#include <utils/util.h>

#define FNS_TX_ROOT          "/config/fns-updater/tx"
#define FNS_ACTIVE_TX_FILE   "/config/fns-updater/tx/active_tx.txt"
#define FNS_TEST_INI_REL     "bootloader/ini/fns_test_emummc.ini"
#define FNS_IO_BUF_SZ        (64 * 1024)
#define FNS_MAX_PATH         320
#define FNS_MAX_LINE         1024

/* -------------------------------------------------------------------------- */
/* Compact streaming SHA-256 (self-contained, exact match with mbedTLS/FIPS)  */
/* -------------------------------------------------------------------------- */

typedef struct {
    u32 state[8];
    u64 bitlen;
    u8  data[64];
    u32 datalen;
} fns_sha256_ctx_t;

static const u32 k_sha256[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

static inline u32 rotr32(u32 x, u32 n) { return (x >> n) | (x << (32 - n)); }

static void sha256_transform(fns_sha256_ctx_t *ctx, const u8 data[64])
{
    u32 m[64];
    for (int i = 0, j = 0; i < 16; ++i, j += 4)
        m[i] = ((u32)data[j] << 24) | ((u32)data[j + 1] << 16) | ((u32)data[j + 2] << 8) | ((u32)data[j + 3]);
    for (int i = 16; i < 64; ++i) {
        u32 s0 = rotr32(m[i - 15], 7) ^ rotr32(m[i - 15], 18) ^ (m[i - 15] >> 3);
        u32 s1 = rotr32(m[i - 2], 17) ^ rotr32(m[i - 2], 19) ^ (m[i - 2] >> 10);
        m[i] = m[i - 16] + s0 + m[i - 7] + s1;
    }

    u32 a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    u32 e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];

    for (int i = 0; i < 64; ++i) {
        u32 S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        u32 ch = (e & f) ^ ((~e) & g);
        u32 t1 = h + S1 + ch + k_sha256[i] + m[i];
        u32 S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        u32 maj = (a & b) ^ (a & c) ^ (b & c);
        u32 t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void sha256_init(fns_sha256_ctx_t *ctx)
{
    ctx->datalen = 0;
    ctx->bitlen = 0;
    ctx->state[0] = 0x6a09e667; ctx->state[1] = 0xbb67ae85;
    ctx->state[2] = 0x3c6ef372; ctx->state[3] = 0xa54ff53a;
    ctx->state[4] = 0x510e527f; ctx->state[5] = 0x9b05688c;
    ctx->state[6] = 0x1f83d9ab; ctx->state[7] = 0x5be0cd19;
}

static void sha256_update(fns_sha256_ctx_t *ctx, const u8 *data, u32 len)
{
    for (u32 i = 0; i < len; ++i) {
        ctx->data[ctx->datalen++] = data[i];
        if (ctx->datalen == 64) {
            sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512;
            ctx->datalen = 0;
        }
    }
}

static void sha256_final_hex(fns_sha256_ctx_t *ctx, char hex_out[65])
{
    u32 i = ctx->datalen;
    ctx->data[i++] = 0x80;
    if (i > 56) {
        while (i < 64) ctx->data[i++] = 0;
        sha256_transform(ctx, ctx->data);
        i = 0;
    }
    while (i < 56) ctx->data[i++] = 0;
    ctx->bitlen += (u64)ctx->datalen * 8ULL;
    for (int j = 7; j >= 0; --j)
        ctx->data[56 + (7 - j)] = (u8)((ctx->bitlen >> (j * 8)) & 0xFF);
    sha256_transform(ctx, ctx->data);

    static const char HEX[] = "0123456789abcdef";
    for (int k = 0; k < 8; ++k) {
        for (int b = 3; b >= 0; --b) {
            u8 v = (u8)((ctx->state[k] >> (b * 8)) & 0xFF);
            hex_out[(k * 4 + (3 - b)) * 2 + 0] = HEX[(v >> 4) & 0xF];
            hex_out[(k * 4 + (3 - b)) * 2 + 1] = HEX[v & 0xF];
        }
    }
    hex_out[64] = '\0';
}

static void sha256_buf_hex(const u8 *buf, u32 len, char hex_out[65])
{
    fns_sha256_ctx_t ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, buf, len);
    sha256_final_hex(&ctx, hex_out);
}

static bool sha256_file_hex(const char *path, char hex_out[65], u8 *io_buf)
{
    FIL fp;
    if (f_open(&fp, path, FA_READ) != FR_OK)
        return false;

    fns_sha256_ctx_t ctx;
    sha256_init(&ctx);

    UINT br = 0;
    FRESULT fr = FR_OK;
    while (true) {
        fr = f_read(&fp, io_buf, FNS_IO_BUF_SZ, &br);
        if (fr != FR_OK) {
            f_close(&fp);
            return false;
        }
        if (br == 0) break;
        sha256_update(&ctx, io_buf, br);
    }
    f_close(&fp);
    sha256_final_hex(&ctx, hex_out);
    return true;
}

/* -------------------------------------------------------------------------- */
/* Path allowlist & protected path enforcement (mirrors boot_profiles.cpp)    */
/* -------------------------------------------------------------------------- */

static void str_to_lower(const char *src, char *dst, size_t max_len)
{
    size_t i = 0;
    while (src[i] && i + 1 < max_len) {
        char c = src[i];
        if (c == '\\') c = '/';
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        dst[i++] = c;
    }
    dst[i] = '\0';
}

static bool has_prefix_path(const char *lo, const char *prefix)
{
    size_t plen = strlen(prefix);
    if (strncmp(lo, prefix, plen) != 0) return false;
    return lo[plen] == '\0' || lo[plen] == '/';
}

static bool fns_is_safe_rel_path(const char *p)
{
    if (!p || !p[0] || p[0] == '/' || p[0] == '\\') return false;
    if (strstr(p, "..") != NULL) return false;
    if (strchr(p, ':') != NULL) return false;
    return true;
}

static bool fns_is_protected_path(const char *rel)
{
    char lo[FNS_MAX_PATH];
    str_to_lower(rel, lo, sizeof(lo));
    if (!lo[0]) return true;

    if (has_prefix_path(lo, "emummc") ||
        has_prefix_path(lo, "nintendo") ||
        has_prefix_path(lo, "emutendo") ||
        has_prefix_path(lo, "jksv") ||
        has_prefix_path(lo, "backup") ||
        has_prefix_path(lo, "_fns_backup_cfw") ||
        has_prefix_path(lo, "config/fns-updater") ||
        has_prefix_path(lo, "switch/fns-updater") ||
        has_prefix_path(lo, "config/8gb") ||
        has_prefix_path(lo, "atmosphere/erpt_reports") ||
        has_prefix_path(lo, "atmosphere/fatal_errors") ||
        has_prefix_path(lo, "atmosphere/crash_reports") ||
        has_prefix_path(lo, "bootloader/sys") ||
        has_prefix_path(lo, "bootloader/res") ||
        has_prefix_path(lo, "switch/tinfoil/themes") ||
        strncmp(lo, "atmosphere/exefs_patches/nextendo_", 34) == 0)
        return true;

    if (strcmp(lo, "payload.bin") == 0 ||
        strcmp(lo, "payload.bin.apg") == 0 ||
        strcmp(lo, "boot.dat") == 0 ||
        strcmp(lo, "boot.ini") == 0 ||
        strcmp(lo, "cleaninstall.flag") == 0 ||
        strcmp(lo, "hbmenu.nro") == 0 ||
        strcmp(lo, "atmosphere/reboot_payload.bin") == 0 ||
        strcmp(lo, "bootloader/update.bin") == 0 ||
        strcmp(lo, "bootloader/hekate_ipl.ini") == 0 ||
        strcmp(lo, "bootloader/hekate_ipl_.ini") == 0 ||
        strcmp(lo, "bootloader/nyx.bin") == 0 ||
        strcmp(lo, "bootloader/payloads/fns_recovery.bin") == 0 ||
        strcmp(lo, "switch/tinfoil/credentials.json") == 0 ||
        strcmp(lo, "switch/tinfoil/gdrive.token") == 0 ||
        strcmp(lo, "switch/tinfoil/locations.conf") == 0 ||
        strcmp(lo, "switch/tinfoil/options.json") == 0)
        return true;

    if (has_prefix_path(lo, "bootloader/ini") && strcmp(lo, FNS_TEST_INI_REL) != 0)
        return true;

    return false;
}

static bool fns_is_allowed_dest(const char *rel)
{
    if (!fns_is_safe_rel_path(rel)) return false;
    if (fns_is_protected_path(rel)) return false;

    char lo[FNS_MAX_PATH];
    str_to_lower(rel, lo, sizeof(lo));

    if (strcmp(lo, "atmosphere/package3") == 0 ||
        strcmp(lo, "atmosphere/stratosphere.romfs") == 0 ||
        strcmp(lo, "bootloader/payloads/fusee.bin") == 0 ||
        strcmp(lo, FNS_TEST_INI_REL) == 0 ||
        strcmp(lo, "exosphere.ini") == 0 ||
        strcmp(lo, "cnx.txt") == 0 ||
        strcmp(lo, "kefir_version") == 0 ||
        has_prefix_path(lo, "atmosphere/config") ||
        has_prefix_path(lo, "atmosphere/config_templates") ||
        has_prefix_path(lo, "atmosphere/contents") ||
        has_prefix_path(lo, "atmosphere/exefs_patches") ||
        has_prefix_path(lo, "atmosphere/kip_patches") ||
        has_prefix_path(lo, "atmosphere/kips") ||
        has_prefix_path(lo, "atmosphere/hosts") ||
        has_prefix_path(lo, "switch/.overlays") ||
        has_prefix_path(lo, "warmboot_mariko"))
        return true;

    return false;
}

/* -------------------------------------------------------------------------- */
/* FatFs helpers with f_sync(), atomic swap, and post-sync SHA-256 check      */
/* -------------------------------------------------------------------------- */

static bool make_parent_dirs(const char *full_path)
{
    char tmp[FNS_MAX_PATH];
    strncpy(tmp, full_path, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';

    for (char *p = tmp + 1; *p; ++p) {
        if (*p == '/') {
            *p = '\0';
            FRESULT fr = f_mkdir(tmp);
            if (fr != FR_OK && fr != FR_EXIST)
                return false;
            *p = '/';
        }
    }
    return true;
}

static bool write_bytes_atomic_sync(const char *dst_path, const u8 *data, u32 len)
{
    if (!make_parent_dirs(dst_path)) return false;

    char tmp_path[FNS_MAX_PATH + 16];
    char old_path[FNS_MAX_PATH + 16];
    snprintf(tmp_path, sizeof(tmp_path), "%s.fnstmp", dst_path);
    snprintf(old_path, sizeof(old_path), "%s.fnsold", dst_path);

    f_unlink(tmp_path);

    FIL fp;
    if (f_open(&fp, tmp_path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
        return false;

    UINT bw = 0;
    FRESULT fr = (len > 0) ? f_write(&fp, data, len, &bw) : FR_OK;
    bool ok = (fr == FR_OK && bw == len);
    if (ok && f_sync(&fp) != FR_OK) ok = false;
    if (f_close(&fp) != FR_OK) ok = false;

    if (!ok) {
        f_unlink(tmp_path);
        return false;
    }

    bool had_dst = (f_stat(dst_path, NULL) == FR_OK);
    f_unlink(old_path);
    if (had_dst) {
        if (f_rename(dst_path, old_path) != FR_OK) {
            f_unlink(tmp_path);
            return false;
        }
    }
    if (f_rename(tmp_path, dst_path) != FR_OK) {
        if (had_dst) f_rename(old_path, dst_path);
        f_unlink(tmp_path);
        return false;
    }
    if (had_dst) f_unlink(old_path);
    return true;
}

static bool copy_file_verified_sha256(const char *src_path, const char *dst_path, const char *expected_sha256, u8 *io_buf)
{
    if (!make_parent_dirs(dst_path)) return false;

    char tmp_path[FNS_MAX_PATH + 16];
    char old_path[FNS_MAX_PATH + 16];
    snprintf(tmp_path, sizeof(tmp_path), "%s.fnstmp", dst_path);
    snprintf(old_path, sizeof(old_path), "%s.fnsold", dst_path);

    f_unlink(tmp_path);

    FIL in_fp, out_fp;
    if (f_open(&in_fp, src_path, FA_READ) != FR_OK)
        return false;
    if (f_open(&out_fp, tmp_path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) {
        f_close(&in_fp);
        return false;
    }

    bool ok = true;
    while (true) {
        UINT br = 0, bw = 0;
        if (f_read(&in_fp, io_buf, FNS_IO_BUF_SZ, &br) != FR_OK) {
            ok = false;
            break;
        }
        if (br == 0) break;
        if (f_write(&out_fp, io_buf, br, &bw) != FR_OK || bw != br) {
            ok = false;
            break;
        }
    }

    if (ok && f_sync(&out_fp) != FR_OK) ok = false;
    if (f_close(&out_fp) != FR_OK) ok = false;
    f_close(&in_fp);

    if (!ok) {
        f_unlink(tmp_path);
        return false;
    }

    bool had_dst = (f_stat(dst_path, NULL) == FR_OK);
    f_unlink(old_path);
    if (had_dst) {
        if (f_rename(dst_path, old_path) != FR_OK) {
            f_unlink(tmp_path);
            return false;
        }
    }
    if (f_rename(tmp_path, dst_path) != FR_OK) {
        if (had_dst) f_rename(old_path, dst_path);
        f_unlink(tmp_path);
        return false;
    }
    if (had_dst) f_unlink(old_path);

    // Reabre destino final e verifica SHA-256 apos sincronizacao!
    char obs_sha[65];
    if (!sha256_file_hex(dst_path, obs_sha, io_buf))
        return false;
    if (expected_sha256 && expected_sha256[0] && strcmp(obs_sha, expected_sha256) != 0)
        return false;
    return true;
}

/* -------------------------------------------------------------------------- */
/* PK31/FSS0 embedded fusee pair verifier (mirrors package3_verify.cpp)       */
/* -------------------------------------------------------------------------- */

static u32 read_le32(const u8 *p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static bool verify_pk31_fusee_pair_sd(
    const char *pkg3_path,
    const char *fusee_path,
    const char *expected_pkg3_sha,
    const char *expected_fusee_sha,
    u8 *io_buf)
{
    char obs_pkg3[65], obs_fusee[65];
    if (!sha256_file_hex(pkg3_path, obs_pkg3, io_buf)) return false;
    if (!sha256_file_hex(fusee_path, obs_fusee, io_buf)) return false;

    if (expected_pkg3_sha && expected_pkg3_sha[0] && strcmp(obs_pkg3, expected_pkg3_sha) != 0)
        return false;
    if (expected_fusee_sha && expected_fusee_sha[0] && strcmp(obs_fusee, expected_fusee_sha) != 0)
        return false;

    FIL fp;
    if (f_open(&fp, pkg3_path, FA_READ) != FR_OK) return false;
    u32 fsz = (u32)f_size(&fp);
    if (fsz < 0x60) { f_close(&fp); return false; }

    u8 hdr[0x20];
    UINT br = 0;
    if (f_read(&fp, hdr, 0x20, &br) != FR_OK || br != 0x20 || memcmp(hdr, "PK31", 4) != 0) {
        f_close(&fp);
        return false;
    }
    u32 fss0_off = read_le32(hdr + 4);
    if (fss0_off < 0x20 || fss0_off + 0x20 > fsz) { f_close(&fp); return false; }

    if (f_lseek(&fp, fss0_off) != FR_OK || f_read(&fp, hdr, 0x20, &br) != FR_OK || br != 0x20 ||
        memcmp(hdr, "FSS0", 4) != 0) {
        f_close(&fp);
        return false;
    }
    u32 total_sz = read_le32(hdr + 0x04);
    u32 ch_off   = read_le32(hdr + 0x0C);
    u32 num_ch   = read_le32(hdr + 0x10);
    if (total_sz > fsz || num_ch == 0 || num_ch > 64 || ch_off + num_ch * 0x20 > total_sz) {
        f_close(&fp);
        return false;
    }

    bool found_fusee = false;
    u32 fusee_off = 0, fusee_sz = 0;
    for (u32 i = 0; i < num_ch; ++i) {
        u8 ent[0x20];
        if (f_lseek(&fp, ch_off + i * 0x20) != FR_OK || f_read(&fp, ent, 0x20, &br) != FR_OK || br != 0x20) {
            f_close(&fp);
            return false;
        }
        u32 c_off = read_le32(ent + 0);
        u32 c_sz  = read_le32(ent + 4);
        if (c_off > total_sz || c_sz > total_sz - c_off) { f_close(&fp); return false; }
        if (memcmp(ent + 0x10, "fusee", 5) == 0 && (ent[0x15] == '\0')) {
            found_fusee = true;
            fusee_off = c_off;
            fusee_sz = c_sz;
            break;
        }
    }

    if (!found_fusee || fusee_sz == 0) { f_close(&fp); return false; }

    fns_sha256_ctx_t ctx;
    sha256_init(&ctx);
    if (f_lseek(&fp, fusee_off) != FR_OK) { f_close(&fp); return false; }
    u32 rem = fusee_sz;
    while (rem > 0) {
        u32 chunk = rem > FNS_IO_BUF_SZ ? FNS_IO_BUF_SZ : rem;
        if (f_read(&fp, io_buf, chunk, &br) != FR_OK || br != chunk) {
            f_close(&fp);
            return false;
        }
        sha256_update(&ctx, io_buf, br);
        rem -= br;
    }
    f_close(&fp);

    char emb_sha[65];
    sha256_final_hex(&ctx, emb_sha);
    return strcmp(emb_sha, obs_fusee) == 0;
}

/* -------------------------------------------------------------------------- */
/* Dual-generation journal (journal_a.json / journal_b.json) & plan.tsv       */
/* -------------------------------------------------------------------------- */

typedef struct {
    char tx_id[128];
    u64  seq;
    char phase[40];
    char plan_sha256[65];
    int  current_entry_index;
    char current_op[64];
    char current_target[FNS_MAX_PATH];
    char last_error_code[64];
    char last_error_msg[160];
    char restore_outcome[64];
} fns_journal_t;

typedef struct {
    char action[16];
    bool existed_before;
    char stage[24];
    char dest_rel[FNS_MAX_PATH];
    char staging_rel[FNS_MAX_PATH];
    char backup_rel[FNS_MAX_PATH];
    char old_sha256[65];
    char new_sha256[65];
} fns_plan_entry_t;

typedef struct {
    char tx_id[128];
    char profile_id[64];
    char display_name[96];
    char expected_pkg3[65];
    char expected_fusee[65];
    char expected_romfs[65];
    char expected_test_ini[65];
    char emummc_ini_sha[65];
    fns_plan_entry_t *entries;
    u32 entry_count;
    u32 entry_cap;
} fns_plan_t;

static bool extract_json_str_field(const char *buf, const char *key, char *out, size_t max_len)
{
    char pat[80];
    snprintf(pat, sizeof(pat), "\"%s\": \"", key);
    const char *p = strstr(buf, pat);
    if (!p) return false;
    p += strlen(pat);
    size_t i = 0;
    while (p[i] && p[i] != '"' && i + 1 < max_len) {
        out[i] = p[i];
        i++;
    }
    out[i] = '\0';
    return p[i] == '"';
}

static long long fns_parse_i64(const char *s)
{
    long long sign = 1;
    long long val = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { sign = -1; s++; }
    else if (*s == '+') { s++; }
    while (*s >= '0' && *s <= '9') {
        val = val * 10 + (*s - '0');
        s++;
    }
    return val * sign;
}

static bool extract_json_int_field(const char *buf, const char *key, long long *out)
{
    char pat[80];
    snprintf(pat, sizeof(pat), "\"%s\": ", key);
    const char *p = strstr(buf, pat);
    if (!p) return false;
    p += strlen(pat);
    *out = fns_parse_i64(p);
    return true;
}

static bool load_one_journal(const char *path, fns_journal_t *out)
{
    FIL fp;
    if (f_open(&fp, path, FA_READ) != FR_OK) return false;
    u32 sz = (u32)f_size(&fp);
    if (sz < 32 || sz > 16384) { f_close(&fp); return false; }

    char *buf = (char *)malloc(sz + 1);
    if (!buf) { f_close(&fp); return false; }
    UINT br = 0;
    if (f_read(&fp, buf, sz, &br) != FR_OK || br != sz) {
        free(buf);
        f_close(&fp);
        return false;
    }
    f_close(&fp);
    buf[sz] = '\0';

    const char *marker = "  \"checksum_sha256\": \"";
    char *pos = strstr(buf, marker);
    if (!pos) { free(buf); return false; }

    char computed[65];
    sha256_buf_hex((const u8 *)buf, (u32)(pos - buf), computed);

    char stored[65];
    if (!extract_json_str_field(pos, "checksum_sha256", stored, sizeof(stored)) ||
        strcmp(stored, computed) != 0) {
        free(buf);
        return false;
    }

    memset(out, 0, sizeof(*out));
    long long seq_v = 0, idx_v = -1;
    extract_json_str_field(buf, "tx_id", out->tx_id, sizeof(out->tx_id));
    extract_json_int_field(buf, "seq", &seq_v);
    out->seq = (u64)seq_v;
    extract_json_str_field(buf, "phase", out->phase, sizeof(out->phase));
    extract_json_str_field(buf, "plan_sha256", out->plan_sha256, sizeof(out->plan_sha256));
    extract_json_int_field(buf, "current_entry_index", &idx_v);
    out->current_entry_index = (int)idx_v;
    extract_json_str_field(buf, "current_op", out->current_op, sizeof(out->current_op));
    extract_json_str_field(buf, "current_target_path", out->current_target, sizeof(out->current_target));
    extract_json_str_field(buf, "last_error_code", out->last_error_code, sizeof(out->last_error_code));
    extract_json_str_field(buf, "last_error_message", out->last_error_msg, sizeof(out->last_error_msg));
    extract_json_str_field(buf, "restore_outcome", out->restore_outcome, sizeof(out->restore_outcome));

    free(buf);
    return out->tx_id[0] != '\0' && out->seq > 0;
}

static bool load_latest_journal(const char *tx_dir, fns_journal_t *out)
{
    char pa[FNS_MAX_PATH], pb[FNS_MAX_PATH];
    snprintf(pa, sizeof(pa), "%s/journal_a.json", tx_dir);
    snprintf(pb, sizeof(pb), "%s/journal_b.json", tx_dir);

    fns_journal_t a, b;
    bool oka = load_one_journal(pa, &a);
    bool okb = load_one_journal(pb, &b);
    if (oka && okb) { *out = (a.seq >= b.seq) ? a : b; return true; }
    if (oka) { *out = a; return true; }
    if (okb) { *out = b; return true; }
    return false;
}

static bool write_next_journal(const char *tx_dir, fns_journal_t *j)
{
    j->seq += 1;
    char *body = (char *)malloc(4096);
    if (!body) return false;

    int n = snprintf(body, 3800,
        "{\n"
        "  \"schema_version\": 1,\n"
        "  \"tx_id\": \"%s\",\n"
        "  \"seq\": %llu,\n"
        "  \"phase\": \"%s\",\n"
        "  \"plan_sha256\": \"%s\",\n"
        "  \"current_entry_index\": %d,\n"
        "  \"current_op\": \"%s\",\n"
        "  \"current_target_path\": \"%s\",\n"
        "  \"completed_apply_count\": 0,\n"
        "  \"completed_restore_count\": 0,\n"
        "  \"last_error_code\": \"%s\",\n"
        "  \"last_error_message\": \"%s\",\n"
        "  \"restore_outcome\": \"%s\",\n",
        j->tx_id, (unsigned long long)j->seq, j->phase, j->plan_sha256,
        j->current_entry_index, j->current_op, j->current_target,
        j->last_error_code, j->last_error_msg, j->restore_outcome);

    if (n <= 0 || n >= 3800) { free(body); return false; }

    char csum[65];
    sha256_buf_hex((const u8 *)body, (u32)n, csum);
    int n2 = snprintf(body + n, 4096 - n, "  \"checksum_sha256\": \"%s\"\n}\n", csum);
    if (n2 <= 0) { free(body); return false; }

    char target[FNS_MAX_PATH];
    snprintf(target, sizeof(target), "%s/%s", tx_dir, ((j->seq % 2ULL) == 0ULL) ? "journal_a.json" : "journal_b.json");
    bool ok = write_bytes_atomic_sync(target, (const u8 *)body, (u32)(n + n2));
    free(body);
    return ok;
}

static bool load_verified_plan_tsv(const char *tx_dir, const char *expected_plan_sha, fns_plan_t *plan, u8 *io_buf)
{
    memset(plan, 0, sizeof(*plan));
    char tsv_path[FNS_MAX_PATH];
    snprintf(tsv_path, sizeof(tsv_path), "%s/plan.tsv", tx_dir);

    char obs_sha[65];
    if (!sha256_file_hex(tsv_path, obs_sha, io_buf)) return false;
    if (expected_plan_sha && expected_plan_sha[0] && strcmp(obs_sha, expected_plan_sha) != 0)
        return false;

    FIL fp;
    if (f_open(&fp, tsv_path, FA_READ) != FR_OK) return false;

    plan->entry_cap = 256;
    plan->entries = (fns_plan_entry_t *)malloc(sizeof(fns_plan_entry_t) * plan->entry_cap);
    if (!plan->entries) { f_close(&fp); return false; }

    char line[FNS_MAX_LINE];
    bool first = true;
    while (f_gets(line, sizeof(line), &fp)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (first) {
            first = false;
            if (strcmp(line, "#FNSPLAN v1") != 0) { f_close(&fp); return false; }
            continue;
        }
        if (strncmp(line, "META ", 5) == 0) {
            char *eq = strchr(line + 5, '=');
            if (!eq) continue;
            *eq = '\0';
            const char *k = line + 5;
            const char *v = eq + 1;
            if (strcmp(k, "tx_id") == 0) strncpy(plan->tx_id, v, sizeof(plan->tx_id) - 1);
            else if (strcmp(k, "profile_id") == 0) strncpy(plan->profile_id, v, sizeof(plan->profile_id) - 1);
            else if (strcmp(k, "display_name") == 0) strncpy(plan->display_name, v, sizeof(plan->display_name) - 1);
            else if (strcmp(k, "expected_pkg3_sha256") == 0) strncpy(plan->expected_pkg3, v, 64);
            else if (strcmp(k, "expected_fusee_sha256") == 0) strncpy(plan->expected_fusee, v, 64);
            else if (strcmp(k, "expected_stratosphere_sha256") == 0) strncpy(plan->expected_romfs, v, 64);
            else if (strcmp(k, "expected_test_ini_sha256") == 0) strncpy(plan->expected_test_ini, v, 64);
            else if (strcmp(k, "emummc_ini_sha256") == 0) strncpy(plan->emummc_ini_sha, v, 64);
        }
        else if (strncmp(line, "ENTRY|", 6) == 0) {
            char *cols[12] = {0};
            int nc = 0;
            char *p = line;
            while (nc < 12) {
                cols[nc++] = p;
                char *pipe = strchr(p, '|');
                if (!pipe) break;
                *pipe = '\0';
                p = pipe + 1;
            }
            if (nc < 10) continue;

            if (plan->entry_count >= plan->entry_cap) {
                u32 new_cap = plan->entry_cap * 2;
                fns_plan_entry_t *grown = (fns_plan_entry_t *)malloc(sizeof(fns_plan_entry_t) * new_cap);
                if (!grown) { f_close(&fp); return false; }
                memcpy(grown, plan->entries, sizeof(fns_plan_entry_t) * plan->entry_count);
                free(plan->entries);
                plan->entries = grown;
                plan->entry_cap = new_cap;
            }

            fns_plan_entry_t *e = &plan->entries[plan->entry_count++];
            memset(e, 0, sizeof(*e));
            strncpy(e->action, cols[2], sizeof(e->action) - 1);
            e->existed_before = (cols[3][0] == '1');
            strncpy(e->stage, cols[4], sizeof(e->stage) - 1);
            strncpy(e->dest_rel, cols[5], sizeof(e->dest_rel) - 1);
            strncpy(e->staging_rel, cols[6], sizeof(e->staging_rel) - 1);
            strncpy(e->backup_rel, cols[7], sizeof(e->backup_rel) - 1);
            strncpy(e->old_sha256, cols[8], 64);
            strncpy(e->new_sha256, cols[9], 64);
        }
    }
    f_close(&fp);
    return plan->tx_id[0] != '\0' && plan->entry_count > 0;
}

static bool validate_plan_and_backups(const char *tx_dir, const fns_plan_t *plan, bool check_staging, u8 *io_buf)
{
    char full[FNS_MAX_PATH];
    char obs[65];

    for (u32 i = 0; i < plan->entry_count; ++i) {
        const fns_plan_entry_t *e = &plan->entries[i];
        if (!fns_is_allowed_dest(e->dest_rel)) {
            EPRINTFARGS("Caminho fora do perfil bloqueado: %s\n", e->dest_rel);
            return false;
        }
        if (e->existed_before) {
            snprintf(full, sizeof(full), "%s/backup/%s", tx_dir, e->backup_rel);
            if (!sha256_file_hex(full, obs, io_buf) || strcmp(obs, e->old_sha256) != 0) {
                EPRINTFARGS("Backup invalido: %s\n", e->dest_rel);
                return false;
            }
        }
        if (check_staging && (strcmp(e->action, "create") == 0 || strcmp(e->action, "replace") == 0)) {
            if (strcmp(e->stage, "test_ini") == 0) {
                snprintf(full, sizeof(full), "%s/test_boot.ini", tx_dir);
            } else {
                snprintf(full, sizeof(full), "%s/staging/%s", tx_dir, e->staging_rel);
            }
            if (!sha256_file_hex(full, obs, io_buf) || strcmp(obs, e->new_sha256) != 0) {
                EPRINTFARGS("Staging invalido: %s\n", e->dest_rel);
                return false;
            }
        }
    }
    return true;
}

static bool execute_idempotent_restore(const char *tx_dir, fns_journal_t *j, const fns_plan_t *plan, u8 *io_buf)
{
    WPRINTF("\nIniciando restauracao idempotente (SHA-256)...\n");

    if (!validate_plan_and_backups(tx_dir, plan, false, io_buf)) {
        EPRINTF("Restauracao abortada: plano ou backup invalido!\n");
        return false;
    }

    int interrupted_idx = (strcmp(j->phase, "applying") == 0) ? j->current_entry_index : -1;
    u32 conflicts = 0;
    char dst[FNS_MAX_PATH], src[FNS_MAX_PATH], conf[FNS_MAX_PATH], tmp[FNS_MAX_PATH + 16];
    char cur_sha[65];

    for (int i = (int)plan->entry_count - 1; i >= 0; --i) {
        const fns_plan_entry_t *e = &plan->entries[i];
        snprintf(dst, sizeof(dst), "/%s", e->dest_rel);
        snprintf(tmp, sizeof(tmp), "%s.fnstmp", dst); f_unlink(tmp);
        snprintf(tmp, sizeof(tmp), "%s.fnsold", dst); f_unlink(tmp);

        bool already_ok = false;
        if (e->existed_before) {
            if (f_stat(dst, NULL) == FR_OK && sha256_file_hex(dst, cur_sha, io_buf)) {
                if (strcmp(cur_sha, e->old_sha256) == 0) {
                    already_ok = true;
                } else if (i != interrupted_idx && e->new_sha256[0] && strcmp(cur_sha, e->new_sha256) != 0) {
                    snprintf(conf, sizeof(conf), "%s/conflicts/%s", tx_dir, e->dest_rel);
                    copy_file_verified_sha256(dst, conf, cur_sha, io_buf);
                    conflicts++;
                    continue;
                }
            }
        } else {
            if (f_stat(dst, NULL) != FR_OK) {
                already_ok = true;
            } else if (sha256_file_hex(dst, cur_sha, io_buf) &&
                       i != interrupted_idx && e->new_sha256[0] && strcmp(cur_sha, e->new_sha256) != 0) {
                snprintf(conf, sizeof(conf), "%s/conflicts/%s", tx_dir, e->dest_rel);
                copy_file_verified_sha256(dst, conf, cur_sha, io_buf);
                conflicts++;
                continue;
            }
        }

        if (!already_ok) {
            strncpy(j->phase, "restoring", sizeof(j->phase) - 1);
            j->current_entry_index = i;
            strncpy(j->current_op, e->existed_before ? "restore_file" : "remove_created_file", sizeof(j->current_op) - 1);
            strncpy(j->current_target, e->dest_rel, sizeof(j->current_target) - 1);
            if (!write_next_journal(tx_dir, j)) {
                EPRINTF("Falha ao gravar intencao no journal!\n");
                return false;
            }

            if (e->existed_before) {
                snprintf(src, sizeof(src), "%s/backup/%s", tx_dir, e->backup_rel);
                if (!copy_file_verified_sha256(src, dst, e->old_sha256, io_buf)) {
                    EPRINTFARGS("Falha ao restaurar: %s\n", e->dest_rel);
                    return false;
                }
            } else {
                if (f_stat(dst, NULL) == FR_OK && f_unlink(dst) != FR_OK) {
                    EPRINTFARGS("Falha ao remover criado: %s\n", e->dest_rel);
                    return false;
                }
            }
            j->current_entry_index = -1;
            strncpy(j->current_op, "restored_entry", sizeof(j->current_op) - 1);
            write_next_journal(tx_dir, j);
        }
    }

    if (conflicts > 0) {
        strncpy(j->phase, "restore_pending", sizeof(j->phase) - 1);
        strncpy(j->last_error_code, "RESTORE_CONFLICT", sizeof(j->last_error_code) - 1);
        strncpy(j->restore_outcome, "CONFLICT_PRESERVED", sizeof(j->restore_outcome) - 1);
        write_next_journal(tx_dir, j);
        EPRINTFARGS("Conflitos preservados em tx/conflicts (%u arquivo(s)).\n", conflicts);
        return false;
    }

    // Revalidacao integral de todos os hashes restaurados!
    for (u32 i = 0; i < plan->entry_count; ++i) {
        const fns_plan_entry_t *e = &plan->entries[i];
        snprintf(dst, sizeof(dst), "/%s", e->dest_rel);
        if (e->existed_before) {
            if (!sha256_file_hex(dst, cur_sha, io_buf) || strcmp(cur_sha, e->old_sha256) != 0) {
                EPRINTFARGS("Revalidacao falhou em: %s\n", e->dest_rel);
                return false;
            }
        } else {
            if (f_stat(dst, NULL) == FR_OK) {
                EPRINTFARGS("Arquivo extra permanece: %s\n", e->dest_rel);
                return false;
            }
        }
    }

    strncpy(j->phase, "restored", sizeof(j->phase) - 1);
    j->current_entry_index = -1;
    strncpy(j->current_op, "restored_verified", sizeof(j->current_op) - 1);
    j->last_error_code[0] = '\0';
    strncpy(j->restore_outcome, "RESTORED_ALL_HASHES_VERIFIED", sizeof(j->restore_outcome) - 1);
    write_next_journal(tx_dir, j);
    f_unlink(FNS_ACTIVE_TX_FILE);

    gfx_printf("\n[OK] Pacote anterior restaurado e verificado integralmente!\n");
    return true;
}

static bool execute_resumable_apply(const char *tx_dir, fns_journal_t *j, const fns_plan_t *plan, u8 *io_buf)
{
    WPRINTF("\nValidando plano, backup, staging e par PK31/fusee...\n");

    if (!validate_plan_and_backups(tx_dir, plan, true, io_buf)) {
        EPRINTF("Pre-validacao falhou! Cartao ativo permanece intacto.\n");
        return false;
    }

    char stg_pkg3[FNS_MAX_PATH], stg_fusee[FNS_MAX_PATH];
    snprintf(stg_pkg3, sizeof(stg_pkg3), "%s/staging/atmosphere/package3", tx_dir);
    snprintf(stg_fusee, sizeof(stg_fusee), "%s/staging/bootloader/payloads/fusee.bin", tx_dir);
    if (!verify_pk31_fusee_pair_sd(stg_pkg3, stg_fusee, plan->expected_pkg3, plan->expected_fusee, io_buf)) {
        EPRINTF("Par PK31/fusee invalido no staging! Cartao ativo intacto.\n");
        return false;
    }

    WPRINTF("Aplicando migracao com journal A/B + f_sync...\n");
    char src[FNS_MAX_PATH], dst[FNS_MAX_PATH];
    bool failed = false;

    for (u32 i = 0; i < plan->entry_count; ++i) {
        const fns_plan_entry_t *e = &plan->entries[i];
        strncpy(j->phase, "applying", sizeof(j->phase) - 1);
        j->current_entry_index = (int)i;
        strncpy(j->current_op, strcmp(e->stage, "test_ini") == 0 ? "write_test_ini" : "apply_entry", sizeof(j->current_op) - 1);
        strncpy(j->current_target, e->dest_rel, sizeof(j->current_target) - 1);
        if (!write_next_journal(tx_dir, j)) {
            failed = true;
            break;
        }

        snprintf(dst, sizeof(dst), "/%s", e->dest_rel);
        if (strcmp(e->action, "delete") == 0 || strcmp(e->action, "quarantine") == 0) {
            if (f_stat(dst, NULL) == FR_OK && f_unlink(dst) != FR_OK) {
                failed = true;
                break;
            }
        } else {
            if (strcmp(e->stage, "test_ini") == 0)
                snprintf(src, sizeof(src), "%s/test_boot.ini", tx_dir);
            else
                snprintf(src, sizeof(src), "%s/staging/%s", tx_dir, e->staging_rel);

            if (!copy_file_verified_sha256(src, dst, e->new_sha256, io_buf)) {
                EPRINTFARGS("Falha de escrita/SHA-256: %s\n", e->dest_rel);
                failed = true;
                break;
            }
        }

        j->current_entry_index = -1;
        strncpy(j->current_op, "applied_entry", sizeof(j->current_op) - 1);
        if (!write_next_journal(tx_dir, j)) {
            failed = true;
            break;
        }
    }

    // Auditoria final no destino real (PK31 + fusee + stratosphere + test_ini + emummc.ini)
    if (!failed) {
        char obs_romfs[65], obs_ini[65], obs_emu[65];
        bool boot_ok = verify_pk31_fusee_pair_sd(
            "/atmosphere/package3", "/bootloader/payloads/fusee.bin",
            plan->expected_pkg3, plan->expected_fusee, io_buf);
        bool romfs_ok = sha256_file_hex("/atmosphere/stratosphere.romfs", obs_romfs, io_buf) &&
                        strcmp(obs_romfs, plan->expected_romfs) == 0;
        bool ini_ok = sha256_file_hex("/" FNS_TEST_INI_REL, obs_ini, io_buf) &&
                      strcmp(obs_ini, plan->expected_test_ini) == 0;
        bool emu_ok = (plan->emummc_ini_sha[0] == '\0') ||
                      (sha256_file_hex("/emuMMC/emummc.ini", obs_emu, io_buf) &&
                       strcmp(obs_emu, plan->emummc_ini_sha) == 0);

        if (!boot_ok || !romfs_ok || !ini_ok || !emu_ok) {
            EPRINTF("Auditoria final de destino falhou! Acionando restauracao...\n");
            failed = true;
        }
    }

    if (failed) {
        strncpy(j->phase, "restore_pending", sizeof(j->phase) - 1);
        strncpy(j->last_error_code, "APPLY_FAILED_OFFLINE", sizeof(j->last_error_code) - 1);
        write_next_journal(tx_dir, j);
        execute_idempotent_restore(tx_dir, j, plan, io_buf);
        return false;
    }

    strncpy(j->phase, "ready_to_test", sizeof(j->phase) - 1);
    j->current_entry_index = -1;
    strncpy(j->current_op, "ready_to_test", sizeof(j->current_op) - 1);
    j->last_error_code[0] = '\0';
    write_next_journal(tx_dir, j);

    gfx_printf("\n[OK] Migracao aplicada e auditada! Pronto para testar.\n");
    gfx_printf("No Hekate: More Configs -> [FNS - Testar emuMMC]\n");
    return true;
}

static bool find_active_tx_id(char *tx_id_out, size_t max_len)
{
    tx_id_out[0] = '\0';
    FIL fp;
    if (f_open(&fp, FNS_ACTIVE_TX_FILE, FA_READ) == FR_OK) {
        if (f_gets(tx_id_out, (int)max_len, &fp)) {
            size_t len = strlen(tx_id_out);
            while (len > 0 && (tx_id_out[len - 1] == '\n' || tx_id_out[len - 1] == '\r' || tx_id_out[len - 1] == ' '))
                tx_id_out[--len] = '\0';
        }
        f_close(&fp);
    }
    if (tx_id_out[0] != '\0') return true;

    // Fallback: procura diretorio tx_* mais recente sob FNS_TX_ROOT
    DIR dir;
    FILINFO fno;
    if (f_opendir(&dir, FNS_TX_ROOT) == FR_OK) {
        while (f_readdir(&dir, &fno) == FR_OK && fno.fname[0] != 0) {
            if ((fno.fattrib & AM_DIR) && strncmp(fno.fname, "tx_", 3) == 0) {
                if (strcmp(fno.fname, tx_id_out) > 0)
                    strncpy(tx_id_out, fno.fname, max_len - 1);
            }
        }
        f_closedir(&dir);
    }
    return tx_id_out[0] != '\0';
}

int fns_recovery_main(void)
{
    gfx_clear_grey(0x1B);
    gfx_con_setpos(0, 0);
    gfx_printf("==================================================\n");
    gfx_printf("  FNS-Updater Recuperador Offline (Hekate)\n");
    gfx_printf("  Migracao Segura CNX <-> Kefir (SHA-256 + A/B)\n");
    gfx_printf("==================================================\n\n");

    if (!sd_mount()) {
        EPRINTF("Falha ao montar cartao microSD!\n");
        WPRINTF("Pressione POWER para voltar ao Hekate...\n");
        btn_wait();
        return 1;
    }

    u8 *io_buf = (u8 *)malloc(FNS_IO_BUF_SZ);
    if (!io_buf) {
        EPRINTF("Falha de alocacao de memoria (64 KB).\n");
        btn_wait();
        return 1;
    }

    char tx_id[128];
    if (!find_active_tx_id(tx_id, sizeof(tx_id))) {
        WPRINTF("Nenhuma transacao pendente encontrada em:\n" FNS_TX_ROOT "\n\n");
        WPRINTF("Pressione qualquer botao para voltar ao Hekate...\n");
        btn_wait();
        free(io_buf);
        return 0;
    }

    char tx_dir[FNS_MAX_PATH];
    snprintf(tx_dir, sizeof(tx_dir), "%s/%s", FNS_TX_ROOT, tx_id);

    fns_journal_t journal;
    if (!load_latest_journal(tx_dir, &journal)) {
        EPRINTF("Journal A/B invalido ou corrompido! Artefatos preservados.\n");
        WPRINTF("Pressione qualquer botao para voltar ao Hekate...\n");
        btn_wait();
        free(io_buf);
        return 0;
    }

    fns_plan_t plan;
    if (!load_verified_plan_tsv(tx_dir, journal.plan_sha256, &plan, io_buf)) {
        EPRINTF("Plano plan.tsv invalido ou diverge do journal! Artefatos preservados.\n");
        WPRINTF("Pressione qualquer botao para voltar ao Hekate...\n");
        btn_wait();
        if (plan.entries) free(plan.entries);
        free(io_buf);
        return 0;
    }

    bool can_apply = (strcmp(journal.phase, "prepared_for_apply") == 0);
    gfx_printf("Transacao : %s\n", plan.tx_id);
    gfx_printf("Pacote    : %s (%s)\n", plan.display_name, plan.profile_id);
    gfx_printf("Estado    : %s (seq=%llu)\n", journal.phase, (unsigned long long)journal.seq);
    gfx_printf("Arquivos  : %u entradas gerenciadas\n\n", plan.entry_count);

    gfx_printf("Acoes disponiveis (Hekate/Nyx/emuMMC preservados):\n");
    if (can_apply)
        gfx_printf("  [VOL +] Aplicar migracao preparada\n");
    else
        gfx_printf("  [VOL +] (Indisponivel neste estado)\n");
    gfx_printf("  [VOL -] Restaurar pacote anterior (idempotente)\n");
    gfx_printf("  [POWER] Voltar ao menu do Hekate sem alterar nada\n\n");

    while (true) {
        u8 btn = btn_wait();
        if ((btn & BTN_VOL_UP) && can_apply) {
            execute_resumable_apply(tx_dir, &journal, &plan, io_buf);
            break;
        }
        if (btn & BTN_VOL_DOWN) {
            execute_idempotent_restore(tx_dir, &journal, &plan, io_buf);
            break;
        }
        if (btn & BTN_POWER) {
            WPRINTF("Retornando ao Hekate sem alteracoes...\n");
            break;
        }
    }

    WPRINTF("\nPressione POWER para retornar ao Hekate...\n");
    msleep(500);
    btn_wait();

    if (plan.entries) free(plan.entries);
    free(io_buf);
    return 0;
}
