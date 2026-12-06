#include "modules/workspaces.h"

#include "components/icons.h"
#include "ffi.h"
#include "theme.h"

#include <QFont>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QPainter>
#include <QPixmap>
#include <QScreen>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyleOptionTab>
#include <QWheelEvent>

#include <algorithm>

namespace
{

constexpr int WORKSPACE_ICON_SIZE = 16;
constexpr int TEXT_ICON_GAP = 5;
constexpr int ICON_GAP = 3;
constexpr int TAB_HPAD = 8;
constexpr int MIN_TAB_WIDTH = 24;

int iconsWidth(qsizetype count)
{
    if (count <= 0) {
        return 0;
    }
    const int n = static_cast<int>(count);
    return (n * WORKSPACE_ICON_SIZE) + ((n - 1) * ICON_GAP);
}

QIcon workspaceAppIcon(const QString &path, bool symbolic, const QColor &color)
{
    if (!path.isEmpty()) {
        const QIcon source(path);
        if (!source.isNull()) {
            return symbolic ? tintIcon(source, WORKSPACE_ICON_SIZE, color) : source;
        }
    }
    return themedIcon(color,
                      WORKSPACE_ICON_SIZE,
                      {QStringLiteral("application-x-executable"),
                       QStringLiteral("application-x-executable-symbolic"),
                       QStringLiteral("application-default-icon")});
}

} // namespace

Workspaces::Workspaces(QScreen *screen, bool bottom, QWidget *parent)
    : QTabBar(parent)
    , screen_(screen)
{
    setShape(bottom ? QTabBar::RoundedSouth : QTabBar::RoundedNorth);
    setDrawBase(false);
    setExpanding(false);
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);

    connect(this, &QTabBar::tabBarClicked, this, [this](int index) {
        if (index >= 0 && index < workspaceIds_.size()) {
            ashell_qt_activate_workspace(static_cast<unsigned long long>(workspaceIds_.at(index)));
        }
    });
}

void Workspaces::setWorkspaces(const QJsonArray &items)
{
    const QString output = screen_->name();
    bool matchesOutput = false;
    for (const auto &value : items) {
        if (value.toObject().value("output").toString() == output) {
            matchesOutput = true;
            break;
        }
    }

    QVector<QJsonObject> filtered;
    QVector<qint64> nextIds;
    filtered.reserve(items.size());
    nextIds.reserve(items.size());
    for (const auto &value : items) {
        const QJsonObject workspace = value.toObject();
        if (matchesOutput && workspace.value("output").toString() != output) {
            continue;
        }
        nextIds.append(workspace.value("id").toInteger());
        filtered.append(workspace);
    }

    const int prevActive = activeWorkspace_;
    activeWorkspace_ = -1;
    if (nextIds == workspaceIds_ && count() == filtered.size()) {
        bool changed = false;
        for (qsizetype i = 0; i < filtered.size(); ++i) {
            const int index = static_cast<int>(i);
            const QString name = filtered[i].value("name").toString();
            if (tabText(index) != name) {
                setTabText(index, name);
            }
            if (updateTabState(tabs_[i], filtered[i])) {
                changed = true;
            }
            if (filtered[i].value("active").toBool()) {
                activeWorkspace_ = index;
            }
        }
        if (activeWorkspace_ >= 0 && currentIndex() != activeWorkspace_) {
            const QSignalBlocker blocker(this);
            setCurrentIndex(activeWorkspace_);
        }
        if (changed) {
            // Force QTabBar to invalidate its cached tab rects after icon changes.
            setExpanding(true);
            setExpanding(false);
            updateGeometry();
        }
        if (changed || prevActive != activeWorkspace_) {
            update();
        }
        return;
    }

    {
        const QSignalBlocker blocker(this);
        while (count() > 0) {
            removeTab(0);
        }
        workspaceIds_.clear();
        tabs_.clear();

        for (const QJsonObject &workspace : filtered) {
            TabState state;
            updateTabState(state, workspace);
            tabs_.append(state);
            workspaceIds_.append(workspace.value("id").toInteger());
            if (workspace.value("active").toBool()) {
                activeWorkspace_ = static_cast<int>(workspaceIds_.size()) - 1;
            }
            addTab(workspace.value("name").toString());
        }
        if (activeWorkspace_ >= 0) {
            setCurrentIndex(activeWorkspace_);
        }
    }
    updateGeometry();
    update();
}

bool Workspaces::updateTabState(TabState &state, const QJsonObject &workspace)
{
    bool changed = false;
    const bool urgent = workspace.value("urgent").toBool();
    if (state.urgent != urgent) {
        state.urgent = urgent;
        changed = true;
    }

    const QJsonArray icons = workspace.value("icons").toArray();
    QString signature;
    for (const auto &value : icons) {
        const QJsonObject entry = value.toObject();
        signature += entry.value("path").toString()
            + QLatin1Char(entry.value("symbolic").toBool() ? 's' : 'n') + QLatin1Char('|');
    }
    if (signature != state.iconSignature) {
        state.iconSignature = signature;
        state.icons.clear();
        state.icons.reserve(icons.size());
        const QColor color = activeTextColor(this);
        for (const auto &value : icons) {
            const QJsonObject entry = value.toObject();
            const QIcon icon =
                workspaceAppIcon(entry.value("path").toString(), entry.value("symbolic").toBool(),
                                 color);
            if (!icon.isNull()) {
                state.icons.append(icon);
            }
        }
        changed = true;
    }
    return changed;
}

QSize Workspaces::tabSizeHint(int index) const
{
    int width = fontMetrics().horizontalAdvance(tabText(index));
    if (index >= 0 && index < tabs_.size() && !tabs_[index].icons.isEmpty()) {
        width += TEXT_ICON_GAP + iconsWidth(tabs_[index].icons.size());
    }
    width = (std::max)(MIN_TAB_WIDTH, width + (2 * TAB_HPAD));
    const int tabHeight = height() > 0 ? height() : QTabBar::tabSizeHint(index).height();
    return {width, tabHeight};
}

QSize Workspaces::minimumTabSizeHint(int index) const
{
    return tabSizeHint(index);
}

void Workspaces::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const QColor textColor = activeTextColor(this);

    auto paintTab = [&](int index) {
        QStyleOptionTab option;
        initStyleOption(&option, index);
        if (!option.rect.isValid() || !rect().intersects(option.rect)) {
            return;
        }
        option.state |= QStyle::State_Active;
        option.palette.setCurrentColorGroup(QPalette::Active);
        if (index == activeWorkspace_) {
            option.state |= QStyle::State_Selected;
        } else {
            option.state &= ~QStyle::State_Selected;
            if (activeWorkspace_ < 0) {
                option.selectedPosition = QStyleOptionTab::NotAdjacent;
            }
        }
        style()->drawControl(QStyle::CE_TabBarTabShape, &option, &painter, this);

        const TabState *tab = (index >= 0 && index < tabs_.size()) ? &tabs_[index] : nullptr;
        QFont tabFont = font();
        tabFont.setUnderline(tab && tab->urgent);
        painter.setFont(tabFont);
        painter.setPen(textColor);

        const QString label = tabText(index);
        const int textWidth = QFontMetrics(tabFont).horizontalAdvance(label);
        const bool hasIcons = tab && !tab->icons.isEmpty();
        const int totalWidth =
            hasIcons ? textWidth + TEXT_ICON_GAP + iconsWidth(tab->icons.size()) : textWidth;

        const QRect rect = option.rect;
        qreal x = rect.x() + ((rect.width() - totalWidth) / 2.0);
        painter.drawText(QRectF(x, rect.y(), textWidth + 2, rect.height()),
                         Qt::AlignVCenter | Qt::AlignLeft,
                         label);
        if (hasIcons) {
            x += textWidth + TEXT_ICON_GAP;
            for (const QIcon &icon : tab->icons) {
                const QPixmap pixmap = icon.pixmap(WORKSPACE_ICON_SIZE, WORKSPACE_ICON_SIZE);
                if (!pixmap.isNull()) {
                    const QSizeF logical = pixmap.deviceIndependentSize();
                    painter.drawPixmap(
                        QPointF(x, rect.y() + ((rect.height() - logical.height()) / 2.0)), pixmap);
                }
                x += WORKSPACE_ICON_SIZE + ICON_GAP;
            }
        }
    };

    const int total = count();
    for (int i = 0; i < total; ++i) {
        if (i != activeWorkspace_) {
            paintTab(i);
        }
    }
    if (activeWorkspace_ >= 0 && activeWorkspace_ < total) {
        paintTab(activeWorkspace_);
    }
}

void Workspaces::wheelEvent(QWheelEvent *event)
{
    const int delta = event->angleDelta().y();
    if (tabAt(event->position().toPoint()) < 0 || workspaceIds_.isEmpty() || delta == 0) {
        event->ignore();
        return;
    }

    int index = activeWorkspace_ < 0 ? 0 : activeWorkspace_;
    index = std::clamp(index + (delta > 0 ? -1 : 1), 0, static_cast<int>(workspaceIds_.size()) - 1);
    if (index != activeWorkspace_) {
        ashell_qt_activate_workspace(static_cast<unsigned long long>(workspaceIds_.at(index)));
    }
    event->accept();
}
