#pragma once

#include <QString>
#include <QStringList>

class QJsonObject;

struct AppConfig
{
    bool bottom = false;
    bool enable_esc_key = true;
    QString lock_cmd;
    QString suspend_cmd;
    QString logout_cmd;
    QString reboot_cmd;
    QString shutdown_cmd;
    QString wifi_more_cmd;
    QString vpn_more_cmd;
    QString bluetooth_more_cmd;
    QString audio_sinks_more_cmd;
    QString media_indicator_format;
    QStringList media_indicator_fields;
    int media_max_text_length = 100;
    bool media_menu_visualizer = false;
    int media_visualizer_framerate = 30;
    bool notifications_grouped = false;
    QString tempo_weather_indicator;
    bool tempo_has_weather = false;
};

extern AppConfig config;

void applyConfigJson(const QJsonObject &object);
