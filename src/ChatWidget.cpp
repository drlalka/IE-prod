#include "ChatWidget.h"
#include <QHBoxLayout>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QDateTime>
#include <QFileInfo>
#include <QLocale>

ChatWidget::ChatWidget(QWidget* parent) : QWidget(parent) {
    buildUi();
    setAcceptDrops(true);
}

void ChatWidget::buildUi() {
    auto* layout = new QVBoxLayout(this);

    // Status
    statusLabel_ = new QLabel("Not connected", this);
    statusLabel_->setStyleSheet("font-weight: bold; color: #888;");
    layout->addWidget(statusLabel_);

    // Chat log
    chatLog_ = new QTextEdit(this);
    chatLog_->setReadOnly(true);
    chatLog_->setStyleSheet(
        "QTextEdit { background: #1e1e1e; color: #d4d4d4;"
        "font-family: 'Consolas', 'Courier New', monospace; font-size: 13px;"
        "border: 1px solid #333; border-radius: 4px; padding: 8px; }");
    layout->addWidget(chatLog_, 1);

    // File progress
    fileProgress_ = new QProgressBar(this);
    fileProgress_->setVisible(false);
    fileProgress_->setTextVisible(true);
    layout->addWidget(fileProgress_);

    // File offer bar
    fileOfferBar_ = new QWidget(this);
    auto* offerLayout = new QHBoxLayout(fileOfferBar_);
    offerLayout->setContentsMargins(0, 0, 0, 0);
    fileOfferLabel_ = new QLabel(this);
    acceptFileBtn_ = new QPushButton("Accept", this);
    rejectFileBtn_ = new QPushButton("Reject", this);
    offerLayout->addWidget(fileOfferLabel_, 1);
    offerLayout->addWidget(acceptFileBtn_);
    offerLayout->addWidget(rejectFileBtn_);
    fileOfferBar_->setVisible(false);
    layout->addWidget(fileOfferBar_);

    connect(acceptFileBtn_, &QPushButton::clicked, this, [this]() {
        fileOfferBar_->setVisible(false);
        emit fileAccepted(pendingFileId_);
    });
    connect(rejectFileBtn_, &QPushButton::clicked, this, [this]() {
        fileOfferBar_->setVisible(false);
        emit fileRejected(pendingFileId_);
    });

    // Input row
    auto* inputLayout = new QHBoxLayout();
    inputLine_ = new QLineEdit(this);
    inputLine_->setPlaceholderText("Type a message...");
    inputLine_->setStyleSheet(
        "QLineEdit { padding: 8px; border: 1px solid #444;"
        "border-radius: 4px; background: #2d2d2d; color: #fff;"
        "font-size: 13px; }");

    sendBtn_ = new QPushButton("Send", this);
    sendBtn_->setStyleSheet(
        "QPushButton { padding: 8px 16px; background: #0078d4;"
        "color: white; border: none; border-radius: 4px; font-weight: bold; }"
        "QPushButton:hover { background: #106ebe; }");

    fileBtn_ = new QPushButton("📎", this);
    fileBtn_->setToolTip("Send file (or drag & drop)");
    fileBtn_->setFixedWidth(36);

    callBtn_ = new QPushButton("📞", this);
    callBtn_->setToolTip("Start voice call");
    callBtn_->setFixedWidth(36);

    hangupBtn_ = new QPushButton("🔴", this);
    hangupBtn_->setToolTip("Hang up");
    hangupBtn_->setFixedWidth(36);
    hangupBtn_->setVisible(false);

    videoBtn_ = new QPushButton("🎥", this);
    videoBtn_->setToolTip("Start video call");
    videoBtn_->setFixedWidth(36);

    videoStopBtn_ = new QPushButton("📵", this);
    videoStopBtn_->setToolTip("Stop video");
    videoStopBtn_->setFixedWidth(36);
    videoStopBtn_->setVisible(false);

    // Video container (hidden by default)
    videoContainer_ = new QWidget(this);
    videoContainer_->setVisible(false);
    videoContainer_->setStyleSheet("background: #111; border-radius: 4px;");
    auto* videoLayout = new QHBoxLayout(videoContainer_);
    videoLayout->setContentsMargins(4, 4, 4, 4);
    // Video widgets will be added via setVideoWidgets()

    inputLayout->addWidget(inputLine_, 1);
    inputLayout->addWidget(sendBtn_);
    inputLayout->addWidget(fileBtn_);
    inputLayout->addWidget(callBtn_);
    inputLayout->addWidget(hangupBtn_);
    inputLayout->addWidget(videoBtn_);
    inputLayout->addWidget(videoStopBtn_);

    layout->insertWidget(layout->indexOf(chatLog_), videoContainer_);
    layout->addLayout(inputLayout);

    connect(sendBtn_, &QPushButton::clicked, this, &ChatWidget::onSend);
    connect(inputLine_, &QLineEdit::returnPressed, this, &ChatWidget::onSend);
    connect(fileBtn_, &QPushButton::clicked, this, &ChatWidget::onFileBtn);
    connect(callBtn_, &QPushButton::clicked, this, &ChatWidget::callRequested);
    connect(hangupBtn_, &QPushButton::clicked, this, &ChatWidget::hangupRequested);
    connect(videoBtn_, &QPushButton::clicked, this, &ChatWidget::videoCallRequested);
    connect(videoStopBtn_, &QPushButton::clicked, this, &ChatWidget::videoStopRequested);
}

void ChatWidget::onSend() {
    QString text = inputLine_->text().trimmed();
    if (text.isEmpty()) return;
    inputLine_->clear();
    emit messageSendRequested(text);
}

void ChatWidget::onFileBtn() {
    // Открываем диалог выбора файла, включая PDF
    QString path = QFileDialog::getOpenFileName(
        this,
        "Send File",
        QString(),
        "All Files (*);;PDF Files (*.pdf);;Images (*.png *.jpg *.jpeg *.gif *.bmp)"
        ";;Documents (*.doc *.docx *.txt *.odt);;Archives (*.zip *.tar *.gz *.7z)"
    );
    if (!path.isEmpty()) {
        emit fileSendRequested(path);
    }
}

void ChatWidget::setCallActive(bool active) {
    callBtn_->setVisible(!active);
    hangupBtn_->setVisible(active);
}

void ChatWidget::setVideoActive(bool active) {
    videoBtn_->setVisible(!active);
    videoStopBtn_->setVisible(active);
    videoContainer_->setVisible(active);
}

void ChatWidget::setVideoWidgets(QLabel* localPreview, QLabel* remoteDisplay) {
    auto* layout = videoContainer_->layout();
    if (!layout) return;
    // Очищаем предыдущие виджеты
    while (layout->count() > 0) {
        auto* item = layout->takeAt(0);
        // Не удаляем виджеты — их ownership у VideoManager
        delete item;
    }
    if (remoteDisplay) layout->addWidget(remoteDisplay);
    if (localPreview)  layout->addWidget(localPreview);
}

void ChatWidget::addMessage(const QString& sender, const QString& text, bool outgoing) {
    addMessage(sender, text, outgoing, QDateTime::currentDateTime());
}

void ChatWidget::addMessage(const QString& sender, const QString& text, bool outgoing,
                            const QDateTime& timestamp) {
    QString time = timestamp.toString("HH:mm:ss");
    QString color = outgoing ? "#569cd6" : "#4ec9b0";
    QString html = QString(
        "<span style='color:#666'>[%1]</span> "
        "<span style='color:%2; font-weight:bold'>%3:</span> "
        "<span style='color:#d4d4d4'>%4</span>")
        .arg(time, color, sender.toHtmlEscaped(), text.toHtmlEscaped());
    chatLog_->append(html);
}

void ChatWidget::addSystemMessage(const QString& text) {
    addSystemMessage(text, QDateTime::currentDateTime());
}

void ChatWidget::addSystemMessage(const QString& text, const QDateTime& timestamp) {
    QString time = timestamp.toString("HH:mm:ss");
    chatLog_->append(QString(
        "<span style='color:#666'>[%1]</span> "
        "<span style='color:#dcdcaa; font-style:italic'>%2</span>")
        .arg(time, text.toHtmlEscaped()));
}

void ChatWidget::setFileProgress(int percent) {
    fileProgress_->setVisible(percent > 0 && percent < 100);
    fileProgress_->setValue(percent);
}

void ChatWidget::showFileOffer(const QString& id, const QString& name, uint64_t size) {
    pendingFileId_ = id;
    QString sizeStr = QLocale().formattedDataSize(size);
    fileOfferLabel_->setText(QString("📁 File offer: %1 (%2)").arg(name, sizeStr));
    fileOfferBar_->setVisible(true);
}

void ChatWidget::clearChat() { chatLog_->clear(); }

void ChatWidget::setConnected(bool connected, const QString& peerName) {
    if (connected) {
        statusLabel_->setText("🔒 Connected to: " + peerName);
        statusLabel_->setStyleSheet("font-weight: bold; color: #4ec9b0;");
    } else {
        statusLabel_->setText("Not connected");
        statusLabel_->setStyleSheet("font-weight: bold; color: #888;");
    }
}

void ChatWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void ChatWidget::dropEvent(QDropEvent* event) {
    for (const QUrl& url : event->mimeData()->urls()) {
        if (url.isLocalFile()) {
            emit fileDropped(url.toLocalFile());
        }
    }
}