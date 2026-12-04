#include "components/indicator_group.h"

#include <QCursor>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QStyleOptionToolButton>
#include <QTimer>
#include <QToolButton>

IndicatorGroup::IndicatorGroup(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    layout_ = new QHBoxLayout(this);
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(0);
    installEventFilter(this);
}

void IndicatorGroup::add(QToolButton *button)
{
    button->setParent(this);
    button->setIconSize(QSize(16, 16));
    button->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    button->installEventFilter(this);
    layout_->addWidget(button);
}

void IndicatorGroup::setPinned(bool pinned)
{
    if (pinned_ == pinned) {
        return;
    }
    pinned_ = pinned;
    if (pinned) {
        hovered_ = true;
    }
    update();
}

void IndicatorGroup::clearHover()
{
    if (pinned_) {
        return;
    }
    hovered_ = false;
    update();
}

void IndicatorGroup::setHovered(bool hovered)
{
    if (pinned_) {
        hovered = true;
    }
    if (hovered_ != hovered) {
        hovered_ = hovered;
        update();
    }
}

void IndicatorGroup::refreshHover()
{
    if (rect().contains(mapFromGlobal(QCursor::pos()))) {
        setHovered(true);
    }
}

void IndicatorGroup::mouseReleaseEvent(QMouseEvent *event)
{
    if (rect().contains(event->position().toPoint()) && onClick) {
        onClick();
    }
}

bool IndicatorGroup::eventFilter(QObject *object, QEvent *event)
{
    if (pinned_) {
        return QWidget::eventFilter(object, event);
    }
    if (event->type() == QEvent::Enter) {
        hovered_ = true;
        update();
    } else if (event->type() == QEvent::Leave) {
        // Only a leave that really ends up outside clears; a child being
        // hidden or the pointer moving between buttons does not.
        QTimer::singleShot(0, this, [this] {
            if (!pinned_ && !rect().contains(mapFromGlobal(QCursor::pos()))) {
                hovered_ = false;
                update();
            }
        });
    }
    return QWidget::eventFilter(object, event);
}

void IndicatorGroup::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    QPalette palette = this->palette();
    palette.setCurrentColorGroup(QPalette::Active);
    painter.fillRect(rect(), palette.color(QPalette::Window));

    if (!hovered_) {
        return;
    }

    QStyleOptionToolButton option;
    option.initFrom(this);
    option.state |= QStyle::State_On | QStyle::State_Raised;
    option.rect = rect();
    style()->drawPrimitive(QStyle::PE_PanelButtonTool, &option, &painter, this);
}
