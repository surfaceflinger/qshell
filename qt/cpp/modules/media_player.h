#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QPixmap>
#include <QPointer>
#include <QString>
#include <QVector>
#include <QWidget>

#include <functional>
#include <memory>
#include <optional>

class IndicatorButton;
class QEvent;
class QLabel;
class QNetworkAccessManager;
class QNetworkReply;
class QProcess;
class QProgressBar;
class QSslError;
class QSlider;
class QTemporaryFile;
class QToolButton;
class VisualizerFrame;

class MediaPlayer : public QWidget
{
public:
    explicit MediaPlayer(QWidget *parent = nullptr);
    ~MediaPlayer() override;

    void setData(const QJsonObject &player);
    void applyConfig();

    std::function<void(QWidget *popup, QWidget *anchor)> onOpenPopup;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    void showPopup();
    void updatePopup();
    void updateBarIndicator();
    void syncVisualizer();
    void startVisualizer();
    void stopVisualizer();
    void readVisualizerOutput();
    void loadArtwork(const QString &url);
    /* QNetworkAccessManager::sslErrors is rejected in handleSslErrors(). */
    void handleSslErrors(QNetworkReply *reply, const QList<QSslError> &errors);

    IndicatorButton *button_ = nullptr;
    QWidget *popup_ = nullptr;
    VisualizerFrame *frame_ = nullptr;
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
    QPixmap roundedArtwork_;
    QPixmap coverIconPixmap_;
    quint64 artworkGen_ = 0;
    QString lastBarFormat_;
    QString lastBarText_;
    quint64 lastBarCoverGen_ = 0;
    QPointer<QNetworkReply> artworkReply_;
    QNetworkAccessManager *network_ = nullptr;
    std::optional<bool> lastPlaying_ = std::nullopt;
    bool canControl_ = false;
    bool canGoNext_ = false;
    bool canGoPrevious_ = false;
    QProcess *cava_ = nullptr;
    int cavaFramerate_ = 0;
    std::unique_ptr<QTemporaryFile> cavaConfig_;
    QByteArray cavaBuffer_;
    QVector<quint8> lastVisualizerFrame_;
};
