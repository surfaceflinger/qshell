#include "config.h"

#include "theme.h"

#include <QColor>
#include <QJsonArray>
#include <QJsonObject>

#include <algorithm>

AppConfig config;

void applyConfigJson(const QJsonObject &object)
{
    warning_color = QColor(object.value("warning_color").toString());
    config.bottom = object.value("position_bottom").toBool();
    config.enable_esc_key = object.value("enable_esc_key").toBool(true);
    config.lock_cmd = object.value("lock_cmd").toString();
    config.suspend_cmd = object.value("suspend_cmd").toString();
    config.logout_cmd = object.value("logout_cmd").toString();
    config.reboot_cmd = object.value("reboot_cmd").toString();
    config.shutdown_cmd = object.value("shutdown_cmd").toString();
    config.wifi_more_cmd = object.value("wifi_more_cmd").toString();
    config.vpn_more_cmd = object.value("vpn_more_cmd").toString();
    config.bluetooth_more_cmd = object.value("bluetooth_more_cmd").toString();
    config.audio_sinks_more_cmd = object.value("audio_sinks_more_cmd").toString();

    const QString mediaFormat = object.value("media_indicator_format").toString();
    config.media_indicator_format =
        mediaFormat.isEmpty() ? QStringLiteral("IconAndText") : mediaFormat;

    QStringList fields;
    for (const auto &value : object.value("media_indicator_fields").toArray()) {
        const QString field = value.toString();
        if (!field.isEmpty()) {
            fields.append(field);
        }
    }
    if (fields.isEmpty()) {
        fields << QStringLiteral("Artist") << QStringLiteral("Title");
    }
    config.media_indicator_fields = fields;
    config.media_max_text_length = std::clamp(object.value("media_max_text_length").toInt(100),
                                              1,
                                              500);
    config.media_menu_visualizer = object.value("media_menu_visualizer").toBool();
    config.media_visualizer_framerate =
        std::clamp(object.value("media_visualizer_framerate").toInt(30), 1, 144);
    config.notifications_grouped = object.value("notifications_grouped").toBool();

    const QString weatherIndicator = object.value("tempo_weather_indicator").toString();
    config.tempo_weather_indicator =
        weatherIndicator.isEmpty() ? QStringLiteral("IconAndTemperature") : weatherIndicator;
    config.tempo_has_weather = object.value("tempo_has_weather").toBool();
}
