#pragma once

#include <QWidget>

#include <functional>

class QGroupBox;
class QJsonObject;
class QListWidget;
class QToolButton;

class BluetoothPanel : public QWidget
{
public:
    explicit BluetoothPanel(QWidget *parent = nullptr);

    void setBluetooth(const QJsonObject &data);

    std::function<void()> onResized;

private:
    void showBluetoothMenu(const QPoint &position);

    bool updating_ = false;
    QGroupBox *group_ = nullptr;
    QToolButton *toggle_ = nullptr;
    QToolButton *scan_ = nullptr;
    QListWidget *list_ = nullptr;
    QString signature_;
    bool listShown_ = true;
};
