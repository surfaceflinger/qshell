#include "components/tooltip.h"

#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayoutItem>
#include <QMargins>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>

Tooltip::Tooltip(QScreen *screen, bool bottom)
    : screen_(screen)
    , bottom_(bottom)
{
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_NativeWindow);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAutoFillBackground(true);
    setScreen(screen);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    frame_ = new QFrame(this);
    frame_->setFrameShape(QFrame::StyledPanel);
    frame_->setFrameShadow(QFrame::Raised);
    outer->addWidget(frame_);

    contentLayout_ = new QVBoxLayout(frame_);
    contentLayout_->setContentsMargins(10, 6, 10, 6);
    contentLayout_->setSpacing(2);

    createWinId();
    layer_ = LayerShellQt::Window::get(windowHandle());
    auto anchors =
        LayerShellQt::Window::Anchors(bottom_ ? LayerShellQt::Window::AnchorBottom
                                              : LayerShellQt::Window::AnchorTop);
    anchors |= LayerShellQt::Window::AnchorRight;
    layer_->setAnchors(anchors);
    layer_->setExclusiveZone(0);
    layer_->setLayer(LayerShellQt::Window::LayerOverlay);
    layer_->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    layer_->setScreen(screen);
}

void Tooltip::showText(const QString &text, QWidget *anchor)
{
    if (text.isEmpty()) {
        hide();
        return;
    }

    QVector<TooltipRow> rows;
    const QStringList lines =
        QString(text).replace(QStringLiteral(" · "), QStringLiteral("\n")).split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        rows.append({.icon = QIcon(), .text = line});
    }
    showRows(rows, anchor);
}

void Tooltip::showRows(const QVector<TooltipRow> &rows, QWidget *anchor)
{
    if (rows.isEmpty()) {
        hide();
        return;
    }

    while (QLayoutItem *item = contentLayout_->takeAt(0)) {
        delete item->widget();
        delete item;
    }

    const int maxWidth = (std::min)(520, screen_->geometry().width() / 2);
    int contentWidth = 0;
    int contentHeight = 0;
    for (const TooltipRow &row : rows) {
        auto *line = new QWidget(frame_);
        auto *lineLayout = new QHBoxLayout(line);
        lineLayout->setContentsMargins(0, 0, 0, 0);
        lineLayout->setSpacing(6);

        if (!row.icon.isNull()) {
            auto *icon = new QLabel(line);
            icon->setPixmap(row.icon.pixmap(16, 16));
            icon->setFixedSize(16, 16);
            lineLayout->addWidget(icon, 0, Qt::AlignVCenter);
        }

        auto *text = new QLabel(row.text, line);
        text->setTextFormat(Qt::PlainText);
        const QFontMetrics metrics(text->font());
        const int textWidth = metrics.horizontalAdvance(row.text);
        const bool wrap = textWidth > maxWidth;
        const int width = wrap ? maxWidth : textWidth + 2;
        text->setWordWrap(wrap);
        text->setFixedWidth(width);
        text->setFixedHeight(wrap ? (std::max)(metrics.lineSpacing(), text->heightForWidth(width))
                                  : metrics.lineSpacing());
        lineLayout->addWidget(text);
        lineLayout->addStretch(1);

        lineLayout->activate();
        line->ensurePolished();
        const QSize lineHint = line->sizeHint();
        // QWidgetItem keeps a stale zero hint for rows added to a visible
        // layout, so pin the minimum size the layout must honor.
        line->setMinimumSize(lineHint);
        contentWidth = (std::max)(contentWidth, lineHint.width());
        contentHeight += lineHint.height();
        contentLayout_->addWidget(line);
    }

    if (rows.size() > 1) {
        contentHeight += static_cast<int>(contentLayout_->spacing() * (rows.size() - 1));
    }

    const QMargins margins = contentLayout_->contentsMargins();
    const int border = frame_->frameWidth() * 2;
    const QSize desired(contentWidth + margins.left() + margins.right() + border,
                        contentHeight + margins.top() + margins.bottom() + border);
    resize(desired);

    const QRect geometry = screen_->geometry();
    const int anchorRight = anchor->mapToGlobal(QPoint(anchor->width(), 0)).x();
    const int rightMargin = (std::max)(4, geometry.right() + 1 - anchorRight);
    layer_->setMargins(bottom_ ? QMargins(0, 0, rightMargin, 2)
                               : QMargins(0, 2, rightMargin, 0));
    layer_->setDesiredSize(desired);

    show();
    raise();
    update();
}
