#pragma once
#include <QDialog>
#include <QComboBox>
#include <QSpinBox>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(QWidget* parent = nullptr);

    QString displayName() const;
    int transportMode() const;     // 0=WiFi, 1=Bluetooth
    int bluetoothHops() const;

    void setDisplayName(const QString& name);
    void setTransportMode(int mode);
    void setBluetoothHops(int hops);

private:
    QLineEdit*  nameEdit_;
    QComboBox*  modeCombo_;
    QSpinBox*   hopsSpin_;
    QPushButton* okBtn_;
    QPushButton* cancelBtn_;

    void buildUi();
    void onModeChanged(int index);
};