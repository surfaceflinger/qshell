#include "components/indicator_button.h"

#include "theme.h"

#include <QPainter>
#include <QPixmap>

IndicatorButton::IndicatorButton(QWidget *parent)
    : QToolButton(parent)
{
}

void IndicatorButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const QPixmap pixmap =
        icon().pixmap(iconSize(), isEnabled() ? QIcon::Normal : QIcon::Disabled);
    if (!pixmap.isNull()) {
        painter.drawPixmap((width() - pixmap.width()) / 2,
                           (height() - pixmap.height()) / 2,
                           pixmap);
    } else if (!text().isEmpty()) {
        painter.setPen(activeTextColor(this));
        painter.drawText(rect(), Qt::AlignCenter, text());
    }
}
