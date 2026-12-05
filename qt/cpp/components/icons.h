#pragma once

#include <QColor>
#include <QIcon>
#include <QStringList>

class QToolButton;

QIcon tintIcon(const QIcon &source, int size, const QColor &color);
QIcon themedIcon(const QColor &color, int size, const QStringList &names);
void applyIcon(QToolButton *button, const QIcon &icon, const QString &title);
QStringList batteryIconNames(int percent, bool charging);
QStringList peripheralIconNames(const QString &kind);
QToolButton *makeIconButton(QWidget *parent, const QStringList &names, const QString &title);
QToolButton *makeMoreButton(QWidget *parent, const QString &command);
