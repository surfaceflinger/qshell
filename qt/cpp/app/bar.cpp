#include "app/bar.h"

#include "components/icons.h"
#include "components/indicator_button.h"
#include "components/indicator_group.h"
#include "config.h"
#include "ffi.h"
#include "modules/media_player.h"
#include "modules/notifications.h"
#include "modules/privacy.h"
#include "modules/settings/settings.h"
#include "modules/tempo.h"
#include "modules/tray.h"
#include "modules/workspaces.h"
#include "theme.h"

#include <QApplication>
#include <QCursor>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QScreen>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

Bar::Bar(QScreen *screen, bool bottom)
    : screen_(screen)
    , bottom_(bottom)
{
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_NativeWindow);
    setAutoFillBackground(true);
    setMouseTracking(true);
    setScreen(screen);

    const int height = fontMetrics().height() + 8;

    auto *root = new QGridLayout(this);
    root->setContentsMargins(8, 0, 0, 0);
    root->setSpacing(0);
    root->setColumnStretch(0, 1);
    root->setColumnStretch(1, 0);
    root->setColumnStretch(2, 1);

    left_ = new QWidget(this);
    left_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    auto *leftLayout = new QHBoxLayout(left_);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(0);
    workspaces_ = new Workspaces(screen, bottom_, left_);
    leftLayout->addWidget(workspaces_);
    leftLayout->addStretch(1);

    clock_ = new Tempo(this);
    clock_->onOpenPopup = [this](QWidget *popup, QWidget *anchor) {
        openPopup(popup, anchor);
    };

    right_ = new QWidget(this);
    right_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    auto *rightLayout = new QHBoxLayout(right_);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);
    rightLayout->addStretch(1);

    indicatorGroup_ = new IndicatorGroup(right_);
    idleIndicator_ = makeIndicator();
    powerProfileIndicator_ = makeIndicator();
    audioIndicator_ = makeIndicator();
    micIndicator_ = makeIndicator();
    bluetoothIndicator_ = makeIndicator();
    networkIndicator_ = makeIndicator();
    vpnIndicator_ = makeIndicator();
    batteryIndicator_ = makeIndicator();
    batteryIndicator_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    brightnessIndicator_ = makeIndicator();
    peripheralIndicator_ = makeIndicator();
    for (QToolButton *indicator :
         {idleIndicator_,
          powerProfileIndicator_,
          audioIndicator_,
          micIndicator_,
          bluetoothIndicator_,
          networkIndicator_,
          vpnIndicator_,
          batteryIndicator_,
          brightnessIndicator_,
          peripheralIndicator_}) {
        indicatorGroup_->add(indicator);
    }

    mediaPlayer_ = new MediaPlayer(right_);
    mediaPlayer_->onOpenPopup = [this](QWidget *popup, QWidget *anchor) {
        openPopup(popup, anchor);
    };

    privacy_ = new Privacy(right_);

    notifications_ = new Notifications(screen, height, right_);
    notifications_->onOpenPopup = [this](QWidget *popup, QWidget *anchor) {
        openPopup(popup, anchor);
    };

    tray_ = new Tray(right_);
    tray_->onOpenPopup = [this](QWidget *popup, QWidget *anchor) {
        openPopup(popup, anchor);
    };
    tray_->onPlacePopup = [this](QWidget *popup, QWidget *anchor) {
        placePopup(popup, anchor);
    };

    settingsButton_ = new IndicatorButton(indicatorGroup_);
    settingsButton_->setAutoRaise(true);
    settingsButton_->setFocusPolicy(Qt::NoFocus);
    settingsButton_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    applyIcon(settingsButton_,
              themedIcon(activeTextColor(this),
                         22,
                         {QStringLiteral("application-menu"),
                          QStringLiteral("open-menu-symbolic"),
                          QStringLiteral("go-down"),
                          QStringLiteral("arrow-down")}),
              tr("Quick settings"));
    indicatorGroup_->add(settingsButton_);
    indicatorGroup_->onClick = [this] {
        openSettings();
    };
    rightLayout->addWidget(mediaPlayer_);
    rightLayout->addWidget(tray_);
    rightLayout->addWidget(privacy_);
    rightLayout->addWidget(notifications_);
    rightLayout->addSpacing(4);
    rightLayout->addWidget(indicatorGroup_);

    settings_ = new Settings(this);
    settings_->onResized = [this] {
        positionSettings();
    };
    notifications_->onDndChanged = [this](bool on) {
        if (onDndChanged) {
            onDndChanged(on);
        }
    };
    connect(settingsButton_, &QToolButton::clicked, this, &Bar::openSettings);

    popupCloseTimer_ = new QTimer(this);
    popupCloseTimer_->setSingleShot(true);
    popupCloseTimer_->setInterval(150);
    connect(popupCloseTimer_, &QTimer::timeout, this, &Bar::syncPopupState);

    root->addWidget(left_, 0, 0);
    root->addWidget(clock_, 0, 1, Qt::AlignCenter);
    root->addWidget(right_, 0, 2);

    setFixedHeight(height);
    resize(screen->geometry().width(), height);

    createWinId();
    layer_ = LayerShellQt::Window::get(windowHandle());
    auto anchors =
        LayerShellQt::Window::Anchors(bottom_ ? LayerShellQt::Window::AnchorBottom
                                              : LayerShellQt::Window::AnchorTop);
    anchors |= LayerShellQt::Window::AnchorLeft;
    anchors |= LayerShellQt::Window::AnchorRight;
    layer_->setAnchors(anchors);
    layer_->setExclusiveZone(height);
    layer_->setLayer(LayerShellQt::Window::LayerTop);
    layer_->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    layer_->setScreen(screen);

    tooltip_ = std::make_unique<Tooltip>(screen, bottom_);
    tooltipHideTimer_ = new QTimer(this);
    tooltipHideTimer_->setSingleShot(true);
    tooltipHideTimer_->setInterval(80);
    connect(tooltipHideTimer_, &QTimer::timeout, tooltip_.get(), &QWidget::hide);
    qApp->installEventFilter(this);

    connect(screen, &QScreen::geometryChanged, this, [this, height] {
        resize(screen_->geometry().width(), height);
    });
}

QScreen *Bar::targetScreen() const
{
    return screen_;
}

void Bar::setWorkspaces(const QJsonArray &items)
{
    workspaces_->setWorkspaces(items);
}

void Bar::setAudio(const AudioState &state)
{
    volume_ = state.volume;
    maxVolume_ = state.maximum;
    volumeStep_ = state.step;
    if (settings_) {
        settings_->setState(state);
    }

    QString name = QStringLiteral("audio-volume-high");
    if (state.volume == 0) {
        name = QStringLiteral("audio-volume-muted");
    } else if (state.volume < 34) {
        name = QStringLiteral("audio-volume-low");
    } else if (state.volume < 67) {
        name = QStringLiteral("audio-volume-medium");
    }
    if (state.sinkMuted) {
        name = QStringLiteral("audio-volume-muted");
    }
    setIndicator(audioIndicator_,
                 {name, name + QStringLiteral("-symbolic")},
                 state.sinkMuted ? tr("Muted") : tr("Volume %1%").arg(state.volume),
                 true);

    setIndicator(micIndicator_,
                 {QStringLiteral("microphone-sensitivity-muted"),
                  QStringLiteral("microphone-sensitivity-muted-symbolic")},
                 tr("Microphone muted"),
                 state.sourceMuted);

    indicatorGroup_->refreshHover();
}

void Bar::setAirplane(const ToggleState &state)
{
    if (settings_) {
        settings_->setAirplane(state);
    }
}

void Bar::setIdle(const ToggleState &state)
{
    if (settings_) {
        settings_->setIdle(state);
    }

    setIndicator(idleIndicator_,
                 {QStringLiteral("preferences-desktop-screensaver"),
                  QStringLiteral("system-suspend-inhibited-symbolic")},
                 tr("Idle inhibitor on"),
                 state.on);

    indicatorGroup_->refreshHover();
}

void Bar::setBrightness(int value, int maximum, bool ddc)
{
    if (settings_) {
        settings_->setBrightness(value, maximum, ddc);
    }
    int percent = 0;
    if (maximum > 0) {
        const int minRaw = ddc ? 0 : (std::max)(1, maximum / 100);
        const int clamped = std::clamp(value, minRaw, maximum);
        percent = maximum > minRaw
            ? static_cast<int>(std::lround((clamped - minRaw) * 100.0 / (maximum - minRaw)))
            : 100;
    }
    setIndicator(brightnessIndicator_,
                 {QStringLiteral("brightness-high"), QStringLiteral("brightness-high-symbolic")},
                 tr("Brightness %1%").arg(percent),
                 maximum > 0);
}

void Bar::setBattery(int percent, bool charging, const QString &status, int health, int time,
                     bool hasChargeLimit, bool chargeLimit)
{
    if (settings_) {
        settings_->setBattery(percent, charging, status, health, time, hasChargeLimit,
                              chargeLimit);
    }

    if (percent < 0) {
        batteryIndicator_->setVisible(false);
        return;
    }

    setIndicator(batteryIndicator_,
                 batteryIconNames(percent, charging),
                 tr("Battery %1% · %2").arg(percent).arg(status),
                 true);
    batteryIndicator_->setText(QStringLiteral("%1%").arg(percent));
}

void Bar::setPeripherals(const QJsonArray &peripherals)
{
    if (settings_) {
        settings_->setPeripherals(peripherals);
    }

    QStringList lines;
    QString lowestKind;
    int lowestPercent = 101;
    peripheralRows_.clear();
    for (const auto &value : peripherals) {
        const QJsonObject peripheral = value.toObject();
        const int percent = peripheral.value("percentage").toInt();
        const QString kind = peripheral.value("kind").toString();
        const QString text =
            QStringLiteral("%1 %2%").arg(peripheral.value("name").toString()).arg(percent);
        lines << text;
        peripheralRows_.append(
            {.icon = themedIcon(activeTextColor(this), 16, peripheralIconNames(kind)),
             .text = text});
        if (percent < lowestPercent) {
            lowestPercent = percent;
            lowestKind = kind;
        }
    }
    setIndicator(peripheralIndicator_,
                 peripheralIconNames(lowestKind),
                 lines.join(QStringLiteral("\n")),
                 !peripherals.isEmpty());
}

void Bar::setPower(const QString &profile)
{
    if (settings_) {
        settings_->setPowerProfile(profile);
    }

    QStringList names = {QStringLiteral("battery-profile-balanced"),
                         QStringLiteral("battery-profile-balanced-symbolic"),
                         QStringLiteral("power-profile-balanced-symbolic")};
    QString label = tr("Balanced");
    if (profile == QStringLiteral("power-saver")) {
        names = {QStringLiteral("battery-profile-powersave"),
                 QStringLiteral("battery-profile-powersave-symbolic"),
                 QStringLiteral("power-profile-power-saver-symbolic")};
        label = tr("Power saver");
    } else if (profile == QStringLiteral("performance")) {
        names = {QStringLiteral("battery-profile-performance"),
                 QStringLiteral("battery-profile-performance-symbolic"),
                 QStringLiteral("power-profile-performance-symbolic")};
        label = tr("Performance");
    }
    setIndicator(powerProfileIndicator_,
                 names,
                 tr("Power profile: %1").arg(label),
                 profile != QStringLiteral("unknown"));

    indicatorGroup_->refreshHover();
}

void Bar::setNetwork(const QJsonObject &data)
{
    if (settings_) {
        settings_->setNetwork(data);
    }

    const bool available = data.value("available").toBool();
    const bool enabled = data.value("wifi_enabled").toBool();
    QStringList names = {QStringLiteral("network-wireless-disconnected-symbolic")};
    if (enabled) {
        names = {QStringLiteral("network-wireless-signal-good"),
                 QStringLiteral("network-wireless-signal-good-symbolic")};
    }

    QStringList active;
    for (const auto &value : data.value("active").toArray()) {
        active << value.toObject().value("name").toString();
    }
    QString tooltip;
    if (!available) {
        tooltip = tr("Network unavailable");
    } else if (!enabled) {
        tooltip = tr("Wi-Fi off");
    } else {
        tooltip = active.join(QStringLiteral(", "));
    }
    setIndicator(networkIndicator_, names, tooltip, available && enabled);

    QStringList vpns;
    for (const auto &value : data.value("vpns").toArray()) {
        const QJsonObject vpn = value.toObject();
        if (vpn.value("active").toBool()) {
            vpns << vpn.value("name").toString();
        }
    }
    setIndicator(vpnIndicator_,
                 {QStringLiteral("network-vpn"), QStringLiteral("network-vpn-symbolic")},
                 vpns.join(QStringLiteral(", ")),
                 available && !vpns.isEmpty());

    indicatorGroup_->refreshHover();
}

void Bar::setBluetooth(const QJsonObject &data)
{
    if (settings_) {
        settings_->setBluetooth(data);
    }

    const bool available = data.value("available").toBool();
    const bool powered = data.value("powered").toBool();
    setIndicator(bluetoothIndicator_,
                 powered ? QStringList{QStringLiteral("network-bluetooth"),
                                       QStringLiteral("network-bluetooth-activated-symbolic"),
                                       QStringLiteral("network-bluetooth-symbolic")}
                         : QStringList{QStringLiteral("network-bluetooth-inactive"),
                                       QStringLiteral("network-bluetooth-inactive-symbolic"),
                                       QStringLiteral("network-bluetooth-symbolic")},
                 powered ? tr("Bluetooth on") : tr("Bluetooth off"),
                 available && powered);

    indicatorGroup_->refreshHover();
}

void Bar::setPrivacy(const QJsonObject &data)
{
    privacy_->setPrivacy(data);
}

void Bar::showWifiPassword(qint64 id, const QString &ssid)
{
    if (!settings_->isVisible()) {
        openSettings();
    }
    settings_->showPassword(id, ssid);
}

void Bar::setMedia(const QJsonObject &player)
{
    mediaPlayer_->setData(player);
}

void Bar::setTray(const QJsonArray &items)
{
    if (tray_) {
        tray_->setItems(items);
    }
}

void Bar::setWeather(const QJsonObject &data)
{
    if (clock_) {
        clock_->setWeather(data);
    }
}

void Bar::setNotifications(const QJsonArray &items)
{
    notifications_->setData(items);
}

void Bar::setDnd(bool on)
{
    notifications_->setDnd(on);
}

void Bar::applyConfig()
{
    if (mediaPlayer_) {
        mediaPlayer_->applyConfig();
    }
    if (notifications_) {
        notifications_->applyConfig();
    }
    if (clock_) {
        clock_->applyConfig();
    }
}

bool Bar::settingsVisible() const
{
    return (settings_ && settings_->isVisible())
        || (activePopup_ && activePopup_->isVisible());
}

void Bar::openSettings()
{
    tooltip_->hide();
    tooltipHideTimer_->stop();
    if (indicatorGroup_) {
        indicatorGroup_->setPinned(true);
    }
    activePopup_ = settings_;
    popupOpen_ = true;
    popupCloseTimer_->stop();
    if (layer_) {
        layer_->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
    }
    settings_->adjustSize();
    settings_->show();
    QApplication::setActiveWindow(settings_);
    settings_->activateWindow();
    settings_->setFocus(Qt::PopupFocusReason);
    positionSettings();
    settings_->raise();
    settings_->refreshSize();
}

void Bar::openPopup(QWidget *popup, QWidget *anchor)
{
    tooltip_->hide();
    tooltipHideTimer_->stop();
    activePopup_ = popup;
    popupOpen_ = true;
    popupCloseTimer_->stop();
    if (layer_) {
        layer_->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
    }

    popup->adjustSize();
    popup->show();
    QApplication::setActiveWindow(popup);
    popup->activateWindow();
    popup->setFocus(Qt::PopupFocusReason);
    placePopup(popup, anchor);
    popup->raise();
}

void Bar::placePopup(QWidget *popup, QWidget *anchor)
{
    if (clock_ && (anchor == clock_ || clock_->isAncestorOf(anchor))) {
        const QPoint center = anchor->mapToGlobal(
            QPoint(anchor->width() / 2, bottom_ ? 0 : anchor->height()));
        const QRect bounds = screen_->geometry();
        const int minX = bounds.left() + 8;
        const int maxX = (std::max)(minX, bounds.left() + bounds.width() - popup->width() - 8);
        const int x = std::clamp(center.x() - (popup->width() / 2), minX, maxX);
        popup->move(x, bottom_ ? center.y() - popup->height() : center.y());
        return;
    }
    const QPoint point = anchor->mapToGlobal(
        bottom_ ? QPoint(0, 0) : QPoint(anchor->width(), anchor->height()));
    popup->move(point.x() - popup->width() - 8,
                bottom_ ? point.y() - popup->height() : point.y());
}

void Bar::positionSettings()
{
    if (!settings_) {
        return;
    }
    const QPoint anchor = settingsButton_->mapToGlobal(
        bottom_ ? QPoint(0, 0) : QPoint(settingsButton_->width(), settingsButton_->height()));
    settings_->move(anchor.x() - settings_->width() - 8,
                    bottom_ ? anchor.y() - settings_->height() : anchor.y());
}

void Bar::syncPopupState()
{
    QWidget *active = QApplication::activePopupWidget();
    const bool open = (settings_ && settings_->isVisible())
        || (activePopup_ && activePopup_->isVisible())
        || (active
            && (active == settings_ || active == activePopup_
                || (settings_ && settings_->isAncestorOf(active))
                || (activePopup_ && activePopup_->isAncestorOf(active))));

    if (open) {
        popupCloseTimer_->stop();
        if (!popupOpen_) {
            popupOpen_ = true;
            indicatorGroup_->setPinned(true);
            layer_->setKeyboardInteractivity(
                LayerShellQt::Window::KeyboardInteractivityOnDemand);
        }
        return;
    }

    if (!popupOpen_) {
        return;
    }
    popupOpen_ = false;
    activePopup_ = nullptr;
    indicatorGroup_->setPinned(false);
    indicatorGroup_->clearHover();
    layer_->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
}

bool Bar::eventFilter(QObject *object, QEvent *event)
{
    const QEvent::Type type = event->type();
    if (type == QEvent::Hide) {
        if (popupOpen_ && (object == activePopup_ || object == settings_)) {
            popupCloseTimer_->start();
        }
        return QWidget::eventFilter(object, event);
    }
    if (type != QEvent::KeyPress && type != QEvent::Wheel && type != QEvent::Enter
        && type != QEvent::Leave) {
        return QWidget::eventFilter(object, event);
    }

    if (type == QEvent::KeyPress && activePopup_ && activePopup_->isVisible()) {
        auto *widget = qobject_cast<QWidget *>(object);
        if (!widget || (widget->window() != activePopup_ && widget->window() != this)) {
            return QWidget::eventFilter(object, event);
        }
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape) {
            if (config.enable_esc_key) {
                activePopup_->hide();
            }
            event->accept();
            return true;
        }
        return QWidget::eventFilter(object, event);
    }

    if (type == QEvent::Wheel) {
        if (audioIndicator_->isVisible() && audioIndicator_->underMouse()) {
            auto *wheel = static_cast<QWheelEvent *>(event);
            const int delta = wheel->angleDelta().y() != 0 ? wheel->angleDelta().y()
                                                           : wheel->pixelDelta().y();
            if (delta != 0 && maxVolume_ > 0) {
                const int step = (std::max)(1, volumeStep_);
                int next = delta > 0 ? ((volume_ / step) + 1) * step
                                     : ((volume_ - 1) / step) * step;
                next = std::clamp(next, 0, maxVolume_);
                volume_ = next;
                ashell_qt_set_sink_volume(static_cast<unsigned int>(next));
                tooltip_->hide();
                tooltipHideTimer_->stop();
                event->accept();
                return true;
            }
        }
        return QWidget::eventFilter(object, event);
    }

    auto *widget = qobject_cast<QWidget *>(object);
    if (widget && widget->window() == this && !widget->toolTip().isEmpty()) {
        if (type == QEvent::Enter) {
            tooltipHideTimer_->stop();
            if (widget == peripheralIndicator_ && !peripheralRows_.isEmpty()) {
                tooltip_->showRows(peripheralRows_, widget);
            } else {
                tooltip_->showText(widget->toolTip(), widget);
            }
        } else if (type == QEvent::Leave) {
            tooltipHideTimer_->start();
        }
    }
    return QWidget::eventFilter(object, event);
}

void Bar::leaveEvent(QEvent *event)
{
    if (indicatorGroup_) {
        indicatorGroup_->clearHover();
    }
    QWidget::leaveEvent(event);
}

void Bar::mouseMoveEvent(QMouseEvent *event)
{
    if (indicatorGroup_) {
        const QRect rect(indicatorGroup_->mapTo(this, QPoint(0, 0)), indicatorGroup_->size());
        if (rect.adjusted(-1, -1, 1, 1).contains(event->position().toPoint())) {
            indicatorGroup_->setHovered(true);
        }
    }
    QWidget::mouseMoveEvent(event);
}

void Bar::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && indicatorGroup_) {
        const QRect rect(indicatorGroup_->mapTo(this, QPoint(0, 0)), indicatorGroup_->size());
        if (rect.adjusted(-1, -1, 1, 1).contains(event->position().toPoint())) {
            clearFocus();
            openSettings();
            event->accept();
            return;
        }
    }
    QWidget::mouseReleaseEvent(event);
}

QToolButton *Bar::makeIndicator()
{
    auto *button = new IndicatorButton(indicatorGroup_);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setToolButtonStyle(Qt::ToolButtonIconOnly);
    button->setVisible(false);
    connect(button, &QToolButton::clicked, this, &Bar::openSettings);
    return button;
}

void Bar::setIndicator(QToolButton *button, const QStringList &names, const QString &tooltip,
                       bool visible, const QColor &color)
{
    const QColor iconColor = color.isValid() ? color : activeTextColor(this);
    const QIcon icon = themedIcon(iconColor, 16, names);
    button->setIcon(icon);
    button->setText(QString());
    button->setToolTip(tooltip);
    button->setVisible(visible && !icon.isNull());
    button->update();
    if (QWidget *parent = button->parentWidget()) {
        parent->update();
    }
}
