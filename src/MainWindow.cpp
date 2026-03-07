#include "MainWindow.h"
#include <QApplication>
#include <QMessageBox>
#include <QDateTime>
#include <QLocale>
#include <QFileInfo>

MainWindow::MainWindow(AppController& app, QWidget* parent)
    : QMainWindow(parent), app_(app)
{
    buildUi();
    buildMenus();
    connectSignals();
    loadPeersFromDb();

    setWindowTitle("P2P Encrypted Messenger");
    resize(900, 600);
}

void MainWindow::buildUi() {
    splitter_ = new QSplitter(Qt::Horizontal, this);

    contactList_ = new QListWidget(this);
    contactList_->setMaximumWidth(250);
    contactList_->setMinimumWidth(150);
    contactList_->setStyleSheet(
        "QListWidget { background: #252526; color: #ccc; border: none;"
        "font-size: 13px; }"
        "QListWidget::item { padding: 10px; border-bottom: 1px solid #333; }"
        "QListWidget::item:selected { background: #094771; color: white; }"
        "QListWidget::item:hover { background: #2a2d2e; }");

    chatWidget_ = new ChatWidget(this);

    splitter_->addWidget(contactList_);
    splitter_->addWidget(chatWidget_);
    splitter_->setStretchFactor(0, 0);
    splitter_->setStretchFactor(1, 1);

    setCentralWidget(splitter_);

    identityLabel_ = new QLabel(this);
    identityLabel_->setText("ID: " + app_.fingerprint());
    statusBar()->addPermanentWidget(identityLabel_);
    statusBar()->showMessage("Ready");

    setStyleSheet(
        "QMainWindow { background: #1e1e1e; }"
        "QMenuBar { background: #333; color: #ccc; }"
        "QMenuBar::item:selected { background: #094771; }"
        "QMenu { background: #252526; color: #ccc; border: 1px solid #444; }"
        "QMenu::item:selected { background: #094771; }"
        "QStatusBar { background: #007acc; color: white; }"
        "QSplitter::handle { background: #333; width: 1px; }");
}

void MainWindow::buildMenus() {
    auto* fileMenu = menuBar()->addMenu("&File");

    // Qt6.4+ API: addAction(text, shortcut, object, slot)
    fileMenu->addAction("&Connect...", QKeySequence("Ctrl+N"),
                        this, &MainWindow::onConnect);
    fileMenu->addAction("&Send File...", QKeySequence("Ctrl+O"),
                        this, [this]() {
        QString path = QFileDialog::getOpenFileName(this, "Send File");
        if (!path.isEmpty()) app_.sendFile(path);
    });
    fileMenu->addSeparator();
    fileMenu->addAction("&Quit", QKeySequence("Ctrl+Q"),
                        qApp, &QApplication::quit);

    auto* netMenu = menuBar()->addMenu("&Network");
    netMenu->addAction("Scan &WiFi Network...", this, &MainWindow::onScanNetwork);
    netMenu->addAction("Scan &Bluetooth...", this, &MainWindow::onScanBluetooth);

    auto* toolsMenu = menuBar()->addMenu("&Tools");
    toolsMenu->addAction("&Settings...", this, &MainWindow::onSettings);

    auto* helpMenu = menuBar()->addMenu("&Help");
    helpMenu->addAction("&About", this, &MainWindow::onAbout);
}

void MainWindow::connectSignals() {
    connect(&app_, &AppController::messageReceived,
            this, &MainWindow::onMessageReceived);
    connect(&app_, &AppController::messageSent, this,
            [this](const QString& text) {
                appendEntry(currentPeerFp_,
                            {ChatEntry::Message, "Me", text, true});
            });
    connect(&app_, &AppController::connected,
            this, &MainWindow::onConnected);
    connect(&app_, &AppController::disconnected,
            this, &MainWindow::onDisconnected);
    connect(&app_, &AppController::peerDiscovered,
            this, &MainWindow::onPeerDiscovered);
    connect(&app_, &AppController::btDeviceFound,
            this, &MainWindow::onBtDeviceFound);
    connect(&app_, &AppController::fileOffered, chatWidget_,
            &ChatWidget::showFileOffer);
    connect(&app_, &AppController::fileProgress, this,
            [this](const QString&, int pct) { chatWidget_->setFileProgress(pct); });
    connect(&app_, &AppController::fileCompleted, this,
            [this](const QString&, const QString& path) {
                appendEntry(currentPeerFp_,
                            {ChatEntry::System, {}, "File saved: " + path, false});
                chatWidget_->setFileProgress(0);
            });
    connect(&app_, &AppController::incomingCall, this,
            [this](const QString& id) {
                // Диалог показываем в следующем цикле событий — иначе он может
                // заблокировать обработку сетевых пакетов до показа
                QMetaObject::invokeMethod(this, [this, id]() {
                    auto r = QMessageBox::question(this, "Incoming Call",
                        "Incoming voice call. Accept?",
                        QMessageBox::Yes | QMessageBox::No);
                    if (r == QMessageBox::Yes) {
                        app_.acceptCall(id);
                    } else {
                        app_.rejectCall(id);
                    }
                }, Qt::QueuedConnection);
            });
    connect(&app_, &AppController::callRinging, this,
            [this](const QString&) {
                appendEntry(currentPeerFp_,
                            {ChatEntry::System, {}, "📞 Calling...", false});
                chatWidget_->setCallActive(true);
                statusBar()->showMessage("Calling...");
            });
    connect(&app_, &AppController::callStarted, this,
            [this](const QString&) {
                appendEntry(currentPeerFp_,
                            {ChatEntry::System, {}, "📞 Call connected", false});
                chatWidget_->setCallActive(true);
                statusBar()->showMessage("In call...");
            });
    connect(&app_, &AppController::callEnded, this,
            [this](const QString&, uint64_t durationMs) {
                int secs = durationMs / 1000;
                appendEntry(currentPeerFp_,
                            {ChatEntry::System, {},
                             QString("📞 Call ended (%1:%2)")
                             .arg(secs / 60, 2, 10, QChar('0'))
                             .arg(secs % 60, 2, 10, QChar('0')), false});
                chatWidget_->setCallActive(false);
                chatWidget_->setVideoActive(false);
                statusBar()->showMessage("Ready");
            });
    connect(&app_, &AppController::videoStarted, this,
            [this](const QString&) {
                appendEntry(currentPeerFp_,
                            {ChatEntry::System, {}, "🎥 Video started", false});
                chatWidget_->setVideoWidgets(
                    app_.videoManager()->localPreview(),
                    app_.videoManager()->remoteDisplay());
                chatWidget_->setVideoActive(true);
                statusBar()->showMessage("Video call active");
            });
    connect(&app_, &AppController::videoEnded, this,
            [this](const QString&) {
                appendEntry(currentPeerFp_,
                            {ChatEntry::System, {}, "🎥 Video ended", false});
                chatWidget_->setVideoActive(false);
                statusBar()->showMessage("Ready");
            });
    connect(&app_, &AppController::error, this,
            [this](const QString& msg) {
                if (!msg.isEmpty())
                    statusBar()->showMessage("Error: " + msg, 5000);
            });
    connect(&app_, &AppController::scanFinished, this,
            [this]() {
                statusBar()->showMessage("Scan complete", 4000);
            });

    // Chat widget signals
    connect(chatWidget_, &ChatWidget::messageSendRequested, this,
            [this](const QString& text) { app_.sendMessage(text); });
    connect(chatWidget_, &ChatWidget::fileDropped, this,
            [this](const QString& path) { app_.sendFile(path); });
    connect(chatWidget_, &ChatWidget::fileSendRequested, this,
            [this](const QString& path) {
                if (!app_.isConnected()) {
                    statusBar()->showMessage("Not connected", 3000);
                    return;
                }
                QString id = app_.sendFile(path);
                if (!id.isEmpty()) {
                    QFileInfo fi(path);
                    appendEntry(currentPeerFp_,
                                {ChatEntry::System, {},
                                 QString("📤 Sending: %1 (%2)")
                                 .arg(fi.fileName(),
                                      QLocale().formattedDataSize(fi.size())),
                                 false});
                }
            });
    connect(chatWidget_, &ChatWidget::fileAccepted, this,
            [this](const QString& id) {
                QString savePath = QFileDialog::getSaveFileName(this, "Save File");
                if (!savePath.isEmpty()) app_.acceptFile(id, savePath);
            });
    connect(chatWidget_, &ChatWidget::fileRejected, this,
            [this](const QString& id) { app_.rejectFile(id); });
    connect(chatWidget_, &ChatWidget::callRequested, this,
            [this]() { app_.startCall(); });
    connect(chatWidget_, &ChatWidget::hangupRequested, this,
            [this]() { app_.hangupCall(); });
    connect(chatWidget_, &ChatWidget::videoCallRequested, this,
            [this]() {
                if (!app_.isConnected()) {
                    statusBar()->showMessage("Not connected", 3000);
                    return;
                }
                // Подключаем видео-виджеты к ChatWidget
                chatWidget_->setVideoWidgets(
                    app_.videoManager()->localPreview(),
                    app_.videoManager()->remoteDisplay());
                app_.startVideo();
            });
    connect(chatWidget_, &ChatWidget::videoStopRequested, this,
            [this]() { app_.stopVideo(); });

    // Contact list: single-click → switch chat panel
    connect(contactList_, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem* current, QListWidgetItem*) {
                if (!current) return;
                QString fp = current->data(Qt::UserRole + 1).toString();
                if (!fp.isEmpty() && fp != currentPeerFp_)
                    switchToPeer(fp);
            });

    // Contact list double-click → connect
    connect(contactList_, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem* item) {
                QString addr = item->data(Qt::UserRole).toString();
                if (!addr.isEmpty()) app_.connectToPeer(addr);
            });
}

void MainWindow::onConnect() {
    bool ok;
    QString addr = QInputDialog::getText(this, "Connect to Peer",
        app_.transportMode() == TransportMode::WIFI
            ? "Enter IP address:" : "Enter Bluetooth address:",
        QLineEdit::Normal, "127.0.0.1", &ok);
    if (ok && !addr.isEmpty()) {
        statusBar()->showMessage("Connecting to " + addr + "...");
        app_.connectToPeer(addr);
    }
}

void MainWindow::onScanNetwork() {
    bool ok;
    QString subnet = QInputDialog::getText(this, "Scan Network",
        "Enter subnet (e.g. 192.168.1):",
        QLineEdit::Normal, "192.168.1", &ok);
    if (ok && !subnet.isEmpty()) {
        statusBar()->showMessage("Scanning " + subnet + ".1-254 ...");
        app_.scanNetwork(subnet);
        // статусбар обновится через сигнал scanFinished → "Scan complete"
    }
}

void MainWindow::onScanBluetooth() {
    statusBar()->showMessage("Scanning Bluetooth (15s)...");
    app_.scanBluetooth();
    // статусбар обновится через сигнал scanFinished → "Scan complete"
}

void MainWindow::onSettings() {
    SettingsDialog dlg(this);
    dlg.setDisplayName(app_.displayName());
    dlg.setTransportMode(app_.transportMode() == TransportMode::BLUETOOTH ? 1 : 0);
    dlg.setBluetoothHops(app_.bluetoothHops());

    if (dlg.exec() == QDialog::Accepted) {
        app_.setDisplayName(dlg.displayName());
        app_.setTransportMode(
            dlg.transportMode() == 1 ? TransportMode::BLUETOOTH : TransportMode::WIFI);
        app_.setBluetoothHops(dlg.bluetoothHops());
        statusBar()->showMessage("Settings saved", 3000);
    }
}

void MainWindow::onAbout() {
    QMessageBox::about(this, "P2P Encrypted Messenger",
        "<h3>P2P Encrypted Messenger</h3>"
        "<p>End-to-end encrypted peer-to-peer messenger</p>"
        "<table>"
        "<tr><td>Identity:</td><td><b>Ed25519</b></td></tr>"
        "<tr><td>Key exchange:</td><td><b>X25519 ECDH</b></td></tr>"
        "<tr><td>Encryption:</td><td><b>XChaCha20-Poly1305</b></td></tr>"
        "<tr><td>Transport:</td><td><b>UDP / Bluetooth RFCOMM</b></td></tr>"
        "<tr><td>BT Relay:</td><td><b>Up to 3 hops</b></td></tr>"
        "</table>"
        "<p>Your fingerprint:<br><code>" + app_.fingerprint() + "</code></p>");
}

void MainWindow::onMessageReceived(const QString& text, const QString& peerFp) {
    appendEntry(peerFp, {ChatEntry::Message, peerFp.left(8), text, false});
}

void MainWindow::onConnected(const QString& peerFp) {
    // Save peer to database so it appears on next startup
    StoredPeer sp;
    sp.fingerprint = peerFp;
    sp.displayName = peerFp.left(16);
    sp.lastSeen = QDateTime::currentDateTime();
    sp.online = true;
    app_.storage().savePeer(sp);

    // Load previous message history from database if not already loaded
    loadHistoryFromDb(peerFp);

    // Add session-established message to this peer's history
    chatHistories_[peerFp].append(
        {ChatEntry::System, {}, "🔒 Encrypted session established", false,
         QDateTime::currentDateTime()});

    activePeerFp_ = peerFp;

    // Switch to (or stay on) this peer's chat panel
    currentPeerFp_ = peerFp;
    chatWidget_->setConnected(true, peerFp.left(16));
    chatWidget_->clearChat();
    for (const auto& e : chatHistories_[peerFp]) {
        if (e.type == ChatEntry::System)
            chatWidget_->addSystemMessage(e.text, e.timestamp);
        else
            chatWidget_->addMessage(e.sender, e.text, e.outgoing, e.timestamp);
    }
    statusBar()->showMessage("Connected to " + peerFp.left(16));

    // Add to contact list if not already present
    for (int i = 0; i < contactList_->count(); i++) {
        if (contactList_->item(i)->data(Qt::UserRole + 1) == peerFp)
            return;
    }
    auto* item = new QListWidgetItem("🟢 " + peerFp.left(16));
    item->setData(Qt::UserRole + 1, peerFp);
    contactList_->addItem(item);
    // Select the newly added item so it becomes current
    contactList_->setCurrentItem(item);
}

void MainWindow::onDisconnected() {
    chatWidget_->setConnected(false);
    appendEntry(currentPeerFp_, {ChatEntry::System, {}, "Disconnected", false});
    activePeerFp_.clear();
    statusBar()->showMessage("Disconnected");
}

void MainWindow::onPeerDiscovered(const QString& ip, const QString& fp) {
    for (int i = 0; i < contactList_->count(); i++) {
        if (contactList_->item(i)->data(Qt::UserRole).toString() == ip)
            return;
    }
    auto* item = new QListWidgetItem("⚪ " + fp.left(16) + " (" + ip + ")");
    item->setData(Qt::UserRole, ip);
    item->setData(Qt::UserRole + 1, fp);
    contactList_->addItem(item);
    statusBar()->showMessage("Found peer: " + ip, 3000);
}

void MainWindow::onBtDeviceFound(const QString& name, const QString& addr) {
    for (int i = 0; i < contactList_->count(); i++) {
        if (contactList_->item(i)->data(Qt::UserRole).toString() == addr)
            return;
    }
    auto* item = new QListWidgetItem("🔵 " + name + " (" + addr + ")");
    item->setData(Qt::UserRole, addr);
    contactList_->addItem(item);
    statusBar()->showMessage("Found BT device: " + name, 3000);
}

void MainWindow::switchToPeer(const QString& fp) {
    currentPeerFp_ = fp;

    // Load previous message history from database if not already loaded
    loadHistoryFromDb(fp);

    chatWidget_->clearChat();
    for (const auto& e : chatHistories_[fp]) {
        if (e.type == ChatEntry::System)
            chatWidget_->addSystemMessage(e.text, e.timestamp);
        else
            chatWidget_->addMessage(e.sender, e.text, e.outgoing, e.timestamp);
    }
    // Show as connected only when the app is actually connected to this peer
    chatWidget_->setConnected(app_.isConnected() && fp == activePeerFp_, fp.left(16));
}

void MainWindow::appendEntry(const QString& fp, const ChatEntry& entry) {
    ChatEntry e = entry;
    if (!e.timestamp.isValid())
        e.timestamp = QDateTime::currentDateTime();
    if (!fp.isEmpty())
        chatHistories_[fp].append(e);
    // Only display if this peer is currently shown
    if (fp != currentPeerFp_) return;
    if (e.type == ChatEntry::System)
        chatWidget_->addSystemMessage(e.text, e.timestamp);
    else
        chatWidget_->addMessage(e.sender, e.text, e.outgoing, e.timestamp);
}

void MainWindow::loadHistoryFromDb(const QString& fp) {
    // Only load from DB once — skip if we already have in-memory history
    if (chatHistories_.contains(fp))
        return;

    auto msgs = app_.storage().getMessages(fp);
    QList<ChatEntry> entries;
    for (const auto& m : msgs) {
        ChatEntry e;
        e.type = ChatEntry::Message;
        e.sender = m.outgoing ? "Me" : fp.left(8);
        e.text = m.text;
        e.outgoing = m.outgoing;
        e.timestamp = m.timestamp;
        entries.append(e);
    }
    chatHistories_[fp] = entries;
}

void MainWindow::loadPeersFromDb() {
    auto peers = app_.storage().getAllPeers();
    for (const auto& p : peers) {
        // Skip if already in the contact list
        bool found = false;
        for (int i = 0; i < contactList_->count(); i++) {
            if (contactList_->item(i)->data(Qt::UserRole + 1) == p.fingerprint) {
                found = true;
                break;
            }
        }
        if (found) continue;

        auto* item = new QListWidgetItem("⚪ " + (p.displayName.isEmpty()
                                                    ? p.fingerprint.left(16)
                                                    : p.displayName));
        item->setData(Qt::UserRole + 1, p.fingerprint);
        if (!p.lastIp.isEmpty())
            item->setData(Qt::UserRole, p.lastIp);
        contactList_->addItem(item);
    }
}