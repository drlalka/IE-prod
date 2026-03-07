#include "Identity.h"
#include <fstream>
#include <stdexcept>
#include <sstream>
#include <iomanip>
#include <cstring>

Identity Identity::generate() {
    if (sodium_init() < 0) throw std::runtime_error("sodium init failed");
    Identity id;
    crypto_sign_keypair(id.sign_pk.data(), id.sign_sk.data());
    crypto_box_keypair(id.kx_pk.data(), id.kx_sk.data());
    return id;
}

void Identity::regenerate_ephemeral() {
    crypto_box_keypair(kx_pk.data(), kx_sk.data());
    has_session = false;
}

std::vector<uint8_t> Identity::sign(const uint8_t* data, size_t len) const {
    std::vector<uint8_t> sig(crypto_sign_BYTES);
    crypto_sign_detached(sig.data(), nullptr, data, len, sign_sk.data());
    return sig;
}

bool Identity::verify(const uint8_t* data, size_t dlen,
                      const uint8_t* sig, size_t slen, const uint8_t* pk) {
    if (slen != crypto_sign_BYTES) return false;
    return crypto_sign_verify_detached(sig, data, dlen, pk) == 0;
}

void Identity::compute_session_key(const uint8_t* peer_kx_pk) {
    uint8_t shared[crypto_scalarmult_BYTES];
    if (crypto_scalarmult(shared, kx_sk.data(), peer_kx_pk) != 0)
        throw std::runtime_error("X25519 failed");
    crypto_generichash(session_key.data(), 32, shared, sizeof(shared), nullptr, 0);
    sodium_memzero(shared, sizeof(shared));
    has_session = true;
}

std::string Identity::fingerprint() const {
    std::stringstream ss;
    for (int i = 0; i < 8; i++) {
        if (i) ss << ":";
        ss << std::hex << std::setw(2) << std::setfill('0') << (int)sign_pk[i];
    }
    return ss.str();
}

bool Identity::save_to_file(const std::string& path) const {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write("P2PID001", 8);
    f.write((const char*)sign_pk.data(), 32);
    f.write((const char*)sign_sk.data(), 64);
    uint16_t nl = (uint16_t)display_name.size();
    f.write((const char*)&nl, 2);
    f.write(display_name.data(), nl);
    return f.good();
}

Identity Identity::load_from_file(const std::string& path) {
    Identity id;
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot open: " + path);
    char magic[8];
    f.read(magic, 8);
    if (std::string(magic, 8) != "P2PID001")
        throw std::runtime_error("Bad identity file");
    f.read((char*)id.sign_pk.data(), 32);
    f.read((char*)id.sign_sk.data(), 64);
    uint16_t nl = 0;
    f.read((char*)&nl, 2);
    if (nl > 0 && nl < 256) {
        id.display_name.resize(nl);
        f.read(id.display_name.data(), nl);
    }
    id.regenerate_ephemeral();
    return id;
}