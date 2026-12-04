#pragma once

#include <LayerShellQt/Window>

#include <QIcon>
#include <QString>
#include <QVector>
#include <QWidget>

class QFrame;
class QScreen;
class QVBoxLayout;

struct TooltipRow
{
    QIcon icon;
    QString text;
};

class Tooltip : public QWidget
{
public:
    Tooltip(QScreen *screen, bool bottom);

    void showText(const QString &text, QWidget *anchor);
    void showRows(const QVector<TooltipRow> &rows, QWidget *anchor);

private:
    QScreen *screen_ = nullptr;
    bool bottom_ = false;
    QFrame *frame_ = nullptr;
    QVBoxLayout *contentLayout_ = nullptr;
    LayerShellQt::Window *layer_ = nullptr;
};
