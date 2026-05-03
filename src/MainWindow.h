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
    QString sender;
    QString text;
    bool outgoing;
    QDateTime timestamp;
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

    QMap<QString, QList<ChatEntry>> chatHistories_;
    QString currentPeerFp_;
    QString activePeerFp_;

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

    void switchToPeer(const QString& fp);
    void appendEntry(const QString& fp, const ChatEntry& entry);
    void loadHistoryFromDb(const QString& fp);
    void loadPeersFromDb();
};