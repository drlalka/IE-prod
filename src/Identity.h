#pragma once
#include <sodium.h>
#include <array>
#include <string>
#include <vector>
#include <cstdint>

struct Identity {
    std::array<uint8_t, crypto_sign_PUBLICKEYBYTES> sign_pk;
    std::array<uint8_t, crypto_sign_SECRETKEYBYTES> sign_sk;
    std::array<uint8_t, crypto_box_PUBLICKEYBYTES>  kx_pk;
    std::array<uint8_t, crypto_box_SECRETKEYBYTES>  kx_sk;
    std::array<uint8_t, 32> session_key;
    bool has_session = false;
    std::string display_name;

    static Identity generate();
    void regenerate_ephemeral();
    std::vector<uint8_t> sign(const uint8_t* data, size_t len) const;
    static bool verify(const uint8_t* data, size_t dlen,
                       const uint8_t* sig, size_t slen, const uint8_t* pk);
    void compute_session_key(const uint8_t* peer_kx_pk);
    std::string fingerprint() const;
    bool save_to_file(const std::string& path) const;
    static Identity load_from_file(const std::string& path);
};