#pragma once

#include <QIcon>
#include <QString>
#include <QTabBar>
#include <QVector>

class QJsonArray;
class QJsonObject;
class QPaintEvent;
class QScreen;
class QWheelEvent;

class Workspaces : public QTabBar
{
public:
    explicit Workspaces(QScreen *screen, bool bottom = false, QWidget *parent = nullptr);

    void setWorkspaces(const QJsonArray &items);

protected:
    [[nodiscard]] QSize tabSizeHint(int index) const override;
    [[nodiscard]] QSize minimumTabSizeHint(int index) const override;
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    struct TabState
    {
        QVector<QIcon> icons;
        QString iconSignature;
        bool urgent = false;
    };

    bool updateTabState(TabState &state, const QJsonObject &workspace);

    QScreen *screen_ = nullptr;
    QVector<qint64> workspaceIds_;
    QVector<TabState> tabs_;
    int activeWorkspace_ = -1;
};
