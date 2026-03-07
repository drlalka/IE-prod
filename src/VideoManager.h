#pragma once
#include "Protocol.h"
#include "Transport.h"
#include <QObject>
#include <QCamera>
#include <QMediaCaptureSession>
#include <QVideoSink>
#include <QVideoFrame>
#include <QVideoWidget>
#include <QTimer>
#include <QImage>
#include <QLabel>
#include <QDateTime>
#include <memory>

struct VideoSession {
    QString  callId;
    QString  peerIp;
    uint16_t peerPort;
    uint32_t videoPort;      // локальный порт для входящего видео
    uint32_t peerVideoPort;  // порт пира для отправки видео
    bool     active;
    uint32_t seqOut;
    uint32_t seqIn;
    QDateTime startTime;
};

class VideoManager : public QObject {
    Q_OBJECT
public:
    explicit VideoManager(Protocol& proto, UdpTransport& transport,
                          QObject* parent = nullptr);
    ~VideoManager();

    // Вызывается когда аудио-звонок уже установлен, добавляет видео
    QString startVideo(const QString& callId, const QString& peerIp,
                       uint16_t peerPort);
    void handleVideoOffer(const QByteArray& data, const QString& ip,
                          uint16_t port);
    void handleVideoAnswer(const QByteArray& data);
    void handleVideoFrame(const QByteArray& data);
    void stopVideo();
    bool isActive() const;

    // Виджеты для показа видео (создаются внутри, ownership у вызывающего)
    QLabel* localPreview()  const { return localPreview_; }
    QLabel* remoteDisplay() const { return remoteDisplay_; }

    void setQuality(int jpegQuality);   // 1-100, default 50
    void setFps(int fps);               // default 15
    void setResolution(int w, int h);   // default 320x240

signals:
    void videoStarted(const QString& callId);
    void videoEnded(const QString& callId);
    void videoFailed(const QString& callId, const QString& reason);
    void remoteFrameReceived();  // для обновления UI-метрик

private:
    Protocol& proto_;
    UdpTransport& mainTransport_;
    UdpTransport  videoTransport_;   // отдельный сокет для видео-потока

    std::unique_ptr<VideoSession> session_;
    QCamera* camera_ = nullptr;
    QMediaCaptureSession* captureSession_ = nullptr;
    QVideoSink* videoSink_ = nullptr;
    QTimer captureTimer_;
    bool   videoConnected_ = false;

    QLabel* localPreview_  = nullptr;
    QLabel* remoteDisplay_ = nullptr;

    int jpegQuality_ = 50;
    int fps_         = 15;
    int resW_        = 320;
    int resH_        = 240;

    // Метрики
    uint64_t bytesSent_     = 0;
    uint64_t bytesReceived_ = 0;
    uint64_t framesSent_    = 0;
    uint64_t framesReceived_= 0;

    void startCapture();
    void requestCameraPermission();
    void startCaptureAfterPermission();
    void stopCapture();
    void onFrameCaptured(const QVideoFrame& frame);
    void captureAndSend();
    void displayRemoteFrame(const QByteArray& jpegData);
};

