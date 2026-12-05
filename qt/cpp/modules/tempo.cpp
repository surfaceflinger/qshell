#include "modules/tempo.h"

#include <QDateTime>
#include <QLocale>
#include <QTimer>

#include <algorithm>

Tempo::Tempo(QWidget *parent)
    : QLabel(parent)
{
    setAlignment(Qt::AlignCenter);

    timer_ = new QTimer(this);
    timer_->setSingleShot(true);
    connect(timer_, &QTimer::timeout, this, &Tempo::updateClock);
    updateClock();
}

void Tempo::updateClock()
{
    const QDateTime now = QDateTime::currentDateTimeUtc().toLocalTime();
    setText(QLocale().toString(now, QStringLiteral("ddd yyyy/MM/dd HH:mm")));
    const int msToNextMinute =
        ((60 - now.time().second()) * 1000) - now.time().msec() + 50;
    timer_->start((std::max)(1000, msToNextMinute));
}
