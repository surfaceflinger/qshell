#include "modules/settings/settings.h"

#include "components/icons.h"
#include "ffi.h"
#include "modules/settings/audio.h"
#include "modules/settings/bluetooth.h"
#include "modules/settings/brightness.h"
#include "modules/settings/network.h"
#include "modules/settings/power.h"
#include "theme.h"

#include <QComboBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QScreen>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

Settings::Settings(QWidget *parent)
    : QWidget(parent, Qt::Popup)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(8);

    power_ = new PowerPanel(this);
    layout->addWidget(power_);

    auto *toggles = new QHBoxLayout();
    airplane_ = new QToolButton(this);
    airplane_->setCheckable(true);
    airplane_->setAutoRaise(true);
    airplane_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    airplane_->setText(tr("Airplane"));
    airplane_->setIcon(themedIcon(activeTextColor(this),
                                  16,
                                  {QStringLiteral("network-flightmode-on-symbolic"),
                                   QStringLiteral("airplane-mode")}));
    idle_ = new QToolButton(this);
    idle_->setCheckable(true);
    idle_->setAutoRaise(true);
    idle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    idle_->setText(tr("Idle inhibitor"));
    idle_->setIcon(themedIcon(activeTextColor(this),
                              16,
                              {QStringLiteral("system-suspend-uninhibited-symbolic"),
                               QStringLiteral("preferences-desktop-screensaver")}));
    toggles->addStretch(1);
    toggles->addWidget(airplane_);
    toggles->addWidget(idle_);
    toggles->addStretch(1);
    layout->addLayout(toggles);

    auto *power = new QGroupBox(tr("Power profile"), this);
    auto *powerLayout = new QHBoxLayout(power);
    powerProfile_ = new QComboBox(power);
    powerProfile_->addItem(tr("Power saver"), 0);
    powerProfile_->addItem(tr("Balanced"), 1);
    powerProfile_->addItem(tr("Performance"), 2);
    powerLayout->addWidget(powerProfile_);
    layout->addWidget(power);

    network_ = new NetworkPanel(this);
    layout->addWidget(network_);

    bluetooth_ = new BluetoothPanel(this);
    layout->addWidget(bluetooth_);

    vpn_ = new VpnPanel(this);
    layout->addWidget(vpn_);

    audio_ = new AudioPanel(this);
    layout->addWidget(audio_);

    brightness_ = new BrightnessPanel(this);
    layout->addWidget(brightness_);

    connect(airplane_, &QToolButton::toggled, this, [this](bool on) {
        if (!updating_) {
            ashell_qt_set_airplane(on);
        }
    });
    connect(idle_, &QToolButton::toggled, this, [this](bool on) {
        if (!updating_) {
            ashell_qt_set_idle_inhibitor(on);
        }
    });
    connect(powerProfile_, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (!updating_) {
            ashell_qt_set_power_profile(
                static_cast<unsigned char>(powerProfile_->itemData(index).toInt()));
        }
    });

    onResized = [] { };
    power_->onResized = [this] {
        scheduleResize();
    };
    network_->onResized = [this] {
        scheduleResize();
    };
    bluetooth_->onResized = [this] {
        scheduleResize();
    };
    vpn_->onResized = [this] {
        scheduleResize();
    };
    brightness_->onResized = [this] {
        scheduleResize();
    };

    resizeTimer_ = new QTimer(this);
    resizeTimer_->setSingleShot(true);
    resizeTimer_->setInterval(0);
    connect(resizeTimer_, &QTimer::timeout, this, [this] {
        for (QWidget *child : findChildren<QWidget *>()) {
            if (child->layout()) {
                child->layout()->invalidate();
            }
            child->updateGeometry();
        }
        auto *settingsLayout = this->layout();
        settingsLayout->invalidate();
        settingsLayout->activate();
        int height = settingsLayout->totalSizeHint().height();
        if (QScreen *target = screen()) {
            height = (std::min)(height, target->availableGeometry().height() - 40);
        }
        setFixedHeight(height);
        onResized();
    });

    setState({.volume = 0, .sinkMuted = false, .sourceVolume = 0, .sourceMuted = false, .maximum = 100, .step = 5});
    setFixedWidth(320);
    resize(320, sizeHint().height());
    scheduleResize();
}

void Settings::setState(const AudioState &state)
{
    audio_->setState(state);
}

void Settings::setAirplane(const ToggleState &state)
{
    updating_ = true;
    airplane_->setChecked(state.on);
    airplane_->setEnabled(state.enabled);
    updating_ = false;

    airplane_->setIcon(themedIcon(activeTextColor(this),
                                  16,
                                  {QStringLiteral("network-flightmode-on-symbolic"),
                                   QStringLiteral("airplane-mode")}));
}

void Settings::setIdle(const ToggleState &state)
{
    updating_ = true;
    idle_->setChecked(state.on);
    idle_->setEnabled(state.enabled);
    updating_ = false;

    const QString name = state.on ? QStringLiteral("system-suspend-inhibited-symbolic")
                                  : QStringLiteral("system-suspend-uninhibited-symbolic");
    idle_->setIcon(themedIcon(activeTextColor(this), 16, {name}));
    idle_->setEnabled(state.enabled);
}

void Settings::setPowerProfile(const QString &profile)
{
    int index = 1;
    bool known = true;
    if (profile == QStringLiteral("power-saver")) {
        index = 0;
    } else if (profile == QStringLiteral("performance")) {
        index = 2;
    } else if (profile == QStringLiteral("unknown")) {
        known = false;
    }

    updating_ = true;
    powerProfile_->setCurrentIndex(index);
    powerProfile_->setEnabled(known);
    updating_ = false;
}

void Settings::setNetwork(const QJsonObject &data)
{
    network_->setNetwork(data);
    vpn_->setNetwork(data);
}

void Settings::setBluetooth(const QJsonObject &data)
{
    bluetooth_->setBluetooth(data);
}

void Settings::showPassword(qint64 id, const QString &ssid)
{
    network_->showPassword(id, ssid);
}

void Settings::showPasswordForConnect(const QString &ssid)
{
    network_->showPasswordForConnect(ssid);
}

void Settings::refreshSize()
{
    scheduleResize();
}

void Settings::setBrightness(int value, int maximum, bool ddc)
{
    brightness_->setBrightness(value, maximum, ddc);
}

void Settings::setBattery(int percent, bool charging, const QString &status, int health, int time,
                          bool hasChargeLimit, bool chargeLimit)
{
    power_->setBattery(percent, charging, status, health, time, hasChargeLimit, chargeLimit);
}

void Settings::setPeripherals(const QJsonArray &peripherals)
{
    power_->setPeripherals(peripherals);
}

void Settings::scheduleResize()
{
    resizeTimer_->start();
}
