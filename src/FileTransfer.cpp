#include "FileTransfer.h"
#include <QFileInfo>
#include <QDir>
#include <QUuid>
#include <cstring>

FileTransfer::FileTransfer(Protocol& proto, UdpTransport& transport,
                           Storage& storage, QObject* parent)
    : QObject(parent), proto_(proto), transport_(transport), storage_(storage) {}

QByteArray FileTransfer::computeFileHash(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};

    // BLAKE2b streaming hash
    crypto_generichash_state state;
    crypto_generichash_init(&state, nullptr, 0, 32);

    while (!f.atEnd()) {
        QByteArray chunk = f.read(65536);
        crypto_generichash_update(&state,
            (const uint8_t*)chunk.constData(), chunk.size());
    }

    QByteArray hash(32, 0);
    crypto_generichash_final(&state, (uint8_t*)hash.data(), 32);
    return hash;
}

QString FileTransfer::sendFile(const QString& filePath, const QString& peerIp,
                                uint16_t peerPort) {
    QFileInfo fi(filePath);
    if (!fi.exists()) return {};

    auto t = std::make_shared<OutgoingTransfer>();
    t->id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    t->filePath = filePath;
    t->peerIp = peerIp;
    t->peerPort = peerPort;
    t->fileSize = fi.size();
    t->chunkSize = DEFAULT_CHUNK_SIZE;
    t->totalChunks = (t->fileSize + t->chunkSize - 1) / t->chunkSize;
    t->nextChunk = 0;
    t->fileHash = computeFileHash(filePath);
    t->file = new QFile(filePath, this);
    t->accepted = false;
    t->paused = false;

    if (!t->file->open(QIODevice::ReadOnly)) return {};

    outgoing_[t->id] = t;
    currentPendingOutgoingId_ = t->id;

    // Send offer
    QByteArray pkt = proto_.buildFileOffer(
        fi.fileName(), t->fileSize, t->fileHash,
        t->chunkSize, t->totalChunks);
    transport_.sendTo(peerIp, peerPort, pkt);

    // Save to DB
    StoredFile sf;
    sf.id = t->id;
    sf.filename = fi.fileName();
    sf.size = t->fileSize;
    sf.localPath = filePath;
    sf.completed = false;
    sf.timestamp = QDateTime::currentDateTime();
    storage_.saveFile(sf);

    return t->id;
}

void FileTransfer::handleFileOffer(const QByteArray& data,
                                    const QString& ip, uint16_t port) {
    PacketType type; QByteArray payload;
    if (!Protocol::parsePacket(data, type, payload)) return;

    // Декриптуем сессионным ключом
    QByteArray sessionKey = proto_.sessionKey();
    if (sessionKey.size() < 32) return;
    auto dec = Crypto::decrypt((const uint8_t*)payload.constData(), payload.size(),
                                (const uint8_t*)sessionKey.constData());
    if (dec.empty()) return;

    // Парсим: [nameLen uint16 LE][name bytes][fileSize uint64 LE][hash 32 bytes][chunkSize uint32 LE][totalChunks uint32 LE]
    const uint8_t* p = dec.data();
    size_t rem = dec.size();
    if (rem < 2) return;

    uint16_t nameLen;
    std::memcpy(&nameLen, p, 2); p += 2; rem -= 2;
    if (rem < nameLen) return;
    QString filename = QString::fromUtf8((const char*)p, nameLen);
    p += nameLen; rem -= nameLen;

    if (rem < 8) return;
    uint64_t fileSize;
    std::memcpy(&fileSize, p, 8); p += 8; rem -= 8;

    if (rem < 32) return;
    QByteArray hash((const char*)p, 32); p += 32; rem -= 32;

    if (rem < 8) return;
    uint32_t chunkSize, totalChunks;
    std::memcpy(&chunkSize, p, 4);   p += 4; rem -= 4;
    std::memcpy(&totalChunks, p, 4); p += 4; rem -= 4;

    auto t = std::make_shared<IncomingTransfer>();
    t->id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    t->filename = filename;
    t->fileSize = fileSize;
    t->chunkSize = chunkSize;
    t->totalChunks = totalChunks;
    t->expectedHash = hash;
    t->completed = false;
    t->receivedChunks = 0;
    t->file = nullptr;
    t->peerIp = ip;
    t->peerPort = port;

    incoming_[t->id] = t;
    emit fileOffered(t->id, t->filename, t->fileSize, ip);
}

void FileTransfer::acceptTransfer(const QString& id, const QString& savePath) {
    auto it = incoming_.find(id);
    if (it == incoming_.end()) return;

    auto& t = *it;
    t->savePath = savePath;
    t->file = new QFile(savePath, this);
    if (!t->file->open(QIODevice::WriteOnly)) {
        emit transferFailed(id, "Cannot create file");
        return;
    }

    QByteArray pkt = proto_.buildFileAccept(0);
    transport_.sendTo(t->peerIp, t->peerPort, pkt);
}

void FileTransfer::rejectTransfer(const QString& id, const QString& reason) {
    auto it = incoming_.find(id);
    if (it != incoming_.end()) {
        auto& t = *it;
        QByteArray pkt = proto_.buildFileReject(reason);
        transport_.sendTo(t->peerIp, t->peerPort, pkt);
        if (t->file) { t->file->close(); }
        incoming_.erase(it);
    }
}

void FileTransfer::handleFileAccept(const QByteArray& data) {
    // Идентифицируем передачу по currentPendingOutgoingId_
    if (currentPendingOutgoingId_.isEmpty()) return;
    auto it = outgoing_.find(currentPendingOutgoingId_);
    if (it == outgoing_.end()) return;

    auto& t = it.value();
    if (t->accepted) return; // уже обработано

    // Декриптуем для извлечения startChunk (resume support)
    PacketType type; QByteArray payload;
    if (Protocol::parsePacket(data, type, payload)) {
        QByteArray sk = proto_.sessionKey();
        if (sk.size() >= 32) {
            auto dec = Crypto::decrypt((const uint8_t*)payload.constData(), payload.size(),
                                        (const uint8_t*)sk.constData());
            if (dec.size() >= 4) {
                uint32_t startChunk = 0;
                std::memcpy(&startChunk, dec.data(), 4);
                if (startChunk > 0 && startChunk < t->totalChunks) {
                    t->nextChunk = startChunk; // resume from given chunk
                }
            }
        }
    }

    t->accepted = true;
    currentPendingOutgoingId_.clear();
    sendNextChunks(it.key(), 16);
}

void FileTransfer::handleFileReject(const QByteArray& data) {
    if (currentPendingOutgoingId_.isEmpty()) return;
    auto it = outgoing_.find(currentPendingOutgoingId_);
    if (it == outgoing_.end()) return;

    QString reason = "Rejected by peer";
    // Декриптуем причину отклонения
    PacketType type; QByteArray payload;
    if (Protocol::parsePacket(data, type, payload)) {
        QByteArray sk = proto_.sessionKey();
        if (sk.size() >= 32) {
            auto dec = Crypto::decrypt((const uint8_t*)payload.constData(), payload.size(),
                                        (const uint8_t*)sk.constData());
            if (!dec.empty()) {
                reason = QString::fromUtf8((const char*)dec.data(), dec.size());
            }
        }
    }

    emit transferFailed(it.key(), reason);
    if (it.value()->file) it.value()->file->close();
    outgoing_.erase(it);
    currentPendingOutgoingId_.clear();
}

void FileTransfer::handleFileChunk(const QByteArray& data) {
    PacketType type; QByteArray payload;
    if (!Protocol::parsePacket(data, type, payload)) return;

    // Декриптуем сессионным ключом
    QByteArray sk = proto_.sessionKey();
    if (sk.size() < 32) return;
    auto dec = Crypto::decrypt((const uint8_t*)payload.constData(), payload.size(),
                                (const uint8_t*)sk.constData());
    if (dec.empty()) return;

    // Формат: [seq uint32 LE][dataLen uint32 LE][chunkData bytes][hash 32 bytes][isLast 1 byte]
    const uint8_t* p = dec.data();
    size_t rem = dec.size();
    if (rem < 9) return; // минимум: seq(4) + dataLen(4) + isLast(1)

    uint32_t seq = 0, dataLen = 0;
    std::memcpy(&seq, p, 4);     p += 4; rem -= 4;
    std::memcpy(&dataLen, p, 4); p += 4; rem -= 4;
    if (rem < dataLen + 32 + 1) return;

    QByteArray chunkData((const char*)p, dataLen); p += dataLen; rem -= dataLen;
    QByteArray receivedHash((const char*)p, 32);   p += 32;      rem -= 32;
    // bool isLast = (*p == 0x01);

    // Верифицируем хэш чанка
    auto computedHashVec = Crypto::hash_blake2b(
        (const uint8_t*)chunkData.constData(), chunkData.size());
    QByteArray computedHash((const char*)computedHashVec.data(), computedHashVec.size());
    if (computedHash != receivedHash) {
        // Плохой чанк — игнорируем (в реальной системе: запросить повтор)
        return;
    }

    // Находим входящую передачу по первой незавершённой (seq соответствует порядку)
    for (const auto& [id, t] : incoming_.asKeyValueRange()) {
        if (!t->completed && t->file && t->file->isOpen()) {
            // Пишем чанк в файл в правильную позицию
            t->file->seek((qint64)seq * t->chunkSize);
            t->file->write(chunkData);
            t->receivedChunks++;
            emit transferProgress(id, t->receivedChunks, t->totalChunks);

            if (t->receivedChunks >= t->totalChunks) {
                t->completed = true;
                t->file->flush();
                t->file->close();

                // Верифицируем хэш всего файла
                QByteArray computedFileHash = computeFileHash(t->savePath);
                if (computedFileHash == t->expectedHash) {
                    storage_.updateFileCompleted(id, t->savePath);
                    emit transferCompleted(id, t->savePath);
                } else {
                    emit transferFailed(id, "Hash verification failed");
                }
            }
            break;
        }
    }
}

void FileTransfer::handleFileDone(const QByteArray& data) {
    // Peer confirms receipt
}

void FileTransfer::sendNextChunks(const QString& id, int count) {
    auto it = outgoing_.find(id);
    if (it == outgoing_.end()) return;
    auto& t = it.value();

    if (t->paused || !t->accepted) return;

    for (int i = 0; i < count && t->nextChunk < t->totalChunks; i++) {
        t->file->seek((qint64)t->nextChunk * t->chunkSize);
        QByteArray chunkData = t->file->read(t->chunkSize);

        auto chunkHash = Crypto::hash_blake2b(
            (const uint8_t*)chunkData.constData(), chunkData.size());
        QByteArray hash((const char*)chunkHash.data(), chunkHash.size());

        bool isLast = (t->nextChunk + 1 >= t->totalChunks);
        QByteArray pkt = proto_.buildFileChunk(
            t->nextChunk, chunkData, hash, isLast);

        transport_.sendTo(t->peerIp, t->peerPort, pkt);

        t->nextChunk++;
        emit transferProgress(id, t->nextChunk, t->totalChunks);
    }

    // Schedule next batch
    if (t->nextChunk < t->totalChunks) {
        QTimer::singleShot(10, this, [this, id]() { sendNextChunks(id, 16); });
    } else {
        t->file->close();
        QByteArray donePkt = proto_.buildFileDone(true, t->fileHash);
        transport_.sendTo(t->peerIp, t->peerPort, donePkt);
        emit transferCompleted(id, t->filePath);
    }
}

void FileTransfer::pauseTransfer(const QString& id) {
    if (outgoing_.contains(id)) outgoing_[id]->paused = true;
}

void FileTransfer::resumeTransfer(const QString& id) {
    if (outgoing_.contains(id)) {
        outgoing_[id]->paused = false;
        sendNextChunks(id, 4);
    }
}