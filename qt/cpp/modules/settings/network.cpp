#include "modules/settings/network.h"

#include "components/icons.h"
#include "config.h"
#include "ffi.h"
#include "theme.h"

#include <QFont>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

NetworkPanel::NetworkPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    networkGroup_ = new QGroupBox(this);
    auto *networkLayout = new QVBoxLayout(networkGroup_);
    auto *networkHeader = new QHBoxLayout();
    wifi_ = new QToolButton(networkGroup_);
    wifi_->setCheckable(true);
    wifi_->setAutoRaise(true);
    wifi_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    wifi_->setText(tr("Wi-Fi"));
    wifi_->setIcon(themedIcon(activeTextColor(this),
                              16,
                              {QStringLiteral("network-wireless-signal-good"),
                               QStringLiteral("network-wireless-signal-good-symbolic"),
                               QStringLiteral("network-wireless")}));
    wifi_->setToolTip(tr("Wi-Fi"));
    networkScan_ = makeIconButton(networkGroup_,
                                  {QStringLiteral("view-refresh"),
                                   QStringLiteral("view-refresh-symbolic")},
                                  tr("Scan"));
    networkHeader->addWidget(wifi_);
    networkHeader->addStretch(1);
    networkHeader->addWidget(networkScan_);
    if (auto *more = makeMoreButton(networkGroup_, config.wifi_more_cmd)) {
        networkHeader->addWidget(more);
    }
    networkLayout->addLayout(networkHeader);
    wifiList_ = new QListWidget(networkGroup_);
    wifiList_->setMaximumHeight(110);
    networkLayout->addWidget(wifiList_);
    layout->addWidget(networkGroup_);

    passwordBox_ = new QGroupBox(tr("Wi-Fi password"), this);
    auto *passwordLayout = new QVBoxLayout(passwordBox_);
    passwordLabel_ = new QLabel(passwordBox_);
    passwordEdit_ = new QLineEdit(passwordBox_);
    passwordEdit_->setEchoMode(QLineEdit::Password);
    auto *passwordButtons = new QHBoxLayout();
    passwordCancel_ = new QPushButton(tr("Cancel"), passwordBox_);
    passwordConnect_ = new QPushButton(tr("Connect"), passwordBox_);
    passwordButtons->addStretch(1);
    passwordButtons->addWidget(passwordCancel_);
    passwordButtons->addWidget(passwordConnect_);
    passwordLayout->addWidget(passwordLabel_);
    passwordLayout->addWidget(passwordEdit_);
    passwordLayout->addLayout(passwordButtons);
    passwordBox_->setVisible(false);
    layout->addWidget(passwordBox_);

    connectTimeout_ = new QTimer(this);
    connectTimeout_->setSingleShot(true);
    connectTimeout_->setInterval(8000);
    connect(connectTimeout_, &QTimer::timeout, this, [this] {
        if (pendingSsid_.isEmpty()) {
            return;
        }
        const QString ssid = pendingSsid_;
        pendingSsid_.clear();
        showPasswordForConnect(ssid);
    });

    connect(wifi_, &QToolButton::toggled, this, [this](bool on) {
        if (!updating_) {
            ashell_qt_set_wifi(on);
        }
    });
    connect(networkScan_, &QToolButton::clicked, this, [] {
        ashell_qt_scan_wifi();
    });
    connect(wifiList_, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (updating_) {
            return;
        }
        if (item->checkState() != Qt::Checked) {
            // Wi-Fi picks one network: unchecking the current one is a no-op.
            const QSignalBlocker blocker(wifiList_);
            item->setCheckState(Qt::Checked);
            return;
        }

        const QString ssid = item->data(Qt::UserRole).toString();
        const bool known = item->data(Qt::UserRole + 1).toBool();
        const bool open = item->data(Qt::UserRole + 2).toBool();

        if (!known && !open) {
            // A new secured network: ask first, the service can't create it without a passphrase.
            const QSignalBlocker blocker(wifiList_);
            item->setCheckState(Qt::Unchecked);
            showPasswordForConnect(ssid);
            return;
        }

        {
            const QSignalBlocker blocker(wifiList_);
            for (int index = 0; index < wifiList_->count(); index++) {
                QListWidgetItem *other = wifiList_->item(index);
                if (other != item) {
                    other->setCheckState(Qt::Unchecked);
                }
            }
        }
        ashell_qt_connect_wifi(ssid.toUtf8().constData(), nullptr);
    });
    wifiList_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(wifiList_,
            &QListWidget::customContextMenuRequested,
            this,
            &NetworkPanel::showWifiMenu);
    connect(passwordConnect_, &QPushButton::clicked, this, &NetworkPanel::submitPassword);
    connect(passwordCancel_, &QPushButton::clicked, this, &NetworkPanel::cancelPassword);
    connect(passwordEdit_, &QLineEdit::returnPressed, this, &NetworkPanel::submitPassword);
}

void NetworkPanel::setNetwork(const QJsonObject &data)
{
    const bool available = data.value("available").toBool();
    const bool enabled = data.value("wifi_enabled").toBool();

    updating_ = true;
    wifi_->setEnabled(available);
    wifi_->setChecked(enabled);
    networkGroup_->setEnabled(available);
    networkScan_->setEnabled(enabled);
    if (wifiListShown_ != enabled) {
        wifiListShown_ = enabled;
        wifiList_->setVisible(enabled);
        if (onResized) {
            onResized();
        }
    }
    updating_ = false;

    wifi_->setIcon(themedIcon(activeTextColor(this),
                              16,
                              enabled ? QStringList{QStringLiteral("network-wireless-signal-good"),
                                                    QStringLiteral(
                                                        "network-wireless-signal-good-symbolic")}
                                      : QStringList{
                                            QStringLiteral("network-wireless-disconnected-symbolic")}));

    QStringList active;
    for (const auto &value : data.value("active").toArray()) {
        active << value.toObject().value("name").toString();
    }

    std::vector<QJsonObject> networks;
    QString signature = QString::number(enabled ? 1 : 0) + active.join(QLatin1Char(','));
    for (const auto &value : data.value("networks").toArray()) {
        const QJsonObject network = value.toObject();
        networks.push_back(network);
        signature += QLatin1Char('|') + network.value("ssid").toString()
            + QLatin1Char(network.value("known").toBool() ? 'k' : 'u')
            + QLatin1Char(network.value("public").toBool() ? 'p' : 's')
            + QLatin1Char(network.value("working").toBool() ? 'w' : '-')
            + QString::number(network.value("strength").toInt());
    }

    if (!pendingSsid_.isEmpty()) {
        bool connected = active.contains(pendingSsid_);
        for (const QJsonObject &network : networks) {
            if (network.value("ssid").toString() == pendingSsid_
                && network.value("working").toBool()) {
                connected = true;
            }
        }
        if (connected) {
            pendingSsid_.clear();
            connectTimeout_->stop();
        }
    }
    if (signature == networkSignature_) {
        return;
    }
    networkSignature_ = signature;

    std::ranges::sort(networks, [](const QJsonObject &a, const QJsonObject &b) {
        const bool aWorking = a.value("working").toBool();
        const bool bWorking = b.value("working").toBool();
        if (aWorking != bWorking) {
            return aWorking;
        }
        const int aStrength = a.value("strength").toInt();
        const int bStrength = b.value("strength").toInt();
        if (aStrength != bStrength) {
            return aStrength > bStrength;
        }
        return a.value("ssid").toString() < b.value("ssid").toString();
    });

    const QSignalBlocker blocker(wifiList_);
    wifiList_->clear();
    for (const QJsonObject &network : networks) {
        const QString ssid = network.value("ssid").toString();
        const bool working = network.value("working").toBool();
        const int strength = network.value("strength").toInt();

        auto *item = new QListWidgetItem(signalIcon(strength),
                                         QStringLiteral("%1 (%2%)").arg(ssid).arg(strength),
                                         wifiList_);
        item->setData(Qt::UserRole, ssid);
        item->setData(Qt::UserRole + 1, network.value("known").toBool());
        item->setData(Qt::UserRole + 2, network.value("public").toBool());
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(working ? Qt::Checked : Qt::Unchecked);

        if (working) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        }
    }
}

void NetworkPanel::showPassword(qint64 id, const QString &ssid)
{
    pendingSsid_.clear();
    connectTimeout_->stop();
    passwordId_ = id;
    passwordSsid_ = ssid;
    passwordLabel_->setText(tr("Password for %1:").arg(ssid).toHtmlEscaped());
    passwordEdit_->clear();
    passwordBox_->setVisible(true);
    window()->raise();
    window()->activateWindow();
    passwordEdit_->setFocus(Qt::OtherFocusReason);
    passwordEdit_->selectAll();
    if (onResized) {
        onResized();
    }
}

void NetworkPanel::showPasswordForConnect(const QString &ssid)
{
    pendingSsid_.clear();
    connectTimeout_->stop();
    passwordId_ = -1;
    passwordSsid_ = ssid;
    passwordLabel_->setText(tr("Password for %1:").arg(ssid).toHtmlEscaped());
    passwordEdit_->clear();
    passwordBox_->setVisible(true);
    window()->raise();
    window()->activateWindow();
    passwordEdit_->setFocus(Qt::OtherFocusReason);
    passwordEdit_->selectAll();
    if (onResized) {
        onResized();
    }
}

void NetworkPanel::showWifiMenu(const QPoint &position)
{
    QListWidgetItem *item = wifiList_->itemAt(position);
    if (!item) {
        return;
    }

    const QString ssid = item->data(Qt::UserRole).toString();
    const bool working = item->checkState() == Qt::Checked;
    const bool known = item->data(Qt::UserRole + 1).toBool();
    const bool open = item->data(Qt::UserRole + 2).toBool();

    QMenu menu(this);
    if (working) {
        menu.addAction(tr("Disconnect"), [ssid] {
            ashell_qt_disconnect_wifi(ssid.toUtf8().constData());
        });
    } else {
        menu.addAction(tr("Connect"), [this, ssid, known, open] {
            if (!known && !open) {
                showPasswordForConnect(ssid);
            } else {
                ashell_qt_connect_wifi(ssid.toUtf8().constData(), nullptr);
            }
        });
    }
    if (known) {
        menu.addAction(tr("Forget"), [ssid] {
            ashell_qt_forget_wifi(ssid.toUtf8().constData());
        });
    }
    menu.exec(wifiList_->viewport()->mapToGlobal(position));
}

void NetworkPanel::submitPassword()
{
    if (passwordId_ >= 0) {
        ashell_qt_reply_wifi_password(static_cast<unsigned long long>(passwordId_),
                                      passwordEdit_->text().toUtf8().constData(),
                                      false);
    } else if (!passwordSsid_.isEmpty()) {
        const QString ssid = passwordSsid_;
        ashell_qt_connect_wifi(ssid.toUtf8().constData(),
                               passwordEdit_->text().toUtf8().constData());
        pendingSsid_ = ssid;
        connectTimeout_->start();
    }
    passwordId_ = -1;
    passwordSsid_.clear();
    passwordBox_->setVisible(false);
    if (onResized) {
        onResized();
    }
}

void NetworkPanel::cancelPassword()
{
    if (passwordId_ >= 0) {
        ashell_qt_reply_wifi_password(static_cast<unsigned long long>(passwordId_), nullptr, true);
    }
    pendingSsid_.clear();
    connectTimeout_->stop();
    passwordId_ = -1;
    passwordSsid_.clear();
    passwordBox_->setVisible(false);
    if (onResized) {
        onResized();
    }
}

QIcon NetworkPanel::signalIcon(int strength)
{
    QString name = QStringLiteral("network-wireless-signal-weak");
    if (strength >= 75) {
        name = QStringLiteral("network-wireless-signal-excellent");
    } else if (strength >= 50) {
        name = QStringLiteral("network-wireless-signal-good");
    } else if (strength >= 25) {
        name = QStringLiteral("network-wireless-signal-ok");
    }

    return themedIcon(activeTextColor(this),
                      16,
                      {name,
                       name + QStringLiteral("-symbolic"),
                       QStringLiteral("network-wireless")});
}

VpnPanel::VpnPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    vpnGroup_ = new QGroupBox(this);
    auto *vpnLayout = new QVBoxLayout(vpnGroup_);
    auto *vpnHeader = new QHBoxLayout();
    vpnHeaderButton_ = new QToolButton(vpnGroup_);
    vpnHeaderButton_->setAutoRaise(true);
    vpnHeaderButton_->setFocusPolicy(Qt::NoFocus);
    vpnHeaderButton_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    vpnHeaderButton_->setText(tr("VPN"));
    vpnHeaderButton_->setIcon(themedIcon(activeTextColor(this),
                                         16,
                                         {QStringLiteral("network-vpn"),
                                          QStringLiteral("network-vpn-symbolic")}));
    vpnHeader->addWidget(vpnHeaderButton_);
    vpnHeader->addStretch(1);
    if (auto *more = makeMoreButton(vpnGroup_, config.vpn_more_cmd)) {
        vpnHeader->addWidget(more);
    }
    vpnLayout->addLayout(vpnHeader);
    vpnList_ = new QListWidget(vpnGroup_);
    vpnList_->setMaximumHeight(110);
    vpnLayout->addWidget(vpnList_);
    vpnGroup_->setVisible(false);
    layout->addWidget(vpnGroup_);

    connect(vpnList_, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (updating_) {
            return;
        }
        ashell_qt_toggle_vpn(item->data(Qt::UserRole).toString().toUtf8().constData());
    });
}

void VpnPanel::setNetwork(const QJsonObject &data)
{
    std::vector<QJsonObject> vpns;
    QString signature;
    for (const auto &value : data.value("vpns").toArray()) {
        const QJsonObject vpn = value.toObject();
        vpns.push_back(vpn);
        signature += QLatin1Char('|') + vpn.value("name").toString()
            + QLatin1Char(vpn.value("active").toBool() ? 'v' : '-');
    }

    const bool shown = !vpns.empty();
    if (shown != shown_) {
        shown_ = shown;
        vpnGroup_->setVisible(shown);
        if (onResized) {
            onResized();
        }
    }
    if (signature == signature_) {
        return;
    }
    signature_ = signature;

    updating_ = true;
    const QSignalBlocker blocker(vpnList_);
    vpnList_->clear();
    for (const QJsonObject &vpn : vpns) {
        const bool active = vpn.value("active").toBool();
        const QString name = vpn.value("name").toString();
        auto *item = new QListWidgetItem(name, vpnList_);
        item->setData(Qt::UserRole, name);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(active ? Qt::Checked : Qt::Unchecked);

        if (active) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        }
    }
    updating_ = false;
}
