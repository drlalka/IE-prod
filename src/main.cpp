#include "AppController.h"
#include "MainWindow.h"
#include "SettingsDialog.h"
#include <QApplication>
#include <QStandardPaths>
#include <QDir>
#include <QIcon>
#include <QMessageBox>
#include <sodium.h>

int main(int argc, char* argv[]) {
    QApplication qapp(argc, argv);
    qapp.setApplicationName("P2P Messenger");
    qapp.setOrganizationName("p2p");
    qapp.setWindowIcon(QIcon(":/icon.png"));

    if (sodium_init() < 0) {
        QMessageBox::critical(nullptr, "Error", "libsodium initialization failed");
        return 1;
    }

    // Data directory
    QString dataDir = QStandardPaths::writableLocation(
        QStandardPaths::AppDataLocation);
    QDir().mkpath(dataDir);

    // App controller
    AppController app;
    if (!app.initialize(dataDir)) {
        QMessageBox::critical(nullptr, "Error", "Application initialization failed");
        return 1;
    }

    // First launch → settings dialog
    bool firstLaunch = app.displayName().isEmpty();
    if (firstLaunch) {
        SettingsDialog dlg;
        dlg.setWindowTitle("Welcome — Initial Setup");
        dlg.setDisplayName("User");
        dlg.setTransportMode(0); // WiFi
        dlg.setBluetoothHops(2);

        if (dlg.exec() == QDialog::Accepted) {
            app.setDisplayName(dlg.displayName());
            app.setTransportMode(
                dlg.transportMode() == 1 ? TransportMode::BLUETOOTH
                                         : TransportMode::WIFI);
            app.setBluetoothHops(dlg.bluetoothHops());
        } else {
            return 0; // cancelled
        }
    }

    // Main window
    MainWindow window(app);
    window.show();

    return qapp.exec();
}