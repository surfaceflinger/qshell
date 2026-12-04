#pragma once

#include <QJsonArray>
#include <QString>
#include <QWidget>

#include <functional>

class QToolButton;

class PowerPanel : public QWidget
{
public:
    explicit PowerPanel(QWidget *parent = nullptr);

    void setBattery(int percent, bool charging, const QString &status, int health, int time,
                    bool hasChargeLimit, bool chargeLimit);
    void setPeripherals(const QJsonArray &peripherals);

    std::function<void()> onResized;

private:
    static QString formatDuration(int seconds);
    static QString statusLabel(const QString &status);
    void showBatteryMenu();
    void showPowerMenu();
    bool confirmAction(const QString &title, const QString &text);

    QToolButton *batteryButton_ = nullptr;
    QToolButton *powerButton_ = nullptr;
    int batteryPercent_ = -1;
    bool batteryCharging_ = false;
    QString batteryStatus_;
    int batteryHealth_ = -1;
    int batteryTime_ = -1;
    bool batteryHasChargeLimit_ = false;
    bool batteryChargeLimit_ = false;
    QJsonArray peripherals_;
};
