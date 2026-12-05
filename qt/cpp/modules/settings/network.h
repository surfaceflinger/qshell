#pragma once

#include <QIcon>
#include <QWidget>

#include <functional>

class QGroupBox;
class QJsonObject;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTimer;
class QToolButton;

class NetworkPanel : public QWidget
{
public:
    explicit NetworkPanel(QWidget *parent = nullptr);

    void setNetwork(const QJsonObject &data);
    void showPassword(qint64 id, const QString &ssid);
    void showPasswordForConnect(const QString &ssid);

    std::function<void()> onResized;

protected:
    void hideEvent(QHideEvent *event) override;

private:
    void showWifiMenu(const QPoint &position);
    void submitPassword();
    void cancelPassword();
    QIcon signalIcon(int strength);

    QToolButton *wifi_ = nullptr;
    QGroupBox *networkGroup_ = nullptr;
    QToolButton *networkScan_ = nullptr;
    QListWidget *wifiList_ = nullptr;
    QGroupBox *passwordBox_ = nullptr;
    QLabel *passwordLabel_ = nullptr;
    QLineEdit *passwordEdit_ = nullptr;
    QPushButton *passwordConnect_ = nullptr;
    QPushButton *passwordCancel_ = nullptr;
    qint64 passwordId_ = -1;
    QString passwordSsid_;
    QString pendingSsid_;
    QTimer *connectTimeout_ = nullptr;
    QString networkSignature_;
    bool wifiListShown_ = true;
};

class VpnPanel : public QWidget
{
public:
    explicit VpnPanel(QWidget *parent = nullptr);

    void setNetwork(const QJsonObject &data);

    std::function<void()> onResized;

private:
    bool shown_ = false;
    QGroupBox *vpnGroup_ = nullptr;
    QToolButton *vpnHeaderButton_ = nullptr;
    QListWidget *vpnList_ = nullptr;
    QString signature_;
};
