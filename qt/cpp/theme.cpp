#include "theme.h"

#include <QApplication>
#include <QPalette>
#include <QProxyStyle>
#include <QStyleOption>
#include <QStyleOptionButton>
#include <QStyleOptionComboBox>
#include <QStyleOptionFocusRect>
#include <QStyleOptionFrame>
#include <QStyleOptionGroupBox>
#include <QStyleOptionMenuItem>
#include <QStyleOptionProgressBar>
#include <QStyleOptionSlider>
#include <QStyleOptionTab>
#include <QStyleOptionTabBarBase>
#include <QStyleOptionToolButton>
#include <QStyleOptionViewItem>
#include <QWidget>

QColor warning_color;

QColor activeTextColor(const QWidget *widget)
{
    return widget->palette().color(QPalette::Active, QPalette::WindowText);
}

namespace
{

QPalette withInactiveFromActive(QPalette palette)
{
    for (int role = 0; role < QPalette::NColorRoles; ++role) {
        const auto colorRole = static_cast<QPalette::ColorRole>(role);
        palette.setColor(QPalette::Inactive,
                         colorRole,
                         palette.color(QPalette::Active, colorRole));
    }
    return palette;
}

template<typename OptionT, typename Fn>
void withActiveCopy(const QStyleOption *option, Fn &&fn)
{
    OptionT copy(*static_cast<const OptionT *>(option));
    copy.state |= QStyle::State_Active;
    copy.palette.setCurrentColorGroup(QPalette::Active);
    fn(&copy);
}

template<typename Fn>
void withActiveOption(const QStyleOption *option, Fn &&fn)
{
    if (!option || (option->state & QStyle::State_Active)) {
        fn(option);
        return;
    }

    switch (option->type) {
    case QStyleOption::SO_Default:
        withActiveCopy<QStyleOption>(option, fn);
        break;
    case QStyleOption::SO_Button:
        withActiveCopy<QStyleOptionButton>(option, fn);
        break;
    case QStyleOption::SO_ToolButton:
        withActiveCopy<QStyleOptionToolButton>(option, fn);
        break;
    case QStyleOption::SO_Slider:
        withActiveCopy<QStyleOptionSlider>(option, fn);
        break;
    case QStyleOption::SO_ProgressBar:
        withActiveCopy<QStyleOptionProgressBar>(option, fn);
        break;
    case QStyleOption::SO_Frame:
        withActiveCopy<QStyleOptionFrame>(option, fn);
        break;
    case QStyleOption::SO_FocusRect:
        withActiveCopy<QStyleOptionFocusRect>(option, fn);
        break;
    case QStyleOption::SO_MenuItem:
        withActiveCopy<QStyleOptionMenuItem>(option, fn);
        break;
    case QStyleOption::SO_ViewItem:
        withActiveCopy<QStyleOptionViewItem>(option, fn);
        break;
    case QStyleOption::SO_ComboBox:
        withActiveCopy<QStyleOptionComboBox>(option, fn);
        break;
    case QStyleOption::SO_GroupBox:
        withActiveCopy<QStyleOptionGroupBox>(option, fn);
        break;
    case QStyleOption::SO_Tab:
        withActiveCopy<QStyleOptionTab>(option, fn);
        break;
    case QStyleOption::SO_TabBarBase:
        withActiveCopy<QStyleOptionTabBarBase>(option, fn);
        break;
    case QStyleOption::SO_Complex:
        withActiveCopy<QStyleOptionComplex>(option, fn);
        break;
    default:
        fn(option);
        break;
    }
}

class ActiveStyle : public QProxyStyle
{
public:
    using QProxyStyle::QProxyStyle;

    void drawControl(ControlElement element,
                     const QStyleOption *option,
                     QPainter *painter,
                     const QWidget *widget) const override
    {
        withActiveOption(option, [&](const QStyleOption *active) {
            QProxyStyle::drawControl(element, active, painter, widget);
        });
    }

    void drawPrimitive(PrimitiveElement element,
                       const QStyleOption *option,
                       QPainter *painter,
                       const QWidget *widget) const override
    {
        withActiveOption(option, [&](const QStyleOption *active) {
            QProxyStyle::drawPrimitive(element, active, painter, widget);
        });
    }

    void drawComplexControl(ComplexControl control,
                            const QStyleOptionComplex *option,
                            QPainter *painter,
                            const QWidget *widget) const override
    {
        withActiveOption(option, [&](const QStyleOption *active) {
            QProxyStyle::drawComplexControl(control,
                                            static_cast<const QStyleOptionComplex *>(active),
                                            painter,
                                            widget);
        });
    }
};

} // namespace

void applyActiveTheme(QApplication &app)
{
    QApplication::setPalette(withInactiveFromActive(QApplication::palette()));
    if (!dynamic_cast<ActiveStyle *>(QApplication::style())) {
        auto *style = new ActiveStyle(QApplication::style()->name());
        style->setParent(&app);
        QApplication::setStyle(style);
    }
}
