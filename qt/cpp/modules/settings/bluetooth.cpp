#include "modules/settings/bluetooth.h"

#include "components/icons.h"
#include "config.h"
#include "ffi.h"
#include "theme.h"

#include <QFont>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QListWidget>
#include <QMenu>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

BluetoothPanel::BluetoothPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    group_ = new QGroupBox(this);
    auto *groupLayout = new QVBoxLayout(group_);
    auto *header = new QHBoxLayout();

    toggle_ = new QToolButton(group_);
    toggle_->setCheckable(true);
    toggle_->setAutoRaise(true);
    toggle_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toggle_->setText(tr("Bluetooth"));
    toggle_->setIcon(themedIcon(activeTextColor(this),
                                16,
                                {QStringLiteral("network-bluetooth-inactive"),
                                 QStringLiteral("network-bluetooth-inactive-symbolic"),
                                 QStringLiteral("network-bluetooth-symbolic"),
                                 QStringLiteral("bluetooth")}));
    toggle_->setToolTip(tr("Bluetooth"));

    scan_ = makeIconButton(group_,
                           {QStringLiteral("view-refresh"), QStringLiteral("view-refresh-symbolic")},
                           tr("Scan"));

    header->addWidget(toggle_);
    header->addStretch(1);
    header->addWidget(scan_);
    if (auto *more = makeMoreButton(group_, config.bluetooth_more_cmd)) {
        header->addWidget(more);
    }
    groupLayout->addLayout(header);

    list_ = new QListWidget(group_);
    list_->setMaximumHeight(110);
    groupLayout->addWidget(list_);
    layout->addWidget(group_);

    connect(toggle_, &QToolButton::toggled, this, [](bool on) {
        ashell_qt_set_bluetooth(on);
    });
    connect(scan_, &QToolButton::clicked, this, [] {
        ashell_qt_scan_bluetooth();
    });
    connect(list_, &QListWidget::itemChanged, this, [](QListWidgetItem *item) {
        ashell_qt_connect_bluetooth(item->data(Qt::UserRole).toString().toUtf8().constData());
    });
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list_,
            &QListWidget::customContextMenuRequested,
            this,
            &BluetoothPanel::showBluetoothMenu);
}

void BluetoothPanel::setBluetooth(const QJsonObject &data)
{
    const bool available = data.value("available").toBool();
    const bool powered = data.value("powered").toBool();
    const bool discovering = data.value("discovering").toBool();

    {
        const QSignalBlocker blocker(toggle_);
        toggle_->setEnabled(available);
        toggle_->setChecked(powered);
    }
    group_->setEnabled(available);
    scan_->setEnabled(powered && !discovering);
    if (listShown_ != powered) {
        listShown_ = powered;
        list_->setVisible(powered);
        if (onResized) {
            onResized();
        }
    }

    std::vector<QJsonObject> devices;
    for (const auto &value : data.value("devices").toArray()) {
        devices.push_back(value.toObject());
    }

    std::ranges::sort(devices, [](const QJsonObject &a, const QJsonObject &b) {
        const bool aConnected = a.value("connected").toBool();
        const bool bConnected = b.value("connected").toBool();
        if (aConnected != bConnected) {
            return aConnected;
        }
        const bool aBattery = a.contains("battery");
        const bool bBattery = b.contains("battery");
        if (aBattery != bBattery) {
            return aBattery;
        }
        if (aBattery && bBattery) {
            const int aLevel = a.value("battery").toInt();
            const int bLevel = b.value("battery").toInt();
            if (aLevel != bLevel) {
                return aLevel > bLevel;
            }
        }
        return a.value("name").toString() < b.value("name").toString();
    });

    QString signature = QString::number(powered ? 1 : 0);
    for (const QJsonObject &device : devices) {
        signature += QLatin1Char('|') + device.value("path").toString() + QLatin1Char(':')
            + device.value("name").toString()
            + QLatin1Char(device.value("connected").toBool() ? 'c' : '-')
            + QLatin1Char(device.value("paired").toBool() ? 'p' : '-')
            + (device.contains("battery") ? QString::number(device.value("battery").toInt())
                                          : QStringLiteral("x"));
    }
    if (signature == signature_) {
        return;
    }
    signature_ = signature;

    toggle_->setIcon(themedIcon(activeTextColor(this),
                                16,
                                powered ? QStringList{QStringLiteral("network-bluetooth"),
                                                      QStringLiteral("network-bluetooth-activated-symbolic"),
                                                      QStringLiteral("network-bluetooth-symbolic")}
                                        : QStringList{QStringLiteral("network-bluetooth-inactive"),
                                                      QStringLiteral("network-bluetooth-inactive-symbolic"),
                                                      QStringLiteral("network-bluetooth-symbolic")}));

    const QSignalBlocker blocker(list_);
    list_->clear();
    for (const QJsonObject &device : devices) {
        QString name = device.value("name").toString();
        if (device.contains("battery")) {
            name += QStringLiteral(" (%1%)").arg(device.value("battery").toInt());
        }

        const bool connected = device.value("connected").toBool();
        auto *item = new QListWidgetItem(name, list_);
        item->setData(Qt::UserRole, device.value("path").toString());
        item->setData(Qt::UserRole + 1, connected);
        item->setData(Qt::UserRole + 2, device.value("paired").toBool());
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(connected ? Qt::Checked : Qt::Unchecked);

        if (connected) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        }
    }
}

void BluetoothPanel::showBluetoothMenu(const QPoint &position)
{
    QListWidgetItem *item = list_->itemAt(position);
    if (!item) {
        return;
    }

    const QString path = item->data(Qt::UserRole).toString();
    const bool connected = item->data(Qt::UserRole + 1).toBool();
    const bool paired = item->data(Qt::UserRole + 2).toBool();

    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (connected) {
        menu->addAction(tr("Disconnect"), this, [path] {
            ashell_qt_connect_bluetooth(path.toUtf8().constData());
        });
    } else {
        menu->addAction(tr("Connect"), this, [path] {
            ashell_qt_connect_bluetooth(path.toUtf8().constData());
        });
    }
    if (paired) {
        menu->addAction(tr("Forget"), this, [path] {
            ashell_qt_forget_bluetooth(path.toUtf8().constData());
        });
    }
    menu->popup(list_->viewport()->mapToGlobal(position));
}
