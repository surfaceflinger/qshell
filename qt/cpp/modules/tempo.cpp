#include "modules/tempo.h"

#include <QDateTime>
#include <QLocale>
#include <QTimer>

Tempo::Tempo(QWidget *parent)
    : QLabel(parent)
{
    setAlignment(Qt::AlignCenter);

    timer_ = new QTimer(this);
    connect(timer_, &QTimer::timeout, this, &Tempo::updateClock);
    timer_->start(1000);
    updateClock();
}

void Tempo::updateClock()
{
    setText(QLocale().toString(QDateTime::currentDateTimeUtc().toLocalTime(), "ddd yyyy/MM/dd HH:mm"));
}
