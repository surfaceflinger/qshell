#pragma once

#include <LayerShellQt/Window>

#include "components/tooltip.h"
#include "state.h"

#include <QColor>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVector>

#include <QWidget>
#include <functional>
#include <memory>

class IndicatorButton;
class IndicatorGroup;
class MediaPlayer;
class Notifications;
class Privacy;
class QGridLayout;
class QHBoxLayout;
class QJsonObject;
class QScreen;
class QTimer;
class QToolButton;
class Settings;
class Tempo;
class Tooltip;
class Tray;
class Workspaces;

class Bar : public QWidget
{
public:
    explicit Bar(QScreen *screen, bool bottom);

    QScreen *targetScreen() const;

    void setWorkspaces(const QJsonArray &items);
    void setAudio(const AudioState &state);
    void setAirplane(const ToggleState &state);
    void setIdle(const ToggleState &state);
    void setPower(const QString &profile);
    void setBattery(int percent, bool charging, const QString &status, int health, int time,
                    bool hasChargeLimit, bool chargeLimit);
    void setPeripherals(const QJsonArray &peripherals);
    void setNetwork(const QJsonObject &data);
    void setBluetooth(const QJsonObject &data);
    void setMedia(const QJsonObject &player);
    void setNotifications(const QJsonArray &items);
    void setTray(const QJsonArray &items);
    void setWeather(const QJsonObject &data);
    void setPrivacy(const QJsonObject &data);
    void setDnd(bool on);
    void setBrightness(int value, int maximum, bool ddc);
    void applyConfig();
    void showWifiPassword(qint64 id, const QString &ssid);
    bool settingsVisible() const;

    std::function<void(bool)> onDndChanged;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void openSettings();
    void openPopup(QWidget *popup, QWidget *anchor);
    void placePopup(QWidget *popup, QWidget *anchor);
    void positionSettings();
    void syncPopupState();
    QToolButton *makeIndicator();
    void setIndicator(QToolButton *button, const QStringList &names, const QString &tooltip,
                      bool visible, const QColor &color = QColor());

    QScreen *screen_;
    bool bottom_ = false;
    std::unique_ptr<Tooltip> tooltip_;
    QTimer *tooltipHideTimer_ = nullptr;
    QVector<TooltipRow> peripheralRows_;
    int volume_ = 0;
    int maxVolume_ = 100;
    int volumeStep_ = 5;
    QWidget *left_ = nullptr;
    QWidget *right_ = nullptr;
    Workspaces *workspaces_ = nullptr;
    Tempo *clock_ = nullptr;
    QToolButton *idleIndicator_ = nullptr;
    QToolButton *powerProfileIndicator_ = nullptr;
    QToolButton *audioIndicator_ = nullptr;
    QToolButton *micIndicator_ = nullptr;
    QToolButton *bluetoothIndicator_ = nullptr;
    QToolButton *networkIndicator_ = nullptr;
    QToolButton *vpnIndicator_ = nullptr;
    QToolButton *batteryIndicator_ = nullptr;
    QToolButton *brightnessIndicator_ = nullptr;
    QToolButton *peripheralIndicator_ = nullptr;
    MediaPlayer *mediaPlayer_ = nullptr;
    Privacy *privacy_ = nullptr;
    Notifications *notifications_ = nullptr;
    Tray *tray_ = nullptr;
    QToolButton *settingsButton_ = nullptr;
    IndicatorGroup *indicatorGroup_ = nullptr;
    Settings *settings_ = nullptr;
    QTimer *popupCloseTimer_ = nullptr;
    QWidget *activePopup_ = nullptr;
    bool popupOpen_ = false;
    LayerShellQt::Window *layer_ = nullptr;
};
