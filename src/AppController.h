#pragma once
#include "Identity.h"
#include "Crypto.h"
#include "Transport.h"
#include "Protocol.h"
#include "Storage.h"
#include "BluetoothRelay.h"
#include "FileTransfer.h"
#include "CallManager.h"
#include "VideoManager.h"
#include <QObject>
#include <QString>
#include <QBluetoothUuid>

class AppController : public QObject {
    Q_OBJECT
public:
    static constexpr uint16_t SERVICE_PORT = 50051;
    static const QBluetoothUuid BT_SERVICE_UUID;

    explicit AppController(QObject* parent = nullptr);

    bool initialize(const QString& dataDir);

    // Settings
    void setTransportMode(TransportMode mode);
    TransportMode transportMode() const;
    void setBluetoothHops(uint8_t hops);
    uint8_t bluetoothHops() const;
    void setDisplayName(const QString& name);
    QString displayName() const;

    // Connection
    bool connectToPeer(const QString& address); // IP or BT address
    bool listenForConnections();
    void disconnect();
    bool isConnected() const;

    // Messaging
    void sendMessage(const QString& text);

    // Files
    QString sendFile(const QString& filePath);
    void acceptFile(const QString& transferId, const QString& savePath);
    void rejectFile(const QString& transferId);

    // Calls
    QString startCall();
    void acceptCall(const QString& callId);
    void rejectCall(const QString& callId);
    void hangupCall();
    void setCallMuted(bool muted);

    // Video
    QString startVideo();
    void stopVideo();
    bool isVideoActive() const;
    VideoManager* videoManager() { return videoManager_; }

    // Discovery
    void scanNetwork(const QString& subnet);
    void scanBluetooth();

    // Access
    Identity& identity() { return identity_; }
    Storage& storage() { return *storage_; }
    QString fingerprint() const { return QString::fromStdString(identity_.fingerprint()); }

signals:
    void connected(const QString& peerFingerprint);
    void disconnected();
    void messageReceived(const QString& text, const QString& peerFp);
    void messageSent(const QString& text);
    void fileOffered(const QString& id, const QString& name, uint64_t size);
    void fileProgress(const QString& id, int percent);
    void fileCompleted(const QString& id, const QString& path);
    void incomingCall(const QString& callId);
    void callRinging(const QString& callId);   // исходящий — ждём ответа пира
    void callStarted(const QString& callId);
    void callEnded(const QString& callId, uint64_t durationMs);
    void videoStarted(const QString& callId);
    void videoEnded(const QString& callId);
    void peerDiscovered(const QString& ip, const QString& fingerprint);
    void btDeviceFound(const QString& name, const QString& address);
    void scanFinished();   // WiFi или BT сканирование завершено
    void error(const QString& msg);

private:
    Identity identity_;
    QString dataDir_;
    Storage* storage_ = nullptr;
    Transport* transport_ = nullptr;
    Protocol* protocol_ = nullptr;
    BluetoothRelay* btRelay_ = nullptr;
    FileTransfer* fileTransfer_ = nullptr;
    CallManager* callManager_ = nullptr;
    VideoManager* videoManager_ = nullptr;

    QString peerIp_;
    uint16_t peerPort_ = 0;
    bool connected_ = false;

    void setupConnections();
    void onWifiData(const QByteArray& data, const QString& ip, uint16_t port);
    void onBtData(const QByteArray& data, const QBluetoothAddress& sender);
};