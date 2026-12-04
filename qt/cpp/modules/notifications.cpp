#include "modules/notifications.h"

#include "components/icons.h"
#include "components/indicator_button.h"
#include "ffi.h"
#include "theme.h"

#include <LayerShellQt/Window>

#include <QFont>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLayoutItem>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSize>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVector>

#include <algorithm>

#include <utility>

namespace
{

QIcon notificationIcon(const QJsonObject &item, const QColor &color, int size)
{
    const QString path = item.value("icon").toString();
    if (!path.isEmpty()) {
        const QIcon icon(path);
        if (!icon.isNull()) {
            return icon;
        }
    }

    const QString app = item.value("app_name").toString().trimmed().toLower();
    if (!app.isEmpty()) {
        const QIcon icon = QIcon::fromTheme(app);
        if (!icon.isNull()) {
            return icon;
        }
    }

    return themedIcon(color,
                      size,
                      {QStringLiteral("notifications-enabled-symbolic"),
                       QStringLiteral("notifications-enabled")});
}

QString notificationSummary(const QJsonObject &item)
{
    const QString summary = item.value("summary").toString();
    return summary.isEmpty() ? item.value("app_name").toString() : summary;
}

class NotificationCard : public QFrame
{
public:
    NotificationCard(QWidget *parent, const QString &urgency)
        : QFrame(parent)
    {
        setFrameShape(QFrame::NoFrame);
        setAttribute(Qt::WA_TranslucentBackground);
        urgency_ = urgency;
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

private:
    QString urgency_;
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

        auto *card = new NotificationCard(this, item.value("urgency").toString());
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
            body->setMaximumHeight(54);
            cardLayout->addWidget(body);
        }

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
            auto *button = new QPushButton(label, card);
            button->setFlat(true);
            actionRow->addWidget(button);
            const QString key = action.value("key").toString();
            connect(button, &QPushButton::clicked, this, [this, card, item, key] {
                const auto id = static_cast<unsigned int>(item.value("id").toInteger());
                const auto revision =
                    static_cast<unsigned long long>(item.value("revision").toInteger());
                ashell_qt_notification_invoke(id, revision, key.toUtf8().constData());
                removeCardWidget(card);
            });
        }
        if (actionRow->count() > 0) {
            actionRow->addStretch(1);
            cardLayout->addLayout(actionRow);
        } else {
            delete actionRow;
        }

        connect(close, &QToolButton::clicked, this, [this, card] {
            removeCardWidget(card);
        });

        card->setFixedWidth(420);
        card->adjustSize();
        card->setMinimumHeight(card->sizeHint().height());
        cards_.append(card);
        layout_->addWidget(card);
        refresh();
        hideTimer_->start();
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
        resize(width(), layout_->totalSizeHint().height());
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
        toasts_->hide();
    }
    updateIndicator();
    updateDndButton();
}

void Notifications::updateDndButton()
{
    if (!dndButton_) {
        return;
    }
    updating_ = true;
    dndButton_->setChecked(dnd_);
    updating_ = false;
    dndButton_->setIcon(themedIcon(activeTextColor(this),
                                   16,
                                   dnd_ ? QStringList{QStringLiteral("notifications-disabled-symbolic"),
                                                      QStringLiteral("notifications-disabled")}
                                        : QStringList{QStringLiteral("notifications-enabled-symbolic"),
                                                      QStringLiteral("notifications-enabled")}));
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
            if (updating_) {
                return;
            }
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
    } else {
        for (const auto &value : items_) {
            const QJsonObject item = value.toObject();
            auto *card =
                new NotificationCard(listLayout_->parentWidget(), item.value("urgency").toString());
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

            const QJsonArray actions = item.value("actions").toArray();
            auto *actionRow = new QHBoxLayout();
            for (const auto &actionValue : actions) {
                const QJsonObject action = actionValue.toObject();
                const QString label = action.value("label").toString().trimmed();
                // GLib encodes a default action, which has no label, as ("default", "").
                if (label.isEmpty()) {
                    continue;
                }
                auto *button = new QPushButton(label, card);
                button->setFlat(true);
                actionRow->addWidget(button);
                const QString key = action.value("key").toString();
                connect(button, &QPushButton::clicked, this, [this, item, key] {
                    invoke(item, key);
                });
            }
            if (actionRow->count() > 0) {
                actionRow->addStretch(1);
                cardLayout->addLayout(actionRow);
            } else {
                delete actionRow;
            }

            connect(dismissButton, &QToolButton::clicked, this, [this, item] {
                dismiss(item);
            });
            listLayout_->addWidget(card);
        }
    }
    listLayout_->addStretch(1);
    listLayout_->invalidate();
    listLayout_->activate();
    if (QWidget *content = listLayout_->parentWidget()) {
        content->setMinimumHeight(listLayout_->totalSizeHint().height());
        content->updateGeometry();
    }
    popup_->updateGeometry();
}

void Notifications::updateIndicator()
{
    const bool hasItems = !items_.isEmpty();
    const QStringList names =
        dnd_ ? QStringList{QStringLiteral("notifications-disabled-symbolic"),
                           QStringLiteral("notifications-disabled")}
             : QStringList{QStringLiteral("notifications-enabled-symbolic"),
                           QStringLiteral("notifications-enabled")};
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
    ashell_qt_notifications_dismiss_all();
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
