#pragma once

#include <QDialog>

class QScreen;

class ConfirmDialog : public QDialog
{
public:
    ConfirmDialog(QScreen *screen, const QString &title, const QString &text);
};
