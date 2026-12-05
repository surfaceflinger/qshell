#pragma once

#include <QWidget>

#include <QVector>

class QHBoxLayout;
class QJsonArray;
class QJsonObject;
class QScreen;
class WorkspaceButton;

class Workspaces : public QWidget
{
public:
    explicit Workspaces(QScreen *screen, QWidget *parent = nullptr);

    void setWorkspaces(const QJsonArray &items);

protected:
    void wheelEvent(QWheelEvent *event) override;

private:
    void addWorkspace(const QJsonObject &workspace);
    void updateButton(WorkspaceButton *button, const QJsonObject &workspace);

    QScreen *screen_ = nullptr;
    QHBoxLayout *layout_ = nullptr;
    QVector<qint64> workspaceIds_;
    QVector<WorkspaceButton *> buttons_;
    int activeWorkspace_ = -1;
};
