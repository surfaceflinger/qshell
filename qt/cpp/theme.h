#pragma once

#include <QColor>

class QWidget;

extern QColor warning_color;

QColor activeTextColor(const QWidget *widget);
void applyActivePalette(QWidget *widget);
void applyActiveStyle(QWidget *widget);
