#include "components/icons.h"

#include "theme.h"

#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QProcess>
#include <QToolButton>

#include <algorithm>

QIcon themedIcon(const QColor &color, int size, const QStringList &names)
{
    for (const QString &name : names) {
        QIcon source = QIcon::fromTheme(name);
        if (source.isNull()) {
            continue;
        }

        const QPixmap mask = source.pixmap(size, size);
        if (mask.isNull()) {
            continue;
        }
        if (!name.endsWith(QStringLiteral("-symbolic"))) {
            return source;
        }

        QImage image = mask.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QImage colored(image.size(), QImage::Format_ARGB32_Premultiplied);
        colored.fill(Qt::transparent);

        QPainter painter(&colored);
        painter.drawImage(0, 0, image);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(colored.rect(), color);
        painter.end();

        return {QPixmap::fromImage(colored)};
    }
    return {};
}

void applyIcon(QToolButton *button, const QIcon &icon, const QString &title)
{
    if (icon.isNull()) {
        button->setIcon(QIcon());
        button->setText(title);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    } else {
        button->setIcon(icon);
        button->setText(QString());
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
    }
    button->setToolTip(title);
}

QStringList batteryIconNames(int percent, bool charging)
{
    const int level = std::clamp((percent / 10) * 10, 0, 100);
    const QString name = QStringLiteral("battery-%1").arg(level, 3, 10, QLatin1Char('0'));
    QStringList names;
    if (charging) {
        names << name + QStringLiteral("-charging-symbolic")
              << name + QStringLiteral("-charging");
    }
    names << name + QStringLiteral("-symbolic") << name;
    return names;
}

QStringList peripheralIconNames(const QString &kind)
{
    if (kind == QLatin1String("Keyboard")) {
        return {QStringLiteral("input-keyboard-symbolic")};
    }
    if (kind == QLatin1String("Mouse")) {
        return {QStringLiteral("input-mouse-symbolic")};
    }
    if (kind == QLatin1String("Headphones")) {
        return {QStringLiteral("audio-headset-symbolic")};
    }
    if (kind == QLatin1String("Gamepad")) {
        return {QStringLiteral("input-gaming")};
    }
    return {QStringLiteral("preferences-system-power-management")};
}

QToolButton *makeIconButton(QWidget *parent, const QStringList &names, const QString &title)
{
    auto *button = new QToolButton(parent);
    button->setAutoRaise(true);
    applyIcon(button, themedIcon(activeTextColor(parent), 16, names), title);
    return button;
}

QToolButton *makeMoreButton(QWidget *parent, const QString &command)
{
    if (command.isEmpty()) {
        return nullptr;
    }

    auto *button = new QToolButton(parent);
    button->setText(QStringLiteral("More"));
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    QObject::connect(button, &QToolButton::clicked, button, [command] {
        QProcess::startDetached(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), command});
    });
    return button;
}
