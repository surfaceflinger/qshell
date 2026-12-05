#include "modules/workspaces.h"

#include "components/icons.h"
#include "ffi.h"
#include "theme.h"

#include <QFont>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QLayoutItem>
#include <QPainter>
#include <QPixmap>
#include <QScreen>
#include <QStyle>
#include <QStyleOptionToolButton>
#include <QToolButton>
#include <QWheelEvent>

#include <algorithm>

namespace
{

constexpr int WORKSPACE_ICON_SIZE = 16;
constexpr int TEXT_ICON_GAP = 5;
constexpr int ICON_GAP = 3;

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

class WorkspaceButton : public QToolButton
{
public:
    explicit WorkspaceButton(QWidget *parent = nullptr)
        : QToolButton(parent)
    {
    }

    void setAppIcons(const QJsonArray &icons)
    {
        QString signature;
        for (const auto &value : icons) {
            const QJsonObject entry = value.toObject();
            signature += entry.value("path").toString()
                + QLatin1Char(entry.value("symbolic").toBool() ? 's' : 'n') + QLatin1Char('|');
        }
        if (signature == iconSignature_) {
            return;
        }
        iconSignature_ = signature;

        icons_.clear();
        icons_.reserve(icons.size());
        const QColor color = activeTextColor(this);
        for (const auto &value : icons) {
            const QJsonObject entry = value.toObject();
            const QIcon icon =
                workspaceAppIcon(entry.value("path").toString(), entry.value("symbolic").toBool(),
                                 color);
            if (!icon.isNull()) {
                icons_.append(icon);
            }
        }
        updateGeometry();
        update();
    }

    [[nodiscard]] QSize sizeHint() const override
    {
        QSize hint = QToolButton::sizeHint();
        if (icons_.isEmpty()) {
            return hint;
        }
        const int count = static_cast<int>(icons_.size());
        const int iconsWidth = (count * WORKSPACE_ICON_SIZE) + ((count - 1) * ICON_GAP);
        hint.setWidth(hint.width() + TEXT_ICON_GAP + iconsWidth);
        return hint;
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        if (icons_.isEmpty()) {
            QToolButton::paintEvent(event);
            return;
        }

        QPainter painter(this);
        QStyleOptionToolButton option;
        initStyleOption(&option);
        option.text.clear();
        option.icon = QIcon();
        style()->drawComplexControl(QStyle::CC_ToolButton, &option, &painter, this);

        const int textWidth = fontMetrics().horizontalAdvance(text());
        const int count = static_cast<int>(icons_.size());
        const int iconsWidth = (count * WORKSPACE_ICON_SIZE) + ((count - 1) * ICON_GAP);
        const int totalWidth = textWidth + TEXT_ICON_GAP + iconsWidth;
        qreal x = (width() - totalWidth) / 2.0;

        painter.setFont(font());
        painter.setPen(activeTextColor(this));
        painter.drawText(QRectF(x, 0, textWidth + 2, height()), Qt::AlignVCenter | Qt::AlignLeft,
                         text());
        x += textWidth + TEXT_ICON_GAP;

        for (const QIcon &icon : icons_) {
            const QPixmap pixmap = icon.pixmap(WORKSPACE_ICON_SIZE, WORKSPACE_ICON_SIZE);
            if (!pixmap.isNull()) {
                const QSizeF logical = pixmap.deviceIndependentSize();
                painter.drawPixmap(QPointF(x, (height() - logical.height()) / 2.0), pixmap);
            }
            x += WORKSPACE_ICON_SIZE + ICON_GAP;
        }
    }

private:
    QVector<QIcon> icons_;
    QString iconSignature_;
};

Workspaces::Workspaces(QScreen *screen, QWidget *parent)
    : QWidget(parent)
    , screen_(screen)
{
    layout_ = new QHBoxLayout(this);
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(0);
    layout_->addStretch(1);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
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

    activeWorkspace_ = -1;
    if (nextIds == workspaceIds_ && buttons_.size() == filtered.size()) {
        for (qsizetype i = 0; i < filtered.size(); ++i) {
            updateButton(buttons_[i], filtered[i]);
            if (filtered[i].value("active").toBool()) {
                activeWorkspace_ = static_cast<int>(i);
            }
        }
        return;
    }

    while (QLayoutItem *item = layout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    workspaceIds_.clear();
    buttons_.clear();

    for (const QJsonObject &workspace : filtered) {
        addWorkspace(workspace);
    }
    layout_->addStretch(1);
}

void Workspaces::updateButton(WorkspaceButton *button, const QJsonObject &workspace)
{
    button->setText(workspace.value("name").toString());
    button->setChecked(workspace.value("active").toBool());
    const bool urgent = workspace.value("urgent").toBool();
    QFont font = button->font();
    if (font.underline() != urgent) {
        font.setUnderline(urgent);
        button->setFont(font);
    }
    button->setAppIcons(workspace.value("icons").toArray());
}

void Workspaces::addWorkspace(const QJsonObject &workspace)
{
    auto *button = new WorkspaceButton(this);
    button->setAutoRaise(true);
    button->setCheckable(true);
    button->setAutoExclusive(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    updateButton(button, workspace);

    const auto id = workspace.value("id").toInteger();
    connect(button, &QToolButton::clicked, button, [id] {
        ashell_qt_activate_workspace(static_cast<unsigned long long>(id));
    });

    workspaceIds_.append(id);
    buttons_.append(button);
    if (workspace.value("active").toBool()) {
        activeWorkspace_ = static_cast<int>(workspaceIds_.size()) - 1;
    }

    layout_->addWidget(button);
}

void Workspaces::wheelEvent(QWheelEvent *event)
{
    const int delta = event->angleDelta().y();
    if (!rect().contains(event->position().toPoint()) || workspaceIds_.isEmpty() || delta == 0) {
        QWidget::wheelEvent(event);
        return;
    }

    int index = activeWorkspace_ < 0 ? 0 : activeWorkspace_;
    index = std::clamp(index + (delta > 0 ? -1 : 1), 0, static_cast<int>(workspaceIds_.size()) - 1);
    if (index != activeWorkspace_) {
        ashell_qt_activate_workspace(static_cast<unsigned long long>(workspaceIds_.at(index)));
    }
    event->accept();
}
