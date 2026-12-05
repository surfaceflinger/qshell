#include "modules/media_player.h"

#include "components/icons.h"
#include "components/indicator_button.h"
#include "ffi.h"
#include "theme.h"

#include <QBuffer>
#include <QByteArray>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QImageReader>
#include <QJsonValue>
#include <QLabel>
#include <QLinearGradient>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProgressBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QSslError>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace
{

constexpr qint64 MAX_ARTWORK_BYTES = 8LL * 1024 * 1024;
constexpr int MAX_ARTWORK_DIMENSION = 4096;
constexpr int ARTWORK_SIZE = 512;

QPixmap decodeArtwork(const QByteArray &data)
{
    QBuffer buffer;
    buffer.setData(data);
    if (!buffer.open(QIODevice::ReadOnly)) {
        return {};
    }

    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (!size.isValid() || size.width() > MAX_ARTWORK_DIMENSION
        || size.height() > MAX_ARTWORK_DIMENSION) {
        return {};
    }
    reader.setScaledSize(size.scaled(ARTWORK_SIZE, ARTWORK_SIZE, Qt::KeepAspectRatio));
    const QImage image = reader.read();
    return image.isNull() ? QPixmap() : QPixmap::fromImage(image);
}

QString formatTime(int seconds)
{
    const int clamped = (std::max)(0, seconds);
    const int minutes = clamped / 60;
    const int remaining = clamped % 60;
    return QStringLiteral("%1:%2").arg(minutes).arg(remaining, 2, 10, QLatin1Char('0'));
}

QPixmap roundedArtwork(const QPixmap &source, int size, const QColor &highlight,
                       const QColor &background, const QColor &foreground)
{
    QPixmap canvas(size, size);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, size, size), 14, 14);
    painter.setClipPath(clip);

    if (!source.isNull()) {
        const QPixmap scaled =
            source.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        const QRectF crop((scaled.width() - size) / 2.0, (scaled.height() - size) / 2.0, size,
                          size);
        painter.drawPixmap(QRectF(0, 0, size, size), scaled, crop);
    } else {
        QLinearGradient gradient(0, 0, size, size);
        gradient.setColorAt(0, highlight);
        gradient.setColorAt(1, background);
        painter.fillRect(QRectF(0, 0, size, size), gradient);
        QFont font = painter.font();
        font.setPointSize(34);
        painter.setFont(font);
        painter.setPen(foreground);
        painter.drawText(QRectF(0, 0, size, size), Qt::AlignCenter, QStringLiteral("♪"));
    }
    painter.end();
    return canvas;
}

} // namespace

MediaPlayer::MediaPlayer(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    button_ = new IndicatorButton(this);
    button_->setAutoRaise(true);
    button_->setFocusPolicy(Qt::NoFocus);
    button_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    button_->setIcon(themedIcon(activeTextColor(this),
                                16,
                                {QStringLiteral("audio-x-generic-symbolic"),
                                 QStringLiteral("audio-x-generic"),
                                 QStringLiteral("media-playback-start")}));
    button_->setVisible(false);
    layout->addWidget(button_);

    connect(button_, &QToolButton::clicked, this, &MediaPlayer::showPopup);
}

void MediaPlayer::setData(const QJsonObject &player)
{
    data_ = player;
    service_ = player.value("service").toString();
    if (service_.isEmpty()) {
        button_->setVisible(false);
        if (popup_) {
            popup_->hide();
        }
        return;
    }

    status_ = player.value("status").toString();
    canControl_ = player.value("can_control").toBool();
    canGoNext_ = player.value("can_go_next").toBool();
    canGoPrevious_ = player.value("can_go_previous").toBool();

    QString tooltip = player.value("title").toString();
    const QString artist = player.value("artists").toString();
    if (!artist.isEmpty()) {
        tooltip = tooltip.isEmpty() ? artist : artist + QStringLiteral(" - ") + tooltip;
    }
    if (tooltip.isEmpty()) {
        tooltip = tr("Media player");
    }
    button_->setToolTip(tooltip);
    button_->setVisible(true);
    loadArtwork(player.value("art_url").toString());

    updatePopup();
}

void MediaPlayer::showPopup()
{
    if (popup_ && popup_->isVisible()) {
        popup_->hide();
        return;
    }

    if (!popup_) {
        popup_ = new QWidget(this, Qt::Popup);
        popup_->setAutoFillBackground(true);

        auto *outer = new QVBoxLayout(popup_);
        outer->setContentsMargins(0, 0, 0, 0);

        auto *frame = new QFrame(popup_);
        frame->setFrameShape(QFrame::NoFrame);
        outer->addWidget(frame);

        auto *layout = new QVBoxLayout(frame);
        layout->setContentsMargins(16, 14, 16, 14);
        layout->setSpacing(8);

        auto *header = new QHBoxLayout();
        header->setSpacing(14);

        art_ = new QLabel(frame);
        art_->setFixedSize(96, 96);
        header->addWidget(art_, 0, Qt::AlignTop);

        auto *textColumn = new QVBoxLayout();
        textColumn->setSpacing(2);
        auto *eyebrow = new QLabel(tr("Now playing"), frame);
        QFont eyebrowFont = eyebrow->font();
        eyebrowFont.setPointSizeF(eyebrowFont.pointSizeF() * 0.85);
        eyebrowFont.setLetterSpacing(QFont::AbsoluteSpacing, 1.0);
        eyebrow->setFont(eyebrowFont);
        eyebrow->setForegroundRole(QPalette::PlaceholderText);
        textColumn->addWidget(eyebrow);

        title_ = new QLabel(frame);
        title_->setTextFormat(Qt::PlainText);
        title_->setWordWrap(false);
        QFont titleFont = title_->font();
        titleFont.setBold(true);
        titleFont.setPointSizeF(titleFont.pointSizeF() * 1.2);
        title_->setFont(titleFont);
        textColumn->addWidget(title_);

        artist_ = new QLabel(frame);
        artist_->setTextFormat(Qt::PlainText);
        artist_->setWordWrap(false);
        textColumn->addWidget(artist_);

        album_ = new QLabel(frame);
        album_->setTextFormat(Qt::PlainText);
        album_->setWordWrap(false);
        album_->setForegroundRole(QPalette::PlaceholderText);
        textColumn->addWidget(album_);

        header->addLayout(textColumn, 1);
        layout->addLayout(header);

        progress_ = new QProgressBar(frame);
        progress_->setTextVisible(false);
        progress_->setMaximumHeight(5);
        progress_->setRange(0, 100);
        progress_->setValue(0);
        layout->addWidget(progress_);

        time_ = new QLabel(QStringLiteral("0:00 / 0:00"), frame);
        time_->setForegroundRole(QPalette::PlaceholderText);
        time_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        layout->addWidget(time_);

        auto *controls = new QHBoxLayout();
        controls->setSpacing(10);
        controls->addStretch(1);
        previous_ = new QToolButton(frame);
        previous_->setAutoRaise(true);
        previous_->setFocusPolicy(Qt::NoFocus);
        previous_->setIconSize(QSize(22, 22));
        previous_->setIcon(themedIcon(activeTextColor(this),
                                      22,
                                      {QStringLiteral("media-skip-backward"),
                                       QStringLiteral("media-skip-backward-symbolic")}));
        previous_->setToolTip(tr("Previous"));
        playPause_ = new QToolButton(frame);
        playPause_->setAutoRaise(true);
        playPause_->setFocusPolicy(Qt::NoFocus);
        playPause_->setIconSize(QSize(32, 32));
        playPause_->setToolTip(tr("Play/pause"));
        next_ = new QToolButton(frame);
        next_->setAutoRaise(true);
        next_->setFocusPolicy(Qt::NoFocus);
        next_->setIconSize(QSize(22, 22));
        next_->setIcon(themedIcon(activeTextColor(this),
                                  22,
                                  {QStringLiteral("media-skip-forward"),
                                   QStringLiteral("media-skip-forward-symbolic")}));
        next_->setToolTip(tr("Next"));
        controls->addWidget(previous_);
        controls->addWidget(playPause_);
        controls->addWidget(next_);
        controls->addStretch(1);
        layout->addLayout(controls);

        auto *volumeRow = new QHBoxLayout();
        volumeRow->setSpacing(8);
        auto *volumeIcon = new QLabel(frame);
        volumeIcon->setPixmap(
            themedIcon(activeTextColor(this),
                       16,
                       {QStringLiteral("audio-volume-high-symbolic"),
                        QStringLiteral("audio-volume-high")})
                .pixmap(16, 16));
        volume_ = new QSlider(Qt::Horizontal, frame);
        volume_->setRange(0, 100);
        volumeValue_ = new QLabel(frame);
        volumeValue_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        volumeValue_->setMinimumWidth(fontMetrics().horizontalAdvance(QStringLiteral("100%")) + 8);
        volumeRow->addWidget(volumeIcon);
        volumeRow->addWidget(volume_, 1);
        volumeRow->addWidget(volumeValue_);
        layout->addLayout(volumeRow);

        connect(previous_, &QToolButton::clicked, this, [this] {
            if (!service_.isEmpty()) {
                ashell_qt_media_previous(service_.toUtf8().constData());
            }
        });
        connect(next_, &QToolButton::clicked, this, [this] {
            if (!service_.isEmpty()) {
                ashell_qt_media_next(service_.toUtf8().constData());
            }
        });
        connect(playPause_, &QToolButton::clicked, this, [this] {
            if (service_.isEmpty()) {
                return;
            }
            status_ = status_ == QLatin1String("playing") ? QStringLiteral("paused")
                                                          : QStringLiteral("playing");
            updatePopup();
            ashell_qt_media_play_pause(service_.toUtf8().constData());
        });
        connect(volume_, &QSlider::valueChanged, this, [this](int value) {
            volumeValue_->setText(QStringLiteral("%1%").arg(value).toHtmlEscaped());
            if (!service_.isEmpty()) {
                ashell_qt_media_set_volume(service_.toUtf8().constData(),
                                           static_cast<unsigned int>(value));
            }
        });

        popup_->setFixedWidth(340);
        popup_->adjustSize();
    }

    if (onOpenPopup) {
        onOpenPopup(popup_, button_);
    }
    updatePopup();
}

void MediaPlayer::updatePopup()
{
    if (!popup_ || !popup_->isVisible()) {
        return;
    }

    const bool canControl = canControl_;
    previous_->setEnabled(canControl && canGoPrevious_);
    next_->setEnabled(canControl && canGoNext_);
    playPause_->setEnabled(canControl);
    volume_->setEnabled(canControl);

    const bool playing = status_ == QLatin1String("playing");
    if (lastPlaying_ != playing) {
        lastPlaying_ = playing;
        playPause_->setIcon(themedIcon(activeTextColor(this),
                                       32,
                                       {playing ? QStringLiteral("media-playback-paused-symbolic")
                                                : QStringLiteral("media-playback-playing-symbolic"),
                                        playing ? QStringLiteral("media-playback-pause")
                                                : QStringLiteral("media-playback-start")}));
    }

    constexpr int textWidth = 190;
    title_->setText(title_->fontMetrics().elidedText(data_.value("title").toString(),
                                                     Qt::ElideRight,
                                                     textWidth));
    artist_->setText(artist_->fontMetrics().elidedText(data_.value("artists").toString(),
                                                       Qt::ElideRight,
                                                       textWidth));
    album_->setText(album_->fontMetrics().elidedText(data_.value("album").toString(),
                                                     Qt::ElideRight,
                                                     textWidth));

    if (roundedArtwork_.isNull()) {
        const QColor highlight = palette().color(QPalette::Active, QPalette::Highlight);
        roundedArtwork_ = roundedArtwork(artwork_,
                                         96,
                                         highlight,
                                         palette().color(QPalette::Active, QPalette::Window),
                                         activeTextColor(this));
        art_->setPixmap(roundedArtwork_);
    }

    const int length = data_.value("length").toInt(0);
    const int position = data_.value("position").toInt(0);
    if (length > 0) {
        const int clampedPos = std::clamp(position, 0, length);
        progress_->setRange(0, length);
        progress_->setValue(clampedPos);
        time_->setText(QStringLiteral("%1 / %2")
                           .arg(formatTime(clampedPos))
                           .arg(formatTime(length))
                           .toHtmlEscaped());
    } else {
        progress_->setRange(0, 100);
        progress_->setValue(0);
        time_->setText(QStringLiteral("0:00 / 0:00"));
    }

    const int volume = data_.value("volume").toInt(0);
    {
        const QSignalBlocker blocker(volume_);
        volume_->setValue(volume);
    }
    volumeValue_->setText(QStringLiteral("%1%").arg(volume).toHtmlEscaped());
}

void MediaPlayer::loadArtwork(const QString &url)
{
    if (url == artUrl_) {
        return;
    }
    if (artworkReply_) {
        artworkReply_->abort();
        artworkReply_ = nullptr;
    }
    artUrl_ = url;
    artwork_ = QPixmap();
    roundedArtwork_ = QPixmap();

    if (url.isEmpty()) {
        if (popup_ && popup_->isVisible()) {
            updatePopup();
        }
        return;
    }

    if (url.startsWith(QLatin1String("data:"))) {
        const qsizetype comma = url.indexOf(QLatin1Char(','));
        if (comma > 0 && url.size() <= MAX_ARTWORK_BYTES * 2
            && url.left(comma).contains(QLatin1String(";base64"))) {
            artwork_ = decodeArtwork(
                QByteArray::fromBase64(url.mid(comma + 1).toLatin1()));
        }
        if (popup_ && popup_->isVisible()) {
            updatePopup();
        }
        return;
    }

    if (url.startsWith(QLatin1String("http://")) || url.startsWith(QLatin1String("https://"))) {
        if (!network_) {
            network_ = new QNetworkAccessManager(this);
            connect(network_,
                    &QNetworkAccessManager::sslErrors,
                    this,
                    &MediaPlayer::handleSslErrors);
        }
        const QUrl artUrl(url);
        QNetworkRequest request(artUrl);
        request.setTransferTimeout(10000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply *reply = network_->get(request);
        artworkReply_ = reply;
        connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
            if (received > MAX_ARTWORK_BYTES) {
                reply->abort();
            }
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
            if (artworkReply_ == reply) {
                artworkReply_ = nullptr;
            }
            if (url == artUrl_ && reply->error() == QNetworkReply::NoError
                && reply->bytesAvailable() <= MAX_ARTWORK_BYTES) {
                artwork_ = decodeArtwork(reply->readAll());
                roundedArtwork_ = QPixmap();
            }
            reply->deleteLater();
            if (popup_ && popup_->isVisible() && url == artUrl_) {
                updatePopup();
            }
        });
        return;
    }

    QString path = url;
    if (path.startsWith(QLatin1String("file://"))) {
        path = QUrl(path).toLocalFile();
    }
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize size = reader.size();
    if (size.isValid() && size.width() <= MAX_ARTWORK_DIMENSION
        && size.height() <= MAX_ARTWORK_DIMENSION) {
        reader.setScaledSize(size.scaled(ARTWORK_SIZE, ARTWORK_SIZE, Qt::KeepAspectRatio));
        const QImage image = reader.read();
        if (!image.isNull()) {
            artwork_ = QPixmap::fromImage(image);
        }
    }
    if (popup_ && popup_->isVisible()) {
        updatePopup();
    }
}

void MediaPlayer::handleSslErrors(QNetworkReply *reply, const QList<QSslError> &errors)
{
    qWarning() << "artwork SSL error:" << errors;
    reply->abort();
}
