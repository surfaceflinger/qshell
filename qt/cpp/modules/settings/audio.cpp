#include "modules/settings/audio.h"

#include "components/icons.h"
#include "config.h"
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

AudioPanel::AudioPanel(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    layout->addWidget(
        makeSection(tr("Output"), sinkMute_, sinkVolume_, sinkValue_, config.audio_sinks_more_cmd));
    layout->addWidget(
        makeSection(tr("Microphone"), sourceMute_, sourceVolume_, sourceValue_, QString()));

    connect(sinkVolume_, &QSlider::valueChanged, this, [this](int value) {
        sinkValue_->setText(QStringLiteral("%1%").arg(value).toHtmlEscaped());
        ashell_qt_set_sink_volume(static_cast<unsigned int>(value));
    });
    connect(sinkMute_, &QToolButton::toggled, this, [](bool muted) {
        ashell_qt_set_sink_mute(muted);
    });
    connect(sourceVolume_, &QSlider::valueChanged, this, [this](int value) {
        sourceValue_->setText(QStringLiteral("%1%").arg(value).toHtmlEscaped());
        ashell_qt_set_source_volume(static_cast<unsigned int>(value));
    });
    connect(sourceMute_, &QToolButton::toggled, this, [](bool muted) {
        ashell_qt_set_source_mute(muted);
    });
}

void AudioPanel::setState(const AudioState &state)
{
    const QSignalBlocker blockSinkVolume(sinkVolume_);
    const QSignalBlocker blockSinkMute(sinkMute_);
    const QSignalBlocker blockSourceVolume(sourceVolume_);
    const QSignalBlocker blockSourceMute(sourceMute_);

    sinkVolume_->setRange(0, state.maximum);
    sinkVolume_->setValue(state.volume);
    sinkValue_->setText(QStringLiteral("%1%").arg(state.volume).toHtmlEscaped());
    sinkMute_->setChecked(state.sinkMuted);
    updateSinkIcon(state.sinkMuted);

    sourceVolume_->setRange(0, state.maximum);
    sourceVolume_->setValue(state.sourceVolume);
    sourceValue_->setText(QStringLiteral("%1%").arg(state.sourceVolume).toHtmlEscaped());
    sourceMute_->setChecked(state.sourceMuted);
    updateSourceIcon(state.sourceMuted);
}

QGroupBox *AudioPanel::makeSection(const QString &title, QToolButton *&mute, QSlider *&slider,
                                   QLabel *&value, const QString &moreCmd)
{
    auto *group = new QGroupBox(this);
    auto *groupLayout = new QVBoxLayout(group);
    auto *header = new QHBoxLayout();
    auto *heading = new QLabel(title, group);
    QFont headingFont = heading->font();
    headingFont.setBold(true);
    heading->setFont(headingFont);
    header->addWidget(heading);
    header->addStretch(1);
    if (auto *more = makeMoreButton(group, moreCmd)) {
        header->addWidget(more);
    }
    groupLayout->addLayout(header);
    auto *row = new QHBoxLayout();

    mute = new QToolButton(group);
    mute->setCheckable(true);
    mute->setAutoRaise(true);

    slider = new QSlider(Qt::Horizontal, group);
    slider->setRange(0, 100);
    slider->setSingleStep(5);
    slider->setPageStep(10);

    value = new QLabel(group);
    value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    value->setMinimumWidth(fontMetrics().horizontalAdvance(QStringLiteral("150%")) + 8);

    row->addWidget(mute);
    row->addWidget(slider, 1);
    row->addWidget(value);
    groupLayout->addLayout(row);

    return group;
}

void AudioPanel::updateSinkIcon(bool muted)
{
    const int volume = sinkVolume_->value();
    QString name = QStringLiteral("audio-volume-high");
    if (volume == 0) {
        name = QStringLiteral("audio-volume-muted");
    } else if (volume < 34) {
        name = QStringLiteral("audio-volume-low");
    } else if (volume < 67) {
        name = QStringLiteral("audio-volume-medium");
    }
    if (muted) {
        name = QStringLiteral("audio-volume-muted");
    }
    updateMuteButton(sinkMute_, {name, name + QStringLiteral("-symbolic")}, muted);
}

void AudioPanel::updateSourceIcon(bool muted)
{
    const QString name = muted ? QStringLiteral("microphone-sensitivity-muted")
                               : QStringLiteral("audio-input-microphone");
    updateMuteButton(sourceMute_, {name, name + QStringLiteral("-symbolic")}, muted);
}

void AudioPanel::updateMuteButton(QToolButton *button, const QStringList &names, bool muted)
{
    applyIcon(button,
              themedIcon(activeTextColor(this), 22, names),
              muted ? tr("Unmute") : tr("Mute"));
}
