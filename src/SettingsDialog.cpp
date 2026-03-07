#include "SettingsDialog.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QGroupBox>

SettingsDialog::SettingsDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle("Settings");
    setMinimumWidth(350);
    buildUi();
}

void SettingsDialog::buildUi() {
    auto* mainLayout = new QVBoxLayout(this);

    // Identity
    auto* idGroup = new QGroupBox("Identity", this);
    auto* idLayout = new QFormLayout(idGroup);
    nameEdit_ = new QLineEdit(this);
    nameEdit_->setPlaceholderText("Your display name");
    idLayout->addRow("Name:", nameEdit_);
    mainLayout->addWidget(idGroup);

    // Transport
    auto* trGroup = new QGroupBox("Transport", this);
    auto* trLayout = new QFormLayout(trGroup);

    modeCombo_ = new QComboBox(this);
    modeCombo_->addItem("WiFi (UDP)", 0);
    modeCombo_->addItem("Bluetooth (RFCOMM)", 1);
    trLayout->addRow("Mode:", modeCombo_);

    hopsSpin_ = new QSpinBox(this);
    hopsSpin_->setRange(1, 3);
    hopsSpin_->setValue(2);
    hopsSpin_->setToolTip("Max relay hops for Bluetooth mesh (1-3)");
    trLayout->addRow("BT Relay Hops:", hopsSpin_);

    mainLayout->addWidget(trGroup);

    // Bluetooth hops only visible in BT mode
    connect(modeCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &SettingsDialog::onModeChanged);
    onModeChanged(0);

    // Buttons
    auto* btnLayout = new QHBoxLayout();
    okBtn_ = new QPushButton("OK", this);
    cancelBtn_ = new QPushButton("Cancel", this);
    btnLayout->addStretch();
    btnLayout->addWidget(okBtn_);
    btnLayout->addWidget(cancelBtn_);
    mainLayout->addLayout(btnLayout);

    connect(okBtn_, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelBtn_, &QPushButton::clicked, this, &QDialog::reject);
}

void SettingsDialog::onModeChanged(int index) {
    hopsSpin_->setEnabled(index == 1);
}

QString SettingsDialog::displayName() const { return nameEdit_->text(); }
int SettingsDialog::transportMode() const { return modeCombo_->currentIndex(); }
int SettingsDialog::bluetoothHops() const { return hopsSpin_->value(); }

void SettingsDialog::setDisplayName(const QString& n) { nameEdit_->setText(n); }
void SettingsDialog::setTransportMode(int m) { modeCombo_->setCurrentIndex(m); }
void SettingsDialog::setBluetoothHops(int h) { hopsSpin_->setValue(h); }