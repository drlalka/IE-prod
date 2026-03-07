#pragma once
#include "Protocol.h"
#include "Transport.h"
#include <QObject>
#include <QAudioSource>
#include <QAudioSink>
#include <QAudioFormat>
#include <QMediaDevices>
#include <QBuffer>
#include <QTimer>
#include <QDateTime>
#include <QString>
#include <memory>
#include <atomic>

struct CallSession {
    QString    callId;
    QString    peerIp;
    uint16_t   peerPort;
    uint32_t   audioPort;     // локальный порт для входящего аудио
    uint32_t   peerAudioPort; // порт пира для отправки аудио
    bool       active;
    bool       muted;
    uint32_t   seqOut;
    uint32_t   seqIn;
    QDateTime  startTime;
};

class CallManager : public QObject {
    Q_OBJECT
public:
    CallManager(Protocol& proto, UdpTransport& transport,
                QObject* parent = nullptr);
    ~CallManager();

    QString callPeer(const QString& ip, uint16_t port);
    void handleCallOffer(const QByteArray& data, const QString& ip, uint16_t port);
    void handleCallAnswer(const QByteArray& data);
    void handleCallHangup(const QByteArray& data);
    void handleAudioFrame(const QByteArray& data);
    void acceptCall(const QString& callId);
    void rejectCall(const QString& callId);
    void hangup();
    void setMuted(bool muted);
    bool isMuted() const;
    bool inCall() const;
    QString pendingCallId() const;

signals:
    void incomingCall(const QString& callId, const QString& fromIp);
    void callRinging(const QString& callId);
    void callStarted(const QString& callId);
    void callEnded(const QString& callId, uint64_t durationMs);
    void callFailed(const QString& callId, const QString& reason);

private:
    Protocol& proto_;
    UdpTransport& transport_;
    std::unique_ptr<CallSession> session_;
    UdpTransport audioTransport_;

    QAudioSource* audioSource_ = nullptr;
    QAudioSink*   audioSink_   = nullptr;
    QIODevice*    audioInput_  = nullptr;
    QIODevice*    audioOutput_ = nullptr;
    QTimer        captureTimer_;
    bool          audioConnected_ = false;
    qint64        lastPlaybackMs_ = 0;

    void startAudio();
    void startAudioAfterPermission(const QAudioFormat& format);
    void stopAudio();
    void captureAndSend();
    void playAudio(const QByteArray& pcmData);
};