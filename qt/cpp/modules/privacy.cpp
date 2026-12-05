#include "modules/privacy.h"

#include "components/icons.h"
#include "components/indicator_button.h"
#include "components/privacy_group.h"
#include "theme.h"

#include <QHBoxLayout>
#include <QJsonObject>
#include <QToolButton>

Privacy::Privacy(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    group_ = new PrivacyGroup(this);
    layout->addWidget(group_);

    auto makeIndicator = [this] {
        auto *button = new IndicatorButton(group_);
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setVisible(false);
        group_->add(button);
        return button;
    };

    microphone_ = makeIndicator();
    webcam_ = makeIndicator();
    screen_ = makeIndicator();
    setVisible(false);
}

void Privacy::setPrivacy(const QJsonObject &data)
{
    const QColor color = warning_color.isValid() ? warning_color : activeTextColor(this);
    const bool microphone = data.value("microphone").toBool();
    const bool webcam = data.value("webcam").toBool();
    const bool screen = data.value("screen").toBool();

    setIndicator(microphone_,
                 {QStringLiteral("microphone-sensitivity-high"),
                  QStringLiteral("microphone-sensitivity-high-symbolic"),
                  QStringLiteral("audio-input-microphone")},
                 tr("Microphone in use"),
                 microphone,
                 color);
    setIndicator(webcam_,
                 {QStringLiteral("camera-web"),
                  QStringLiteral("camera-web-symbolic"),
                  QStringLiteral("camera-video"),
                  QStringLiteral("camera-video-symbolic")},
                 tr("Camera in use"),
                 webcam,
                 color);
    setIndicator(screen_,
                 {QStringLiteral("video-display"),
                  QStringLiteral("video-display-symbolic"),
                  QStringLiteral("preferences-desktop-display")},
                 tr("Screen sharing"),
                 screen,
                 color);

    group_->setColor(color);
    group_->setVisible(microphone || webcam || screen);
    setVisible(microphone || webcam || screen);
}

void Privacy::setIndicator(QToolButton *button, const QStringList &names, const QString &tooltip,
                           bool visible, const QColor &color)
{
    if (!visible) {
        button->setVisible(false);
        return;
    }
    const QIcon icon = themedIcon(color.isValid() ? color : activeTextColor(this), 16, names);
    button->setIcon(icon);
    button->setToolTip(tooltip);
    button->setVisible(!icon.isNull());
}
