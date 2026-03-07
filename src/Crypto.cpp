#include "Crypto.h"

std::vector<uint8_t> Crypto::encrypt(const uint8_t* pt, size_t len, const uint8_t* key) {
    constexpr size_t NL = crypto_aead_xchacha20poly1305_ietf_NPUBBYTES; // 24
    constexpr size_t TL = crypto_aead_xchacha20poly1305_ietf_ABYTES;    // 16
    std::vector<uint8_t> out(NL + len + TL);
    randombytes_buf(out.data(), NL);
    unsigned long long clen;
    crypto_aead_xchacha20poly1305_ietf_encrypt(
        out.data() + NL, &clen, pt, len, nullptr, 0, nullptr, out.data(), key);
    out.resize(NL + clen);
    return out;
}

std::vector<uint8_t> Crypto::decrypt(const uint8_t* ct, size_t len, const uint8_t* key) {
    constexpr size_t NL = crypto_aead_xchacha20poly1305_ietf_NPUBBYTES;
    constexpr size_t TL = crypto_aead_xchacha20poly1305_ietf_ABYTES;
    if (len < NL + TL) return {};
    std::vector<uint8_t> pt(len - NL - TL);
    unsigned long long plen;
    if (crypto_aead_xchacha20poly1305_ietf_decrypt(
            pt.data(), &plen, nullptr,
            ct + NL, len - NL, nullptr, 0, ct, key) != 0)
        return {};
    pt.resize(plen);
    return pt;
}

std::vector<uint8_t> Crypto::hash_blake2b(const uint8_t* data, size_t len, size_t hlen) {
    std::vector<uint8_t> h(hlen);
    crypto_generichash(h.data(), hlen, data, len, nullptr, 0);
    return h;
}

std::vector<uint8_t> Crypto::random_bytes(size_t n) {
    std::vector<uint8_t> b(n);
    randombytes_buf(b.data(), n);
    return b;
}

std::array<uint8_t, 16> Crypto::make_uuid() {
    std::array<uint8_t, 16> u;
    randombytes_buf(u.data(), 16);
    u[6] = (u[6] & 0x0F) | 0x40;
    u[8] = (u[8] & 0x3F) | 0x80;
    return u;
}