#pragma once
#include <QObject>
#include <QBluetoothSocket>
#include <QBluetoothServer>
#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothServiceDiscoveryAgent>
#include <QBluetoothLocalDevice>
#include <QUdpSocket>
#include <QString>
#include <QByteArray>
#include <QMap>
#include <QTimer>
#include <vector>
#include <cstdint>
#include <functional>
#include <mutex>

// ─── Режим связи ───────────────────────────────
enum class TransportMode { WIFI, BLUETOOTH };

// ─── UDP транспорт ──────────────────────────────
class UdpTransport : public QObject {
    Q_OBJECT
public:
    explicit UdpTransport(QObject* parent = nullptr);
    bool bind(uint16_t port);
    bool sendTo(const QString& ip, uint16_t port, const QByteArray& data);
    void close();
    uint16_t localPort() const;

signals:
    void dataReceived(const QByteArray& data, const QString& senderIp, uint16_t senderPort);

private:
    QUdpSocket* socket_ = nullptr;
    void onReadyRead();
};

// ─── Bluetooth peer (одно соединение) ───────────
class BTPeer : public QObject {
    Q_OBJECT
public:
    explicit BTPeer(QBluetoothSocket* sock, QObject* parent = nullptr);
    explicit BTPeer(const QBluetoothAddress& addr, QObject* parent = nullptr);

    bool connectToDevice(const QBluetoothAddress& addr,
                         const QBluetoothUuid& serviceUuid);
    bool send(const QByteArray& data);
    void disconnect();
    bool isConnected() const;
    QBluetoothAddress address() const;

signals:
    void dataReceived(const QByteArray& data);
    void connected();
    void disconnected();
    void errorOccurred(const QString& error);

private:
    QBluetoothSocket* socket_ = nullptr;
    bool ownsSocket_ = false;
    QByteArray readBuffer_;

    void onReadyRead();
    void onConnected();
    void onDisconnected();
    void onError(QBluetoothSocket::SocketError err);
    void processBuffer();
};

// ─── Bluetooth relay header ─────────────────────
// [0]     packet type: 0x01=direct, 0x02=relay
// [1]     TTL (hops remaining)
// [2..33] destination public key (32 bytes)
// [34..35] payload length (uint16 LE)
// [36..]  payload

struct RelayHeader {
    uint8_t  type;         // 0x01 direct, 0x02 relay
    uint8_t  ttl;
    uint8_t  dest_pk[32];
    uint16_t payload_len;

    static constexpr size_t SIZE = 36;

    QByteArray serialize() const;
    static RelayHeader deserialize(const QByteArray& data);
};

// ─── Bluetooth Transport + Relay ────────────────
class BTTransport : public QObject {
    Q_OBJECT
public:
    explicit BTTransport(QObject* parent = nullptr);
    ~BTTransport();

    bool startServer(const QBluetoothUuid& serviceUuid);
    void stopServer();

    // Connect to specific device
    BTPeer* connectTo(const QBluetoothAddress& addr);

    // Send direct
    bool sendTo(const QBluetoothAddress& addr, const QByteArray& data);

    // Send with relay (hops through intermediaries)
    bool sendRelay(const uint8_t* dest_pk, const QByteArray& payload,
                   uint8_t maxHops);

    // Set local public key (for relay routing)
    void setLocalPublicKey(const uint8_t* pk);

    // Max relay hops (1-3)
    void setMaxHops(uint8_t hops) { maxHops_ = std::min(hops, (uint8_t)3); }
    uint8_t maxHops() const { return maxHops_; }

    // Discovery
    void startDiscovery(std::function<void()> onFinished = nullptr,
                        std::function<void(const QString&)> onError = nullptr);
    void stopDiscovery();

signals:
    void dataReceived(const QByteArray& data, const QBluetoothAddress& sender);
    void peerConnected(const QBluetoothAddress& addr);
    void peerDisconnected(const QBluetoothAddress& addr);
    void deviceDiscovered(const QString& name, const QBluetoothAddress& addr);

private:
    QBluetoothServer* server_ = nullptr;
    QBluetoothDeviceDiscoveryAgent* discoveryAgent_ = nullptr;
    QMap<QBluetoothAddress, BTPeer*> peers_;
    uint8_t localPk_[32] = {};
    uint8_t maxHops_ = 2;
    QBluetoothUuid serviceUuid_;

    void onNewConnection();
    void onPeerData(BTPeer* peer, const QByteArray& data);
    void handleRelayPacket(BTPeer* sender, const QByteArray& raw);
    void forwardRelay(const QByteArray& raw, BTPeer* exclude);
};

// ─── Unified Transport ──────────────────────────
class Transport : public QObject {
    Q_OBJECT
public:
    explicit Transport(QObject* parent = nullptr);

    void setMode(TransportMode mode);
    TransportMode mode() const { return mode_; }

    // UDP
    UdpTransport* udp() { return &udp_; }

    // Bluetooth
    BTTransport* bt() { return &bt_; }

    void setLocalPublicKey(const uint8_t* pk);

signals:
    void wifiDataReceived(const QByteArray& data, const QString& ip, uint16_t port);
    void btDataReceived(const QByteArray& data, const QBluetoothAddress& sender);

private:
    TransportMode mode_ = TransportMode::WIFI;
    UdpTransport udp_;
    BTTransport bt_;
};