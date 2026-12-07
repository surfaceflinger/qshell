#include "modules/tempo.h"

#include "components/icons.h"
#include "components/indicator_button.h"
#include "config.h"
#include "theme.h"

#include <QCalendarWidget>
#include <QDate>
#include <QDateTime>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonValue>
#include <QLabel>
#include <QLayoutItem>
#include <QLocale>
#include <QPushButton>
#include <QTimeZone>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace
{

QStringList weatherIconNames(int code, bool isDay)
{
    const auto dayOrNight = [isDay](const QString &dayName, const QString &nightName) {
        return isDay ? dayName : nightName;
    };

    switch (code) {
    case 0: {
        const QString name =
            dayOrNight(QStringLiteral("weather-clear"), QStringLiteral("weather-clear-night"));
        return {name, name + QStringLiteral("-symbolic")};
    }
    case 1: {
        const QString name = dayOrNight(QStringLiteral("weather-few-clouds"),
                                        QStringLiteral("weather-few-clouds-night"));
        return {name, name + QStringLiteral("-symbolic")};
    }
    case 2:
        return {dayOrNight(QStringLiteral("weather-clouds"), QStringLiteral("weather-clouds-night")),
                dayOrNight(QStringLiteral("weather-few-clouds"),
                           QStringLiteral("weather-few-clouds-night")),
                dayOrNight(QStringLiteral("weather-few-clouds-symbolic"),
                           QStringLiteral("weather-few-clouds-night-symbolic"))};
    case 3:
        return {QStringLiteral("weather-overcast"), QStringLiteral("weather-overcast-symbolic")};
    case 45:
    case 48:
        return {QStringLiteral("weather-fog"),
                QStringLiteral("weather-mist"),
                QStringLiteral("weather-fog-symbolic")};
    case 51:
    case 53:
    case 55:
        return {QStringLiteral("weather-showers-scattered"),
                QStringLiteral("weather-showers-scattered-symbolic")};
    case 56:
    case 57:
    case 66:
    case 67:
        return {QStringLiteral("weather-freezing-rain"),
                QStringLiteral("weather-showers"),
                QStringLiteral("weather-showers-symbolic")};
    case 61:
    case 63:
    case 65:
    case 80:
    case 81:
    case 82:
        return {QStringLiteral("weather-showers"), QStringLiteral("weather-showers-symbolic")};
    case 71:
    case 73:
    case 75:
    case 77:
    case 85:
    case 86:
        return {QStringLiteral("weather-snow"), QStringLiteral("weather-snow-symbolic")};
    case 95:
    case 96:
    case 99:
        return {QStringLiteral("weather-storm"), QStringLiteral("weather-storm-symbolic")};
    default:
        return {QStringLiteral("weather-none-available"),
                QStringLiteral("weather-few-clouds-symbolic")};
    }
}

QString weatherDescription(int code)
{
    switch (code) {
    case 0:
        return Tempo::tr("Clear");
    case 1:
        return Tempo::tr("Mainly clear");
    case 2:
        return Tempo::tr("Partly cloudy");
    case 3:
        return Tempo::tr("Overcast");
    case 45:
    case 48:
        return Tempo::tr("Fog");
    case 51:
    case 53:
    case 55:
        return Tempo::tr("Drizzle");
    case 56:
    case 57:
    case 66:
    case 67:
        return Tempo::tr("Freezing rain");
    case 61:
    case 63:
    case 65:
        return Tempo::tr("Rain");
    case 71:
    case 73:
    case 75:
    case 77:
    case 85:
    case 86:
        return Tempo::tr("Snow");
    case 80:
    case 81:
    case 82:
        return Tempo::tr("Showers");
    case 95:
    case 96:
    case 99:
        return Tempo::tr("Thunderstorm");
    default:
        return Tempo::tr("Unknown");
    }
}

QString windCompass(int degrees)
{
    static constexpr const char *DIRECTIONS[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    const int normalized = ((degrees % 360) + 360) % 360;
    const int index = ((normalized + 22) / 45) % 8;
    return QString::fromLatin1(DIRECTIONS[index]);
}

int roundValue(double value)
{
    return static_cast<int>(std::lround(value));
}

} // namespace

Tempo::Tempo(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    button_ = new IndicatorButton(this);
    button_->setAutoRaise(true);
    button_->setFocusPolicy(Qt::NoFocus);
    button_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    layout->addWidget(button_);

    weatherButton_ = new IndicatorButton(this);
    weatherButton_->setAutoRaise(true);
    weatherButton_->setFocusPolicy(Qt::NoFocus);
    weatherButton_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    weatherButton_->setIconSize(QSize(16, 16));
    weatherButton_->setVisible(false);
    layout->addWidget(weatherButton_);

    connect(button_, &QToolButton::clicked, this, &Tempo::showPopup);
    connect(weatherButton_, &QToolButton::clicked, this, &Tempo::showPopup);

    timer_ = new QTimer(this);
    timer_->setSingleShot(true);
    connect(timer_, &QTimer::timeout, this, &Tempo::updateClock);
    updateClock();
}

void Tempo::setWeather(const QJsonObject &data)
{
    weather_ = data;
    updateBarDisplay();
    if (popup_ && popup_->isVisible()) {
        rebuildWeather();
        popup_->adjustSize();
    }
}

void Tempo::applyConfig()
{
    updateBarDisplay();
    if (popup_ && popup_->isVisible() && weatherPanel_) {
        const bool showWeather = config.tempo_has_weather;
        weatherPanel_->setVisible(showWeather);
        if (showWeather) {
            rebuildWeather();
        }
        popup_->adjustSize();
    }
}

void Tempo::updateClock()
{
    const QDateTime now = QDateTime::currentDateTimeUtc().toLocalTime();
    clockText_ = QLocale().toString(now, QStringLiteral("ddd yyyy/MM/dd HH:mm"));
    updateBarDisplay();
    const int msToNextMinute =
        ((60 - now.time().second()) * 1000) - now.time().msec() + 50;
    timer_->start((std::max)(1000, msToNextMinute));
}

void Tempo::updateBarDisplay()
{
    button_->setText(clockText_);

    const QString &mode = config.tempo_weather_indicator;
    const QJsonObject current = weather_.value("current").toObject();
    if (mode == QLatin1String("None") || current.isEmpty()) {
        weatherButton_->setVisible(false);
        return;
    }

    const int code = current.value("code").toInt(-1);
    const bool isDay = current.value("is_day").toBool(true);
    weatherButton_->setIcon(
        themedIcon(activeTextColor(this), 16, weatherIconNames(code, isDay)));

    if (mode == QLatin1String("Icon")) {
        weatherButton_->setText(QString());
        weatherButton_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    } else {
        const int temp = roundValue(current.value("temperature").toDouble());
        const QString unit = weather_.value("temp_unit").toString(QStringLiteral("°C"));
        weatherButton_->setText(QStringLiteral("%1%2").arg(temp).arg(unit));
        weatherButton_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    }
    weatherButton_->setVisible(true);
}

void Tempo::showPopup()
{
    if (popup_ && popup_->isVisible()) {
        popup_->hide();
        return;
    }

    if (!popup_) {
        popup_ = new QWidget(this, Qt::Popup);
        popup_->setAutoFillBackground(true);

        auto *outer = new QVBoxLayout(popup_);
        outer->setContentsMargins(0, 0, 0, 0);

        auto *frame = new QFrame(popup_);
        frame->setFrameShape(QFrame::StyledPanel);
        frame->setFrameShadow(QFrame::Raised);
        outer->addWidget(frame);

        auto *root = new QHBoxLayout(frame);
        root->setContentsMargins(14, 14, 14, 14);
        root->setSpacing(14);

        auto *calendarColumn = new QVBoxLayout();
        calendarColumn->setSpacing(8);

        auto *calNav = new QHBoxLayout();
        calNav->setSpacing(4);
        auto *prevMonth = new QToolButton(frame);
        prevMonth->setAutoRaise(true);
        prevMonth->setFocusPolicy(Qt::NoFocus);
        prevMonth->setIconSize(QSize(16, 16));
        prevMonth->setIcon(themedIcon(activeTextColor(this),
                                      16,
                                      {QStringLiteral("go-previous"),
                                       QStringLiteral("go-previous-symbolic")}));
        prevMonth->setToolTip(tr("Previous month"));

        calendarHeader_ = new QLabel(frame);
        calendarHeader_->setTextFormat(Qt::PlainText);
        calendarHeader_->setAlignment(Qt::AlignCenter);
        QFont calHeaderFont = calendarHeader_->font();
        calHeaderFont.setBold(true);
        calendarHeader_->setFont(calHeaderFont);

        auto *nextMonth = new QToolButton(frame);
        nextMonth->setAutoRaise(true);
        nextMonth->setFocusPolicy(Qt::NoFocus);
        nextMonth->setIconSize(QSize(16, 16));
        nextMonth->setIcon(themedIcon(activeTextColor(this),
                                      16,
                                      {QStringLiteral("go-next"),
                                       QStringLiteral("go-next-symbolic")}));
        nextMonth->setToolTip(tr("Next month"));

        calNav->addWidget(prevMonth);
        calNav->addStretch(1);
        calNav->addWidget(calendarHeader_);
        calNav->addStretch(1);
        calNav->addWidget(nextMonth);
        calendarColumn->addLayout(calNav);

        calendar_ = new QCalendarWidget(frame);
        calendar_->setNavigationBarVisible(false);
        calendar_->setGridVisible(false);
        calendar_->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
        calendarColumn->addWidget(calendar_);

        connect(prevMonth, &QToolButton::clicked, calendar_, &QCalendarWidget::showPreviousMonth);
        connect(nextMonth, &QToolButton::clicked, calendar_, &QCalendarWidget::showNextMonth);
        connect(calendar_, &QCalendarWidget::currentPageChanged, this,
                &Tempo::updateCalendarHeader);

        auto *todayRow = new QHBoxLayout();
        todayRow->addStretch(1);
        auto *todayButton = new QPushButton(tr("Today"), frame);
        todayButton->setFlat(true);
        todayButton->setFocusPolicy(Qt::NoFocus);
        connect(todayButton, &QPushButton::clicked, this, [this] {
            if (calendar_) {
                calendar_->setSelectedDate(QDate::currentDate());
                calendar_->showToday();
            }
        });
        todayRow->addWidget(todayButton);
        calendarColumn->addLayout(todayRow);
        root->addLayout(calendarColumn);

        weatherPanel_ = new QWidget(frame);
        weatherLayout_ = new QVBoxLayout(weatherPanel_);
        weatherLayout_->setContentsMargins(0, 0, 0, 0);
        weatherLayout_->setSpacing(8);
        root->addWidget(weatherPanel_);
    }

    if (calendar_) {
        calendar_->setSelectedDate(QDate::currentDate());
        calendar_->showToday();
        updateCalendarHeader(calendar_->yearShown(), calendar_->monthShown());
    }

    const bool showWeather = config.tempo_has_weather;
    weatherPanel_->setVisible(showWeather);
    if (showWeather) {
        rebuildWeather();
    }
    popup_->adjustSize();

    if (onOpenPopup) {
        onOpenPopup(popup_, this);
    }
}

void Tempo::updateCalendarHeader(int year, int month)
{
    if (calendarHeader_) {
        const QString text =
            QLocale().standaloneMonthName(month) + QLatin1Char(' ') + QString::number(year);
        calendarHeader_->setText(text.toHtmlEscaped());
    }
}

void Tempo::rebuildWeather()
{
    if (!weatherLayout_) {
        return;
    }

    while (QLayoutItem *item = weatherLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    QWidget *container = new QWidget(weatherPanel_);
    auto *containerLayout = new QVBoxLayout(container);
    containerLayout->setContentsMargins(0, 0, 0, 0);
    containerLayout->setSpacing(8);
    weatherLayout_->addWidget(container);

    QWidget *parent = container;
    if (weather_.isEmpty()) {
        auto *loading = new QLabel(tr("Loading weather..."), parent);
        loading->setAlignment(Qt::AlignCenter);
        loading->setForegroundRole(QPalette::PlaceholderText);
        loading->setMinimumWidth(260);
        containerLayout->addWidget(loading, 1);
        return;
    }

    weatherPanel_->setFixedWidth(340);

    const QJsonObject place = weather_.value("place").toObject();
    const QString city = place.value("city").toString();
    const QString region = place.value("region").toString();
    const QString placeText =
        region.isEmpty() ? city : city + QStringLiteral(", ") + region;

    const QJsonObject current = weather_.value("current").toObject();
    const QString tempUnit = weather_.value("temp_unit").toString(QStringLiteral("°C"));
    const QString windUnit = weather_.value("wind_unit").toString(QStringLiteral("km/h"));
    const QColor iconColor = activeTextColor(this);

    auto *header = new QHBoxLayout();
    header->setSpacing(8);
    auto *locationButton = new QToolButton(parent);
    locationButton->setAutoRaise(true);
    locationButton->setFocusPolicy(Qt::NoFocus);
    QFont locFont = locationButton->font();
    locFont.setBold(true);
    locationButton->setFont(locFont);
    locationButton->setText(locationBlurred_ ? QStringLiteral("•••••") : placeText);
    locationButton->setToolTip(locationBlurred_ ? tr("Click to reveal location")
                                                : tr("Click to hide location"));
    connect(locationButton, &QToolButton::clicked, this, [this] {
        locationBlurred_ = !locationBlurred_;
        rebuildWeather();
    });
    header->addWidget(locationButton);
    header->addStretch(1);

    const qint64 obsSecs = current.value("time").toInteger();
    const QDateTime obsLocal =
        QDateTime::fromSecsSinceEpoch(obsSecs, QTimeZone::utc()).toLocalTime();
    auto *updatedLabel =
        new QLabel(QLocale().toString(obsLocal.time(), QStringLiteral("HH:mm")), parent);
    updatedLabel->setForegroundRole(QPalette::PlaceholderText);
    header->addWidget(updatedLabel);
    containerLayout->addLayout(header);

    auto *currentRow = new QHBoxLayout();
    currentRow->setSpacing(12);
    const int currentCode = current.value("code").toInt(-1);
    const bool currentDay = current.value("is_day").toBool(true);
    auto *currentIcon = new QLabel(parent);
    currentIcon->setFixedSize(48, 48);
    currentIcon->setPixmap(
        themedIcon(iconColor, 48, weatherIconNames(currentCode, currentDay)).pixmap(48, 48));
    currentRow->addWidget(currentIcon, 0, Qt::AlignVCenter);

    auto *summaryCol = new QVBoxLayout();
    summaryCol->setSpacing(2);
    auto *tempLine = new QHBoxLayout();
    tempLine->setSpacing(8);
    auto *tempLabel = new QLabel(
        QStringLiteral("%1%2").arg(roundValue(current.value("temperature").toDouble())).arg(tempUnit),
        parent);
    QFont tempFont = tempLabel->font();
    tempFont.setBold(true);
    tempFont.setPointSizeF(tempFont.pointSizeF() * 1.6);
    tempLabel->setFont(tempFont);
    tempLine->addWidget(tempLabel);

    auto *descLabel = new QLabel(weatherDescription(currentCode), parent);
    tempLine->addWidget(descLabel, 1, Qt::AlignVCenter);
    summaryCol->addLayout(tempLine);

    const int feelsLike = roundValue(current.value("feels_like").toDouble());
    const int humidity = current.value("humidity").toInt();
    const int windSpeed = roundValue(current.value("wind_speed").toDouble());
    const QString windDir = windCompass(current.value("wind_direction").toInt());
    auto *detailsLabel = new QLabel(
        tr("Feels like %1%2 · %3% · %4 %5 %6")
            .arg(feelsLike)
            .arg(tempUnit)
            .arg(humidity)
            .arg(windSpeed)
            .arg(windUnit, windDir),
        parent);
    detailsLabel->setForegroundRole(QPalette::PlaceholderText);
    summaryCol->addWidget(detailsLabel);
    currentRow->addLayout(summaryCol, 1);
    containerLayout->addLayout(currentRow);

    const QJsonArray hours = weather_.value("hours").toArray();
    if (!hours.isEmpty()) {
        auto *stripLayout = new QHBoxLayout();
        stripLayout->setContentsMargins(0, 2, 0, 2);
        stripLayout->setSpacing(6);

        const qsizetype count = (std::min)(qsizetype{6}, hours.size());
        for (qsizetype i = 0; i < count; ++i) {
            const QJsonObject hour = hours.at(i).toObject();
            auto *colWidget = new QWidget(parent);
            auto *col = new QVBoxLayout(colWidget);
            col->setContentsMargins(2, 2, 2, 2);
            col->setSpacing(3);

            const QDateTime dt =
                QDateTime::fromSecsSinceEpoch(hour.value("time").toInteger(), QTimeZone::utc())
                    .toLocalTime();
            auto *timeLbl =
                new QLabel(QLocale().toString(dt.time(), QStringLiteral("HH:mm")), colWidget);
            timeLbl->setAlignment(Qt::AlignCenter);
            timeLbl->setForegroundRole(QPalette::PlaceholderText);
            col->addWidget(timeLbl);

            auto *iconLbl = new QLabel(colWidget);
            iconLbl->setAlignment(Qt::AlignCenter);
            iconLbl->setPixmap(themedIcon(iconColor,
                                          22,
                                          weatherIconNames(hour.value("code").toInt(-1),
                                                           hour.value("is_day").toBool(true)))
                                   .pixmap(22, 22));
            col->addWidget(iconLbl);

            auto *tLbl = new QLabel(
                QStringLiteral("%1°").arg(roundValue(hour.value("temperature").toDouble())),
                colWidget);
            tLbl->setAlignment(Qt::AlignCenter);
            col->addWidget(tLbl);

            stripLayout->addWidget(colWidget, 1);
        }
        containerLayout->addLayout(stripLayout);
    }

    const QJsonArray days = weather_.value("days").toArray();
    if (!days.isEmpty()) {
        auto *divider = new QFrame(parent);
        divider->setFrameShape(QFrame::HLine);
        divider->setFrameShadow(QFrame::Sunken);
        containerLayout->addWidget(divider);

        const QLocale locale;
        for (qsizetype i = 0; i < days.size(); ++i) {
            const QJsonObject day = days.at(i).toObject();
            auto *row = new QHBoxLayout();
            row->setSpacing(8);

            const QDate date = QDate::fromString(day.value("date").toString(), Qt::ISODate);
            const QString dayName =
                (i == 0) ? tr("Today") : locale.toString(date, QStringLiteral("ddd dd"));
            auto *dayLbl = new QLabel(dayName, parent);
            dayLbl->setMinimumWidth(64);
            row->addWidget(dayLbl);

            auto *iconLbl = new QLabel(parent);
            iconLbl->setFixedSize(20, 20);
            iconLbl->setPixmap(
                themedIcon(iconColor, 20, weatherIconNames(day.value("code").toInt(-1), true))
                    .pixmap(20, 20));
            row->addWidget(iconLbl);

            auto *metaLbl = new QLabel(
                QStringLiteral("%1% · %2 %3 %4")
                    .arg(day.value("humidity").toInt())
                    .arg(roundValue(day.value("wind_speed").toDouble()))
                    .arg(windUnit, windCompass(day.value("wind_direction").toInt())),
                parent);
            metaLbl->setForegroundRole(QPalette::PlaceholderText);
            row->addWidget(metaLbl, 1);

            auto *rangeLbl = new QLabel(
                QStringLiteral("%1° / %2°")
                    .arg(roundValue(day.value("min").toDouble()))
                    .arg(roundValue(day.value("max").toDouble())),
                parent);
            rangeLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            row->addWidget(rangeLbl);

            containerLayout->addLayout(row);
        }
    }
}
