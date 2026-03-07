#pragma once
#include "AppController.h"
#include "ChatWidget.h"
#include "SettingsDialog.h"
#include <QMainWindow>
#include <QListWidget>
#include <QStackedWidget>
#include <QAction>
#include <QMenuBar>
#include <QStatusBar>
#include <QSplitter>
#include <QInputDialog>
#include <QFileDialog>
#include <QMap>
#include <QList>

struct ChatEntry {
    enum Type { Message, System } type;
    QString sender;   // for Message
    QString text;
    bool outgoing;    // for Message
    QDateTime timestamp;  // message timestamp (empty = use current time)
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(AppController& app, QWidget* parent = nullptr);

private:
    AppController& app_;
    ChatWidget*    chatWidget_;
    QListWidget*   contactList_;
    QSplitter*     splitter_;
    QLabel*        identityLabel_;

    // Per-peer chat history: key = full hex peer public key
    QMap<QString, QList<ChatEntry>> chatHistories_;
    QString currentPeerFp_;  // peer currently shown in the chat panel
    QString activePeerFp_;   // peer we are actually connected to (set by onConnected)

    void buildUi();
    void buildMenus();
    void connectSignals();

    void onConnect();
    void onScanNetwork();
    void onScanBluetooth();
    void onSettings();
    void onAbout();

    void onMessageReceived(const QString& text, const QString& peerFp);
    void onConnected(const QString& peerFp);
    void onDisconnected();
    void onPeerDiscovered(const QString& ip, const QString& fp);
    void onBtDeviceFound(const QString& name, const QString& addr);

    // Switch the chat panel to the given peer fingerprint
    void switchToPeer(const QString& fp);
    // Append a chat entry to history and, if peer is current, display it
    void appendEntry(const QString& fp, const ChatEntry& entry);
    // Load message history from the database for a peer
    void loadHistoryFromDb(const QString& fp);
    // Load known peers from the database into the contact list
    void loadPeersFromDb();
};