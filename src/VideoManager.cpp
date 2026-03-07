#include "VideoManager.h"
#include <QUuid>
#include <QBuffer>
#include <QImageReader>
#include <QCameraDevice>
#include <QMediaDevices>
#include <QApplication>
#include <cstring>

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
#include <QPermissions>
#endif

VideoManager::VideoManager(Protocol& proto, UdpTransport& transport,
                           QObject* parent)
    : QObject(parent), proto_(proto), mainTransport_(transport),
      videoTransport_(this)
{
    localPreview_  = new QLabel();
    remoteDisplay_ = new QLabel();

    localPreview_->setFixedSize(160, 120);
    localPreview_->setStyleSheet("background: #111; border: 1px solid #444;");
    localPreview_->setAlignment(Qt::AlignCenter);
    localPreview_->setText("Local");

    remoteDisplay_->setFixedSize(320, 240);
    remoteDisplay_->setStyleSheet("background: #111; border: 1px solid #444;");
    remoteDisplay_->setAlignment(Qt::AlignCenter);
    remoteDisplay_->setText("Remote");

    connect(&captureTimer_, &QTimer::timeout, this, &VideoManager::captureAndSend);
}

VideoManager::~VideoManager() {
    stopVideo();
    // Виджеты не удаляем — их ownership у layout/parent
}

QString VideoManager::startVideo(const QString& callId, const QString& peerIp,
                                  uint16_t peerPort) {
    if (session_) return {};

    session_ = std::make_unique<VideoSession>();
    session_->callId = callId;
    session_->peerIp = peerIp;
    session_->peerPort = peerPort;
    session_->videoPort = 50070;      // локальный порт приёма видео
    session_->peerVideoPort = 0;      // заполнится из ответа
    session_->active = false;
    session_->seqOut = 0;
    session_->seqIn = 0;

    // Собираем VIDEO_OFFER пакет: [uint32 LE videoPort]
    QByteArray payload;
    uint32_t port = session_->videoPort;
    payload.append((const char*)&port, 4);

    QByteArray sk = proto_.sessionKey();
    if (sk.size() >= 32) {
        auto enc = Crypto::encrypt((const uint8_t*)payload.constData(), payload.size(),
                                    (const uint8_t*)sk.constData());
        QByteArray encData((const char*)enc.data(), enc.size());
        QByteArray pkt = Protocol::makePacket(PacketType::VIDEO_OFFER, encData);
        mainTransport_.sendTo(peerIp, peerPort, pkt);
    }

    return session_->callId;
}

void VideoManager::handleVideoOffer(const QByteArray& data,
                                     const QString& ip, uint16_t port) {
    PacketType type; QByteArray payload;
    if (!Protocol::parsePacket(data, type, payload)) return;

    QByteArray sk = proto_.sessionKey();
    if (sk.size() < 32) return;
    auto dec = Crypto::decrypt((const uint8_t*)payload.constData(), payload.size(),
                                (const uint8_t*)sk.constData());
    if (dec.empty()) return;

    uint32_t peerVideoPort = 50070;
    if (dec.size() >= 4) {
        std::memcpy(&peerVideoPort, dec.data(), 4);
    }

    // Автоматически принимаем видео (если уже в звонке)
    session_ = std::make_unique<VideoSession>();
    session_->callId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    session_->peerIp = ip;
    session_->peerPort = port;
    session_->videoPort = 50071;
    session_->peerVideoPort = peerVideoPort;
    session_->active = false;
    session_->seqOut = 0;
    session_->seqIn = 0;

    // Отправляем VIDEO_ANSWER: [0x01 accepted][uint32 LE videoPort]
    QByteArray ansPayload;
    ansPayload.append((char)0x01);
    uint32_t myPort = session_->videoPort;
    ansPayload.append((const char*)&myPort, 4);

    auto enc = Crypto::encrypt((const uint8_t*)ansPayload.constData(),
                                ansPayload.size(),
                                (const uint8_t*)sk.constData());
    QByteArray encData((const char*)enc.data(), enc.size());
    QByteArray pkt = Protocol::makePacket(PacketType::VIDEO_ANSWER, encData);
    mainTransport_.sendTo(ip, port, pkt);

    session_->active = true;
    session_->startTime = QDateTime::currentDateTime();
    startCapture();
    emit videoStarted(session_->callId);
}

void VideoManager::handleVideoAnswer(const QByteArray& data) {
    if (!session_) return;

    PacketType type; QByteArray payload;
    if (!Protocol::parsePacket(data, type, payload)) return;

    QByteArray sk = proto_.sessionKey();
    if (sk.size() < 32) return;
    auto dec = Crypto::decrypt((const uint8_t*)payload.constData(), payload.size(),
                                (const uint8_t*)sk.constData());
    if (dec.empty()) return;

    if (dec[0] == 0x01 && dec.size() >= 5) {
        uint32_t peerVideoPort = 0;
        std::memcpy(&peerVideoPort, dec.data() + 1, 4);
        session_->peerVideoPort = peerVideoPort;
        session_->active = true;
        session_->startTime = QDateTime::currentDateTime();
        startCapture();
        emit videoStarted(session_->callId);
    } else {
        emit videoFailed(session_->callId, "Video rejected");
        session_.reset();
    }
}

void VideoManager::handleVideoFrame(const QByteArray& data) {
    if (!session_ || !session_->active) return;

    PacketType type; QByteArray payload;
    if (!Protocol::parsePacket(data, type, payload)) return;

    QByteArray sk = proto_.sessionKey();
    if (sk.size() < 32) return;
    auto dec = Crypto::decrypt((const uint8_t*)payload.constData(), payload.size(),
                                (const uint8_t*)sk.constData());

    if (dec.size() > 4) {
        // Пропускаем seq (4 байта), остаток — JPEG-данные
        QByteArray jpegData((const char*)dec.data() + 4, dec.size() - 4);
        bytesReceived_ += jpegData.size();
        framesReceived_++;
        displayRemoteFrame(jpegData);
        emit remoteFrameReceived();
    }
}

void VideoManager::stopVideo() {
    if (!session_) return;
    QString id = session_->callId;
    stopCapture();
    session_.reset();

    localPreview_->clear();
    localPreview_->setText("Local");
    remoteDisplay_->clear();
    remoteDisplay_->setText("Remote");

    emit videoEnded(id);
}

bool VideoManager::isActive() const {
    return session_ && session_->active;
}

void VideoManager::setQuality(int q) { jpegQuality_ = qBound(1, q, 100); }
void VideoManager::setFps(int fps)   { fps_ = qBound(1, fps, 30); }
void VideoManager::setResolution(int w, int h) { resW_ = w; resH_ = h; }

void VideoManager::startCapture() {
    // Видеозвонок требует разрешения и камеры, и микрофона.
    // Запрашиваем сначала микрофон (для голоса в видеозвонке),
    // затем камеру. Порт привязывается только после получения обоих.
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    QMicrophonePermission micPermission;
    switch (qApp->checkPermission(micPermission)) {
    case Qt::PermissionStatus::Granted:
        requestCameraPermission();
        break;
    case Qt::PermissionStatus::Undetermined:
        qApp->requestPermission(micPermission, this, [this](const QPermission& perm) {
            if (perm.status() != Qt::PermissionStatus::Granted) {
                qWarning() << "Microphone permission denied for video call";
            }
            // Продолжаем с камерой независимо от результата микрофона
            if (session_ && session_->active)
                requestCameraPermission();
        });
        break;
    case Qt::PermissionStatus::Denied:
        qWarning() << "Microphone permission denied for video call";
        requestCameraPermission();
        break;
    }
#else
    startCaptureAfterPermission();
#endif
}

void VideoManager::requestCameraPermission() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    if (!session_ || !session_->active) return;

    QCameraPermission cameraPermission;
    switch (qApp->checkPermission(cameraPermission)) {
    case Qt::PermissionStatus::Granted:
        startCaptureAfterPermission();
        break;
    case Qt::PermissionStatus::Undetermined:
        qApp->requestPermission(cameraPermission, this, [this](const QPermission& perm) {
            if (perm.status() == Qt::PermissionStatus::Granted) {
                if (session_ && session_->active)
                    startCaptureAfterPermission();
            } else {
                if (session_) {
                    QString id = session_->callId;
                    stopCapture();
                    session_.reset();
                    emit videoFailed(id, "Camera permission denied");
                }
            }
        });
        break;
    case Qt::PermissionStatus::Denied:
        if (session_) {
            QString id = session_->callId;
            stopCapture();
            session_.reset();
            emit videoFailed(id,
                             "Camera permission denied. Enable in System Settings.");
        }
        break;
    }
#else
    startCaptureAfterPermission();
#endif
}

void VideoManager::startCaptureAfterPermission() {
    if (!session_ || !session_->active) return;

    // Привязываем UDP порт для видео только после подтверждения разрешений
    if (!videoTransport_.bind(session_->videoPort)) {
        emit videoFailed(session_->callId, "Failed to bind video port");
        return;
    }

    // Настраиваем камеру через Qt6 Multimedia
    auto cameras = QMediaDevices::videoInputs();
    if (cameras.isEmpty()) {
        emit videoFailed(session_ ? session_->callId : QString(), "No camera found");
        return;
    }

    camera_ = new QCamera(cameras.first(), this);
    captureSession_ = new QMediaCaptureSession(this);
    videoSink_ = new QVideoSink(this);

    captureSession_->setCamera(camera_);
    captureSession_->setVideoSink(videoSink_);

    connect(videoSink_, &QVideoSink::videoFrameChanged,
            this, &VideoManager::onFrameCaptured);

    // Обработка ошибок камеры
    connect(camera_, &QCamera::errorOccurred, this,
            [this](QCamera::Error err, const QString& errStr) {
                qWarning() << "Camera error:" << err << errStr;
                emit videoFailed(session_ ? session_->callId : QString(), errStr);
            });

    camera_->start();

    // Таймер для отправки фреймов с заданным FPS
    captureTimer_.start(1000 / fps_);

    // Слушаем входящие видео-пакеты
    if (!videoConnected_) {
        connect(&videoTransport_, &UdpTransport::dataReceived, this,
                [this](const QByteArray& data, const QString&, uint16_t) {
                    handleVideoFrame(data);
                });
        videoConnected_ = true;
    }
}

void VideoManager::stopCapture() {
    captureTimer_.stop();
    videoTransport_.close();
    videoConnected_ = false;

    if (camera_) {
        camera_->stop();
        delete camera_;
        camera_ = nullptr;
    }
    if (captureSession_) {
        delete captureSession_;
        captureSession_ = nullptr;
    }
    if (videoSink_) {
        delete videoSink_;
        videoSink_ = nullptr;
    }

    bytesSent_ = bytesReceived_ = framesSent_ = framesReceived_ = 0;
}

void VideoManager::onFrameCaptured(const QVideoFrame& frame) {
    // Конвертируем в QImage для локального превью
    QVideoFrame f = frame;
    if (!f.map(QVideoFrame::ReadOnly)) return;

    QImage img = f.toImage();
    f.unmap();

    if (img.isNull()) return;

    // Масштабируем для локального превью
    QImage preview = img.scaled(localPreview_->size(), Qt::KeepAspectRatio,
                                 Qt::SmoothTransformation);
    localPreview_->setPixmap(QPixmap::fromImage(preview));
}

void VideoManager::captureAndSend() {
    if (!session_ || !session_->active || !videoSink_) return;

    QVideoFrame frame = videoSink_->videoFrame();
    if (!frame.isValid()) return;
    if (!frame.map(QVideoFrame::ReadOnly)) return;

    QImage img = frame.toImage();
    frame.unmap();
    if (img.isNull()) return;

    // Масштабируем до заданного разрешения
    QImage scaled = img.scaled(resW_, resH_, Qt::KeepAspectRatio,
                                Qt::SmoothTransformation);

    // Кодируем в JPEG
    QByteArray jpegData;
    QBuffer buf(&jpegData);
    buf.open(QIODevice::WriteOnly);
    scaled.save(&buf, "JPEG", jpegQuality_);
    buf.close();

    // Ограничиваем размер фрейма (UDP < 65535, разумный лимит ~60KB)
    if (jpegData.size() > 60000) {
        // Пробуем с меньшим качеством
        jpegData.clear();
        buf.open(QIODevice::WriteOnly);
        scaled.save(&buf, "JPEG", 20);
        buf.close();
        if (jpegData.size() > 60000) return; // слишком большой фрейм — пропускаем
    }

    // Собираем пакет: [seq(4)] + jpegData, шифруем
    QByteArray payload;
    uint32_t seq = session_->seqOut++;
    payload.append((const char*)&seq, 4);
    payload.append(jpegData);

    QByteArray sk = proto_.sessionKey();
    if (sk.size() < 32) return;

    auto enc = Crypto::encrypt((const uint8_t*)payload.constData(), payload.size(),
                                (const uint8_t*)sk.constData());
    QByteArray encData((const char*)enc.data(), enc.size());
    QByteArray pkt = Protocol::makePacket(PacketType::VIDEO_FRAME, encData);

    videoTransport_.sendTo(session_->peerIp, session_->peerVideoPort, pkt);
    bytesSent_ += jpegData.size();
    framesSent_++;
}

void VideoManager::displayRemoteFrame(const QByteArray& jpegData) {
    QImage img;
    if (!img.loadFromData(jpegData, "JPEG")) return;

    QImage scaled = img.scaled(remoteDisplay_->size(), Qt::KeepAspectRatio,
                                Qt::SmoothTransformation);
    remoteDisplay_->setPixmap(QPixmap::fromImage(scaled));
}

