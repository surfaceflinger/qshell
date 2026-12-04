#pragma once

#include <QJsonObject>
#include <QList>
#include <QPixmap>
#include <QString>
#include <QWidget>

#include <functional>

class IndicatorButton;
class QLabel;
class QNetworkAccessManager;
class QNetworkReply;
class QProgressBar;
class QSslError;
class QSlider;
class QToolButton;

class MediaPlayer : public QWidget
{
public:
    explicit MediaPlayer(QWidget *parent = nullptr);

    void setData(const QJsonObject &player);

    std::function<void(QWidget *popup, QWidget *anchor)> onOpenPopup;

private:
    void showPopup();
    void updatePopup();
    void loadArtwork(const QString &url);
    /* QNetworkAccessManager::sslErrors is rejected in handleSslErrors(). */
    void handleSslErrors(QNetworkReply *reply, const QList<QSslError> &errors);

    IndicatorButton *button_ = nullptr;
    QWidget *popup_ = nullptr;
    QLabel *art_ = nullptr;
    QLabel *title_ = nullptr;
    QLabel *artist_ = nullptr;
    QLabel *album_ = nullptr;
    QProgressBar *progress_ = nullptr;
    QLabel *time_ = nullptr;
    QJsonObject data_;
    QToolButton *previous_ = nullptr;
    QToolButton *playPause_ = nullptr;
    QToolButton *next_ = nullptr;
    QSlider *volume_ = nullptr;
    QLabel *volumeValue_ = nullptr;
    QString service_;
    QString status_;
    QString artUrl_;
    QPixmap artwork_;
    QNetworkAccessManager *network_ = nullptr;
    bool canControl_ = false;
    bool canGoNext_ = false;
    bool canGoPrevious_ = false;
    bool updating_ = false;
};
