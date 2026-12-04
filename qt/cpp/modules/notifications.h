#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>

#include <functional>

class IndicatorButton;
class NotificationToasts;
class QLabel;
class QScreen;
class QToolButton;
class QVBoxLayout;

class Notifications : public QWidget
{
public:
    explicit Notifications(QScreen *screen, int barHeight, QWidget *parent = nullptr);

    void setData(const QJsonArray &items);
    void setDnd(bool on);

    std::function<void(QWidget *popup, QWidget *anchor)> onOpenPopup;
    std::function<void(bool)> onDndChanged;

private:
    void showPopup();
    void rebuildPopup();
    void updateIndicator();
    void updateDndButton();
    void dismissAll();
    void invoke(const QJsonObject &item, const QString &action);
    void dismiss(const QJsonObject &item);

    QScreen *screen_ = nullptr;
    int barHeight_ = 0;
    IndicatorButton *button_ = nullptr;
    QWidget *popup_ = nullptr;
    QToolButton *dndButton_ = nullptr;
    QVBoxLayout *listLayout_ = nullptr;
    QJsonArray items_;
    QHash<quint32, quint64> knownIds_;
    bool first_ = true;
    bool dnd_ = false;
    bool updating_ = false;
    NotificationToasts *toasts_ = nullptr;
};
