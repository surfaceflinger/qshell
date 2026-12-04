#pragma once

#include <QColor>
#include <QWidget>

class QHBoxLayout;
class QToolButton;

class PrivacyGroup : public QWidget
{
public:
    explicit PrivacyGroup(QWidget *parent);

    void add(QToolButton *button);
    void setColor(const QColor &color);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QHBoxLayout *layout_ = nullptr;
    QColor color_;
};
