#include "components/confirm_dialog.h"

#include <LayerShellQt/Window>

#include <QDialogButtonBox>
#include <QFont>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

ConfirmDialog::ConfirmDialog(QScreen *screen, const QString &title, const QString &text)
    : QDialog(nullptr)
{
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_NativeWindow);
    setModal(true);
    setAutoFillBackground(true);
    setScreen(screen);
    setWindowTitle(title);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto *frame = new QFrame(this);
    frame->setFrameShape(QFrame::StyledPanel);
    frame->setFrameShadow(QFrame::Raised);
    outer->addWidget(frame);

    auto *layout = new QVBoxLayout(frame);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(12);

    auto *heading = new QLabel(title, frame);
    QFont font = heading->font();
    font.setBold(true);
    font.setPointSizeF(font.pointSizeF() * 1.15);
    heading->setFont(font);

    auto *body = new QLabel(text, frame);
    body->setWordWrap(true);

    auto *buttons = new QDialogButtonBox(frame);
    auto *confirm = buttons->addButton(tr("Confirm"), QDialogButtonBox::AcceptRole);
    buttons->addButton(tr("Cancel"), QDialogButtonBox::RejectRole);
    confirm->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    layout->addWidget(heading);
    layout->addWidget(body);
    layout->addWidget(buttons);

    setFixedWidth(360);
    adjustSize();

    createWinId();
    auto *layer = LayerShellQt::Window::get(windowHandle());
    layer->setAnchors(LayerShellQt::Window::Anchors());
    layer->setExclusiveZone(-1);
    layer->setLayer(LayerShellQt::Window::LayerOverlay);
    layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
    layer->setScreen(screen);
}
