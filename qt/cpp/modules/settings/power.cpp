#include "modules/settings/power.h"

#include "components/confirm_dialog.h"
#include "components/icons.h"
#include "config.h"
#include "ffi.h"
#include "theme.h"

#include <QHBoxLayout>
#include <QJsonObject>
#include <QMenu>
#include <QProcess>
#include <QToolButton>

PowerPanel::PowerPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    batteryButton_ = new QToolButton(this);
    batteryButton_->setAutoRaise(true);
    batteryButton_->setFocusPolicy(Qt::NoFocus);
    batteryButton_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    batteryButton_->setVisible(false);

    powerButton_ = new QToolButton(this);
    powerButton_->setAutoRaise(true);
    powerButton_->setFocusPolicy(Qt::NoFocus);
    powerButton_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    applyIcon(powerButton_,
              themedIcon(activeTextColor(this),
                         16,
                         {QStringLiteral("system-shutdown"),
                          QStringLiteral("system-shutdown-symbolic"),
                          QStringLiteral("system-log-out")}),
              tr("Power"));

    layout->addWidget(batteryButton_);
    layout->addStretch(1);
    layout->addWidget(powerButton_);

    connect(powerButton_, &QToolButton::clicked, this, &PowerPanel::showPowerMenu);
    connect(batteryButton_, &QToolButton::clicked, this, &PowerPanel::showBatteryMenu);
}

void PowerPanel::setBattery(int percent, bool charging, const QString &status, int health, int time,
                            bool hasChargeLimit, bool chargeLimit)
{
    batteryPercent_ = percent;
    batteryCharging_ = charging;
    batteryStatus_ = status;
    batteryHealth_ = health;
    batteryTime_ = time;
    batteryHasChargeLimit_ = hasChargeLimit;
    batteryChargeLimit_ = chargeLimit;

    const bool wasHidden = batteryButton_->isHidden();
    if (percent < 0) {
        batteryButton_->setVisible(false);
        if (!wasHidden && onResized) {
            onResized();
        }
        return;
    }

    const QStringList names = batteryIconNames(percent, charging);

    QStringList details;
    details << tr("Battery %1%").arg(percent);
    if (!status.isEmpty()) {
        details << statusLabel(status);
    }
    if (time >= 0) {
        details << formatDuration(time);
    }
    if (health >= 0) {
        details << tr("Health %1%").arg(health);
    }

    batteryButton_->setIcon(themedIcon(activeTextColor(this), 16, names));
    batteryButton_->setText(QStringLiteral("%1%").arg(percent));
    batteryButton_->setToolTip(details.join(QStringLiteral(" · ")));
    batteryButton_->setVisible(true);
    if (wasHidden && onResized) {
        onResized();
    }
}

void PowerPanel::setPeripherals(const QJsonArray &peripherals)
{
    peripherals_ = peripherals;
}

QString PowerPanel::formatDuration(int seconds)
{
    const int hours = seconds / 3600;
    const int minutes = (seconds % 3600) / 60;
    if (hours > 0) {
        return tr("%1h %2m").arg(hours).arg(minutes);
    }
    return tr("%1m").arg(minutes);
}

QString PowerPanel::statusLabel(const QString &status)
{
    if (status.isEmpty()) {
        return status;
    }
    QString label = status;
    label[0] = label[0].toUpper();
    return label.replace(QLatin1Char('-'), QLatin1Char(' '));
}

void PowerPanel::showBatteryMenu()
{
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto info = [menu](const QString &text) {
        QAction *action = menu->addAction(text);
        action->setEnabled(false);
    };
    auto infoIcon = [menu](const QIcon &icon, const QString &text) {
        QAction *action = menu->addAction(icon, text);
        action->setEnabled(false);
    };

    if (batteryPercent_ >= 0) {
        infoIcon(themedIcon(activeTextColor(this), 16,
                            batteryIconNames(batteryPercent_, batteryCharging_)),
                 tr("Battery %1%").arg(batteryPercent_));
    }
    if (!batteryStatus_.isEmpty()) {
        info(tr("Status: %1").arg(statusLabel(batteryStatus_)));
    }
    if (batteryTime_ >= 0) {
        info(tr("Time: %1").arg(formatDuration(batteryTime_)));
    }
    if (batteryHealth_ >= 0) {
        info(tr("Health: %1%").arg(batteryHealth_));
    }
    if (batteryHasChargeLimit_) {
        QAction *limit = menu->addAction(tr("Charge limit"));
        limit->setCheckable(true);
        limit->setChecked(batteryChargeLimit_);
        connect(limit, &QAction::triggered, this, [] {
            ashell_qt_toggle_charge_limit();
        });
    }
    if (!peripherals_.isEmpty()) {
        menu->addSeparator();
        info(tr("Peripherals"));
        for (const auto &value : peripherals_) {
            const QJsonObject peripheral = value.toObject();
            const QString kind = peripheral.value("kind").toString();
            infoIcon(themedIcon(activeTextColor(this), 16, peripheralIconNames(kind)),
                     QStringLiteral("%1 · %2%")
                         .arg(peripheral.value("name").toString())
                         .arg(peripheral.value("percentage").toInt()));
        }
    }

    if (menu->actions().isEmpty()) {
        delete menu;
        return;
    }
    menu->popup(batteryButton_->mapToGlobal(QPoint(0, batteryButton_->height())));
}

void PowerPanel::showPowerMenu()
{
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto add = [this, menu](const QString &label, const QString &command, const QString &question) {
        if (command.isEmpty()) {
            return;
        }
        menu->addAction(label, this, [this, label, command, question] {
            if (question.isEmpty()) {
                QProcess::startDetached(QStringLiteral("/bin/sh"),
                                        {QStringLiteral("-c"), command});
                return;
            }
            auto *dialog = new ConfirmDialog(screen(), label, question);
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            connect(dialog, &QDialog::accepted, dialog, [command] {
                QProcess::startDetached(QStringLiteral("/bin/sh"),
                                        {QStringLiteral("-c"), command});
            });
            dialog->open();
        });
    };

    add(tr("Lock"), config.lock_cmd, QString());
    add(tr("Suspend"), config.suspend_cmd, QString());
    add(tr("Log out"), config.logout_cmd, QString());
    add(tr("Reboot"), config.reboot_cmd, tr("The computer will restart."));
    add(tr("Shut down"), config.shutdown_cmd, tr("The computer will shut down."));

    if (menu->actions().isEmpty()) {
        delete menu;
        return;
    }
    menu->popup(powerButton_->mapToGlobal(QPoint(0, powerButton_->height())));
}
