#pragma once

extern "C" {
const char *ashell_qt_config_json();
void ashell_qt_core_start(void (*callback)(const char *));
void ashell_qt_activate_workspace(unsigned long long id);
void ashell_qt_set_sink_volume(unsigned int percent);
void ashell_qt_set_sink_mute(bool mute);
void ashell_qt_set_source_volume(unsigned int percent);
void ashell_qt_set_source_mute(bool mute);
void ashell_qt_media_play_pause(const char *service);
void ashell_qt_media_next(const char *service);
void ashell_qt_media_previous(const char *service);
void ashell_qt_media_set_volume(const char *service, unsigned int percent);
void ashell_qt_media_raise(const char *service);
void ashell_qt_tray_activate(const char *name);
void ashell_qt_tray_menu(const char *name, int id);
void ashell_qt_notification_invoke(unsigned int id, unsigned long long revision,
                                   const char *action);
void ashell_qt_notification_dismiss(unsigned int id, unsigned long long revision);
void ashell_qt_notifications_dismiss_all();
void ashell_qt_notifications_dismiss_app(const char *app);
void ashell_qt_set_airplane(bool on);
void ashell_qt_set_idle_inhibitor(bool on);
void ashell_qt_set_power_profile(unsigned char profile);
void ashell_qt_set_brightness(unsigned int value);
void ashell_qt_toggle_charge_limit();
void ashell_qt_set_wifi(bool on);
void ashell_qt_scan_wifi();
void ashell_qt_connect_wifi(const char *ssid, const char *password);
void ashell_qt_disconnect_wifi(const char *ssid);
void ashell_qt_forget_wifi(const char *ssid);
void ashell_qt_toggle_vpn(const char *name);
void ashell_qt_reply_wifi_password(unsigned long long id, const char *password, bool cancel);
void ashell_qt_set_bluetooth(bool on);
void ashell_qt_scan_bluetooth();
void ashell_qt_connect_bluetooth(const char *path);
void ashell_qt_forget_bluetooth(const char *path);
}
