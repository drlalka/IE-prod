#pragma once
#include <QObject>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <QDateTime>
#include <QByteArray>
#include <vector>

struct StoredMessage {
    QString    id;
    QString    peerFingerprint;
    QString    text;
    bool       outgoing;
    QDateTime  timestamp;
    bool       read;
};

struct StoredPeer {
    QString    fingerprint;
    QByteArray publicKey;
    QString    displayName;
    QString    lastIp;
    uint16_t   lastPort;
    QDateTime  lastSeen;
    bool       online;
};

struct StoredFile {
    QString   id;
    QString   peerFingerprint;
    QString   filename;
    uint64_t  size;
    QString   localPath;
    bool      completed;
    QDateTime timestamp;
};

class Storage : public QObject {
    Q_OBJECT
public:
    explicit Storage(const QString& dbPath, QObject* parent = nullptr);
    bool open();
    void close();

    // Messages
    void saveMessage(const StoredMessage& msg);
    std::vector<StoredMessage> getMessages(const QString& peerFp, int limit = 100);
    void markRead(const QString& msgId);

    // Peers
    void savePeer(const StoredPeer& peer);
    void updatePeerAddress(const QString& fp, const QString& ip, uint16_t port);
    void updatePeerOnline(const QString& fp, bool online);
    StoredPeer getPeer(const QString& fp);
    std::vector<StoredPeer> getAllPeers();
    void removePeer(const QString& fp);

    // Files
    void saveFile(const StoredFile& file);
    void updateFileCompleted(const QString& id, const QString& localPath);
    std::vector<StoredFile> getFiles(const QString& peerFp);

    // Settings
    void setSetting(const QString& key, const QString& value);
    QString getSetting(const QString& key, const QString& defaultVal = "");

private:
    QString dbPath_;
    QSqlDatabase db_;
    void createTables();
};