#pragma once

#include <QColor>
#include <QStringList>
#include <QWidget>

class IndicatorButton;
class PrivacyGroup;
class QJsonObject;
class QToolButton;

class Privacy : public QWidget
{
public:
    explicit Privacy(QWidget *parent = nullptr);

    void setPrivacy(const QJsonObject &data);

private:
    void setIndicator(QToolButton *button, const QStringList &names, const QString &tooltip,
                      bool visible, const QColor &color);

    PrivacyGroup *group_ = nullptr;
    IndicatorButton *microphone_ = nullptr;
    IndicatorButton *webcam_ = nullptr;
    IndicatorButton *screen_ = nullptr;
};
