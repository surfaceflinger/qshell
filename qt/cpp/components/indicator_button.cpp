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
    const bool showText = !text().isEmpty()
        && (pixmap.isNull() || toolButtonStyle() == Qt::ToolButtonTextBesideIcon);

    if (!pixmap.isNull() && showText) {
        constexpr int spacing = 4;
        const QSizeF iconLogical = pixmap.deviceIndependentSize();
        const int textWidth = fontMetrics().horizontalAdvance(text());
        const qreal totalWidth = iconLogical.width() + spacing + textWidth;
        const qreal startX = (width() - totalWidth) / 2.0;

        painter.drawPixmap(QPointF(startX, (height() - iconLogical.height()) / 2.0), pixmap);
        painter.setPen(activeTextColor(this));
        painter.drawText(
            QRectF(startX + iconLogical.width() + spacing, 0, textWidth + 2, height()),
            Qt::AlignVCenter | Qt::AlignLeft,
            text());
    } else if (!pixmap.isNull()) {
        const QSizeF logicalSize = pixmap.deviceIndependentSize();
        painter.drawPixmap(QPointF((width() - logicalSize.width()) / 2.0,
                                   (height() - logicalSize.height()) / 2.0),
                           pixmap);
    } else if (!text().isEmpty()) {
        painter.setPen(activeTextColor(this));
        painter.drawText(rect(), Qt::AlignCenter, text());
    }
}
