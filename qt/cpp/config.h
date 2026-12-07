#pragma once

#include <QString>

struct AppConfig
{
    bool bottom = false;
    QString lock_cmd;
    QString suspend_cmd;
    QString logout_cmd;
    QString reboot_cmd;
    QString shutdown_cmd;
    QString wifi_more_cmd;
    QString vpn_more_cmd;
    QString bluetooth_more_cmd;
    QString audio_sinks_more_cmd;
    bool media_menu_visualizer = false;
    int media_visualizer_framerate = 30;
    bool notifications_grouped = false;
};

extern AppConfig config;
