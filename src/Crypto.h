#pragma once
#include <sodium.h>
#include <vector>
#include <array>
#include <cstdint>

class Crypto {
public:
    static std::vector<uint8_t> encrypt(const uint8_t* pt, size_t len, const uint8_t* key);
    static std::vector<uint8_t> decrypt(const uint8_t* ct, size_t len, const uint8_t* key);
    static std::vector<uint8_t> hash_blake2b(const uint8_t* data, size_t len, size_t hlen = 32);
    static std::vector<uint8_t> random_bytes(size_t n);
    static std::array<uint8_t, 16> make_uuid();
};