#include "ui/FrozenView.h"

#include <QEvent>
#include <QPainter>
#include <QStackedWidget>

namespace tsuzuku {

FrozenView::FrozenView(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("frozenView"));
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    hide();
    timeout_.setSingleShot(true);
    connect(&timeout_, &QTimer::timeout, this, &FrozenView::Thaw);
    parent->installEventFilter(this);
    // A stack raises the page it turns to: over it again.
    if (auto* stack = qobject_cast<QStackedWidget*>(parent)) {
        connect(stack, &QStackedWidget::currentChanged, this, [this] {
            if (IsFrozen()) {
                raise();
            }
        });
    }
}

void FrozenView::Freeze(int timeout_ms)
{
    QWidget* parent = parentWidget();
    if (!parent->isVisible()) {
        return;
    }
    if (!IsFrozen()) {
        still_ = parent->grab();
        setGeometry(parent->rect());
        raise();
        show();
    }
    timeout_.start(timeout_ms);
}

void FrozenView::Thaw()
{
    timeout_.stop();
    hide();
    still_ = QPixmap();
}

bool FrozenView::eventFilter(QObject* watched, QEvent* event)
{
    // As large as the parent: where it grew past the still, the parent
    // shows as it is.
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        setGeometry(parentWidget()->rect());
    }
    return QWidget::eventFilter(watched, event);
}

void FrozenView::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(this);
    painter.drawPixmap(0, 0, still_);
}

}  // namespace tsuzuku
