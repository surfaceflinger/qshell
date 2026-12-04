#pragma once

#include "state.h"

#include <QWidget>

class QGroupBox;
class QLabel;
class QSlider;
class QToolButton;

class AudioPanel : public QWidget
{
public:
    explicit AudioPanel(QWidget *parent = nullptr);

    void setState(const AudioState &state);

private:
    QGroupBox *makeSection(const QString &title, QToolButton *&mute, QSlider *&slider,
                           QLabel *&value, const QString &moreCmd);
    void updateSinkIcon(bool muted);
    void updateSourceIcon(bool muted);
    void updateMuteButton(QToolButton *button, const QStringList &names, bool muted);

    bool updating_ = false;
    QToolButton *sinkMute_ = nullptr;
    QSlider *sinkVolume_ = nullptr;
    QLabel *sinkValue_ = nullptr;
    QToolButton *sourceMute_ = nullptr;
    QSlider *sourceVolume_ = nullptr;
    QLabel *sourceValue_ = nullptr;
};
