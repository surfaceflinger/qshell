#include "modules/notifications.h"

#include "components/icons.h"
#include "components/indicator_button.h"
#include "config.h"
#include "ffi.h"
#include "theme.h"

#include <LayerShellQt/Window>

#include <QFont>
#include <QFontMetrics>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QLayoutItem>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSize>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVector>

#include <algorithm>

#include <utility>

namespace
{

QStringList notificationIconNames(bool dnd)
{
    return dnd ? QStringList{QStringLiteral("notifications-disabled-symbolic"),
                             QStringLiteral("notifications-disabled"),
                             QStringLiteral("preferences-desktop-notification-bell"),
                             QStringLiteral("preferences-desktop-notification"),
                             QStringLiteral("preferences-system-notifications-symbolic")}
               : QStringList{QStringLiteral("preferences-desktop-notification-bell"),
                             QStringLiteral("preferences-desktop-notification"),
                             QStringLiteral("notifications-enabled-symbolic"),
                             QStringLiteral("notifications-enabled"),
                             QStringLiteral("preferences-system-notifications-symbolic")};
}

QIcon notificationIcon(const QJsonObject &item, const QColor &color, int size)
{
    const QString path = item.value("icon").toString();
    if (!path.isEmpty()) {
        const QIcon icon(path);
        if (!icon.isNull()) {
            return icon;
        }
    }

    const QJsonObject rgbaObj = item.value("icon_rgba").toObject();
    if (!rgbaObj.isEmpty()) {
        constexpr int MAX_ICON_DIMENSION = 4096;
        const int width = rgbaObj.value("width").toInt();
        const int height = rgbaObj.value("height").toInt();
        if (width > 0 && height > 0 && width <= MAX_ICON_DIMENSION
            && height <= MAX_ICON_DIMENSION) {
            const qsizetype expected = static_cast<qsizetype>(width) * height * 4;
            const QString encoded = rgbaObj.value("data").toString();
            if (encoded.size() <= ((((expected + 2) / 3) * 4) + 4)) {
                const QByteArray rgba = QByteArray::fromBase64(encoded.toLatin1());
                if (rgba.size() == expected) {
                    const QImage image(reinterpret_cast<const uchar *>(rgba.constData()),
                                       width,
                                       height,
                                       static_cast<qsizetype>(width) * 4,
                                       QImage::Format_RGBA8888);
                    return {QPixmap::fromImage(
                        image.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation))};
                }
            }
        }
    }

    const QString app = item.value("app_name").toString().trimmed().toLower();
    if (!app.isEmpty()) {
        const QIcon icon = QIcon::fromTheme(app);
        if (!icon.isNull()) {
            return icon;
        }
    }

    return themedIcon(color, size, notificationIconNames(false));
}

QString notificationSummary(const QJsonObject &item)
{
    const QString summary = item.value("summary").toString();
    return summary.isEmpty() ? item.value("app_name").toString() : summary;
}

template<typename InvokeFn>
QHBoxLayout *makeActionRow(const QJsonObject &item, QWidget *parent, InvokeFn &&onInvoke)
{
    const QJsonArray actions = item.value("actions").toArray();
    auto *actionRow = new QHBoxLayout();
    actionRow->setSpacing(4);
    for (const auto &actionValue : actions) {
        const QJsonObject action = actionValue.toObject();
        const QString label = action.value("label").toString().trimmed();
        // GLib encodes a default action, which has no label, as ("default", "").
        if (label.isEmpty()) {
            continue;
        }
        auto *button = new QPushButton(label, parent);
        button->setFlat(true);
        actionRow->addWidget(button);
        const QString key = action.value("key").toString();
        QObject::connect(button, &QPushButton::clicked, parent, [onInvoke, key] {
            onInvoke(key);
        });
    }
    if (actionRow->count() > 0) {
        actionRow->addStretch(1);
        return actionRow;
    }
    delete actionRow;
    return nullptr;
}

class NotificationCard : public QFrame
{
public:
    explicit NotificationCard(QWidget *parent)
        : QFrame(parent)
    {
        setFrameShape(QFrame::NoFrame);
        setAttribute(Qt::WA_TranslucentBackground);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const QRectF rect = QRectF(this->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QColor background = palette().color(QPalette::Base);
        const QColor window = palette().color(QPalette::Window);
        if (!background.isValid() || background == window) {
            background = window.lightness() < 128 ? window.lighter(118) : window.darker(106);
        }

        QColor border = palette().color(QPalette::Mid);
        if (!border.isValid() || border == background) {
            border = background.lightness() < 128 ? background.lighter(128)
                                                  : background.darker(128);
        }
        border.setAlpha(190);

        painter.setPen(QPen(border, 1));
        painter.setBrush(background);
        painter.drawRoundedRect(rect, 12, 12);
    }
};

} // namespace

class NotificationToasts : public QWidget
{
public:
    NotificationToasts(QScreen *screen, int barHeight, QWidget *parent)
        : QWidget(parent)
        , screen_(screen)
        , barHeight_(barHeight)
    {
        setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_NativeWindow);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TranslucentBackground);
        setScreen(screen);
        setFixedWidth(420);

        layout_ = new QVBoxLayout(this);
        layout_->setContentsMargins(0, 0, 0, 0);
        layout_->setSpacing(10);

        createWinId();
        layer_ = LayerShellQt::Window::get(windowHandle());
        layer_->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop
                                                         | LayerShellQt::Window::AnchorLeft));
        layer_->setExclusiveZone(0);
        layer_->setLayer(LayerShellQt::Window::LayerOverlay);
        layer_->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
        layer_->setScreen(screen);

        hideTimer_ = new QTimer(this);
        hideTimer_->setSingleShot(true);
        hideTimer_->setInterval(5000);
        connect(hideTimer_, &QTimer::timeout, this, [this] {
            clearCards();
            hide();
        });
    }

    void showNotification(const QJsonObject &item)
    {
        const auto id = static_cast<quint32>(item.value("id").toInteger());
        if (cardsById_.contains(id)) {
            removeCardWidget(cardsById_.value(id), false);
        }
        while (cards_.size() >= 3) {
            removeCardWidget(cards_.first(), false);
        }

        auto *card = new NotificationCard(this);
        card->setProperty("notificationId", id);
        auto *shadow = new QGraphicsDropShadowEffect(card);
        shadow->setBlurRadius(24);
        shadow->setOffset(0, 4);
        shadow->setColor(QColor(0, 0, 0, 90));
        card->setGraphicsEffect(shadow);
        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(12, 10, 12, 10);
        cardLayout->setSpacing(3);

        auto *header = new QHBoxLayout();
        header->setSpacing(8);
        auto *icon = new QLabel(card);
        const QIcon iconSource = notificationIcon(item, activeTextColor(this), 22);
        icon->setPixmap(iconSource.pixmap(22, 22));
        icon->setFixedSize(22, 22);
        header->addWidget(icon, 0, Qt::AlignVCenter);

        auto *app = new QLabel(item.value("app_name").toString(), card);
        app->setTextFormat(Qt::PlainText);
        app->setForegroundRole(QPalette::PlaceholderText);
        header->addWidget(app, 1);

        auto *close = new QToolButton(card);
        close->setText(QStringLiteral("×"));
        close->setAutoRaise(true);
        close->setFocusPolicy(Qt::NoFocus);
        close->setToolTip(tr("Dismiss"));
        header->addWidget(close);
        cardLayout->addLayout(header);

        auto *summary = new QLabel(notificationSummary(item), card);
        summary->setTextFormat(Qt::PlainText);
        summary->setWordWrap(true);
        QFont summaryFont = summary->font();
        summaryFont.setBold(true);
        summary->setFont(summaryFont);
        cardLayout->addWidget(summary);

        const QString bodyText = item.value("body").toString();
        if (!bodyText.isEmpty()) {
            auto *body = new QLabel(bodyText, card);
            body->setTextFormat(Qt::PlainText);
            body->setWordWrap(true);
            body->setAlignment(Qt::AlignTop | Qt::AlignLeft);
            const QFontMetrics bodyMetrics(body->font());
            body->setMaximumHeight(bodyMetrics.height() + (2 * bodyMetrics.lineSpacing()));
            cardLayout->addWidget(body);
        }

        if (QHBoxLayout *actionRow = makeActionRow(item, card, [this, card, item](const QString &key) {
            const auto id = static_cast<unsigned int>(item.value("id").toInteger());
            const auto revision =
                static_cast<unsigned long long>(item.value("revision").toInteger());
            ashell_qt_notification_invoke(id, revision, key.toUtf8().constData());
            removeCardWidget(card);
        })) {
            cardLayout->addLayout(actionRow);
        }

        connect(close, &QToolButton::clicked, this, [this, card] {
            removeCardWidget(card);
        });

        card->setFixedWidth(420);
        const int cardHeight = card->hasHeightForWidth() ? card->heightForWidth(420)
                                                         : card->sizeHint().height();
        card->setFixedHeight(cardHeight);
        cards_.append(card);
        cardsById_.insert(id, card);
        layout_->addWidget(card);
        card->show();
        refresh();
        hideTimer_->start();
    }

    void clear()
    {
        hideTimer_->stop();
        clearCards();
        hide();
    }

private:
    void removeCardWidget(QWidget *card, bool refreshNow = true)
    {
        if (!card) {
            return;
        }
        cardsById_.remove(card->property("notificationId").toUInt());
        cards_.removeAll(card);
        layout_->removeWidget(card);
        card->hide();
        card->deleteLater();
        if (refreshNow) {
            refresh();
        }
    }

    void clearCards()
    {
        for (QWidget *card : cards_) {
            layout_->removeWidget(card);
            card->hide();
            card->deleteLater();
        }
        cards_.clear();
        cardsById_.clear();
    }

    void refresh()
    {
        if (cards_.isEmpty()) {
            hide();
            return;
        }
        layout_->invalidate();
        layout_->activate();
        const int desiredHeight = layout_->hasHeightForWidth()
            ? layout_->totalHeightForWidth(width())
            : layout_->totalSizeHint().height();
        if (desiredHeight <= 0) {
            hide();
            return;
        }
        resize(width(), desiredHeight);
        const int left = (screen_->geometry().width() - width()) / 2;
        layer_->setMargins(QMargins(left, barHeight_ + 2, 0, 0));
        layer_->setDesiredSize(size());
        show();
        raise();
    }

    QScreen *screen_ = nullptr;
    int barHeight_ = 0;
    QVBoxLayout *layout_ = nullptr;
    QVector<QWidget *> cards_;
    QHash<quint32, QWidget *> cardsById_;
    QTimer *hideTimer_ = nullptr;
    LayerShellQt::Window *layer_ = nullptr;
};

Notifications::Notifications(QScreen *screen, int barHeight, QWidget *parent)
    : QWidget(parent)
    , screen_(screen)
    , barHeight_(barHeight)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    button_ = new IndicatorButton(this);
    button_->setAutoRaise(true);
    button_->setFocusPolicy(Qt::NoFocus);
    button_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    layout->addWidget(button_);

    toasts_ = new NotificationToasts(screen_, barHeight_, this);

    connect(button_, &QToolButton::clicked, this, &Notifications::showPopup);
    updateIndicator();
}

void Notifications::setData(const QJsonArray &items)
{
    items_ = items;

    QHash<quint32, quint64> current;
    for (const auto &value : items_) {
        const QJsonObject item = value.toObject();
        const auto id = static_cast<quint32>(item.value("id").toInteger());
        const auto revision = static_cast<quint64>(item.value("revision").toInteger());
        current.insert(id, revision);

        const bool isNew = !knownIds_.contains(id) || knownIds_.value(id) != revision;
        const bool critical = item.value("urgency").toString() == QLatin1String("critical");
        if (!first_ && isNew && (!dnd_ || critical)) {
            toasts_->showNotification(item);
        }
    }
    knownIds_ = std::move(current);
    first_ = false;

    updateIndicator();
    if (popup_ && popup_->isVisible()) {
        rebuildPopup();
    }
}

void Notifications::setDnd(bool on)
{
    dnd_ = on;
    if (dnd_) {
        toasts_->clear();
    }
    updateIndicator();
    updateDndButton();
}

void Notifications::applyConfig()
{
    if (popup_ && popup_->isVisible()) {
        rebuildPopup();
    }
}

void Notifications::updateDndButton()
{
    if (!dndButton_) {
        return;
    }
    {
        const QSignalBlocker blocker(dndButton_);
        dndButton_->setChecked(dnd_);
    }
    dndButton_->setIcon(themedIcon(activeTextColor(this), 16, notificationIconNames(dnd_)));
    dndButton_->setToolTip(dnd_ ? tr("Disable do not disturb") : tr("Do not disturb"));
}

void Notifications::showPopup()
{
    if (popup_ && popup_->isVisible()) {
        popup_->hide();
        return;
    }

    if (!popup_) {
        popup_ = new QWidget(this, Qt::Popup);
        popup_->setAutoFillBackground(true);

        auto *outer = new QVBoxLayout(popup_);
        outer->setContentsMargins(0, 0, 0, 0);

        auto *frame = new QFrame(popup_);
        frame->setFrameShape(QFrame::StyledPanel);
        frame->setFrameShadow(QFrame::Raised);
        outer->addWidget(frame);

        auto *layout = new QVBoxLayout(frame);
        layout->setContentsMargins(14, 14, 14, 14);
        layout->setSpacing(8);

        auto *header = new QHBoxLayout();
        auto *heading = new QLabel(tr("Notifications"), frame);
        QFont headingFont = heading->font();
        headingFont.setBold(true);
        headingFont.setPointSizeF(headingFont.pointSizeF() * 1.1);
        heading->setFont(headingFont);
        header->addWidget(heading);
        header->addStretch(1);
        dndButton_ = new QToolButton(frame);
        dndButton_->setCheckable(true);
        dndButton_->setAutoRaise(true);
        dndButton_->setFocusPolicy(Qt::NoFocus);
        dndButton_->setIconSize(QSize(16, 16));
        header->addWidget(dndButton_);
        auto *clear = new QPushButton(tr("Clear all"), frame);
        clear->setFlat(true);
        header->addWidget(clear);
        layout->addLayout(header);

        auto *scroll = new QScrollArea(frame);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

        auto *content = new QWidget(scroll);
        listLayout_ = new QVBoxLayout(content);
        listLayout_->setContentsMargins(0, 0, 0, 0);
        listLayout_->setSpacing(10);
        scroll->setWidget(content);
        layout->addWidget(scroll, 1);

        connect(clear, &QPushButton::clicked, this, &Notifications::dismissAll);
        connect(dndButton_, &QToolButton::toggled, this, [this](bool on) {
            dnd_ = on;
            updateIndicator();
            updateDndButton();
            if (onDndChanged) {
                onDndChanged(on);
            }
        });

        popup_->setFixedWidth(380);
        popup_->setFixedHeight(
            std::clamp(screen_->availableGeometry().height() - 160, 360, 560));
        updateDndButton();
    }

    rebuildPopup();
    if (onOpenPopup) {
        onOpenPopup(popup_, button_);
    }
}

void Notifications::rebuildPopup()
{
    if (!listLayout_) {
        return;
    }

    while (QLayoutItem *item = listLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    if (items_.isEmpty()) {
        auto *empty = new QLabel(tr("No notifications"), listLayout_->parentWidget());
        empty->setAlignment(Qt::AlignCenter);
        empty->setForegroundRole(QPalette::PlaceholderText);
        listLayout_->addWidget(empty);
    } else if (!config.notifications_grouped) {
        for (const auto &value : items_) {
            listLayout_->addWidget(
                buildStandaloneCard(value.toObject(), listLayout_->parentWidget()));
        }
    } else {
        QVector<QString> groupOrder;
        QHash<QString, QVector<QJsonObject>> groups;
        for (const auto &value : items_) {
            const QJsonObject item = value.toObject();
            const QString appName = item.value("app_name").toString();
            if (!groups.contains(appName)) {
                groupOrder.append(appName);
            }
            groups[appName].append(item);
        }
        for (const QString &appName : groupOrder) {
            const QVector<QJsonObject> &group = groups.value(appName);
            if (group.size() == 1) {
                listLayout_->addWidget(
                    buildStandaloneCard(group.first(), listLayout_->parentWidget()));
            } else {
                listLayout_->addWidget(
                    buildGroupCard(appName, group, listLayout_->parentWidget()));
            }
        }
    }
    listLayout_->addStretch(1);
}

QWidget *Notifications::buildStandaloneCard(const QJsonObject &item, QWidget *parent)
{
    auto *card = new NotificationCard(parent);
    card->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(10, 8, 10, 8);
    cardLayout->setSpacing(3);

    auto *header = new QHBoxLayout();
    header->setSpacing(8);
    auto *icon = new QLabel(card);
    const QIcon iconSource = notificationIcon(item, activeTextColor(this), 22);
    icon->setPixmap(iconSource.pixmap(22, 22));
    icon->setFixedSize(22, 22);
    header->addWidget(icon, 0, Qt::AlignVCenter);
    auto *app = new QLabel(item.value("app_name").toString(), card);
    app->setTextFormat(Qt::PlainText);
    app->setForegroundRole(QPalette::PlaceholderText);
    header->addWidget(app, 1);
    auto *dismissButton = new QToolButton(card);
    dismissButton->setText(QStringLiteral("×"));
    dismissButton->setAutoRaise(true);
    dismissButton->setFocusPolicy(Qt::NoFocus);
    dismissButton->setToolTip(tr("Dismiss"));
    header->addWidget(dismissButton);
    cardLayout->addLayout(header);

    auto *summary = new QLabel(notificationSummary(item), card);
    summary->setTextFormat(Qt::PlainText);
    summary->setWordWrap(true);
    QFont summaryFont = summary->font();
    summaryFont.setBold(true);
    summary->setFont(summaryFont);
    cardLayout->addWidget(summary);

    const QString bodyText = item.value("body").toString();
    if (!bodyText.isEmpty()) {
        auto *body = new QLabel(bodyText, card);
        body->setTextFormat(Qt::PlainText);
        body->setWordWrap(true);
        cardLayout->addWidget(body);
    }

    if (QHBoxLayout *actionRow = makeActionRow(item, card, [this, item](const QString &key) {
        invoke(item, key);
    })) {
        cardLayout->addLayout(actionRow);
    }

    connect(dismissButton, &QToolButton::clicked, this, [this, item] {
        dismiss(item);
    });
    return card;
}

QWidget *Notifications::buildGroupCard(const QString &appName, const QVector<QJsonObject> &group,
                                       QWidget *parent)
{
    auto *card = new NotificationCard(parent);
    card->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(10, 8, 10, 8);
    cardLayout->setSpacing(6);

    const bool expanded = expandedGroups_.contains(appName);
    const QString displayName = appName.isEmpty() ? tr("Unknown") : appName;

    auto *header = new QHBoxLayout();
    header->setSpacing(6);
    auto *toggleButton = new QToolButton(card);
    toggleButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toggleButton->setAutoRaise(true);
    toggleButton->setFocusPolicy(Qt::NoFocus);
    toggleButton->setIconSize(QSize(22, 22));
    toggleButton->setIcon(notificationIcon(group.first(), activeTextColor(this), 22));
    toggleButton->setText(QStringLiteral("%1 (%2) %3")
                              .arg(displayName)
                              .arg(group.size())
                              .arg(expanded ? QStringLiteral("▾") : QStringLiteral("▸")));
    toggleButton->setToolTip(expanded ? tr("Collapse group") : tr("Expand group"));
    header->addWidget(toggleButton);
    header->addStretch(1);

    auto *dismissGroupButton = new QToolButton(card);
    dismissGroupButton->setText(QStringLiteral("×"));
    dismissGroupButton->setAutoRaise(true);
    dismissGroupButton->setFocusPolicy(Qt::NoFocus);
    dismissGroupButton->setToolTip(tr("Dismiss all from %1").arg(displayName));
    header->addWidget(dismissGroupButton);
    cardLayout->addLayout(header);

    connect(toggleButton, &QToolButton::clicked, this, [this, appName] {
        if (!expandedGroups_.remove(appName)) {
            expandedGroups_.insert(appName);
        }
        rebuildPopup();
    });
    connect(dismissGroupButton, &QToolButton::clicked, this, [this, appName] {
        dismissApp(appName);
    });

    const qsizetype visibleCount = expanded ? group.size() : 1;
    for (qsizetype i = 0; i < visibleCount; ++i) {
        auto *divider = new QFrame(card);
        divider->setFrameShape(QFrame::HLine);
        divider->setFrameShadow(QFrame::Sunken);
        cardLayout->addWidget(divider);
        cardLayout->addWidget(buildGroupEntry(group.at(i), card));
    }

    return card;
}

QWidget *Notifications::buildGroupEntry(const QJsonObject &item, QWidget *parent)
{
    auto *entry = new QWidget(parent);
    auto *entryLayout = new QVBoxLayout(entry);
    entryLayout->setContentsMargins(0, 0, 0, 0);
    entryLayout->setSpacing(3);

    auto *top = new QHBoxLayout();
    top->setSpacing(6);
    auto *summary = new QLabel(notificationSummary(item), entry);
    summary->setTextFormat(Qt::PlainText);
    summary->setWordWrap(true);
    QFont summaryFont = summary->font();
    summaryFont.setBold(true);
    summary->setFont(summaryFont);
    top->addWidget(summary, 1);

    auto *dismissButton = new QToolButton(entry);
    dismissButton->setText(QStringLiteral("×"));
    dismissButton->setAutoRaise(true);
    dismissButton->setFocusPolicy(Qt::NoFocus);
    dismissButton->setToolTip(tr("Dismiss"));
    top->addWidget(dismissButton);
    entryLayout->addLayout(top);

    const QString bodyText = item.value("body").toString();
    if (!bodyText.isEmpty()) {
        auto *body = new QLabel(bodyText, entry);
        body->setTextFormat(Qt::PlainText);
        body->setWordWrap(true);
        entryLayout->addWidget(body);
    }

    if (QHBoxLayout *actionRow = makeActionRow(item, entry, [this, item](const QString &key) {
        invoke(item, key);
    })) {
        entryLayout->addLayout(actionRow);
    }

    connect(dismissButton, &QToolButton::clicked, this, [this, item] {
        dismiss(item);
    });
    return entry;
}

void Notifications::updateIndicator()
{
    const bool hasItems = !items_.isEmpty();
    const QStringList names = notificationIconNames(dnd_);
    button_->setIcon(themedIcon(activeTextColor(this), 16, names));
    QString tooltip = tr("Notifications");
    if (dnd_) {
        tooltip = tr("Do not disturb");
    } else if (hasItems) {
        tooltip = tr("%1 notification(s)").arg(items_.size());
    }
    button_->setToolTip(tooltip);
    button_->setVisible(true);
}

void Notifications::dismissAll()
{
    expandedGroups_.clear();
    ashell_qt_notifications_dismiss_all();
}

void Notifications::dismissApp(const QString &appName)
{
    expandedGroups_.remove(appName);
    ashell_qt_notifications_dismiss_app(appName.toUtf8().constData());
}

void Notifications::invoke(const QJsonObject &item, const QString &action)
{
    const auto id = static_cast<unsigned int>(item.value("id").toInteger());
    const auto revision = static_cast<unsigned long long>(item.value("revision").toInteger());
    ashell_qt_notification_invoke(id, revision, action.toUtf8().constData());
}

void Notifications::dismiss(const QJsonObject &item)
{
    const auto id = static_cast<unsigned int>(item.value("id").toInteger());
    const auto revision = static_cast<unsigned long long>(item.value("revision").toInteger());
    ashell_qt_notification_dismiss(id, revision);
}
