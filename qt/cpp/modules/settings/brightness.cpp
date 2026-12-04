#include "modules/settings/brightness.h"

#include "components/icons.h"
#include "ffi.h"
#include "theme.h"

#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSlider>
#include <QToolButton>

BrightnessPanel::BrightnessPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    group_ = new QGroupBox(tr("Brightness"), this);
    auto *groupLayout = new QHBoxLayout(group_);

    icon_ = new QToolButton(group_);
    icon_->setAutoRaise(true);
    icon_->setFocusPolicy(Qt::NoFocus);
    applyIcon(icon_,
              themedIcon(activeTextColor(this),
                         22,
                         {QStringLiteral("brightness-high"),
                          QStringLiteral("brightness-high-symbolic"),
                          QStringLiteral("video-display")}),
              tr("Brightness"));

    slider_ = new QSlider(Qt::Horizontal, group_);
    value_ = new QLabel(group_);
    value_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    value_->setMinimumWidth(fontMetrics().horizontalAdvance(QStringLiteral("150%")) + 8);

    groupLayout->addWidget(icon_);
    groupLayout->addWidget(slider_, 1);
    groupLayout->addWidget(value_);

    layout->addWidget(group_);
    group_->setVisible(false);

    connect(slider_, &QSlider::valueChanged, this, [this](int value) {
        value_->setText(QStringLiteral("%1%").arg(value).toHtmlEscaped());
        if (updating_) {
            return;
        }
        // DDC writes are slow: only on release. A real backlight is cheap.
        if (!ddc_ || !slider_->isSliderDown()) {
            ashell_qt_set_brightness(static_cast<unsigned int>(value));
        }
    });
    connect(slider_, &QSlider::sliderReleased, this, [this] {
        if (!updating_ && ddc_) {
            ashell_qt_set_brightness(static_cast<unsigned int>(slider_->value()));
        }
    });
}

void BrightnessPanel::setBrightness(int value, int maximum, bool ddc)
{
    ddc_ = ddc;
    const bool wasHidden = group_->isHidden();
    updating_ = true;
    group_->setVisible(maximum > 0);
    slider_->setRange(0, maximum);
    slider_->setValue(value);
    value_->setText(QStringLiteral("%1%").arg(value).toHtmlEscaped());
    updating_ = false;
    if (wasHidden != group_->isHidden() && onResized) {
        onResized();
    }
}
