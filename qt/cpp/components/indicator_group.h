#pragma once

#include <QWidget>

#include <functional>

class QHBoxLayout;
class QToolButton;

class IndicatorGroup : public QWidget
{
public:
    explicit IndicatorGroup(QWidget *parent);

    void add(QToolButton *button);
    void setPinned(bool pinned);
    void clearHover();
    void setHovered(bool hovered);
    void refreshHover();

    std::function<void()> onClick;

protected:
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    QHBoxLayout *layout_ = nullptr;
    bool hovered_ = false;
    bool pinned_ = false;
};
