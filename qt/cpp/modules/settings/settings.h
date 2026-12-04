#pragma once

#include "state.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>

#include <functional>

class AudioPanel;
class BluetoothPanel;
class BrightnessPanel;
class NetworkPanel;
class PowerPanel;
class QComboBox;
class QTimer;
class QToolButton;
class VpnPanel;

class Settings : public QWidget
{
public:
    explicit Settings(QWidget *parent = nullptr);

    void setState(const AudioState &state);
    void setAirplane(const ToggleState &state);
    void setIdle(const ToggleState &state);
    void setPowerProfile(const QString &profile);
    void setNetwork(const QJsonObject &data);
    void setBluetooth(const QJsonObject &data);
    void showPassword(qint64 id, const QString &ssid);
    void showPasswordForConnect(const QString &ssid);
    void refreshSize();
    void setBrightness(int value, int maximum, bool ddc);
    void setBattery(int percent, bool charging, const QString &status, int health, int time,
                    bool hasChargeLimit, bool chargeLimit);
    void setPeripherals(const QJsonArray &peripherals);

    std::function<void()> onResized;

private:
    void scheduleResize();

    bool updating_ = false;
    QToolButton *airplane_ = nullptr;
    QToolButton *idle_ = nullptr;
    QComboBox *powerProfile_ = nullptr;
    PowerPanel *power_ = nullptr;
    NetworkPanel *network_ = nullptr;
    BluetoothPanel *bluetooth_ = nullptr;
    VpnPanel *vpn_ = nullptr;
    AudioPanel *audio_ = nullptr;
    BrightnessPanel *brightness_ = nullptr;
    QTimer *resizeTimer_ = nullptr;
};
