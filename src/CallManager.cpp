#include "CallManager.h"
#include <QUuid>
#include <QAudioFormat>
#include <QMediaDevices>
#include <QApplication>
#include <QDateTime>
#include <cstring>

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
#include <QPermissions>
#endif

CallManager::CallManager(Protocol& proto, UdpTransport& transport,
                         QObject* parent)
    : QObject(parent), proto_(proto), transport_(transport),
      audioTransport_(this)
{
    connect(&captureTimer_, &QTimer::timeout, this, &CallManager::captureAndSend);
}

CallManager::~CallManager() {
    hangup();
}

QString CallManager::callPeer(const QString& ip, uint16_t port) {
    if (session_) return {};

    session_ = std::make_unique<CallSession>();
    session_->callId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    session_->peerIp = ip;
    session_->peerPort = port;
    session_->audioPort = 50060;
    session_->peerAudioPort = 0; // будет заполнен из CALL_ANSWER
    session_->active = false;
    session_->muted = false;
    session_->seqOut = 0;
    session_->seqIn = 0;

    QByteArray pkt = proto_.buildCallOffer(session_->audioPort);
    transport_.sendTo(ip, port, pkt);

    emit callRinging(session_->callId);
    return session_->callId;
}

void CallManager::handleCallOffer(const QByteArray& data,
                                   const QString& ip, uint16_t port) {
    if (session_) {
        // Already in call — reject
        QByteArray pkt = proto_.buildCallAnswer(false, 0);
        transport_.sendTo(ip, port, pkt);
        return;
    }

    PacketType type; QByteArray payload;
    if (!Protocol::parsePacket(data, type, payload)) return;

    // Декриптуем сессионным ключом (не публичным ключом!)
    QByteArray sk = proto_.sessionKey();
    if (sk.size() < 32) return;
    auto dec = Crypto::decrypt((const uint8_t*)payload.constData(), payload.size(),
                                (const uint8_t*)sk.constData());
    if (dec.empty()) return;

    // Парсим audioPort пира [uint32 LE]
    uint32_t peerAudioPort = 50060;
    if (dec.size() >= 4) {
        std::memcpy(&peerAudioPort, dec.data(), 4);
    }

    session_ = std::make_unique<CallSession>();
    session_->callId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    session_->peerIp = ip;
    session_->peerPort = port;
    session_->audioPort = 50061;
    session_->peerAudioPort = peerAudioPort;
    session_->active = false;
    session_->muted = false;
    session_->seqOut = 0;
    session_->seqIn = 0;

    emit incomingCall(session_->callId, ip);
}

void CallManager::acceptCall(const QString& callId) {
    if (!session_ || session_->callId != callId) return;

    QByteArray pkt = proto_.buildCallAnswer(true, session_->audioPort);
    transport_.sendTo(session_->peerIp, session_->peerPort, pkt);

    session_->active = true;
    session_->startTime = QDateTime::currentDateTime();
    startAudio();
    emit callStarted(callId);
}

void CallManager::rejectCall(const QString& callId) {
    if (!session_ || session_->callId != callId) return;

    QByteArray pkt = proto_.buildCallAnswer(false, 0);
    transport_.sendTo(session_->peerIp, session_->peerPort, pkt);
    session_.reset();
}

void CallManager::handleCallAnswer(const QByteArray& data) {
    if (!session_) return;

    PacketType type; QByteArray payload;
    if (!Protocol::parsePacket(data, type, payload)) return;

    // Декриптуем сессионным ключом (не публичным ключом!)
    QByteArray sk = proto_.sessionKey();
    if (sk.size() < 32) return;
    auto dec = Crypto::decrypt((const uint8_t*)payload.constData(), payload.size(),
                                (const uint8_t*)sk.constData());
    if (dec.empty()) return;

    if (dec[0] == 0x01) {
        // Извлекаем audioPort пира [1 байт флаг][4 байта uint32 LE audioPort]
        if (dec.size() >= 5) {
            uint32_t peerAudioPort = 0;
            std::memcpy(&peerAudioPort, dec.data() + 1, 4);
            session_->peerAudioPort = peerAudioPort;
        }
        session_->active = true;
        session_->startTime = QDateTime::currentDateTime();
        startAudio();
        emit callStarted(session_->callId);
    } else {
        emit callFailed(session_->callId, "Call rejected");
        session_.reset();
    }
}

void CallManager::handleCallHangup(const QByteArray& data) {
    if (!session_) return;
    uint64_t duration = (session_->active && session_->startTime.isValid())
        ? (uint64_t)session_->startTime.msecsTo(QDateTime::currentDateTime())
        : 0;
    QString id = session_->callId;
    stopAudio();
    session_.reset();
    emit callEnded(id, duration);
}

void CallManager::handleAudioFrame(const QByteArray& data) {
    if (!session_ || !session_->active) return;

    PacketType type; QByteArray payload;
    if (!Protocol::parsePacket(data, type, payload)) return;

    // Декриптуем сессионным ключом (не публичным ключом!)
    QByteArray sk = proto_.sessionKey();
    if (sk.size() < 32) return;
    auto dec = Crypto::decrypt((const uint8_t*)payload.constData(), payload.size(),
                                (const uint8_t*)sk.constData());

    if (dec.size() > 4) {
        // Пропускаем seq (4 байта), остаток — аудиоданные
        QByteArray audioData((const char*)dec.data() + 4, dec.size() - 4);
        playAudio(audioData);
    }
}

void CallManager::hangup() {
    if (!session_) return;
    if (session_->active) {
        QByteArray pkt = proto_.buildCallHangup();
        transport_.sendTo(session_->peerIp, session_->peerPort, pkt);
    }
    uint64_t duration = (session_->active && session_->startTime.isValid())
        ? (uint64_t)session_->startTime.msecsTo(QDateTime::currentDateTime())
        : 0;
    QString id = session_->callId;
    stopAudio();
    session_.reset();
    emit callEnded(id, duration);
}

void CallManager::setMuted(bool muted) {
    if (session_) session_->muted = muted;
}

bool CallManager::isMuted() const {
    return session_ ? session_->muted : false;
}

bool CallManager::inCall() const {
    return session_ && session_->active;
}

QString CallManager::pendingCallId() const {
    if (session_ && !session_->active) return session_->callId;
    return {};
}

void CallManager::startAudio() {
    QAudioFormat format;
    format.setSampleRate(48000);
    format.setChannelCount(1);
    format.setSampleFormat(QAudioFormat::Int16);

    // Запрашиваем разрешение микрофона ПЕРЕД привязкой порта и открытием устройства.
    // На macOS без явного запроса диалог системы может не появиться.
    // Порт привязывается только после подтверждения разрешения, чтобы
    // избежать залипания занятого порта при отказе.
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    QMicrophonePermission micPermission;
    switch (qApp->checkPermission(micPermission)) {
    case Qt::PermissionStatus::Granted:
        startAudioAfterPermission(format);
        break;
    case Qt::PermissionStatus::Undetermined:
        qApp->requestPermission(micPermission, this, [this, format](const QPermission& perm) {
            if (perm.status() == Qt::PermissionStatus::Granted) {
                if (session_ && session_->active)
                    startAudioAfterPermission(format);
            } else {
                if (session_) {
                    QString id = session_->callId;
                    QByteArray pkt = proto_.buildCallHangup();
                    transport_.sendTo(session_->peerIp, session_->peerPort, pkt);
                    stopAudio();
                    session_.reset();
                    emit callFailed(id, "Microphone permission denied");
                }
            }
        });
        break;
    case Qt::PermissionStatus::Denied:
        if (session_) {
            QString id = session_->callId;
            QByteArray pkt = proto_.buildCallHangup();
            transport_.sendTo(session_->peerIp, session_->peerPort, pkt);
            stopAudio();
            session_.reset();
            emit callFailed(id,
                            "Microphone permission denied. Enable in System Settings.");
        }
        break;
    }
#else
    startAudioAfterPermission(format);
#endif
}

void CallManager::startAudioAfterPermission(const QAudioFormat& format) {
    if (!session_ || !session_->active) return;

    if (!audioTransport_.bind(session_->audioPort)) {
        emit callFailed(session_->callId, "Failed to bind audio port");
        return;
    }

    auto inputDevice = QMediaDevices::defaultAudioInput();
    audioSource_ = new QAudioSource(inputDevice, format, this);
    audioInput_ = audioSource_->start();

    auto outputDevice = QMediaDevices::defaultAudioOutput();
    audioSink_ = new QAudioSink(outputDevice, format, this);
    audioSink_->setVolume(1.0f);
    audioOutput_ = audioSink_->start();

    captureTimer_.start(20);

    if (!audioConnected_) {
        connect(&audioTransport_, &UdpTransport::dataReceived, this,
                [this](const QByteArray& data, const QString&, uint16_t) {
                    handleAudioFrame(data);
                });
        audioConnected_ = true;
    }
}

void CallManager::stopAudio() {
    captureTimer_.stop();
    audioTransport_.close();
    audioConnected_ = false; // сбрасываем, чтобы при следующем звонке переподключить

    if (audioSource_) { audioSource_->stop(); delete audioSource_; audioSource_ = nullptr; }
    if (audioSink_)   { audioSink_->stop();   delete audioSink_;   audioSink_   = nullptr; }
    audioInput_ = nullptr;
    audioOutput_ = nullptr;
}

void CallManager::captureAndSend() {
    if (!session_ || !session_->active || session_->muted || !audioInput_) return;


    QByteArray pcm = audioInput_->readAll();
    if (pcm.isEmpty()) return;

    QByteArray pkt = proto_.buildAudioFrame(session_->seqOut++, pcm);
    audioTransport_.sendTo(session_->peerIp, session_->peerAudioPort, pkt);
}

void CallManager::playAudio(const QByteArray& pcmData) {
    if (!audioOutput_) return;
    lastPlaybackMs_ = QDateTime::currentMSecsSinceEpoch();
    audioOutput_->write(pcmData);
}