#pragma once

#include <QWidget>

#include <QVector>

class QHBoxLayout;
class QJsonArray;
class QJsonObject;
class QScreen;

class Workspaces : public QWidget
{
public:
    explicit Workspaces(QScreen *screen, QWidget *parent = nullptr);

    void setWorkspaces(const QJsonArray &items);

protected:
    void wheelEvent(QWheelEvent *event) override;

private:
    void addWorkspace(const QJsonObject &workspace);

    QScreen *screen_ = nullptr;
    QHBoxLayout *layout_ = nullptr;
    QVector<qint64> workspaceIds_;
    int activeWorkspace_ = -1;
};
