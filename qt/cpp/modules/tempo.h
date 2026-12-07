#pragma once

#include <QJsonObject>
#include <QWidget>

#include <functional>

class IndicatorButton;
class QCalendarWidget;
class QLabel;
class QTimer;
class QVBoxLayout;

class Tempo : public QWidget
{
public:
    explicit Tempo(QWidget *parent = nullptr);

    void setWeather(const QJsonObject &data);
    void applyConfig();

    std::function<void(QWidget *popup, QWidget *anchor)> onOpenPopup;

private:
    void updateClock();
    void updateBarDisplay();
    void updateCalendarHeader(int year, int month);
    void showPopup();
    void rebuildWeather();

    IndicatorButton *button_ = nullptr;
    IndicatorButton *weatherButton_ = nullptr;
    QTimer *timer_ = nullptr;
    QWidget *popup_ = nullptr;
    QLabel *calendarHeader_ = nullptr;
    QCalendarWidget *calendar_ = nullptr;
    QWidget *weatherPanel_ = nullptr;
    QVBoxLayout *weatherLayout_ = nullptr;
    QJsonObject weather_;
    QString clockText_;
    bool locationBlurred_ = false;
};
