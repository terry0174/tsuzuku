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
    window->installEventFilter(this);
}

QPointF EdgePixelForwarder::Clamp(const QPointF& pos) const
{
    return {std::min(pos.x(), static_cast<double>(window_->width() - 1)),
            std::min(pos.y(), static_cast<double>(window_->height() - 1))};
}

QWidget* EdgePixelForwarder::TargetAt(const QPointF& clamped) const
{
    return window_->childAt(clamped);
}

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
            const QPointF clamped = Clamp(mouse->position());
            QWidget* target = pressed_;
            if (target == nullptr) {
                if (clamped == mouse->position()) {
                    return false;  // not on the last column or row: the window's own
                }
                target = TargetAt(clamped);
                if (target == nullptr) {
                    return false;
                }
            }
            const QEvent::Type type = event->type();
            if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick) {
                pressed_ = target;
            } else if (type == QEvent::MouseButtonRelease && mouse->buttons() == Qt::NoButton) {
                pressed_ = nullptr;
            }
            if (type == QEvent::MouseMove && mouse->buttons() == Qt::NoButton) {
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
            const QPointF clamped = Clamp(wheel->position());
            if (clamped == wheel->position()) {
                return false;
            }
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
