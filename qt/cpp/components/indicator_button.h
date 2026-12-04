#pragma once

#include <QToolButton>

class IndicatorButton : public QToolButton
{
public:
    explicit IndicatorButton(QWidget *parent);

protected:
    void paintEvent(QPaintEvent *event) override;
};
