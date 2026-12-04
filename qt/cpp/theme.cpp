#include "theme.h"

#include <QPalette>
#include <QProxyStyle>
#include <QStyleOption>
#include <QWidget>

QColor warning_color;

QColor activeTextColor(const QWidget *widget)
{
    return widget->palette().color(QPalette::Active, QPalette::WindowText);
}

void applyActivePalette(QWidget *widget)
{
    auto apply = [](QWidget *target) {
        QPalette palette = target->palette();
        for (int role = 0; role < QPalette::NColorRoles; ++role) {
            const auto colorRole = static_cast<QPalette::ColorRole>(role);
            palette.setColor(QPalette::Inactive,
                             colorRole,
                             palette.color(QPalette::Active, colorRole));
        }
        target->setPalette(palette);
    };

    apply(widget);
    for (QWidget *child : widget->findChildren<QWidget *>()) {
        apply(child);
    }
}

namespace
{

class ActiveStyle : public QProxyStyle
{
public:
    using QProxyStyle::QProxyStyle;

    void drawControl(ControlElement element,
                     const QStyleOption *option,
                     QPainter *painter,
                     const QWidget *widget) const override
    {
        auto *mutableOption = const_cast<QStyleOption *>(option);
        const auto state = mutableOption->state;
        mutableOption->state |= State_Active;
        QProxyStyle::drawControl(element, option, painter, widget);
        mutableOption->state = state;
    }

    void drawPrimitive(PrimitiveElement element,
                       const QStyleOption *option,
                       QPainter *painter,
                       const QWidget *widget) const override
    {
        auto *mutableOption = const_cast<QStyleOption *>(option);
        const auto state = mutableOption->state;
        mutableOption->state |= State_Active;
        QProxyStyle::drawPrimitive(element, option, painter, widget);
        mutableOption->state = state;
    }

    void drawComplexControl(ComplexControl control,
                            const QStyleOptionComplex *option,
                            QPainter *painter,
                            const QWidget *widget) const override
    {
        auto *mutableOption = const_cast<QStyleOptionComplex *>(option);
        const auto state = mutableOption->state;
        mutableOption->state |= State_Active;
        QProxyStyle::drawComplexControl(control, option, painter, widget);
        mutableOption->state = state;
    }
};

} // namespace

void applyActiveStyle(QWidget *widget)
{
    if (dynamic_cast<ActiveStyle *>(widget->style())) {
        return;
    }
    auto *style = new ActiveStyle(widget->style());
    style->setParent(widget);
    widget->setStyle(style);
}
