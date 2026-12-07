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
#include <QFont>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QScreen>
#include <QSignalBlocker>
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
                                   QStringLiteral("airplane-mode-symbolic"),
                                   QStringLiteral("airplane-mode")}));
    idle_ = new QToolButton(this);
    idle_->setCheckable(true);
    idle_->setAutoRaise(true);
    idle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    idle_->setText(tr("Idle inhibitor"));
    idle_->setIcon(themedIcon(activeTextColor(this),
                              16,
                              {QStringLiteral("preferences-desktop-screensaver"),
                               QStringLiteral("system-suspend-uninhibited-symbolic")}));
    toggles->addStretch(1);
    toggles->addWidget(airplane_);
    toggles->addWidget(idle_);
    toggles->addStretch(1);
    layout->addLayout(toggles);

    auto *power = new QGroupBox(this);
    auto *powerLayout = new QVBoxLayout(power);
    auto *powerHeading = new QLabel(tr("Power profile"), power);
    QFont powerFont = powerHeading->font();
    powerFont.setBold(true);
    powerHeading->setFont(powerFont);
    powerLayout->addWidget(powerHeading);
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

    connect(airplane_, &QToolButton::toggled, this, [](bool on) {
        ashell_qt_set_airplane(on);
    });
    connect(idle_, &QToolButton::toggled, this, [](bool on) {
        ashell_qt_set_idle_inhibitor(on);
    });
    connect(powerProfile_, &QComboBox::currentIndexChanged, this, [this](int index) {
        ashell_qt_set_power_profile(
            static_cast<unsigned char>(powerProfile_->itemData(index).toInt()));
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
        if (!isVisible()) {
            return;
        }
        // Panels nest QGroupBox layouts whose cached sizeHint can lag behind
        // a child visibility change on a 0 ms timer.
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
    const QSignalBlocker blocker(airplane_);
    airplane_->setChecked(state.on);
    airplane_->setEnabled(state.enabled);
}

void Settings::setIdle(const ToggleState &state)
{
    {
        const QSignalBlocker blocker(idle_);
        idle_->setChecked(state.on);
        idle_->setEnabled(state.enabled);
    }

    const QString name = state.on ? QStringLiteral("system-suspend-inhibited-symbolic")
                                  : QStringLiteral("system-suspend-uninhibited-symbolic");
    idle_->setIcon(themedIcon(activeTextColor(this),
                              16,
                              {QStringLiteral("preferences-desktop-screensaver"), name}));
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

    const QSignalBlocker blocker(powerProfile_);
    powerProfile_->setCurrentIndex(index);
    powerProfile_->setEnabled(known);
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
