#include "AppController.h"
#include <QDir>
#include <QUuid>
#include <QDateTime>
#include <QBluetoothLocalDevice>

const QBluetoothUuid AppController::BT_SERVICE_UUID(
    QStringLiteral("a1b2c3d4-e5f6-7890-abcd-ef1234567890"));

AppController::AppController(QObject* parent) : QObject(parent) {}

bool AppController::initialize(const QString& dataDir) {
    dataDir_ = dataDir;
    QDir().mkpath(dataDir);

    if (sodium_init() < 0) { emit error("libsodium init failed"); return false; }

    // Identity
    QString idPath = dataDir + "/identity.key";
    try { identity_ = Identity::load_from_file(idPath.toStdString()); }
    catch (...) {
        identity_ = Identity::generate();
        identity_.save_to_file(idPath.toStdString());
    }

    // Storage
    storage_ = new Storage(dataDir + "/messenger.db", this);
    if (!storage_->open()) { emit error("Database open failed"); return false; }

    // Load settings
    QString savedName = storage_->getSetting("display_name", "");
    if (!savedName.isEmpty()) identity_.display_name = savedName.toStdString();

    // Transport
    transport_ = new Transport(this);
    transport_->setLocalPublicKey(identity_.sign_pk.data());

    // Protocol
    protocol_ = new Protocol(identity_, this);

    // Bluetooth relay
    btRelay_ = new BluetoothRelay(*(transport_->bt()), identity_, this);
    uint8_t hops = storage_->getSetting("bt_hops", "2").toUInt();
    btRelay_->setMaxHops(hops);

    // File transfer
    fileTransfer_ = new FileTransfer(*protocol_, *(transport_->udp()),
                                      *storage_, this);

    // Call manager
    callManager_ = new CallManager(*protocol_, *(transport_->udp()), this);

    // Video manager
    videoManager_ = new VideoManager(*protocol_, *(transport_->udp()), this);

    // Load transport mode
    QString mode = storage_->getSetting("transport_mode", "wifi");
    transport_->setMode(mode == "bluetooth" ? TransportMode::BLUETOOTH
                                            : TransportMode::WIFI);

    setupConnections();

    // Bind service port (WiFi)
    transport_->udp()->bind(SERVICE_PORT);

    // Start BT server
    transport_->bt()->startServer(BT_SERVICE_UUID);
    btRelay_->start();

    return true;
}

void AppController::setupConnections() {
    // WiFi data
    connect(transport_, &Transport::wifiDataReceived,
            this, &AppController::onWifiData);

    // BT data
    connect(transport_, &Transport::btDataReceived,
            this, &AppController::onBtData);

    // BT discovery
    connect(transport_->bt(), &BTTransport::deviceDiscovered,
            this, [this](const QString& name, const QBluetoothAddress& addr) {
                emit btDeviceFound(name, addr.toString());
            });

    // File transfer signals
    connect(fileTransfer_, &FileTransfer::fileOffered, this,
            [this](const QString& id, const QString& name, uint64_t size, const QString&) {
                emit fileOffered(id, name, size);
            });
    connect(fileTransfer_, &FileTransfer::transferProgress, this,
            [this](const QString& id, uint32_t chunk, uint32_t total) {
                emit fileProgress(id, total > 0 ? (chunk * 100 / total) : 0);
            });
    connect(fileTransfer_, &FileTransfer::transferCompleted, this,
            &AppController::fileCompleted);

    // Call signals
    connect(callManager_, &CallManager::incomingCall,
            this, [this](const QString& callId, const QString&) {
                emit incomingCall(callId);
            });
    connect(callManager_, &CallManager::callRinging,
            this, [this](const QString& callId) { emit callRinging(callId); });
    connect(callManager_, &CallManager::callStarted,
            this, &AppController::callStarted);
    connect(callManager_, &CallManager::callEnded,
            this, [this](const QString& callId, uint64_t durationMs) {
                // Если видео активно — останавливаем вместе с голосом
                if (videoManager_->isActive())
                    videoManager_->stopVideo();
                emit callEnded(callId, durationMs);
            });
    connect(callManager_, &CallManager::callFailed,
            this, [this](const QString& callId, const QString& reason) {
                emit error("Call failed: " + reason);
                // Сбрасываем состояние UI через callEnded
                emit callEnded(callId, 0);
            });

    // Video signals
    connect(videoManager_, &VideoManager::videoStarted,
            this, &AppController::videoStarted);
    connect(videoManager_, &VideoManager::videoEnded,
            this, &AppController::videoEnded);
    connect(videoManager_, &VideoManager::videoFailed,
            this, [this](const QString& callId, const QString& reason) {
                emit error("Video failed: " + reason);
                // Сбрасываем состояние UI через videoEnded
                emit videoEnded(callId);
            });
}

void AppController::onWifiData(const QByteArray& data,
                                const QString& ip, uint16_t port) {
    if (data.isEmpty()) return;
    PacketType type = (PacketType)(uint8_t)data[0];

    switch (type) {
    case PacketType::HANDSHAKE_INIT: {
        QByteArray resp = protocol_->processHandshakeInit(data);
        if (!resp.isEmpty()) {
            transport_->udp()->sendTo(ip, port, resp);
            peerIp_ = ip;
            peerPort_ = port;
            connected_ = true;
            emit connected(protocol_->peerPublicKey().toHex());
        }
        break;
    }
    case PacketType::HANDSHAKE_RESPONSE:
        if (protocol_->processHandshakeResponse(data)) {
            connected_ = true;
            emit connected(protocol_->peerPublicKey().toHex());
        }
        break;
    case PacketType::MESSAGE: {
        QString text = protocol_->decryptMessage(data);
        if (!text.isEmpty()) {
            // Save to DB
            StoredMessage msg;
            msg.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            msg.peerFingerprint = protocol_->peerPublicKey().toHex();
            msg.text = text;
            msg.outgoing = false;
            msg.timestamp = QDateTime::currentDateTime();
            msg.read = false;
            storage_->saveMessage(msg);
            emit messageReceived(text, protocol_->peerPublicKey().toHex());
        }
        break;
    }
    case PacketType::FILE_OFFER:
        fileTransfer_->handleFileOffer(data, ip, port); break;
    case PacketType::FILE_ACCEPT:
        fileTransfer_->handleFileAccept(data); break;
    case PacketType::FILE_REJECT:
        fileTransfer_->handleFileReject(data); break;
    case PacketType::FILE_CHUNK:
        fileTransfer_->handleFileChunk(data); break;
    case PacketType::FILE_DONE:
        fileTransfer_->handleFileDone(data); break;
    case PacketType::CALL_OFFER:
        callManager_->handleCallOffer(data, ip, port); break;
    case PacketType::CALL_ANSWER:
        callManager_->handleCallAnswer(data); break;
    case PacketType::CALL_HANGUP:
        callManager_->handleCallHangup(data); break;
    case PacketType::VIDEO_OFFER: {
        // Auto-accept pending audio call so video calls also have audio
        QString pendingCallId = callManager_->pendingCallId();
        if (!pendingCallId.isEmpty()) {
            callManager_->acceptCall(pendingCallId);
        }
        videoManager_->handleVideoOffer(data, ip, port);
        break;
    }
    case PacketType::VIDEO_ANSWER:
        videoManager_->handleVideoAnswer(data); break;
    // VIDEO_FRAME не обрабатывается здесь — видео идёт через
    // отдельный UDP-сокет videoTransport_ внутри VideoManager (порты 50070/50071)
    // AUDIO_FRAME не обрабатывается здесь — аудио идёт через
    // отдельный UDP-сокет audioTransport_ внутри CallManager (порты 50060/50061)
    case PacketType::DISCOVERY_REQ: {
        // После parsePacket: payload = [sign_pk(32)][nonce(32)]
        PacketType t2; QByteArray payload2;
        if (!Protocol::parsePacket(data, t2, payload2) || payload2.size() < 64) break;
        QByteArray nonce = payload2.mid(32, 32);
        QByteArray resp = protocol_->buildDiscoveryResponse(nonce);
        transport_->udp()->sendTo(ip, port, resp);
        break;
    }
    case PacketType::DISCOVERY_RESP: {
        // После parsePacket: payload = [sign_pk(32)][nonce(32)][sig(64)]
        PacketType t2; QByteArray payload2;
        if (!Protocol::parsePacket(data, t2, payload2) || payload2.size() < 96) break;
        // Формируем fingerprint из первых 8 байт sign_pk
        QString fp;
        for (int i = 0; i < 8; i++) {
            if (i) fp += ":";
            fp += QString("%1").arg((uint8_t)payload2[i], 2, 16, QChar('0'));
        }
        emit peerDiscovered(ip, fp);
        break;
    }
    default: break;
    }
}

void AppController::onBtData(const QByteArray& data,
                              const QBluetoothAddress& sender) {
    // Same packet handling as WiFi
    onWifiData(data, sender.toString(), 0);
}

// ─── Public API ─────────────────────────────────

void AppController::setTransportMode(TransportMode mode) {
    transport_->setMode(mode);
    storage_->setSetting("transport_mode",
                         mode == TransportMode::BLUETOOTH ? "bluetooth" : "wifi");
}

TransportMode AppController::transportMode() const {
    return transport_->mode();
}

void AppController::setBluetoothHops(uint8_t hops) {
    btRelay_->setMaxHops(hops);
    storage_->setSetting("bt_hops", QString::number(hops));
}

uint8_t AppController::bluetoothHops() const { return btRelay_->maxHops(); }

void AppController::setDisplayName(const QString& name) {
    identity_.display_name = name.toStdString();
    identity_.save_to_file((dataDir_ + "/identity.key").toStdString());
    storage_->setSetting("display_name", name);
}

QString AppController::displayName() const {
    return QString::fromStdString(identity_.display_name);
}

bool AppController::connectToPeer(const QString& address) {
    if (transport_->mode() == TransportMode::WIFI) {
        peerIp_ = address;
        peerPort_ = SERVICE_PORT;
        QByteArray init = protocol_->buildHandshakeInit();
        return transport_->udp()->sendTo(address, SERVICE_PORT, init);
    } else {
        QBluetoothAddress btAddr(address);
        transport_->bt()->connectTo(btAddr);
        return true;
    }
}

bool AppController::listenForConnections() {
    // Already listening on service port
    return true;
}

void AppController::disconnect() {
    connected_ = false;
    peerIp_.clear();
    peerPort_ = 0;
    emit disconnected();
}

bool AppController::isConnected() const { return connected_; }

void AppController::sendMessage(const QString& text) {
    if (!connected_ || !protocol_->isAuthenticated()) return;

    QByteArray pkt = protocol_->encryptMessage(text);
    if (transport_->mode() == TransportMode::WIFI) {
        transport_->udp()->sendTo(peerIp_, peerPort_, pkt);
    } else {
        btRelay_->sendTo(
            (const uint8_t*)protocol_->peerPublicKey().constData(), pkt);
    }

    StoredMessage msg;
    msg.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    msg.peerFingerprint = protocol_->peerPublicKey().toHex();
    msg.text = text;
    msg.outgoing = true;
    msg.timestamp = QDateTime::currentDateTime();
    msg.read = true;
    storage_->saveMessage(msg);

    emit messageSent(text);
}

QString AppController::sendFile(const QString& filePath) {
    if (!connected_) return {};
    return fileTransfer_->sendFile(filePath, peerIp_, peerPort_);
}

void AppController::acceptFile(const QString& id, const QString& savePath) {
    fileTransfer_->acceptTransfer(id, savePath);
}

void AppController::rejectFile(const QString& id) {
    fileTransfer_->rejectTransfer(id, "Rejected");
}

QString AppController::startCall() {
    if (!connected_) return {};
    return callManager_->callPeer(peerIp_, peerPort_);
}

void AppController::acceptCall(const QString& callId) {
    callManager_->acceptCall(callId);
}

void AppController::rejectCall(const QString& callId) {
    callManager_->rejectCall(callId);
}

void AppController::hangupCall() { callManager_->hangup(); }
void AppController::setCallMuted(bool m) { callManager_->setMuted(m); }

QString AppController::startVideo() {
    if (!connected_) return {};
    // Видеозвонок включает и видео, и голос. Если голосовой звонок
    // ещё не активен — инициируем его, чтобы микрофон тоже работал.
    if (!callManager_->inCall()) {
        callManager_->callPeer(peerIp_, peerPort_);
    }
    QString callId = "video-" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    return videoManager_->startVideo(callId, peerIp_, peerPort_);
}

void AppController::stopVideo() {
    videoManager_->stopVideo();
}

bool AppController::isVideoActive() const {
    return videoManager_->isActive();
}

void AppController::scanNetwork(const QString& subnet) {
    QByteArray pkt = protocol_->buildDiscoveryRequest();

    // Отправляем пакетами по 20 адресов через QTimer чтобы не блокировать event loop
    auto* counter = new int(1);
    auto* timer = new QTimer(this);
    timer->setInterval(5); // 5мс между пакетами

    connect(timer, &QTimer::timeout, this, [this, subnet, pkt, counter, timer]() {
        int end = std::min(*counter + 20, 255);
        for (int i = *counter; i < end; i++) {
            QString ip = subnet + "." + QString::number(i);
            transport_->udp()->sendTo(ip, SERVICE_PORT, pkt);
        }
        *counter = end;
        if (*counter >= 255) {
            timer->stop();
            timer->deleteLater();
            delete counter;
            emit scanFinished();
        }
    });

    timer->start();
}

void AppController::scanBluetooth() {
    // Делаем устройство видимым для обнаружения
    QBluetoothLocalDevice localDevice;
    if (localDevice.isValid()) {
        localDevice.setHostMode(QBluetoothLocalDevice::HostDiscoverable);
    }

    transport_->bt()->startDiscovery(
        [this]() { emit scanFinished(); },           // finished
        [this](const QString& err) { emit error("BT scan error: " + err); } // error
    );
}