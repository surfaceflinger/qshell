#pragma once

#include <QIcon>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QSet>
#include <QWidget>

#include <functional>

class QHBoxLayout;
class QScrollArea;
class QVBoxLayout;

class Tray : public QWidget
{
public:
    explicit Tray(QWidget *parent = nullptr);

    void setItems(const QJsonArray &items);

    std::function<void(QWidget *popup, QWidget *anchor)> onOpenPopup;
    std::function<void(QWidget *popup, QWidget *anchor)> onPlacePopup;

private:
    QIcon iconFromJson(const QJsonObject &icon) const;
    void rebuildButtons();
    void openMenu(const QString &name, const QJsonArray &menu, QWidget *anchor);
    void renderMenu();
    void addMenuEntries(QVBoxLayout *layout, const QJsonArray &entries, int depth = 0);
    void resizePopup();
    void placePopup();

    QHBoxLayout *layout_ = nullptr;
    QJsonArray items_;
    QWidget *popup_ = nullptr;
    QScrollArea *scroll_ = nullptr;
    QWidget *content_ = nullptr;
    QVBoxLayout *contentLayout_ = nullptr;
    QString menuName_;
    QJsonArray menu_;
    QSet<int> expanded_;
    QPointer<QWidget> anchor_;
};
