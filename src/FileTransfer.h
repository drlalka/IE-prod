#pragma once
#include "Protocol.h"
#include "Crypto.h"
#include "Transport.h"
#include "Storage.h"
#include <QObject>
#include <QFile>
#include <QTimer>
#include <QString>
#include <QMap>
#include <memory>

struct OutgoingTransfer {
    QString    id;
    QString    filePath;
    QString    peerIp;
    uint16_t   peerPort;
    uint64_t   fileSize;
    uint32_t   chunkSize;
    uint32_t   totalChunks;
    uint32_t   nextChunk;
    QByteArray fileHash;
    QFile*     file;
    bool       accepted;
    bool       paused;
};

struct IncomingTransfer {
    QString    id;
    QString    filename;
    uint64_t   fileSize;
    uint32_t   chunkSize;
    uint32_t   totalChunks;
    uint32_t   receivedChunks;
    QByteArray expectedHash;
    QString    savePath;
    QFile*     file;
    bool       completed;
    QString    peerIp;
    uint16_t   peerPort;
};

class FileTransfer : public QObject {
    Q_OBJECT
public:
    static constexpr uint32_t DEFAULT_CHUNK_SIZE = 1024;

    FileTransfer(Protocol& proto, UdpTransport& transport,
                 Storage& storage, QObject* parent = nullptr);

    QString sendFile(const QString& filePath, const QString& peerIp,
                     uint16_t peerPort);

    void handleFileOffer(const QByteArray& data, const QString& ip, uint16_t port);
    void handleFileAccept(const QByteArray& data);
    void handleFileReject(const QByteArray& data);
    void handleFileChunk(const QByteArray& data);
    void handleFileDone(const QByteArray& data);

    void acceptTransfer(const QString& id, const QString& savePath);
    void rejectTransfer(const QString& id, const QString& reason);

    void pauseTransfer(const QString& id);
    void resumeTransfer(const QString& id);

signals:
    void fileOffered(const QString& id, const QString& filename,
                     uint64_t size, const QString& fromIp);
    void transferProgress(const QString& id, uint32_t chunk, uint32_t total);
    void transferCompleted(const QString& id, const QString& path);
    void transferFailed(const QString& id, const QString& reason);

private:
    Protocol& proto_;
    UdpTransport& transport_;
    Storage& storage_;
    QMap<QString, std::shared_ptr<OutgoingTransfer>> outgoing_;
    QMap<QString, std::shared_ptr<IncomingTransfer>> incoming_;
    QString currentPendingOutgoingId_;

    QByteArray computeFileHash(const QString& path);
    void sendNextChunks(const QString& id, int count = 4);
};