#include "app/shell.h"
#include "config.h"
#include "ffi.h"
#include "theme.h"

#include <QApplication>
#include <QByteArray>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>

#include <mutex>

namespace
{

std::mutex eventMutex;
bool acceptingEvents = false;
Shell *shell = nullptr;

void onCoreEvent(const char *json)
{
    if (!json) {
        return;
    }
    const QByteArray event(json);
    const std::scoped_lock lock(eventMutex);
    if (!acceptingEvents || !qApp) {
        return;
    }
    QMetaObject::invokeMethod(qApp, [event] {
        if (shell) {
            shell->handleEvent(event);
        }
    }, Qt::QueuedConnection);
}

} // namespace

extern "C" int ashell_qt_run(int argc, char **argv)
{
    QApplication::setApplicationName("ashell");
    QApplication::setDesktopFileName("ashell");
    QApplication app(argc, argv);
    applyActiveTheme(app);
    QIcon::setFallbackThemeName(QStringLiteral("Adwaita"));

    {
        const QByteArray json(ashell_qt_config_json());
        const QJsonDocument document = QJsonDocument::fromJson(json);
        if (document.isObject()) {
            const QJsonObject object = document.object();
            warning_color = QColor(object.value("warning_color").toString());
            config.bottom = object.value("position_bottom").toBool();
            config.lock_cmd = object.value("lock_cmd").toString();
            config.suspend_cmd = object.value("suspend_cmd").toString();
            config.logout_cmd = object.value("logout_cmd").toString();
            config.reboot_cmd = object.value("reboot_cmd").toString();
            config.shutdown_cmd = object.value("shutdown_cmd").toString();
            config.wifi_more_cmd = object.value("wifi_more_cmd").toString();
            config.vpn_more_cmd = object.value("vpn_more_cmd").toString();
            config.bluetooth_more_cmd = object.value("bluetooth_more_cmd").toString();
            config.audio_sinks_more_cmd = object.value("audio_sinks_more_cmd").toString();
            config.media_menu_visualizer = object.value("media_menu_visualizer").toBool();
            config.media_visualizer_framerate =
                object.value("media_visualizer_framerate").toInt(30);
            config.notifications_grouped = object.value("notifications_grouped").toBool();
            const QString weatherIndicator = object.value("tempo_weather_indicator").toString();
            config.tempo_weather_indicator = weatherIndicator.isEmpty()
                ? QStringLiteral("IconAndTemperature")
                : weatherIndicator;
            config.tempo_has_weather = object.value("tempo_has_weather").toBool();
        }
    }

    Shell instance;
    {
        const std::scoped_lock lock(eventMutex);
        shell = &instance;
        acceptingEvents = true;
    }
    instance.start();

    ashell_qt_core_start(onCoreEvent);

    const int code = QApplication::exec();
    {
        const std::scoped_lock lock(eventMutex);
        acceptingEvents = false;
        shell = nullptr;
    }
    return code;
}
