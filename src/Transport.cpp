#include "Transport.h"
#include <QNetworkDatagram>
#include <QDataStream>
#include <cstring>
#include <algorithm>

// ═══════════════════════════════════════════════
//  UdpTransport
// ════════════════════════════════════���══════════

UdpTransport::UdpTransport(QObject* parent) : QObject(parent) {}

bool UdpTransport::bind(uint16_t port) {
    if (socket_) { socket_->close(); delete socket_; }
    socket_ = new QUdpSocket(this);
    connect(socket_, &QUdpSocket::readyRead, this, &UdpTransport::onReadyRead);
    return socket_->bind(QHostAddress::Any, port, QAbstractSocket::ShareAddress);
}

bool UdpTransport::sendTo(const QString& ip, uint16_t port, const QByteArray& data) {
    if (!socket_) return false;
    return socket_->writeDatagram(data, QHostAddress(ip), port) == data.size();
}

void UdpTransport::close() {
    if (socket_) { socket_->close(); delete socket_; socket_ = nullptr; }
}

uint16_t UdpTransport::localPort() const {
    return socket_ ? socket_->localPort() : 0;
}

void UdpTransport::onReadyRead() {
    while (socket_->hasPendingDatagrams()) {
        QNetworkDatagram dg = socket_->receiveDatagram();
        emit dataReceived(dg.data(),
                          dg.senderAddress().toString().remove("::ffff:"),
                          dg.senderPort());
    }
}

// ═════════════════════════════��═════════════════
//  BTPeer
// ═══════════════════════════════════════════════

BTPeer::BTPeer(QBluetoothSocket* sock, QObject* parent)
    : QObject(parent), socket_(sock), ownsSocket_(false)
{
    connect(socket_, &QBluetoothSocket::readyRead, this, &BTPeer::onReadyRead);
    connect(socket_, &QBluetoothSocket::disconnected, this, &BTPeer::onDisconnected);
}

BTPeer::BTPeer(const QBluetoothAddress& addr, QObject* parent)
    : QObject(parent), ownsSocket_(true)
{
    socket_ = new QBluetoothSocket(QBluetoothServiceInfo::RfcommProtocol, this);
    connect(socket_, &QBluetoothSocket::readyRead, this, &BTPeer::onReadyRead);
    connect(socket_, &QBluetoothSocket::connected, this, &BTPeer::onConnected);
    connect(socket_, &QBluetoothSocket::disconnected, this, &BTPeer::onDisconnected);
    connect(socket_, &QBluetoothSocket::errorOccurred, this, &BTPeer::onError);
}

bool BTPeer::connectToDevice(const QBluetoothAddress& addr,
                              const QBluetoothUuid& serviceUuid) {
    if (!socket_) return false;
    socket_->connectToService(addr, serviceUuid);
    return true;
}

bool BTPeer::send(const QByteArray& data) {
    if (!socket_ || socket_->state() != QBluetoothSocket::SocketState::ConnectedState)
        return false;

    // Length-prefix framing: [uint32 LE length][data]
    uint32_t len = (uint32_t)data.size();
    QByteArray frame;
    frame.append((const char*)&len, 4);
    frame.append(data);
    return socket_->write(frame) == frame.size();
}

void BTPeer::disconnect() {
    if (socket_) socket_->disconnectFromService();
}

bool BTPeer::isConnected() const {
    return socket_ && socket_->state() == QBluetoothSocket::SocketState::ConnectedState;
}

QBluetoothAddress BTPeer::address() const {
    return socket_ ? socket_->peerAddress() : QBluetoothAddress();
}

void BTPeer::onReadyRead() {
    readBuffer_.append(socket_->readAll());
    processBuffer();
}

void BTPeer::processBuffer() {
    while (readBuffer_.size() >= 4) {
        uint32_t len;
        std::memcpy(&len, readBuffer_.constData(), 4);
        if (len > 1048576) { // 1MB max
            readBuffer_.clear();
            return;
        }
        if ((uint32_t)readBuffer_.size() < 4 + len) return; // incomplete

        QByteArray payload = readBuffer_.mid(4, len);
        readBuffer_.remove(0, 4 + len);
        emit dataReceived(payload);
    }
}

void BTPeer::onConnected() { emit connected(); }
void BTPeer::onDisconnected() { emit disconnected(); }
void BTPeer::onError(QBluetoothSocket::SocketError err) {
    emit errorOccurred(socket_->errorString());
}

// ═══════════════════════════════════════════════
//  RelayHeader
// ═══════════════════════════════════════════════

QByteArray RelayHeader::serialize() const {
    QByteArray out(SIZE + payload_len, 0);
    out[0] = (char)type;
    out[1] = (char)ttl;
    std::memcpy(out.data() + 2, dest_pk, 32);
    std::memcpy(out.data() + 34, &payload_len, 2);
    return out.left(SIZE); // payload appended separately
}

RelayHeader RelayHeader::deserialize(const QByteArray& data) {
    RelayHeader h{};
    if (data.size() < (int)SIZE) return h;
    h.type = (uint8_t)data[0];
    h.ttl  = (uint8_t)data[1];
    std::memcpy(h.dest_pk, data.constData() + 2, 32);
    std::memcpy(&h.payload_len, data.constData() + 34, 2);
    return h;
}

// ═══════════════════════════════════════════════
//  BTTransport
// ═══════════════════════════════════════════════

BTTransport::BTTransport(QObject* parent) : QObject(parent) {}

BTTransport::~BTTransport() { stopServer(); stopDiscovery(); }

bool BTTransport::startServer(const QBluetoothUuid& serviceUuid) {
    serviceUuid_ = serviceUuid;
    server_ = new QBluetoothServer(QBluetoothServiceInfo::RfcommProtocol, this);
    connect(server_, &QBluetoothServer::newConnection,
            this, &BTTransport::onNewConnection);

    if (!server_->listen(QBluetoothAddress(), 0)) return false;

    // Register SDP service
    QBluetoothServiceInfo serviceInfo;
    serviceInfo.setAttribute(QBluetoothServiceInfo::ServiceName,
                             QStringLiteral("P2PMessenger"));
    serviceInfo.setAttribute(QBluetoothServiceInfo::ServiceDescription,
                             QStringLiteral("P2P Encrypted Messenger"));
    serviceInfo.setAttribute(QBluetoothServiceInfo::ServiceProvider,
                             QStringLiteral("p2p"));
    serviceInfo.setServiceUuid(serviceUuid);

    QBluetoothServiceInfo::Sequence publicBrowse;
    publicBrowse << QVariant::fromValue(
        QBluetoothUuid(QBluetoothUuid::ServiceClassUuid::PublicBrowseGroup));
    serviceInfo.setAttribute(QBluetoothServiceInfo::BrowseGroupList, publicBrowse);

    QBluetoothServiceInfo::Sequence protocolDescriptorList;
    QBluetoothServiceInfo::Sequence protocol;
    protocol << QVariant::fromValue(
        QBluetoothUuid(QBluetoothUuid::ProtocolUuid::L2cap));
    protocolDescriptorList.append(QVariant::fromValue(protocol));
    protocol.clear();
    protocol << QVariant::fromValue(
        QBluetoothUuid(QBluetoothUuid::ProtocolUuid::Rfcomm))
             << QVariant::fromValue(quint8(server_->serverPort()));
    protocolDescriptorList.append(QVariant::fromValue(protocol));
    serviceInfo.setAttribute(QBluetoothServiceInfo::ProtocolDescriptorList,
                             protocolDescriptorList);

    serviceInfo.registerService();
    return true;
}

void BTTransport::stopServer() {
    for (auto* p : peers_) { p->disconnect(); p->deleteLater(); }
    peers_.clear();
    if (server_) { server_->close(); delete server_; server_ = nullptr; }
}

BTPeer* BTTransport::connectTo(const QBluetoothAddress& addr) {
    if (peers_.contains(addr)) return peers_[addr];

    auto* peer = new BTPeer(addr, this);
    peers_[addr] = peer;

    connect(peer, &BTPeer::dataReceived, this,
            [this, peer](const QByteArray& data) { onPeerData(peer, data); });
    connect(peer, &BTPeer::connected, this,
            [this, addr]() { emit peerConnected(addr); });
    connect(peer, &BTPeer::disconnected, this,
            [this, peer]() {
                auto addr = peer->address();
                peers_.remove(addr);
                emit peerDisconnected(addr);
                peer->deleteLater();
            });

    peer->connectToDevice(addr, serviceUuid_);
    return peer;
}

bool BTTransport::sendTo(const QBluetoothAddress& addr, const QByteArray& data) {
    auto it = peers_.find(addr);
    if (it == peers_.end()) return false;

    // Direct packet
    RelayHeader h{};
    h.type = 0x01;
    h.ttl = 0;
    h.payload_len = (uint16_t)data.size();

    QByteArray pkt = h.serialize();
    pkt.append(data);
    return (*it)->send(pkt);
}

bool BTTransport::sendRelay(const uint8_t* dest_pk, const QByteArray& payload,
                             uint8_t maxHops) {
    // Is destination directly connected?
    // We don't know BT address → pk mapping here,
    // so we broadcast to all peers with TTL
    RelayHeader h{};
    h.type = 0x02; // relay
    h.ttl = std::min(maxHops, maxHops_);
    std::memcpy(h.dest_pk, dest_pk, 32);
    h.payload_len = (uint16_t)payload.size();

    QByteArray pkt = h.serialize();
    pkt.append(payload);

    bool sent = false;
    for (auto* peer : peers_) {
        if (peer->isConnected()) {
            peer->send(pkt);
            sent = true;
        }
    }
    return sent;
}

void BTTransport::setLocalPublicKey(const uint8_t* pk) {
    std::memcpy(localPk_, pk, 32);
}

void BTTransport::startDiscovery(std::function<void()> onFinished,
                                  std::function<void(const QString&)> onError) {
    if (discoveryAgent_) {
        discoveryAgent_->stop();
        delete discoveryAgent_;
    }
    discoveryAgent_ = new QBluetoothDeviceDiscoveryAgent(this);
    discoveryAgent_->setLowEnergyDiscoveryTimeout(15000);

    connect(discoveryAgent_, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered,
            this, [this](const QBluetoothDeviceInfo& info) {
                // Показываем только устройства с нашим UUID сервиса
                // или все Classic-устройства (UUID ещё неизвестен до подключения)
                if (!info.name().isEmpty()) {
                    emit deviceDiscovered(info.name(), info.address());
                }
            });

    connect(discoveryAgent_, &QBluetoothDeviceDiscoveryAgent::finished,
            this, [onFinished]() {
                if (onFinished) onFinished();
            });

    connect(discoveryAgent_, &QBluetoothDeviceDiscoveryAgent::errorOccurred,
            this, [this, onError](QBluetoothDeviceDiscoveryAgent::Error err) {
                Q_UNUSED(err)
                QString msg = discoveryAgent_->errorString();
                if (onError) onError(msg);
            });

    discoveryAgent_->start(QBluetoothDeviceDiscoveryAgent::ClassicMethod);
}

void BTTransport::stopDiscovery() {
    if (discoveryAgent_) {
        discoveryAgent_->stop();
        delete discoveryAgent_;
        discoveryAgent_ = nullptr;
    }
}

void BTTransport::onNewConnection() {
    while (server_->hasPendingConnections()) {
        QBluetoothSocket* sock = server_->nextPendingConnection();
        auto addr = sock->peerAddress();

        auto* peer = new BTPeer(sock, this);
        peers_[addr] = peer;

        connect(peer, &BTPeer::dataReceived, this,
                [this, peer](const QByteArray& data) { onPeerData(peer, data); });
        connect(peer, &BTPeer::disconnected, this,
                [this, peer]() {
                    auto a = peer->address();
                    peers_.remove(a);
                    emit peerDisconnected(a);
                    peer->deleteLater();
                });

        emit peerConnected(addr);
    }
}

void BTTransport::onPeerData(BTPeer* peer, const QByteArray& data) {
    if (data.size() < (int)RelayHeader::SIZE) return;

    RelayHeader h = RelayHeader::deserialize(data);
    QByteArray payload = data.mid(RelayHeader::SIZE, h.payload_len);

    if (h.type == 0x01) {
        // Direct — for us
        emit dataReceived(payload, peer->address());
        return;
    }

    if (h.type == 0x02) {
        // Relay — is it for us?
        if (std::memcmp(h.dest_pk, localPk_, 32) == 0) {
            emit dataReceived(payload, peer->address());
            return;
        }

        // Not for us — forward if TTL > 0
        if (h.ttl > 0) {
            RelayHeader fwd = h;
            fwd.ttl--;
            QByteArray fwdPkt = fwd.serialize();
            fwdPkt.append(payload);

            for (auto it = peers_.begin(); it != peers_.end(); ++it) {
                if (it.value() != peer && it.value()->isConnected()) {
                    it.value()->send(fwdPkt);
                }
            }
        }
    }
}

// ═══════════════════════════════════════════════
//  Unified Transport
// ═══════════════════════════════════════════════

Transport::Transport(QObject* parent)
    : QObject(parent), udp_(this), bt_(this)
{
    connect(&udp_, &UdpTransport::dataReceived,
            this, &Transport::wifiDataReceived);
    connect(&bt_, &BTTransport::dataReceived,
            this, &Transport::btDataReceived);
}

void Transport::setMode(TransportMode mode) { mode_ = mode; }

void Transport::setLocalPublicKey(const uint8_t* pk) {
    bt_.setLocalPublicKey(pk);
}