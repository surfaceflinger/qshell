#include "modules/settings/brightness.h"

#include "components/icons.h"
#include "ffi.h"
#include "theme.h"

#include <QFont>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace
{

int brightnessPercent(int value, int maximum, bool ddc)
{
    if (maximum <= 0) {
        return 0;
    }
    const int minRaw = ddc ? 0 : (std::max)(1, maximum / 100);
    if (maximum <= minRaw) {
        return 100;
    }
    const int clamped = std::clamp(value, minRaw, maximum);
    return static_cast<int>(std::lround((clamped - minRaw) * 100.0 / (maximum - minRaw)));
}

unsigned int percentToHardware(int percent, int maximum, bool ddc)
{
    if (maximum <= 0) {
        return 0;
    }
    const int clamped = std::clamp(percent, 0, 100);
    const int minRaw = ddc ? 0 : (std::max)(1, maximum / 100);
    if (maximum <= minRaw) {
        return static_cast<unsigned int>(maximum);
    }
    return static_cast<unsigned int>(
        minRaw + std::lround(clamped * static_cast<double>(maximum - minRaw) / 100.0));
}

} // namespace

BrightnessPanel::BrightnessPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    group_ = new QGroupBox(this);
    auto *groupLayout = new QVBoxLayout(group_);
    auto *heading = new QLabel(tr("Brightness"), group_);
    QFont headingFont = heading->font();
    headingFont.setBold(true);
    heading->setFont(headingFont);
    groupLayout->addWidget(heading);
    auto *row = new QHBoxLayout();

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
    slider_->setRange(0, 100);
    slider_->setSingleStep(1);
    slider_->setPageStep(5);
    value_ = new QLabel(group_);
    value_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    value_->setMinimumWidth(fontMetrics().horizontalAdvance(QStringLiteral("150%")) + 8);

    row->addWidget(icon_);
    row->addWidget(slider_, 1);
    row->addWidget(value_);
    groupLayout->addLayout(row);

    layout->addWidget(group_);
    group_->setVisible(false);

    connect(slider_, &QSlider::valueChanged, this, [this](int percent) {
        value_->setText(QStringLiteral("%1%").arg(percent).toHtmlEscaped());
        // DDC writes are slow: only on release. A real backlight is cheap.
        if (!ddc_ || !slider_->isSliderDown()) {
            ashell_qt_set_brightness(percentToHardware(percent, maximum_, ddc_));
        }
    });
    connect(slider_, &QSlider::sliderReleased, this, [this] {
        if (ddc_) {
            ashell_qt_set_brightness(percentToHardware(slider_->value(), maximum_, ddc_));
        }
    });
}

void BrightnessPanel::setBrightness(int value, int maximum, bool ddc)
{
    ddc_ = ddc;
    maximum_ = (std::max)(0, maximum);
    const int percent = brightnessPercent(value, maximum_, ddc_);
    const bool wasHidden = group_->isHidden();
    {
        const QSignalBlocker blocker(slider_);
        group_->setVisible(maximum_ > 0);
        slider_->setValue(percent);
        value_->setText(QStringLiteral("%1%").arg(percent).toHtmlEscaped());
    }
    if (wasHidden != group_->isHidden() && onResized) {
        onResized();
    }
}
