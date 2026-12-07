#include "modules/media_player.h"

#include "components/icons.h"
#include "components/indicator_button.h"
#include "config.h"
#include "ffi.h"
#include "theme.h"

#include <QBuffer>
#include <QByteArray>
#include <QDir>
#include <QEvent>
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
#include <QProcess>
#include <QProgressBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QSslError>
#include <QTemporaryFile>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{

constexpr qint64 MAX_ARTWORK_BYTES = 8LL * 1024 * 1024;
constexpr int MAX_ARTWORK_DIMENSION = 4096;
constexpr int ARTWORK_SIZE = 512;
constexpr int VISUALIZER_BAR_COUNT = 32;
constexpr qreal VISUALIZER_BAR_MIN_WIDTH = 2.0;
constexpr qreal VISUALIZER_BG_BAR_MAX_WIDTH = 8.0;
constexpr qreal VISUALIZER_BAR_GAP = 2.0;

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

class VisualizerFrame : public QFrame
{
public:
    explicit VisualizerFrame(QWidget *parent = nullptr)
        : QFrame(parent)
    {
    }

    void setBars(QVector<float> bars)
    {
        bars_ = std::move(bars);
        update();
    }

    void clearBars()
    {
        if (bars_.isEmpty()) {
            return;
        }
        bars_.clear();
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QFrame::paintEvent(event);
        if (bars_.isEmpty() || width() <= 0 || height() <= 0) {
            return;
        }

        QPainter painter(this);
        const qreal w = width();
        const qreal h = height();
        const int src = static_cast<int>(bars_.size());
        const int n = std::clamp(
            static_cast<int>(std::ceil((w + VISUALIZER_BAR_GAP)
                                       / (VISUALIZER_BG_BAR_MAX_WIDTH + VISUALIZER_BAR_GAP))),
            1,
            src);
        const qreal barWidth = (std::max)(VISUALIZER_BAR_MIN_WIDTH,
                                          (w - (static_cast<qreal>(n - 1) * VISUALIZER_BAR_GAP)) / static_cast<qreal>(n));
        const qreal step = barWidth + VISUALIZER_BAR_GAP;

        QColor low = palette().color(QPalette::Active, QPalette::Highlight);
        QColor mid = warning_color.isValid() ? warning_color : low.lighter(115);
        QColor high = warning_color.isValid() ? warning_color.darker(115) : low.lighter(135);
        constexpr int alpha = 32;
        low.setAlpha(alpha);
        mid.setAlpha(alpha);
        high.setAlpha(alpha);

        QLinearGradient gradient(0, 0, 0, h);
        gradient.setColorAt(0.0, high);
        gradient.setColorAt(0.5, mid);
        gradient.setColorAt(1.0, low);

        for (int i = 0; i < n; ++i) {
            const int idx = (std::min)((i * src) / n, src - 1);
            const qreal value = std::clamp(static_cast<qreal>(bars_[idx]), 0.0, 1.0);
            const qreal barHeight = value * h;
            if (barHeight <= 0.0) {
                continue;
            }
            const qreal x = static_cast<qreal>(i) * step;
            const qreal y = h - barHeight;
            painter.fillRect(QRectF(x, y, barWidth, barHeight), gradient);
        }
    }

private:
    QVector<float> bars_;
};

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
                                {QStringLiteral("audio-x-generic"),
                                 QStringLiteral("audio-x-generic-symbolic"),
                                 QStringLiteral("media-playback-start")}));
    button_->setVisible(false);
    layout->addWidget(button_);

    connect(button_, &QToolButton::clicked, this, &MediaPlayer::showPopup);
}

MediaPlayer::~MediaPlayer()
{
    if (cava_) {
        cava_->disconnect(this);
    }
    stopVisualizer();
}

bool MediaPlayer::eventFilter(QObject *object, QEvent *event)
{
    if (object == popup_ && event->type() == QEvent::Hide) {
        syncVisualizer();
    }
    return QWidget::eventFilter(object, event);
}

void MediaPlayer::setData(const QJsonObject &player)
{
    data_ = player;
    service_ = player.value("service").toString();
    if (service_.isEmpty()) {
        status_.clear();
        lastBarFormat_.clear();
        lastBarText_.clear();
        lastBarCoverGen_ = 0;
        button_->setVisible(false);
        if (popup_) {
            popup_->hide();
        }
        syncVisualizer();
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
    updateBarIndicator();

    updatePopup();
    syncVisualizer();
}

void MediaPlayer::applyConfig()
{
    updateBarIndicator();
    syncVisualizer();
}

void MediaPlayer::updateBarIndicator()
{
    if (service_.isEmpty()) {
        return;
    }

    QStringList parts;
    for (const QString &field : config.media_indicator_fields) {
        QString value;
        if (field == QLatin1String("Artist")) {
            value = data_.value("artists").toString();
        } else if (field == QLatin1String("Title")) {
            value = data_.value("title").toString();
        } else if (field == QLatin1String("Album")) {
            value = data_.value("album").toString();
        }
        if (!value.isEmpty()) {
            parts.append(value);
        }
    }
    QString text = parts.join(QStringLiteral(" - "));
    if (text.isEmpty()) {
        text = data_.value("title").toString();
    }
    if (text.isEmpty()) {
        text = data_.value("identity").toString();
    }
    if (text.isEmpty()) {
        text = tr("Media player");
    }
    const int maxLen = (std::max)(1, config.media_max_text_length);
    if (text.size() > maxLen) {
        text = text.left((std::max)(1, maxLen - 1)) + QStringLiteral("…");
    }

    const QString &fmt = config.media_indicator_format;
    const bool usesCover = (fmt == QLatin1String("Cover") || fmt == QLatin1String("CoverAndText"));
    const quint64 coverGen = usesCover ? artworkGen_ : 0;
    if (fmt == lastBarFormat_ && text == lastBarText_ && coverGen == lastBarCoverGen_) {
        return;
    }
    lastBarFormat_ = fmt;
    lastBarText_ = text;
    lastBarCoverGen_ = coverGen;

    const bool needsTextOnly = (fmt == QLatin1String("Text") || fmt == QLatin1String("Title"));
    QIcon mediaIcon;
    if (!needsTextOnly && (!usesCover || artwork_.isNull())) {
        mediaIcon = themedIcon(activeTextColor(this),
                               16,
                               {QStringLiteral("audio-x-generic"),
                                QStringLiteral("audio-x-generic-symbolic"),
                                QStringLiteral("media-playback-start")});
    }
    QIcon coverIcon;
    if (usesCover) {
        if (artwork_.isNull()) {
            coverIcon = mediaIcon;
        } else {
            if (coverIconPixmap_.isNull()) {
                coverIconPixmap_ = artwork_.scaled(18,
                                                   18,
                                                   Qt::KeepAspectRatioByExpanding,
                                                   Qt::SmoothTransformation);
            }
            coverIcon = QIcon(coverIconPixmap_);
        }
    }

    const bool showText = (fmt != QLatin1String("Icon") && fmt != QLatin1String("Cover"));
    const QIcon icon = usesCover ? coverIcon : mediaIcon;
    auto style = showText ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly;
    if (needsTextOnly) {
        style = Qt::ToolButtonTextOnly;
    }
    button_->setIcon(needsTextOnly ? QIcon() : icon);
    button_->setText(showText ? text : QString());
    button_->setToolButtonStyle(style);
}

void MediaPlayer::showPopup()
{
    if (popup_ && popup_->isVisible()) {
        popup_->hide();
        syncVisualizer();
        return;
    }

    if (!popup_) {
        popup_ = new QWidget(this, Qt::Popup);
        popup_->setAutoFillBackground(true);
        popup_->installEventFilter(this);

        auto *outer = new QVBoxLayout(popup_);
        outer->setContentsMargins(0, 0, 0, 0);

        frame_ = new VisualizerFrame(popup_);
        auto *frame = frame_;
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
            syncVisualizer();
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
    syncVisualizer();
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

void MediaPlayer::syncVisualizer()
{
    const bool want = config.media_menu_visualizer && popup_ && popup_->isVisible()
        && status_ == QLatin1String("playing");
    if (want) {
        startVisualizer();
    } else {
        stopVisualizer();
    }
}

void MediaPlayer::startVisualizer()
{
    const int framerate = std::clamp(config.media_visualizer_framerate, 1, 144);
    if (cava_ && cava_->state() != QProcess::NotRunning) {
        if (cavaFramerate_ == framerate) {
            return;
        }
        stopVisualizer();
    }
    auto tempConfig =
        std::make_unique<QTemporaryFile>(QDir::tempPath() + QStringLiteral("/ashell_cava_XXXXXX.cfg"));
    if (!tempConfig->open()) {
        return;
    }

    const QByteArray body =
        QStringLiteral("[general]\nbars = %1\nframerate = %2\n\n"
                       "[output]\nmethod = raw\nraw_target = /dev/stdout\n"
                       "data_format = ascii\nascii_max_range = 1000\n\n"
                       "[smoothing]\nmonstercat = 1\n")
            .arg(VISUALIZER_BAR_COUNT)
            .arg(framerate)
            .toUtf8();
    if (tempConfig->write(body) != body.size() || !tempConfig->flush()) {
        return;
    }
    cavaConfig_ = std::move(tempConfig);

    if (!cava_) {
        cava_ = new QProcess(this);
        connect(cava_, &QProcess::readyReadStandardOutput, this,
                &MediaPlayer::readVisualizerOutput);
        connect(cava_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
            stopVisualizer();
        });
        connect(cava_, &QProcess::finished, this, [this](int, QProcess::ExitStatus) {
            cavaBuffer_.clear();
            lastVisualizerFrame_.clear();
            if (frame_) {
                frame_->clearBars();
            }
        });
    }

    cavaBuffer_.clear();
    lastVisualizerFrame_.clear();
    cavaFramerate_ = framerate;
    cava_->start(QStringLiteral("cava"), {QStringLiteral("-p"), cavaConfig_->fileName()});
}

void MediaPlayer::stopVisualizer()
{
    if (cava_ && cava_->state() != QProcess::NotRunning) {
        cava_->terminate();
        if (!cava_->waitForFinished(150)) {
            cava_->kill();
            cava_->waitForFinished(150);
        }
    }
    cavaFramerate_ = 0;
    cavaConfig_ = nullptr;
    cavaBuffer_.clear();
    lastVisualizerFrame_.clear();
    if (frame_) {
        frame_->clearBars();
    }
}

void MediaPlayer::readVisualizerOutput()
{
    if (!cava_ || !frame_) {
        return;
    }

    cavaBuffer_.append(cava_->readAllStandardOutput());
    const qsizetype lastNewline = cavaBuffer_.lastIndexOf('\n');
    if (lastNewline < 0) {
        if (cavaBuffer_.size() > static_cast<qsizetype>(64) * 1024) {
            cavaBuffer_.clear();
        }
        return;
    }

    const qsizetype prevNewline =
        lastNewline > 0 ? cavaBuffer_.lastIndexOf('\n', lastNewline - 1) : -1;
    const QByteArray line =
        cavaBuffer_.mid(prevNewline + 1, lastNewline - (prevNewline + 1)).trimmed();
    cavaBuffer_.remove(0, lastNewline + 1);

    if (line.isEmpty()) {
        return;
    }

    QVector<float> bars;
    QVector<quint8> quantized;
    bars.reserve(VISUALIZER_BAR_COUNT);
    quantized.reserve(VISUALIZER_BAR_COUNT);

    for (const QByteArray &part : line.split(';')) {
        if (part.isEmpty()) {
            continue;
        }
        bool ok = false;
        const int raw = part.trimmed().toInt(&ok);
        if (!ok) {
            continue;
        }
        const float value = std::clamp(static_cast<float>(raw) / 1000.0F, 0.0F, 1.0F);
        bars.append(value);
        quantized.append(static_cast<quint8>(value * 255.0F));
    }

    if (bars.isEmpty() || quantized == lastVisualizerFrame_) {
        return;
    }
    lastVisualizerFrame_ = std::move(quantized);
    frame_->setBars(std::move(bars));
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
    coverIconPixmap_ = QPixmap();
    ++artworkGen_;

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
            ++artworkGen_;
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
                coverIconPixmap_ = QPixmap();
                ++artworkGen_;
            }
            reply->deleteLater();
            if (url == artUrl_) {
                updateBarIndicator();
                if (popup_ && popup_->isVisible()) {
                    updatePopup();
                }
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
            ++artworkGen_;
        }
    }
    updateBarIndicator();
    if (popup_ && popup_->isVisible()) {
        updatePopup();
    }
}

void MediaPlayer::handleSslErrors(QNetworkReply *reply, const QList<QSslError> &errors)
{
    qWarning() << "artwork SSL error:" << errors;
    reply->abort();
}
