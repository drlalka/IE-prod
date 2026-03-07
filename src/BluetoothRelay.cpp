#include "BluetoothRelay.h"
#include <QDateTime>
#include <cstring>

BluetoothRelay::BluetoothRelay(BTTransport& bt, Identity& identity, QObject* parent)
    : QObject(parent), bt_(bt), identity_(identity)
{
    connect(&bt_, &BTTransport::dataReceived, this, &BluetoothRelay::onBtData);
    connect(&cleanupTimer_, &QTimer::timeout, this, &BluetoothRelay::cleanupSeen);
}

void BluetoothRelay::setMaxHops(uint8_t hops) {
    maxHops_ = std::clamp(hops, (uint8_t)1, (uint8_t)3);
    bt_.setMaxHops(maxHops_);
}

bool BluetoothRelay::sendTo(const uint8_t* destPk, const QByteArray& data) {
    auto encrypted = Crypto::encrypt(
        (const uint8_t*)data.constData(), data.size(),
        identity_.session_key.data());
    QByteArray payload((const char*)encrypted.data(), encrypted.size());
    return bt_.sendRelay(destPk, payload, maxHops_);
}

void BluetoothRelay::start() {
    cleanupTimer_.start(30000);
}

void BluetoothRelay::stop() {
    cleanupTimer_.stop();
}

void BluetoothRelay::onBtData(const QByteArray& data,
                                const QBluetoothAddress& sender) {
    if (isDuplicate(data)) return;

    auto decrypted = Crypto::decrypt(
        (const uint8_t*)data.constData(), data.size(),
        identity_.session_key.data());

    if (!decrypted.empty()) {
        QByteArray msg((const char*)decrypted.data(), decrypted.size());
        // Sender pk is embedded by the sending side (first 32 bytes)
        QByteArray senderPk = msg.left(32);
        QByteArray content = msg.mid(32);
        emit messageReceived(content, senderPk);
    }
    // If decryption failed — it's a relay packet, BTTransport handles forwarding
}

bool BluetoothRelay::isDuplicate(const QByteArray& packet) {
    auto hash = Crypto::hash_blake2b(
        (const uint8_t*)packet.constData(), packet.size(), 16);
    QByteArray key((const char*)hash.data(), hash.size());

    if (seenPackets_.contains(key)) return true;

    seenPackets_[key] = QDateTime::currentMSecsSinceEpoch();
    return false;
}

void BluetoothRelay::cleanupSeen() {
    qint64 cutoff = QDateTime::currentMSecsSinceEpoch() - 60000; // 60s
    for (auto it = seenPackets_.begin(); it != seenPackets_.end();) {
        if (it.value() < cutoff) it = seenPackets_.erase(it);
        else ++it;
    }
}