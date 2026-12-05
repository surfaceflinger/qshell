#include "components/indicator_group.h"

#include <QEnterEvent>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QStyleOptionToolButton>
#include <QToolButton>

IndicatorGroup::IndicatorGroup(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    layout_ = new QHBoxLayout(this);
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(0);
}

void IndicatorGroup::add(QToolButton *button)
{
    button->setParent(this);
    button->setIconSize(QSize(16, 16));
    button->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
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
    if (underMouse()) {
        setHovered(true);
    }
}

void IndicatorGroup::enterEvent(QEnterEvent *event)
{
    if (!pinned_) {
        setHovered(true);
    }
    QWidget::enterEvent(event);
}

void IndicatorGroup::leaveEvent(QEvent *event)
{
    if (!pinned_) {
        setHovered(false);
    }
    QWidget::leaveEvent(event);
}

void IndicatorGroup::mouseReleaseEvent(QMouseEvent *event)
{
    if (rect().contains(event->position().toPoint()) && onClick) {
        onClick();
    }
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
