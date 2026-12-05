#include "app/osd.h"

#include "components/icons.h"
#include "theme.h"

#include <LayerShellQt/Window>

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

Osd::Osd(QScreen *screen)
    : screen_(screen)
{
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_NativeWindow);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAutoFillBackground(true);
    setScreen(screen);
    resize(260, 64);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto *frame = new QFrame(this);
    frame->setFrameShape(QFrame::StyledPanel);
    frame->setFrameShadow(QFrame::Raised);
    outer->addWidget(frame);

    auto *layout = new QHBoxLayout(frame);
    layout->setContentsMargins(16, 12, 16, 12);
    layout->setSpacing(12);

    icon_ = new QLabel(frame);
    icon_->setFixedSize(28, 28);
    icon_->setAlignment(Qt::AlignCenter);

    auto *detail = new QHBoxLayout();
    bar_ = new QProgressBar(frame);
    bar_->setTextVisible(false);
    percent_ = new QLabel(frame);
    percent_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    percent_->setMinimumWidth(fontMetrics().horizontalAdvance(tr("Muted")) + 8);
    detail->addWidget(bar_, 1);
    detail->addWidget(percent_);

    layout->addWidget(icon_);
    layout->addLayout(detail, 1);

    createWinId();
    auto *layer = LayerShellQt::Window::get(windowHandle());
    layer->setAnchors(LayerShellQt::Window::AnchorBottom);
    layer->setMargins(QMargins(0, 0, 0, 48));
    layer->setExclusiveZone(0);
    layer->setLayer(LayerShellQt::Window::LayerOverlay);
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    layer->setScreen(screen);

    hide_timer_ = new QTimer(this);
    hide_timer_->setSingleShot(true);
    connect(hide_timer_, &QTimer::timeout, this, &QWidget::hide);
}

QScreen *Osd::targetScreen() const
{
    return screen_;
}

void Osd::showVolume(int volume, int maximum, bool muted)
{
    const int safeMax = (std::max)(1, maximum);
    const int clamped = std::clamp(volume, 0, safeMax);
    QString name = QStringLiteral("audio-volume-high");
    if (clamped == 0) {
        name = QStringLiteral("audio-volume-muted");
    } else if (clamped < 34) {
        name = QStringLiteral("audio-volume-low");
    } else if (clamped < 67) {
        name = QStringLiteral("audio-volume-medium");
    }
    if (muted) {
        name = QStringLiteral("audio-volume-muted");
    }
    icon_->setPixmap(
        themedIcon(activeTextColor(this), 28, {name, name + QStringLiteral("-symbolic")})
            .pixmap(28, 28));
    bar_->setRange(0, safeMax);
    bar_->setValue(clamped);
    bar_->setEnabled(!muted);
    percent_->setText(muted ? tr("Muted") : QStringLiteral("%1%").arg(clamped));
    present();
}

void Osd::showBrightness(int value, int maximum)
{
    if (maximum <= 0) {
        return;
    }
    const int clamped = std::clamp(value, 0, maximum);
    const int percent = static_cast<int>(std::lround(clamped * 100.0 / maximum));
    const QString name = QStringLiteral("brightness-high");
    icon_->setPixmap(themedIcon(activeTextColor(this),
                                28,
                                {name, name + QStringLiteral("-symbolic"),
                                 QStringLiteral("video-display")})
                         .pixmap(28, 28));
    bar_->setRange(0, 100);
    bar_->setValue(percent);
    bar_->setEnabled(true);
    percent_->setText(QStringLiteral("%1%").arg(percent).toHtmlEscaped());
    present();
}

void Osd::showMicrophone(int volume, int maximum, bool muted)
{
    const int safeMax = (std::max)(1, maximum);
    const int clamped = std::clamp(volume, 0, safeMax);
    const QString name = muted ? QStringLiteral("microphone-sensitivity-muted")
                               : QStringLiteral("audio-input-microphone");
    icon_->setPixmap(
        themedIcon(activeTextColor(this), 28, {name, name + QStringLiteral("-symbolic")})
            .pixmap(28, 28));
    bar_->setRange(0, safeMax);
    bar_->setValue(clamped);
    bar_->setEnabled(!muted);
    percent_->setText(muted ? tr("Muted") : QStringLiteral("%1%").arg(clamped));
    present();
}

void Osd::present()
{
    show();
    raise();
    hide_timer_->start(1500);
}
