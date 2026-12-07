#include "app/shell.h"

#include "app/bar.h"
#include "app/osd.h"
#include "config.h"

#include <QCursor>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScreen>

#include <algorithm>

Shell::~Shell()
{
    QObject::disconnect(screenAddedConn_);
    QObject::disconnect(screenRemovedConn_);
}

void Shell::start()
{
    for (QScreen *screen : QGuiApplication::screens()) {
        addBar(screen);
        addOsd(screen);
    }

    screenAddedConn_ =
        QObject::connect(qApp, &QGuiApplication::screenAdded, qApp, [this](QScreen *screen) {
        addBar(screen);
        addOsd(screen);
    });
    screenRemovedConn_ =
        QObject::connect(qApp, &QGuiApplication::screenRemoved, qApp, [this](QScreen *screen) {
        removeBar(screen);
        removeOsd(screen);
    });
}

void Shell::handleEvent(const QByteArray &json)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject()) {
        return;
    }

    const QJsonObject event = document.object();
    const QString type = event.value("type").toString();

    if (type == "workspaces") {
        const QJsonArray items = event.value("items").toArray();
        for (const auto &bar : bars_) {
            bar->setWorkspaces(items);
        }
    } else if (type == "audio") {
        handleAudio(event);
    } else if (type == "airplane") {
        const bool on = event.value("on").toBool();
        const bool canChange = event.value("can_change").toBool();
        for (const auto &bar : bars_) {
            bar->setAirplane({.on = on, .enabled = canChange});
        }
        if (!airplaneSeen_) {
            airplaneSeen_ = true;
        } else if (on != lastAirplaneOn_ && !anyPopupOpen() && !suppressOsd()) {
            if (Osd *target = osd()) {
                target->showAirplane(on);
            }
        }
        lastAirplaneOn_ = on;
    } else if (type == "idle") {
        const bool on = event.value("on").toBool();
        const bool available = event.value("available").toBool();
        for (const auto &bar : bars_) {
            bar->setIdle({.on = on, .enabled = available});
        }
        if (!idleSeen_) {
            idleSeen_ = true;
        } else if (on != lastIdleOn_ && !anyPopupOpen() && !suppressOsd()) {
            if (Osd *target = osd()) {
                target->showIdle(on);
            }
        }
        lastIdleOn_ = on;
    } else if (type == "power") {
        const QString profile = event.value("profile").toString();
        const QJsonValue battery = event.value("battery");
        const int percent = battery.isDouble() ? battery.toInt() : -1;
        const bool charging = event.value("charging").toBool();
        const QString status = event.value("status").toString();
        const int health = event.contains("health") ? event.value("health").toInt() : -1;
        const int time = event.contains("time") ? event.value("time").toInt() : -1;
        const bool hasChargeLimit = event.contains("charge_limit");
        const bool chargeLimit = event.value("charge_limit").toBool();
        const QJsonArray peripherals = event.value("peripherals").toArray();
        for (const auto &bar : bars_) {
            bar->setPower(profile);
            bar->setBattery(percent, charging, status, health, time, hasChargeLimit, chargeLimit);
            bar->setPeripherals(peripherals);
        }
    } else if (type == "network") {
        for (const auto &bar : bars_) {
            bar->setNetwork(event);
        }
    } else if (type == "bluetooth") {
        for (const auto &bar : bars_) {
            bar->setBluetooth(event);
        }
    } else if (type == "wifi_password") {
        promptWifiPassword(event.value("id").toInteger(), event.value("ssid").toString());
    } else if (type == "privacy") {
        for (const auto &bar : bars_) {
            bar->setPrivacy(event);
        }
    } else if (type == "media") {
        const QJsonObject player = event.value("player").toObject();
        for (const auto &bar : bars_) {
            bar->setMedia(player);
        }
    } else if (type == "notifications") {
        const QJsonArray items = event.value("items").toArray();
        for (const auto &bar : bars_) {
            bar->setNotifications(items);
        }
    } else if (type == "tray") {
        const QJsonArray items = event.value("items").toArray();
        for (const auto &bar : bars_) {
            bar->setTray(items);
        }
    } else if (type == "weather") {
        for (const auto &bar : bars_) {
            bar->setWeather(event);
        }
    } else if (type == "brightness") {
        const int value = event.value("value").toInt();
        const int maximum = event.value("max").toInt(100);
        const bool ddc = event.value("ddc").toBool();

        for (const auto &bar : bars_) {
            bar->setBrightness(value, maximum, ddc);
        }

        if (!brightnessSeen_) {
            brightnessSeen_ = true;
            return;
        }

        if (!anyPopupOpen() && !suppressOsd()) {
            if (Osd *target = osd()) {
                target->showBrightness(value, maximum);
            }
        }
    } else if (type == "suppress_osd") {
        suppressOsdMs_ = event.value("ms").toInteger(800);
        suppressOsdTimer_.start();
    } else if (type == "visibility") {
        barsVisible_ =
            event.contains("visible") ? event.value("visible").toBool() : !barsVisible_;
        for (const auto &bar : bars_) {
            bar->setVisible(barsVisible_);
        }
    } else if (type == "config") {
        applyConfigJson(event);
        for (const auto &bar : bars_) {
            bar->applyConfig();
        }
    }
}

void Shell::promptWifiPassword(qint64 id, const QString &ssid)
{
    Bar *target = nullptr;
    for (const auto &bar : bars_) {
        if (bar->settingsVisible()) {
            target = bar.get();
            break;
        }
    }
    if (!target && !bars_.empty()) {
        target = bars_.front().get();
    }
    if (target) {
        target->showWifiPassword(id, ssid);
    }
}

void Shell::handleAudio(const QJsonObject &event)
{
    const int volume = event.value("sink_volume").toInt();
    const bool sinkMuted = event.value("sink_muted").toBool();
    const int sourceVolume = event.value("source_volume").toInt();
    const bool sourceMuted = event.value("source_muted").toBool();
    const int maximum = event.value("max_volume").toInt(100);
    const int step = event.value("volume_step").toInt(5);

    const AudioState state{.volume = volume,
                           .sinkMuted = sinkMuted,
                           .sourceVolume = sourceVolume,
                           .sourceMuted = sourceMuted,
                           .maximum = maximum,
                           .step = step};
    for (const auto &bar : bars_) {
        bar->setAudio(state);
    }

    const bool popupOpen = anyPopupOpen();

    if (!audioSeen_) {
        audioSeen_ = true;
    } else if (!popupOpen && !suppressOsd()
               && (volume != lastVolume_ || sinkMuted != lastSinkMuted_)) {
        if (Osd *target = osd()) {
            target->showVolume(volume, maximum, sinkMuted);
        }
    } else if (!popupOpen && !suppressOsd()
               && (sourceVolume != lastSourceVolume_ || sourceMuted != lastSourceMuted_)) {
        if (Osd *target = osd()) {
            target->showMicrophone(sourceVolume, maximum, sourceMuted);
        }
    }

    lastVolume_ = volume;
    lastSourceVolume_ = sourceVolume;
    lastSinkMuted_ = sinkMuted;
    lastSourceMuted_ = sourceMuted;
}

bool Shell::anyPopupOpen() const
{
    return std::ranges::any_of(bars_, [](const auto &bar) {
        return bar->settingsVisible();
    });
}

bool Shell::suppressOsd() const
{
    return suppressOsdTimer_.isValid() && suppressOsdTimer_.elapsed() < suppressOsdMs_;
}

Osd *Shell::osd()
{
    QScreen *target = QGuiApplication::screenAt(QCursor::pos());
    if (!target) {
        target = QGuiApplication::primaryScreen();
    }

    for (const auto &osd : osds_) {
        if (osd->targetScreen() == target) {
            return osd.get();
        }
    }
    return osds_.empty() ? nullptr : osds_.front().get();
}

void Shell::setDnd(bool on)
{
    dnd_ = on;
    for (const auto &bar : bars_) {
        bar->setDnd(on);
    }
}

void Shell::addBar(QScreen *screen)
{
    auto bar = std::make_unique<Bar>(screen, config.bottom);
    bar->onDndChanged = [this](bool on) {
        setDnd(on);
    };
    bars_.push_back(std::move(bar));
    bars_.back()->setDnd(dnd_);
    bars_.back()->setVisible(barsVisible_);
}

void Shell::removeBar(QScreen *screen)
{
    std::erase_if(bars_, [screen](const auto &bar) {
        return bar->targetScreen() == screen;
    });
}

void Shell::addOsd(QScreen *screen)
{
    osds_.push_back(std::make_unique<Osd>(screen));
}

void Shell::removeOsd(QScreen *screen)
{
    std::erase_if(osds_, [screen](const auto &osd) {
        return osd->targetScreen() == screen;
    });
}
