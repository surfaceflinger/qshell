#include "modules/tray.h"

#include "ffi.h"
#include "theme.h"

#include <QCheckBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace
{

QString cleanLabel(const QString &label)
{
    QString text = label;
    text.replace(QLatin1Char('_'), QString());
    return text;
}

bool isVisible(const QJsonObject &entry)
{
    return entry.value("visible").toBool(true);
}

bool isSeparator(const QJsonObject &entry)
{
    return entry.value("type").toString() == QLatin1String("separator");
}

QJsonArray visibleEntries(const QJsonArray &entries)
{
    QJsonArray visible;
    for (const auto &value : entries) {
        const QJsonObject entry = value.toObject();
        if (isVisible(entry)) {
            visible.append(entry);
        }
    }

    while (!visible.isEmpty() && isSeparator(visible.last().toObject())) {
        visible.removeLast();
    }

    QJsonArray result;
    bool previousSeparator = false;
    for (const auto &value : visible) {
        const bool separator = isSeparator(value.toObject());
        if (separator && previousSeparator) {
            continue;
        }
        previousSeparator = separator;
        result.append(value);
    }
    return result;
}

} // namespace

Tray::Tray(QWidget *parent)
    : QWidget(parent)
{
    layout_ = new QHBoxLayout(this);
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(2);
}

void Tray::setItems(const QJsonArray &items)
{
    items_ = items;
    rebuildButtons();

    if (!popup_ || !popup_->isVisible()) {
        return;
    }

    for (const auto &value : items_) {
        const QJsonObject item = value.toObject();
        if (item.value("name").toString() != menuName_) {
            continue;
        }
        const QJsonArray menu = item.value("menu").toArray();
        if (menu.isEmpty()) {
            popup_->hide();
            return;
        }
        menu_ = menu;
        renderMenu();
        resizePopup();
        placePopup();
        return;
    }

    popup_->hide();
}

QIcon Tray::iconFromJson(const QJsonObject &icon) const
{
    if (icon.isEmpty()) {
        return {};
    }

    if (icon.value("kind").toString() == QLatin1String("pixmap")) {
        const int width = icon.value("width").toInt();
        const int height = icon.value("height").toInt();
        const QByteArray rgba =
            QByteArray::fromBase64(icon.value("data").toString().toLatin1());
        const qsizetype expected = static_cast<qsizetype>(width) * height * 4;
        if (width <= 0 || height <= 0 || rgba.size() != expected) {
            return {};
        }
        const QImage image(reinterpret_cast<const uchar *>(rgba.constData()),
                           width,
                           height,
                           static_cast<qsizetype>(width) * 4,
                           QImage::Format_RGBA8888);
        return {QPixmap::fromImage(
            image.scaled(18, 18, Qt::KeepAspectRatio, Qt::SmoothTransformation))};
    }

    QIcon source(icon.value("path").toString());
    if (source.isNull() || !icon.value("symbolic").toBool()) {
        return source;
    }

    const QPixmap mask = source.pixmap(18, 18);
    if (mask.isNull()) {
        return {};
    }
    QImage image = mask.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QImage colored(image.size(), QImage::Format_ARGB32_Premultiplied);
    colored.fill(Qt::transparent);

    QPainter painter(&colored);
    painter.drawImage(0, 0, image);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(colored.rect(), activeTextColor(this));
    painter.end();

    return {QPixmap::fromImage(colored)};
}

void Tray::rebuildButtons()
{
    while (QLayoutItem *item = layout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    for (const auto &value : items_) {
        const QJsonObject item = value.toObject();
        if (item.value("status").toString() == QLatin1String("passive")) {
            continue;
        }

        const QJsonObject icon = item.value("status").toString() == QLatin1String("attention")
                && !item.value("attention_icon").toObject().isEmpty()
            ? item.value("attention_icon").toObject()
            : item.value("icon").toObject();
        const QString name = item.value("name").toString();
        const QString title = item.value("title").toString();
        const QJsonArray menu = item.value("menu").toArray();

        auto *button = new QToolButton(this);
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setIconSize(QSize(18, 18));
        const QIcon trayIcon = iconFromJson(icon);
        if (trayIcon.isNull()) {
            button->setText(QStringLiteral("\u2022"));
        } else {
            button->setIcon(trayIcon);
        }
        button->setToolTip(title);

        connect(button, &QToolButton::clicked, this, [this, name, menu, button] {
            if (menu.isEmpty()) {
                ashell_qt_tray_activate(name.toUtf8().constData());
            } else {
                openMenu(name, menu, button);
            }
        });

        layout_->addWidget(button);
        if (popup_ && popup_->isVisible() && name == menuName_) {
            anchor_ = button;
        }
    }
}

void Tray::openMenu(const QString &name, const QJsonArray &menu, QWidget *anchor)
{
    if (popup_ && popup_->isVisible() && menuName_ == name) {
        popup_->hide();
        return;
    }

    menuName_ = name;
    menu_ = menu;
    expanded_.clear();
    anchor_ = anchor;

    if (!popup_) {
        popup_ = new QWidget(this, Qt::Popup);
        popup_->setAutoFillBackground(true);

        auto *outer = new QVBoxLayout(popup_);
        outer->setContentsMargins(0, 0, 0, 0);

        auto *frame = new QFrame(popup_);
        frame->setFrameShape(QFrame::NoFrame);
        outer->addWidget(frame);

        auto *frameLayout = new QVBoxLayout(frame);
        frameLayout->setContentsMargins(4, 4, 4, 4);

        scroll_ = new QScrollArea(frame);
        scroll_->setWidgetResizable(true);
        scroll_->setFrameShape(QFrame::NoFrame);
        scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

        content_ = new QWidget(scroll_);
        contentLayout_ = new QVBoxLayout(content_);
        contentLayout_->setContentsMargins(0, 0, 0, 0);
        contentLayout_->setSpacing(2);
        scroll_->setWidget(content_);

        frameLayout->addWidget(scroll_);
    }

    renderMenu();
    resizePopup();

    if (onOpenPopup) {
        onOpenPopup(popup_, anchor);
    }
}

void Tray::renderMenu()
{
    while (QLayoutItem *item = contentLayout_->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }

    addMenuEntries(contentLayout_, menu_);
}

// NOLINTNEXTLINE(misc-no-recursion)
void Tray::addMenuEntries(QVBoxLayout *layout, const QJsonArray &entries)
{
    QWidget *parent = layout->parentWidget();

    for (const auto &value : visibleEntries(entries)) {
        const QJsonObject entry = value.toObject();

        if (isSeparator(entry)) {
            auto *line = new QFrame(parent);
            line->setFrameShape(QFrame::HLine);
            line->setFrameShadow(QFrame::Sunken);
            layout->addWidget(line);
            line->show();
            continue;
        }

        const QString label = cleanLabel(entry.value("label").toString());
        const QJsonArray children = entry.value("children").toArray();
        const int id = entry.value("id").toInt();

        if (!children.isEmpty()) {
            const bool enabled = entry.value("enabled").toBool(true);
            const bool open = expanded_.contains(id);
            auto *header = new QToolButton(parent);
            header->setText(label);
            header->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
            header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            header->setAutoRaise(true);
            header->setFocusPolicy(Qt::NoFocus);
            header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            header->setEnabled(enabled);
            layout->addWidget(header);
            header->show();

            connect(header, &QToolButton::clicked, this, [this, id] {
                if (expanded_.contains(id)) {
                    expanded_.remove(id);
                } else {
                    expanded_.insert(id);
                }
                // Rebuilding here would delete the button that is emitting.
                QTimer::singleShot(0, this, [this] {
                    if (!popup_ || !popup_->isVisible()) {
                        return;
                    }
                    renderMenu();
                    resizePopup();
                    placePopup();
                });
            });

            if (open) {
                auto *container = new QWidget(parent);
                container->setContentsMargins(12, 0, 0, 0);
                auto *childLayout = new QVBoxLayout(container);
                childLayout->setContentsMargins(0, 0, 0, 0);
                childLayout->setSpacing(2);
                addMenuEntries(childLayout, children);
                layout->addWidget(container);
                container->show();
            }
            continue;
        }

        if (entry.value("toggle-type").toString() == QLatin1String("checkmark")) {
            auto *check = new QCheckBox(label, parent);
            check->setChecked(entry.value("toggle-state").toInt() > 0);
            check->setEnabled(entry.value("enabled").toBool(true));
            layout->addWidget(check);
            check->show();
            connect(check, &QCheckBox::clicked, this, [this, id] {
                ashell_qt_tray_menu(menuName_.toUtf8().constData(), id);
            });
            continue;
        }

        if (label.isEmpty()) {
            continue;
        }

        auto *button = new QPushButton(label, parent);
        button->setFlat(true);
        button->setStyleSheet(QStringLiteral("text-align: left; padding: 4px 8px;"));
        button->setEnabled(entry.value("enabled").toBool(true));
        layout->addWidget(button);
        button->show();
        connect(button, &QPushButton::clicked, this, [this, id] {
            popup_->hide();
            ashell_qt_tray_menu(menuName_.toUtf8().constData(), id);
        });
    }
}

void Tray::resizePopup()
{
    contentLayout_->activate();
    const QSize hint = contentLayout_->totalSizeHint();

    const int width = std::clamp(hint.width() + 8, 180, 380);
    const int height = (std::min)(hint.height(), 560);
    scroll_->setFixedSize(width, height);
    // The frame layout has 4 px margins on every side.
    popup_->setFixedSize(width + 8, height + 8);
}

void Tray::placePopup()
{
    if (!popup_ || !popup_->isVisible() || !anchor_ || !onPlacePopup) {
        return;
    }
    onPlacePopup(popup_, anchor_);
}
