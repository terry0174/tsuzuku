#include "ui/PageSlider.h"

#include <QMouseEvent>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace tsuzuku {

PageSlider::PageSlider(QWidget* parent) : QSlider(Qt::Horizontal, parent)
{
    setObjectName(QStringLiteral("pageSlider"));
    setFocusPolicy(Qt::NoFocus);
    setTracking(false);
}

void PageSlider::CancelDrag()
{
    if (!isSliderDown()) {
        return;
    }
    {
        // Quietly: no page to go to when it is let go.
        const QSignalBlocker blocker(this);
        setSliderPosition(value());
        // As if the button were let go, so that the slider does not follow
        // the rest of the drag; then up, when it was set down without the
        // mouse.
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(), QPointF(), QPointF(),
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QSlider::mouseReleaseEvent(&release);
        setSliderDown(false);
    }
    emit DragCanceled();
}

void PageSlider::mousePressEvent(QMouseEvent* event)
{
    QStyleOptionSlider option;
    initStyleOption(&option);
    QRect handle =
        style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
    const QPointF position = event->position();
    if (event->button() != Qt::LeftButton || handle.contains(position.toPoint())) {
        QSlider::mousePressEvent(event);
        return;
    }
    // The handle to the page where the mouse is, quietly: the drag started
    // below reports it.
    const QRect groove =
        style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, this);
    const int span = std::max(1, groove.width() - handle.width());
    const int x = position.toPoint().x() - groove.x() - handle.width() / 2;
    {
        const QSignalBlocker blocker(this);
        setValue(QStyle::sliderValueFromPosition(minimum(), maximum(), std::clamp(x, 0, span), span,
                                                 option.upsideDown));
    }
    // Pressed on the handle where it is now: with few pages it cannot be
    // right under the mouse, and a press beside it would only step a page.
    initStyleOption(&option);
    handle = style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
    const QPointF offset = QPointF(handle.center()) - position;
    QMouseEvent press(event->type(), position + offset, event->scenePosition() + offset,
                      event->globalPosition() + offset, event->button(), event->buttons(),
                      event->modifiers(), event->pointingDevice());
    QSlider::mousePressEvent(&press);
    event->setAccepted(press.isAccepted());
}

void PageSlider::wheelEvent(QWheelEvent* event)
{
    // A page for each step, as over the page; a touchpad's small steps add up
    // to one. While it is dragged, the drag says where to go.
    event->accept();
    if (isSliderDown()) {
        return;
    }
    wheel_delta_ += event->angleDelta().y();
    const int steps = wheel_delta_ / QWheelEvent::DefaultDeltasPerStep;
    wheel_delta_ -= steps * QWheelEvent::DefaultDeltasPerStep;
    if (steps != 0) {
        emit PagesTurned(-steps);  // towards the user (negative) is on
    }
}

}  // namespace tsuzuku
