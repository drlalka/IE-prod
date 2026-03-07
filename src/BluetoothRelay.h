#pragma once
#include "Transport.h"
#include "Identity.h"
#include "Crypto.h"
#include <QObject>
#include <QMap>
#include <QTimer>

// Manages Bluetooth mesh relay:
// - Maintains connections to nearby BT peers
// - Routes encrypted messages through up to maxHops intermediaries
// - Each hop decrements TTL; drops at 0
// - Deduplication by packet hash

class BluetoothRelay : public QObject {
    Q_OBJECT
public:
    explicit BluetoothRelay(BTTransport& bt, Identity& identity,
                            QObject* parent = nullptr);

    void setMaxHops(uint8_t hops);
    uint8_t maxHops() const { return maxHops_; }

    // Send data to destination identified by public key
    bool sendTo(const uint8_t* destPk, const QByteArray& data);

    // Start/stop relay service
    void start();
    void stop();

    signals:
        void messageReceived(const QByteArray& data, const QByteArray& senderPk);

private:
    BTTransport& bt_;
    Identity& identity_;
    uint8_t maxHops_ = 2;

    // Deduplication: hash → timestamp
    QMap<QByteArray, qint64> seenPackets_;
    QTimer cleanupTimer_;

    bool isDuplicate(const QByteArray& packet);
    void cleanupSeen();

    void onBtData(const QByteArray& data, const QBluetoothAddress& sender);
};