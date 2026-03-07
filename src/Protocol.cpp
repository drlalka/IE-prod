#include "Protocol.h"
#include <cstring>
#include <QDateTime>

Protocol::Protocol(Identity& identity, QObject* parent)
    : QObject(parent), id_(identity) {}

QByteArray Protocol::makePacket(PacketType type, const QByteArray& payload) {
    QByteArray pkt;
    pkt.append((char)type);
    pkt.append(payload);
    return pkt;
}

bool Protocol::parsePacket(const QByteArray& raw, PacketType& type, QByteArray& payload) {
    if (raw.isEmpty()) return false;
    type = (PacketType)(uint8_t)raw[0];
    payload = raw.mid(1);
    return true;
}

// ─── Handshake ──────────────────────────────────

QByteArray Protocol::buildHandshakeInit() {
    id_.regenerate_ephemeral();
    auto sig = id_.sign(id_.kx_pk.data(), 32);

    QByteArray payload(32 + 32 + 64, 0);
    std::memcpy(payload.data(),      id_.sign_pk.data(), 32);
    std::memcpy(payload.data() + 32, id_.kx_pk.data(),   32);
    std::memcpy(payload.data() + 64, sig.data(),         64);

    return makePacket(PacketType::HANDSHAKE_INIT, payload);
}

QByteArray Protocol::processHandshakeInit(const QByteArray& data) {
    PacketType type; QByteArray payload;
    if (!parsePacket(data, type, payload) || type != PacketType::HANDSHAKE_INIT
        || payload.size() < 128)
        return {};

    auto* peerSPK = (const uint8_t*)payload.constData();
    auto* peerKXPK = (const uint8_t*)payload.constData() + 32;
    auto* peerSig  = (const uint8_t*)payload.constData() + 64;

    if (!Identity::verify(peerKXPK, 32, peerSig, 64, peerSPK))
        return {};

    std::memcpy(peerSignPk_, peerSPK, 32);

    id_.regenerate_ephemeral();
    auto sig = id_.sign(id_.kx_pk.data(), 32);

    QByteArray resp(32 + 32 + 64, 0);
    std::memcpy(resp.data(),      id_.sign_pk.data(), 32);
    std::memcpy(resp.data() + 32, id_.kx_pk.data(),   32);
    std::memcpy(resp.data() + 64, sig.data(),         64);

    id_.compute_session_key(peerKXPK);
    authenticated_ = true;

    return makePacket(PacketType::HANDSHAKE_RESPONSE, resp);
}

bool Protocol::processHandshakeResponse(const QByteArray& data) {
    PacketType type; QByteArray payload;
    if (!parsePacket(data, type, payload) || type != PacketType::HANDSHAKE_RESPONSE
        || payload.size() < 128)
        return false;

    auto* peerSPK  = (const uint8_t*)payload.constData();
    auto* peerKXPK = (const uint8_t*)payload.constData() + 32;
    auto* peerSig  = (const uint8_t*)payload.constData() + 64;

    if (!Identity::verify(peerKXPK, 32, peerSig, 64, peerSPK))
        return false;

    std::memcpy(peerSignPk_, peerSPK, 32);
    id_.compute_session_key(peerKXPK);
    authenticated_ = true;
    return true;
}

// ─── Messages ───────────────────────────────────

QByteArray Protocol::encryptMessage(const QString& text) {
    if (!id_.has_session) return {};
    QByteArray utf8 = text.toUtf8();
    auto enc = Crypto::encrypt((const uint8_t*)utf8.constData(), utf8.size(),
                                id_.session_key.data());
    return makePacket(PacketType::MESSAGE,
                      QByteArray((const char*)enc.data(), enc.size()));
}

QString Protocol::decryptMessage(const QByteArray& data) {
    PacketType type; QByteArray payload;
    if (!parsePacket(data, type, payload) || type != PacketType::MESSAGE) return {};

    auto dec = Crypto::decrypt((const uint8_t*)payload.constData(), payload.size(),
                                id_.session_key.data());
    if (dec.empty()) return {};
    return QString::fromUtf8((const char*)dec.data(), dec.size());
}

// ─── File Transfer ──────────────────────────────

QByteArray Protocol::buildFileOffer(const QString& filename, uint64_t size,
                                     const QByteArray& hash, uint32_t chunkSize,
                                     uint32_t totalChunks, uint16_t tcpPort) {
    QByteArray payload;
    QByteArray nameUtf8 = filename.toUtf8();
    uint16_t nameLen = (uint16_t)nameUtf8.size();
    payload.append((const char*)&nameLen, 2);
    payload.append(nameUtf8);
    payload.append((const char*)&size, 8);
    payload.append(hash);
    payload.append((const char*)&chunkSize, 4);
    payload.append((const char*)&totalChunks, 4);
    payload.append((const char*)&tcpPort, 2); // новый хвост: TCP порт для надёжной передачи

    auto enc = Crypto::encrypt((const uint8_t*)payload.constData(), payload.size(),
                                id_.session_key.data());
    return makePacket(PacketType::FILE_OFFER,
                      QByteArray((const char*)enc.data(), (qsizetype)enc.size()));
}

QByteArray Protocol::buildFileChunk(uint32_t seq, const QByteArray& data,
                                     const QByteArray& hash, bool isLast) {
    QByteArray payload;
    payload.append((const char*)&seq, 4);
    uint32_t dlen = (uint32_t)data.size();
    payload.append((const char*)&dlen, 4);
    payload.append(data);
    payload.append(hash);
    payload.append(isLast ? '\x01' : '\x00');

    auto enc = Crypto::encrypt((const uint8_t*)payload.constData(), payload.size(),
                                id_.session_key.data());
    return makePacket(PacketType::FILE_CHUNK,
                      QByteArray((const char*)enc.data(), enc.size()));
}

QByteArray Protocol::buildFileAccept(uint32_t startChunk) {
    QByteArray payload((const char*)&startChunk, 4);
    auto enc = Crypto::encrypt((const uint8_t*)payload.constData(), payload.size(),
                                id_.session_key.data());
    return makePacket(PacketType::FILE_ACCEPT,
                      QByteArray((const char*)enc.data(), enc.size()));
}

QByteArray Protocol::buildFileReject(const QString& reason) {
    QByteArray payload = reason.toUtf8();
    auto enc = Crypto::encrypt((const uint8_t*)payload.constData(), payload.size(),
                                id_.session_key.data());
    return makePacket(PacketType::FILE_REJECT,
                      QByteArray((const char*)enc.data(), enc.size()));
}

QByteArray Protocol::buildFileDone(bool verified, const QByteArray& hash) {
    QByteArray payload;
    payload.append(verified ? '\x01' : '\x00');
    payload.append(hash);
    auto enc = Crypto::encrypt((const uint8_t*)payload.constData(), payload.size(),
                                id_.session_key.data());
    return makePacket(PacketType::FILE_DONE,
                      QByteArray((const char*)enc.data(), enc.size()));
}

// ─── Calls ──────────────────────────────────────

QByteArray Protocol::buildCallOffer(uint32_t audioPort) {
    QByteArray payload((const char*)&audioPort, 4);
    auto enc = Crypto::encrypt((const uint8_t*)payload.constData(), payload.size(),
                                id_.session_key.data());
    return makePacket(PacketType::CALL_OFFER,
                      QByteArray((const char*)enc.data(), enc.size()));
}

QByteArray Protocol::buildCallAnswer(bool accepted, uint32_t audioPort) {
    QByteArray payload;
    payload.append(accepted ? '\x01' : '\x00');
    payload.append((const char*)&audioPort, 4);
    auto enc = Crypto::encrypt((const uint8_t*)payload.constData(), payload.size(),
                                id_.session_key.data());
    return makePacket(PacketType::CALL_ANSWER,
                      QByteArray((const char*)enc.data(), enc.size()));
}

QByteArray Protocol::buildCallHangup() {
    QByteArray payload(1, '\x00');
    auto enc = Crypto::encrypt((const uint8_t*)payload.constData(), payload.size(),
                                id_.session_key.data());
    return makePacket(PacketType::CALL_HANGUP,
                      QByteArray((const char*)enc.data(), enc.size()));
}

QByteArray Protocol::buildAudioFrame(uint32_t seq, const QByteArray& opusData) {
    QByteArray payload;
    payload.append((const char*)&seq, 4);
    payload.append(opusData);
    // Audio frames encrypted but no packet-type wrapping overhead
    auto enc = Crypto::encrypt((const uint8_t*)payload.constData(), payload.size(),
                                id_.session_key.data());
    return makePacket(PacketType::AUDIO_FRAME,
                      QByteArray((const char*)enc.data(), enc.size()));
}

// ─── Discovery ──────────────────────────────────

QByteArray Protocol::buildDiscoveryRequest() {
    auto nonce = Crypto::random_bytes(32);
    QByteArray payload;
    payload.append((const char*)id_.sign_pk.data(), 32);
    payload.append((const char*)nonce.data(), 32);
    return makePacket(PacketType::DISCOVERY_REQ, payload);
}

QByteArray Protocol::buildDiscoveryResponse(const QByteArray& nonce) {
    QByteArray payload;
    payload.append((const char*)id_.sign_pk.data(), 32);
    payload.append(nonce);
    auto sig = id_.sign((const uint8_t*)nonce.constData(), nonce.size());
    payload.append((const char*)sig.data(), 64);
    return makePacket(PacketType::DISCOVERY_RESP, payload);
}