#pragma once

#include <QWidget>

#include <functional>

class QGroupBox;
class QLabel;
class QSlider;
class QToolButton;

class BrightnessPanel : public QWidget
{
public:
    explicit BrightnessPanel(QWidget *parent = nullptr);

    void setBrightness(int value, int maximum, bool ddc);

    std::function<void()> onResized;

private:
    QGroupBox *group_ = nullptr;
    QToolButton *icon_ = nullptr;
    QSlider *slider_ = nullptr;
    QLabel *value_ = nullptr;
    bool updating_ = false;
    bool ddc_ = false;
};
