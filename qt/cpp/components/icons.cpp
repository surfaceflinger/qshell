#include "components/icons.h"

#include "theme.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QPixmap>
#include <QProcess>
#include <QToolButton>

#include <algorithm>
#include <cmath>

namespace
{

struct IconCacheKey
{
    QStringList names;
    int size = 0;
    QRgb color = 0;
    int dprPercent = 100;

    bool operator==(const IconCacheKey &) const = default;
};

size_t qHash(const IconCacheKey &key, size_t seed = 0) noexcept
{
    return qHashMulti(seed, key.names, key.size, key.color, key.dprPercent);
}

QHash<IconCacheKey, QIcon> &iconCache()
{
    static QHash<IconCacheKey, QIcon> cache;
    static const bool registered = [] {
        // Clear QPixmap-backed icons before QGuiApplication tears down.
        qAddPostRoutine([] {
            iconCache().clear();
        });
        return true;
    }();
    (void)registered;
    return cache;
}

} // namespace

QIcon tintIcon(const QIcon &source, int size, const QColor &color)
{
    const QPixmap mask = source.pixmap(size, size);
    if (mask.isNull()) {
        return {};
    }

    QImage image = mask.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QImage colored(image.size(), QImage::Format_ARGB32_Premultiplied);
    colored.setDevicePixelRatio(image.devicePixelRatio());
    colored.fill(Qt::transparent);

    QPainter painter(&colored);
    painter.drawImage(0, 0, image);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(QRectF(QPointF(0, 0), colored.deviceIndependentSize()), color);
    painter.end();

    return {QPixmap::fromImage(colored)};
}

QIcon themedIcon(const QColor &color, int size, const QStringList &names)
{
    static QString cachedTheme;
    auto &cache = iconCache();

    const QString theme = QIcon::themeName();
    if (theme != cachedTheme) {
        cache.clear();
        cachedTheme = theme;
    }

    const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
    const IconCacheKey key{
        .names = names,
        .size = size,
        .color = color.rgba(),
        .dprPercent = static_cast<int>(std::lround(dpr * 100.0)),
    };
    if (const auto it = cache.constFind(key); it != cache.cend()) {
        return it.value();
    }

    static const bool svgSupported = QImageReader::supportedImageFormats().contains("svg");
    QIcon result;
    for (const QString &name : names) {
        const bool symbolic = name.endsWith(QStringLiteral("-symbolic"));
        if (symbolic && !svgSupported) {
            continue;
        }

        const QIcon source = QIcon::fromTheme(name);
        if (source.isNull()) {
            continue;
        }

        if (!symbolic) {
            if (source.pixmap(size, size).isNull()) {
                continue;
            }
            result = source;
            break;
        }

        result = tintIcon(source, size, color);
        if (!result.isNull()) {
            break;
        }
    }

    if (cache.size() >= 256) {
        cache.clear();
    }
    cache.insert(key, result);
    return result;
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
