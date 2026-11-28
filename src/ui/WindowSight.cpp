#include "ui/WindowSight.h"

#include <QEvent>
#include <QWidget>
#include <QWindow>

namespace tsuzuku {

WindowSight::WindowSight(QWidget* widget) : QObject(widget), widget_(widget)
{
    widget_->installEventFilter(this);  // shown: its window may have changed
    Follow();
}

bool WindowSight::IsOutOfSight() const
{
    const QWidget* top = widget_->window();
    if (top->isMinimized()) {
        return true;
    }
    if (top->testAttribute(Qt::WA_DontShowOnScreen)) {
        return false;  // drawn in memory: never shown by the system
    }
    const QWindow* handle = top->windowHandle();
    return handle != nullptr && !handle->isExposed();
}

bool WindowSight::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type()) {
        case QEvent::Show:
            if (watched == widget_) {
                Follow();
            }
            break;
        case QEvent::WindowStateChange:
            if (watched == window_) {
                emit Changed();
            }
            break;
        case QEvent::Expose:
            if (watched == handle_) {
                emit Changed();
            }
            break;
        default:
            break;
    }
    return false;
}

void WindowSight::Follow()
{
    QWidget* top = widget_->window();
    if (top != window_) {
        if (window_ != nullptr && window_ != widget_) {
            window_->removeEventFilter(this);
        }
        window_ = top;
        if (top != widget_) {
            top->installEventFilter(this);
        }
    }
    QWindow* handle = top->windowHandle();  // made as the window is shown
    if (handle != handle_) {
        if (handle_ != nullptr) {
            handle_->removeEventFilter(this);
        }
        handle_ = handle;
        if (handle_ != nullptr) {
            handle_->installEventFilter(this);
        }
    }
}

}  // namespace tsuzuku
