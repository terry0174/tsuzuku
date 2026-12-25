#include "ui/EdgePixelForwarder.h"

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QStyleHints>
#include <QWheelEvent>
#include <QWidget>

#include <algorithm>

namespace tsuzuku {

EdgePixelForwarder::EdgePixelForwarder(QWidget* window) : QObject(window), window_(window)
{
    // For the whole application: a move with no button over a window that
    // does not track the mouse reaches no filter of its own, only the
    // application's (code review).
    QCoreApplication::instance()->installEventFilter(this);
}

QPointF EdgePixelForwarder::Clamp(const QPointF& pos) const
{
    return {std::min(pos.x(), static_cast<double>(window_->width() - 1)),
            std::min(pos.y(), static_cast<double>(window_->height() - 1))};
}

bool EdgePixelForwarder::IsOnLastPixels(const QPointF& pos) const
{
    const double width = window_->width();
    const double height = window_->height();
    const bool inside = pos.x() >= 0 && pos.y() >= 0 && pos.x() < width && pos.y() < height;
    return inside && (pos.x() > width - 1 || pos.y() > height - 1);
}

QWidget* EdgePixelForwarder::TargetAt(const QPointF& clamped) const
{
    return window_->childAt(clamped);
}

namespace {

// The keys to target or what it is in, as a click on it gives them (Qt gives
// them only for a press from the window system).
void GiveClickFocus(QWidget* target)
{
    for (QWidget* widget = target; widget != nullptr; widget = widget->parentWidget()) {
        if (widget->isEnabled() && (widget->focusPolicy() & Qt::ClickFocus) == Qt::ClickFocus) {
            widget->setFocus(Qt::MouseFocusReason);
            return;
        }
        if (widget->isWindow()) {
            return;
        }
    }
}

}  // namespace

bool EdgePixelForwarder::eventFilter(QObject* watched, QEvent* event)
{
    if (watched != window_) {
        return false;
    }
    // The mouse gone from the window from the last column: the widget it was
    // sent on to left too (no one else tells it).
    if (event->type() == QEvent::Leave) {
        if (hovered_ != nullptr) {
            QEvent leave(QEvent::Leave);
            QCoreApplication::sendEvent(hovered_, &leave);
            hovered_ = nullptr;
        }
        return false;
    }
    // The release of a press taken here may never come (Alt+Tab, a dialog).
    if (event->type() == QEvent::WindowDeactivate) {
        pressed_ = nullptr;
        context_menu_ = nullptr;
        return false;
    }
    // Only what the window system gave the window: not what is sent on to a
    // child here, nor what comes up from one, not taken.
    if (!event->spontaneous()) {
        return false;
    }
    switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseMove: {
            auto* mouse = static_cast<QMouseEvent*>(event);
            const QEvent::Type type = event->type();
            const bool pressing =
                type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick;
            // A move with no button, a first press: a press taken before is
            // over, its release gone elsewhere (code review).
            if ((type == QEvent::MouseMove && mouse->buttons() == Qt::NoButton) ||
                (pressing && mouse->buttons() == mouse->button())) {
                pressed_ = nullptr;
            }
            QWidget* target = pressed_;
            if (target == nullptr) {
                // Not a drag or a release of a press taken elsewhere (a
                // child's, come up to the window, outside it while the child
                // has the mouse): only what is on the last column or row.
                if (type == QEvent::MouseButtonRelease ||
                    (type == QEvent::MouseMove && mouse->buttons() != Qt::NoButton) ||
                    !IsOnLastPixels(mouse->position())) {
                    return false;
                }
                target = TargetAt(Clamp(mouse->position()));
                if (target == nullptr) {
                    return false;
                }
            }
            const QPointF clamped = Clamp(mouse->position());
            if (pressing) {
                pressed_ = target;
                GiveClickFocus(target);
            } else if (type == QEvent::MouseButtonRelease && mouse->buttons() == Qt::NoButton) {
                pressed_ = nullptr;
            }
            if (type == QEvent::MouseMove && mouse->buttons() == Qt::NoButton &&
                hovered_ != target) {
                // Moved on to another: the one before is left (code review).
                if (hovered_ != nullptr) {
                    QEvent leave(QEvent::Leave);
                    QCoreApplication::sendEvent(hovered_, &leave);
                }
                hovered_ = target;
            }
            // The context menu comes after the right button is let go (or
            // pressed), to the window: the widget's.
            const bool menu_on_release = QGuiApplication::styleHints()->contextMenuTrigger() ==
                                         Qt::ContextMenuTrigger::Release;
            if (mouse->button() == Qt::RightButton &&
                type == (menu_on_release ? QEvent::MouseButtonRelease : QEvent::MouseButtonPress)) {
                context_menu_ = target;
            }
            QMouseEvent forwarded(type, target->mapFrom(window_, clamped), clamped,
                                  mouse->globalPosition(), mouse->button(), mouse->buttons(),
                                  mouse->modifiers(), mouse->source(), mouse->pointingDevice());
            forwarded.setTimestamp(mouse->timestamp());
            QCoreApplication::sendEvent(target, &forwarded);
            return true;
        }
        case QEvent::Wheel: {
            auto* wheel = static_cast<QWheelEvent*>(event);
            if (!IsOnLastPixels(wheel->position())) {
                return false;
            }
            const QPointF clamped = Clamp(wheel->position());
            QWidget* target = TargetAt(clamped);
            if (target == nullptr) {
                return false;
            }
            QWheelEvent forwarded(target->mapFrom(window_, clamped), wheel->globalPosition(),
                                  wheel->pixelDelta(), wheel->angleDelta(), wheel->buttons(),
                                  wheel->modifiers(), wheel->phase(), wheel->inverted(),
                                  wheel->source(), wheel->pointingDevice());
            forwarded.setTimestamp(wheel->timestamp());
            QCoreApplication::sendEvent(target, &forwarded);
            return true;
        }
        case QEvent::ContextMenu: {
            QWidget* target = context_menu_;
            context_menu_ = nullptr;
            auto* menu = static_cast<QContextMenuEvent*>(event);
            if (target == nullptr || menu->reason() != QContextMenuEvent::Mouse) {
                return false;
            }
            const QPoint at = target->mapFrom(window_, Clamp(QPointF(menu->pos())).toPoint());
            QContextMenuEvent forwarded(menu->reason(), at, menu->globalPos(), menu->modifiers());
            QCoreApplication::sendEvent(target, &forwarded);
            return true;
        }
        default:
            return false;
    }
}

}  // namespace tsuzuku
