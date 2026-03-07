#pragma once
#include "Identity.h"
#include "Crypto.h"
#include "Transport.h"
#include <QObject>
#include <QString>
#include <QByteArray>
#include <functional>

enum class PacketType : uint8_t {
    HANDSHAKE_INIT     = 0x01,
    HANDSHAKE_RESPONSE = 0x02,
    MESSAGE            = 0x10,
    MESSAGE_ACK        = 0x11,
    FILE_OFFER         = 0x20,
    FILE_ACCEPT        = 0x21,
    FILE_REJECT        = 0x22,
    FILE_CHUNK         = 0x23,
    FILE_DONE          = 0x24,
    CALL_OFFER         = 0x30,
    CALL_ANSWER        = 0x31,
    CALL_HANGUP        = 0x32,
    AUDIO_FRAME        = 0x33,
    VIDEO_OFFER        = 0x34,
    VIDEO_ANSWER       = 0x35,
    VIDEO_FRAME        = 0x36,
    DISCOVERY_REQ      = 0xD0,
    DISCOVERY_RESP     = 0xD1,
    TYPING             = 0xE0,
};

class Protocol : public QObject {
    Q_OBJECT
public:
    Protocol(Identity& identity, QObject* parent = nullptr);

    // Handshake
    QByteArray buildHandshakeInit();
    QByteArray processHandshakeInit(const QByteArray& data);
    bool processHandshakeResponse(const QByteArray& data);

    // Messages
    QByteArray encryptMessage(const QString& text);
    QString decryptMessage(const QByteArray& data);

    // File transfer
    QByteArray buildFileOffer(const QString& filename, uint64_t size,
                               const QByteArray& hash, uint32_t chunkSize,
                               uint32_t totalChunks, uint16_t tcpPort = 0);
    QByteArray buildFileChunk(uint32_t seq, const QByteArray& data,
                               const QByteArray& hash, bool isLast);
    QByteArray buildFileAccept(uint32_t startChunk = 0);
    QByteArray buildFileReject(const QString& reason);
    QByteArray buildFileDone(bool verified, const QByteArray& hash);

    // Calls
    QByteArray buildCallOffer(uint32_t audioPort);
    QByteArray buildCallAnswer(bool accepted, uint32_t audioPort);
    QByteArray buildCallHangup();
    QByteArray buildAudioFrame(uint32_t seq, const QByteArray& opusData);

    // Discovery
    QByteArray buildDiscoveryRequest();
    QByteArray buildDiscoveryResponse(const QByteArray& nonce);

    // Helpers
    static QByteArray makePacket(PacketType type, const QByteArray& payload);
    static bool parsePacket(const QByteArray& raw, PacketType& type, QByteArray& payload);

    bool isAuthenticated() const { return authenticated_; }
    QByteArray peerPublicKey() const { return QByteArray((const char*)peerSignPk_, 32); }
    QByteArray sessionKey() const { return QByteArray((const char*)id_.session_key.data(), 32); }

private:
    Identity& id_;
    uint8_t peerSignPk_[32] = {};
    bool authenticated_ = false;
};