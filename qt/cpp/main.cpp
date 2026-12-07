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
            applyConfigJson(document.object());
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
