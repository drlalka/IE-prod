#include "Storage.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <QDebug>

Storage::Storage(const QString& dbPath, QObject* parent)
    : QObject(parent), dbPath_(dbPath) {}

bool Storage::open() {
    db_ = QSqlDatabase::addDatabase("QSQLITE");
    db_.setDatabaseName(dbPath_);
    if (!db_.open()) { qWarning() << "DB open failed:" << db_.lastError(); return false; }
    createTables();
    return true;
}

void Storage::close() { db_.close(); }

void Storage::createTables() {
    QSqlQuery q(db_);
    q.exec("CREATE TABLE IF NOT EXISTS messages ("
           "id TEXT PRIMARY KEY, peer_fp TEXT, text TEXT, outgoing INTEGER,"
           "timestamp INTEGER, read INTEGER DEFAULT 0)");
    q.exec("CREATE TABLE IF NOT EXISTS peers ("
           "fingerprint TEXT PRIMARY KEY, public_key BLOB, display_name TEXT,"
           "last_ip TEXT, last_port INTEGER, last_seen INTEGER, online INTEGER DEFAULT 0)");
    q.exec("CREATE TABLE IF NOT EXISTS files ("
           "id TEXT PRIMARY KEY, peer_fp TEXT, filename TEXT, size INTEGER,"
           "local_path TEXT, completed INTEGER DEFAULT 0, timestamp INTEGER)");
    q.exec("CREATE TABLE IF NOT EXISTS settings ("
           "key TEXT PRIMARY KEY, value TEXT)");
    q.exec("CREATE INDEX IF NOT EXISTS idx_msg_peer ON messages(peer_fp)");
    q.exec("CREATE INDEX IF NOT EXISTS idx_files_peer ON files(peer_fp)");
}

void Storage::saveMessage(const StoredMessage& m) {
    QSqlQuery q(db_);
    q.prepare("INSERT OR REPLACE INTO messages VALUES(?,?,?,?,?,?)");
    q.addBindValue(m.id);
    q.addBindValue(m.peerFingerprint);
    q.addBindValue(m.text);
    q.addBindValue(m.outgoing ? 1 : 0);
    q.addBindValue(m.timestamp.toMSecsSinceEpoch());
    q.addBindValue(m.read ? 1 : 0);
    q.exec();
}

std::vector<StoredMessage> Storage::getMessages(const QString& peerFp, int limit) {
    std::vector<StoredMessage> msgs;
    QSqlQuery q(db_);
    q.prepare("SELECT * FROM messages WHERE peer_fp=? ORDER BY timestamp DESC LIMIT ?");
    q.addBindValue(peerFp);
    q.addBindValue(limit);
    q.exec();
    while (q.next()) {
        StoredMessage m;
        m.id = q.value(0).toString();
        m.peerFingerprint = q.value(1).toString();
        m.text = q.value(2).toString();
        m.outgoing = q.value(3).toInt() != 0;
        m.timestamp = QDateTime::fromMSecsSinceEpoch(q.value(4).toLongLong());
        m.read = q.value(5).toInt() != 0;
        msgs.push_back(m);
    }
    std::reverse(msgs.begin(), msgs.end());
    return msgs;
}

void Storage::markRead(const QString& msgId) {
    QSqlQuery q(db_);
    q.prepare("UPDATE messages SET read=1 WHERE id=?");
    q.addBindValue(msgId);
    q.exec();
}

void Storage::savePeer(const StoredPeer& p) {
    QSqlQuery q(db_);
    q.prepare("INSERT OR REPLACE INTO peers VALUES(?,?,?,?,?,?,?)");
    q.addBindValue(p.fingerprint);
    q.addBindValue(p.publicKey);
    q.addBindValue(p.displayName);
    q.addBindValue(p.lastIp);
    q.addBindValue(p.lastPort);
    q.addBindValue(p.lastSeen.toMSecsSinceEpoch());
    q.addBindValue(p.online ? 1 : 0);
    q.exec();
}

void Storage::updatePeerAddress(const QString& fp, const QString& ip, uint16_t port) {
    QSqlQuery q(db_);
    q.prepare("UPDATE peers SET last_ip=?, last_port=?, last_seen=?, online=1 WHERE fingerprint=?");
    q.addBindValue(ip);
    q.addBindValue(port);
    q.addBindValue(QDateTime::currentMSecsSinceEpoch());
    q.addBindValue(fp);
    q.exec();
}

void Storage::updatePeerOnline(const QString& fp, bool online) {
    QSqlQuery q(db_);
    q.prepare("UPDATE peers SET online=? WHERE fingerprint=?");
    q.addBindValue(online ? 1 : 0);
    q.addBindValue(fp);
    q.exec();
}

StoredPeer Storage::getPeer(const QString& fp) {
    QSqlQuery q(db_);
    q.prepare("SELECT * FROM peers WHERE fingerprint=?");
    q.addBindValue(fp);
    q.exec();
    StoredPeer p{};
    if (q.next()) {
        p.fingerprint = q.value(0).toString();
        p.publicKey = q.value(1).toByteArray();
        p.displayName = q.value(2).toString();
        p.lastIp = q.value(3).toString();
        p.lastPort = q.value(4).toInt();
        p.lastSeen = QDateTime::fromMSecsSinceEpoch(q.value(5).toLongLong());
        p.online = q.value(6).toInt() != 0;
    }
    return p;
}

std::vector<StoredPeer> Storage::getAllPeers() {
    std::vector<StoredPeer> peers;
    QSqlQuery q("SELECT * FROM peers ORDER BY last_seen DESC", db_);
    while (q.next()) {
        StoredPeer p;
        p.fingerprint = q.value(0).toString();
        p.publicKey = q.value(1).toByteArray();
        p.displayName = q.value(2).toString();
        p.lastIp = q.value(3).toString();
        p.lastPort = q.value(4).toInt();
        p.lastSeen = QDateTime::fromMSecsSinceEpoch(q.value(5).toLongLong());
        p.online = q.value(6).toInt() != 0;
        peers.push_back(p);
    }
    return peers;
}

void Storage::removePeer(const QString& fp) {
    QSqlQuery q(db_);
    q.prepare("DELETE FROM peers WHERE fingerprint=?");
    q.addBindValue(fp);
    q.exec();
}

void Storage::saveFile(const StoredFile& f) {
    QSqlQuery q(db_);
    q.prepare("INSERT OR REPLACE INTO files VALUES(?,?,?,?,?,?,?)");
    q.addBindValue(f.id); q.addBindValue(f.peerFingerprint);
    q.addBindValue(f.filename); q.addBindValue((qint64)f.size);
    q.addBindValue(f.localPath); q.addBindValue(f.completed ? 1 : 0);
    q.addBindValue(f.timestamp.toMSecsSinceEpoch());
    q.exec();
}

void Storage::updateFileCompleted(const QString& id, const QString& localPath) {
    QSqlQuery q(db_);
    q.prepare("UPDATE files SET completed=1, local_path=? WHERE id=?");
    q.addBindValue(localPath); q.addBindValue(id);
    q.exec();
}

std::vector<StoredFile> Storage::getFiles(const QString& peerFp) {
    std::vector<StoredFile> files;
    QSqlQuery q(db_);
    q.prepare("SELECT * FROM files WHERE peer_fp=? ORDER BY timestamp DESC");
    q.addBindValue(peerFp);
    q.exec();
    while (q.next()) {
        StoredFile f;
        f.id = q.value(0).toString();
        f.peerFingerprint = q.value(1).toString();
        f.filename = q.value(2).toString();
        f.size = q.value(3).toULongLong();
        f.localPath = q.value(4).toString();
        f.completed = q.value(5).toInt() != 0;
        f.timestamp = QDateTime::fromMSecsSinceEpoch(q.value(6).toLongLong());
        files.push_back(f);
    }
    return files;
}

void Storage::setSetting(const QString& key, const QString& value) {
    QSqlQuery q(db_);
    q.prepare("INSERT OR REPLACE INTO settings VALUES(?,?)");
    q.addBindValue(key); q.addBindValue(value);
    q.exec();
}

QString Storage::getSetting(const QString& key, const QString& defaultVal) {
    QSqlQuery q(db_);
    q.prepare("SELECT value FROM settings WHERE key=?");
    q.addBindValue(key);
    q.exec();
    return q.next() ? q.value(0).toString() : defaultVal;
}