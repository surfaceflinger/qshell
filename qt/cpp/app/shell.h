#pragma once

#include "app/bar.h"
#include "app/osd.h"

#include <QByteArray>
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
    Osd *osd();
    void addBar(QScreen *screen);
    void removeBar(QScreen *screen);
    void addOsd(QScreen *screen);
    void removeOsd(QScreen *screen);

    std::vector<std::unique_ptr<Bar>> bars_;
    std::vector<std::unique_ptr<Osd>> osds_;
    QMetaObject::Connection screenAddedConn_;
    QMetaObject::Connection screenRemovedConn_;
    bool audioSeen_ = false;
    bool brightnessSeen_ = false;
    bool dnd_ = false;
    int lastVolume_ = 0;
    bool lastSinkMuted_ = false;
    bool lastSourceMuted_ = false;
};
