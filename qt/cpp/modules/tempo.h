#pragma once

#include <QLabel>

class QTimer;

class Tempo : public QLabel
{
public:
    explicit Tempo(QWidget *parent = nullptr);

private:
    void updateClock();

    QTimer *timer_ = nullptr;
};
