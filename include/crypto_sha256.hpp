#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#if defined(__SWITCH__) || defined(FNS_USE_MBEDTLS)
#include <mbedtls/sha256.h>
#include <mbedtls/version.h>
#endif

namespace crypto {

class Sha256 {
public:
    Sha256() { reset(); }
    ~Sha256()
    {
#if defined(__SWITCH__) || defined(FNS_USE_MBEDTLS)
        mbedtls_sha256_free(&ctx_);
#endif
    }

    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;

    void reset()
    {
#if defined(__SWITCH__) || defined(FNS_USE_MBEDTLS)
        if (initialized_) {
            mbedtls_sha256_free(&ctx_);
        }
        mbedtls_sha256_init(&ctx_);
        initialized_ = true;
#if defined(MBEDTLS_VERSION_MAJOR) && MBEDTLS_VERSION_MAJOR >= 3
        mbedtls_sha256_starts(&ctx_, 0);
#else
        mbedtls_sha256_starts_ret(&ctx_, 0);
#endif
#else
        state_[0] = 0x6a09e667u;
        state_[1] = 0xbb67ae85u;
        state_[2] = 0x3c6ef372u;
        state_[3] = 0xa54ff53au;
        state_[4] = 0x510e527fu;
        state_[5] = 0x9b05688cu;
        state_[6] = 0x1f83d9abu;
        state_[7] = 0x5be0cd19u;
        totalBits_ = 0;
        bufLen_ = 0;
#endif
    }

    void update(const uint8_t* data, size_t len)
    {
        if (!data || len == 0) return;
#if defined(__SWITCH__) || defined(FNS_USE_MBEDTLS)
#if defined(MBEDTLS_VERSION_MAJOR) && MBEDTLS_VERSION_MAJOR >= 3
        mbedtls_sha256_update(&ctx_, data, len);
#else
        mbedtls_sha256_update_ret(&ctx_, data, len);
#endif
#else
        for (size_t i = 0; i < len; ++i) {
            buf_[bufLen_++] = data[i];
            if (bufLen_ == 64) {
                compress(buf_);
                totalBits_ += 512;
                bufLen_ = 0;
            }
        }
#endif
    }

    void finish(uint8_t out[32])
    {
#if defined(__SWITCH__) || defined(FNS_USE_MBEDTLS)
#if defined(MBEDTLS_VERSION_MAJOR) && MBEDTLS_VERSION_MAJOR >= 3
        mbedtls_sha256_finish(&ctx_, out);
#else
        mbedtls_sha256_finish_ret(&ctx_, out);
#endif
#else
        uint64_t total = totalBits_ + static_cast<uint64_t>(bufLen_) * 8ULL;
        buf_[bufLen_++] = 0x80u;
        if (bufLen_ > 56) {
            while (bufLen_ < 64) buf_[bufLen_++] = 0;
            compress(buf_);
            bufLen_ = 0;
        }
        while (bufLen_ < 56) buf_[bufLen_++] = 0;
        for (int i = 7; i >= 0; --i) {
            buf_[56 + (7 - i)] = static_cast<uint8_t>((total >> (i * 8)) & 0xFFu);
        }
        compress(buf_);
        for (int i = 0; i < 8; ++i) {
            out[i * 4 + 0] = static_cast<uint8_t>((state_[i] >> 24) & 0xFFu);
            out[i * 4 + 1] = static_cast<uint8_t>((state_[i] >> 16) & 0xFFu);
            out[i * 4 + 2] = static_cast<uint8_t>((state_[i] >> 8) & 0xFFu);
            out[i * 4 + 3] = static_cast<uint8_t>(state_[i] & 0xFFu);
        }
#endif
    }

    std::string finishHex()
    {
        uint8_t digest[32];
        finish(digest);
        static constexpr char HEX[] = "0123456789abcdef";
        std::string out(64, '0');
        for (int i = 0; i < 32; ++i) {
            out[i * 2]     = HEX[(digest[i] >> 4) & 0x0Fu];
            out[i * 2 + 1] = HEX[digest[i] & 0x0Fu];
        }
        return out;
    }

private:
#if defined(__SWITCH__) || defined(FNS_USE_MBEDTLS)
    mbedtls_sha256_context ctx_{};
    bool initialized_ = false;
#else
    uint32_t state_[8]{};
    uint64_t totalBits_ = 0;
    uint8_t buf_[64]{};
    size_t bufLen_ = 0;

    static inline uint32_t rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }

    void compress(const uint8_t block[64])
    {
        static constexpr uint32_t K[64] = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
            0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
            0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
            0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
            0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
        };
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
                   static_cast<uint32_t>(block[i * 4 + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
        uint32_t e = state_[4], f = state_[5], g = state_[6], h = state_[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = h + S1 + ch + K[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            h = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }
        state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
        state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
    }
#endif
};

inline bool isValidSha256Hex(const std::string& hex)
{
    if (hex.size() != 64) return false;
    for (char c : hex) {
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
            return false;
        }
    }
    return true;
}

inline std::string toLowerHex(std::string s)
{
    for (char& c : s) {
        if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
    }
    return s;
}

inline bool parseApiSha256Digest(const std::string& digestField, std::string& hexOut)
{
    if (digestField.size() != 71) return false;  // "sha256:" (7) + 64 hex
    if (digestField.compare(0, 7, "sha256:") != 0) return false;
    std::string hex = digestField.substr(7);
    if (!isValidSha256Hex(hex)) return false;
    hexOut = toLowerHex(hex);
    return true;
}

inline std::string sha256BytesHex(const uint8_t* data, size_t len)
{
    Sha256 ctx;
    ctx.update(data, len);
    return ctx.finishHex();
}

inline std::string sha256StringHex(const std::string& s)
{
    return sha256BytesHex(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

inline bool sha256FileHex(const std::string& path, std::string& hexOut, uint64_t* sizeOut = nullptr)
{
    FILE* fp = fopen(path.c_str(), "rb");
    if (!fp) return false;

    Sha256 ctx;
    std::vector<uint8_t> buf(64 * 1024);
    uint64_t total = 0;
    bool ok = true;
    while (true) {
        size_t got = fread(buf.data(), 1, buf.size(), fp);
        if (got > 0) {
            ctx.update(buf.data(), got);
            total += got;
        }
        if (got < buf.size()) {
            if (ferror(fp)) ok = false;
            break;
        }
    }
    fclose(fp);
    if (!ok) return false;

    hexOut = ctx.finishHex();
    if (sizeOut) *sizeOut = total;
    return true;
}

}  // namespace crypto
