#pragma once

#include <QWidget>

class QLabel;
class QProgressBar;
class QScreen;
class QTimer;

class Osd : public QWidget
{
public:
    explicit Osd(QScreen *screen);

    QScreen *targetScreen() const;

    void showVolume(int volume, int maximum, bool muted);
    void showBrightness(int value, int maximum);
    void showMicrophone(int volume, int maximum, bool muted);
    void showAirplane(bool on);
    void showIdle(bool on);

private:
    void showLevel(const QStringList &iconNames,
                   int value,
                   int maximum,
                   bool enabled,
                   const QString &label);
    void showToggle(const QStringList &iconNames, const QString &label);
    void present();

    QScreen *screen_ = nullptr;
    QLabel *icon_ = nullptr;
    QLabel *percent_ = nullptr;
    QProgressBar *bar_ = nullptr;
    QTimer *hide_timer_ = nullptr;
};
