#include "modules/workspaces.h"

#include "ffi.h"

#include <QCursor>
#include <QFont>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QLayoutItem>
#include <QScreen>
#include <QToolButton>
#include <QWheelEvent>

#include <algorithm>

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
    while (QLayoutItem *item = layout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    workspaceIds_.clear();
    activeWorkspace_ = -1;

    const QString output = screen_->name();
    bool matchesOutput = false;
    for (const auto &value : items) {
        if (value.toObject().value("output").toString() == output) {
            matchesOutput = true;
            break;
        }
    }

    for (const auto &value : items) {
        const QJsonObject workspace = value.toObject();
        if (matchesOutput && workspace.value("output").toString() != output) {
            continue;
        }
        addWorkspace(workspace);
    }
    layout_->addStretch(1);
}

void Workspaces::addWorkspace(const QJsonObject &workspace)
{
    auto *button = new QToolButton(this);
    button->setText(workspace.value("name").toString());
    button->setAutoRaise(true);
    button->setCheckable(true);
    button->setChecked(workspace.value("active").toBool());
    button->setAutoExclusive(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);

    if (workspace.value("urgent").toBool()) {
        QFont font = button->font();
        font.setUnderline(true);
        button->setFont(font);
    }

    const auto id = workspace.value("id").toInteger();
    connect(button, &QToolButton::clicked, button, [id] {
        ashell_qt_activate_workspace(static_cast<unsigned long long>(id));
    });

    workspaceIds_.append(id);
    if (workspace.value("active").toBool()) {
        activeWorkspace_ = static_cast<int>(workspaceIds_.size()) - 1;
    }

    layout_->addWidget(button);
}

void Workspaces::wheelEvent(QWheelEvent *event)
{
    const int delta = event->angleDelta().y();
    if (!rect().contains(mapFromGlobal(QCursor::pos())) || workspaceIds_.isEmpty()
        || delta == 0) {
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
