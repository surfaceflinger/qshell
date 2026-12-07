#pragma once

#include "app/bar.h"
#include "app/osd.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QMetaObject>
#include <QString>

#include <memory>
#include <vector>

class QJsonObject;
class QScreen;

class Shell
{
public:
    ~Shell();
    void start();
    void handleEvent(const QByteArray &json);
    void setDnd(bool on);

private:
    void promptWifiPassword(qint64 id, const QString &ssid);
    void handleAudio(const QJsonObject &event);
    bool anyPopupOpen() const;
    bool suppressOsd() const;
    Osd *osd();
    void addBar(QScreen *screen);
    void removeBar(QScreen *screen);
    void addOsd(QScreen *screen);
    void removeOsd(QScreen *screen);

    std::vector<std::unique_ptr<Bar>> bars_;
    std::vector<std::unique_ptr<Osd>> osds_;
    QMetaObject::Connection screenAddedConn_;
    QMetaObject::Connection screenRemovedConn_;
    QElapsedTimer suppressOsdTimer_;
    qint64 suppressOsdMs_ = 0;
    bool audioSeen_ = false;
    bool brightnessSeen_ = false;
    bool airplaneSeen_ = false;
    bool idleSeen_ = false;
    bool barsVisible_ = true;
    bool dnd_ = false;
    int lastVolume_ = 0;
    int lastSourceVolume_ = 0;
    bool lastSinkMuted_ = false;
    bool lastSourceMuted_ = false;
    bool lastAirplaneOn_ = false;
    bool lastIdleOn_ = false;
};
