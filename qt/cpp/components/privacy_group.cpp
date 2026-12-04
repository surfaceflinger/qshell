#include "components/privacy_group.h"

#include <QHBoxLayout>
#include <QPainter>
#include <QToolButton>

PrivacyGroup::PrivacyGroup(QWidget *parent)
    : QWidget(parent)
{
    layout_ = new QHBoxLayout(this);
    layout_->setContentsMargins(0, 0, 0, 0);
    layout_->setSpacing(0);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
}

void PrivacyGroup::add(QToolButton *button)
{
    button->setParent(this);
    button->setIconSize(QSize(16, 16));
    button->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    layout_->addWidget(button);
}

void PrivacyGroup::setColor(const QColor &color)
{
    color_ = color;
    update();
}

void PrivacyGroup::paintEvent(QPaintEvent *)
{
    QColor color = color_;
    if (!color.isValid()) {
        return;
    }
    color.setAlpha(70);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
}
