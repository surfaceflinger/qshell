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
    percent_->setTextFormat(Qt::PlainText);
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
    showLevel({name, name + QStringLiteral("-symbolic")},
              clamped,
              safeMax,
              !muted,
              muted ? tr("Muted") : QStringLiteral("%1%").arg(clamped));
}

void Osd::showBrightness(int value, int maximum)
{
    if (maximum <= 0) {
        return;
    }
    const int clamped = std::clamp(value, 0, maximum);
    const int percent = static_cast<int>(std::lround(clamped * 100.0 / maximum));
    const QString name = QStringLiteral("brightness-high");
    showLevel({name, name + QStringLiteral("-symbolic"), QStringLiteral("video-display")},
              percent,
              100,
              true,
              QStringLiteral("%1%").arg(percent));
}

void Osd::showMicrophone(int volume, int maximum, bool muted)
{
    const int safeMax = (std::max)(1, maximum);
    const int clamped = std::clamp(volume, 0, safeMax);
    const QString name = muted ? QStringLiteral("microphone-sensitivity-muted")
                               : QStringLiteral("audio-input-microphone");
    showLevel({name, name + QStringLiteral("-symbolic")},
              clamped,
              safeMax,
              !muted,
              muted ? tr("Muted") : QStringLiteral("%1%").arg(clamped));
}

void Osd::showLevel(const QStringList &iconNames,
                    int value,
                    int maximum,
                    bool enabled,
                    const QString &label)
{
    icon_->setPixmap(themedIcon(activeTextColor(this), 28, iconNames).pixmap(28, 28));
    bar_->setVisible(true);
    bar_->setRange(0, maximum);
    bar_->setValue(value);
    bar_->setEnabled(enabled);
    percent_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    // percent_ uses Qt::PlainText, so rich-text injection cannot occur.
    percent_->setText(label); // NOLINT(custom-qt-kde-lint-qlabel-qmessagebox-unescaped-rich-text)
    present();
}

void Osd::showAirplane(bool on)
{
    const QString symbolic = on ? QStringLiteral("network-flightmode-on-symbolic")
                                : QStringLiteral("network-flightmode-off-symbolic");
    showToggle({symbolic,
                QStringLiteral("airplane-mode-symbolic"),
                QStringLiteral("airplane-mode")},
               on ? tr("Airplane on") : tr("Airplane off"));
}

void Osd::showIdle(bool on)
{
    const QString symbolic = on ? QStringLiteral("system-suspend-inhibited-symbolic")
                                : QStringLiteral("system-suspend-uninhibited-symbolic");
    showToggle({QStringLiteral("preferences-desktop-screensaver"), symbolic},
               on ? tr("Idle inhibitor on") : tr("Idle inhibitor off"));
}

void Osd::showToggle(const QStringList &iconNames, const QString &label)
{
    icon_->setPixmap(themedIcon(activeTextColor(this), 28, iconNames).pixmap(28, 28));
    bar_->setVisible(false);
    percent_->setAlignment(Qt::AlignCenter);
    // percent_ uses Qt::PlainText, so rich-text injection cannot occur.
    percent_->setText(label); // NOLINT(custom-qt-kde-lint-qlabel-qmessagebox-unescaped-rich-text)
    present();
}

void Osd::present()
{
    show();
    raise();
    hide_timer_->start(1500);
}
