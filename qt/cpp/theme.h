#pragma once

#include <QColor>

class QApplication;
class QWidget;

extern QColor warning_color;

QColor activeTextColor(const QWidget *widget);
void applyActiveTheme(QApplication &app);
