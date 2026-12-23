#include "ui/PageSlider.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#include "ui/Appearance.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// Pages the PageDown and PageUp keys move the handle by.
constexpr int kKeyboardPageStep = 10;
// Digits of a page number: more would not fit an int.
constexpr int kMaxTypedDigits = 9;

// The keys the keyboard's operation takes (StartKeyboard()), without
// modifiers but those of the number pad; digits with Shift too, as some
// layouts type them (AZERTY).
bool IsKeyboardKey(const QKeyEvent& key)
{
    const Qt::KeyboardModifiers modifiers = key.modifiers() & ~Qt::KeypadModifier;
    if (key.key() >= Qt::Key_0 && key.key() <= Qt::Key_9) {
        return modifiers == Qt::NoModifier || modifiers == Qt::ShiftModifier;
    }
    if (modifiers != Qt::NoModifier) {
        return false;
    }
    switch (key.key()) {
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_PageUp:
        case Qt::Key_PageDown:
        case Qt::Key_Home:
        case Qt::Key_End:
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Escape:
        case Qt::Key_Backspace:
            return true;
        default:
            return false;
    }
}

}  // namespace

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

bool PageSlider::StartKeyboard()
{
    if (keyboard_ || isSliderDown() || !isEnabled() || !isVisible()) {
        return false;
    }
    keyboard_ = true;
    typed_.clear();
    focus_before_ = window()->focusWidget();
    setFocus(Qt::OtherFocusReason);
    update();
    // Started unless the focus left it at once, which cancels (M23).
    return keyboard_;
}

void PageSlider::AcceptKeyboard(int position)
{
    if (!keyboard_) {
        return;
    }
    MoveTo(position);
    const int accepted = sliderPosition();
    EndKeyboard();
    emit KeyboardAccepted(accepted);
}

void PageSlider::CancelKeyboard()
{
    if (!keyboard_) {
        return;
    }
    EndKeyboard();
    setSliderPosition(value());
    emit KeyboardCanceled();
}

void PageSlider::Cancel()
{
    CancelDrag();
    CancelKeyboard();
}

void PageSlider::EndKeyboard()
{
    keyboard_ = false;
    typed_.clear();
    update();
    // The focus back where it was. When another window took it, there once
    // this one is active again: Qt gives it to the window's last focus.
    if (hasFocus() || window()->focusWidget() == this) {
        GiveFocusBack();
    }
}

void PageSlider::GiveFocusBack()
{
    if (focus_before_ != nullptr && focus_before_ != this && focus_before_->isVisible() &&
        focus_before_->isEnabled()) {
        focus_before_->setFocus(Qt::OtherFocusReason);
    } else {
        clearFocus();
    }
}

void PageSlider::MoveTo(int position)
{
    setSliderPosition(std::clamp(position, minimum(), maximum()));  // not the value
    emit KeyboardMoved(sliderPosition());
}

bool PageSlider::event(QEvent* event)
{
    if (keyboard_) {
        // Its keys before the shortcuts that have them: digits switch the
        // modes.
        if (event->type() == QEvent::ShortcutOverride &&
            IsKeyboardKey(*static_cast<QKeyEvent*>(event))) {
            event->accept();
            return true;
        }
        // Every key to keyPressEvent(): Tab too, which would pass the focus on.
        if (event->type() == QEvent::KeyPress) {
            keyPressEvent(static_cast<QKeyEvent*>(event));
            return true;
        }
    }
    return QSlider::event(event);
}

void PageSlider::keyPressEvent(QKeyEvent* event)
{
    if (!keyboard_) {
        QSlider::keyPressEvent(event);
        return;
    }
    event->accept();  // other keys do nothing meanwhile
    if (!IsKeyboardKey(*event)) {
        return;
    }
    const int key = event->key();
    if (key >= Qt::Key_0 && key <= Qt::Key_9) {
        if (typed_.isEmpty()) {
            position_before_typing_ = sliderPosition();
        }
        if (typed_.size() < kMaxTypedDigits) {
            typed_ += QChar(u'0' + (key - Qt::Key_0));
        }
        MoveTo(position_of_page_ ? position_of_page_(typed_.toInt()) : typed_.toInt());
        return;
    }
    if (key == Qt::Key_Backspace) {
        if (!typed_.isEmpty()) {
            typed_.chop(1);
            // No digits left: as if none had been typed.
            MoveTo(typed_.isEmpty()    ? position_before_typing_
                   : position_of_page_ ? position_of_page_(typed_.toInt())
                                       : typed_.toInt());
        }
        return;
    }
    typed_.clear();  // a number typed after this is a new one
    switch (key) {
        case Qt::Key_Right:
            MoveTo(sliderPosition() + 1);
            break;
        case Qt::Key_Left:
            MoveTo(sliderPosition() - 1);
            break;
        case Qt::Key_PageDown:
            MoveTo(sliderPosition() + kKeyboardPageStep);
            break;
        case Qt::Key_PageUp:
            MoveTo(sliderPosition() - kKeyboardPageStep);
            break;
        case Qt::Key_End:
            MoveTo(maximum());
            break;
        case Qt::Key_Home:
            MoveTo(minimum());
            break;
        case Qt::Key_Return:
        case Qt::Key_Enter: {
            const int position = sliderPosition();
            EndKeyboard();
            emit KeyboardAccepted(position);
            break;
        }
        case Qt::Key_Escape:
            CancelKeyboard();
            break;
        default:
            break;
    }
}

void PageSlider::focusInEvent(QFocusEvent* event)
{
    QSlider::focusInEvent(event);
    // Only the keys give it the focus. Given back after them (the menu bar,
    // which took it from the slider, left with Esc): the page's again.
    if (!keyboard_) {
        GiveFocusBack();
    }
}

void PageSlider::focusOutEvent(QFocusEvent* event)
{
    QSlider::focusOutEvent(event);
    CancelKeyboard();  // a click elsewhere, another window
}

void PageSlider::hideEvent(QHideEvent* event)
{
    // Hidden with its bar (auto-hidden again, the thumbnail mode): the focus
    // goes back before Qt passes it on to the next widget in the window.
    CancelKeyboard();
    QSlider::hideEvent(event);
}

void PageSlider::paintEvent(QPaintEvent* event)
{
    QSlider::paintEvent(event);
    if (!keyboard_) {
        return;
    }
    // The keyboard operates it: a frame of the accent's color around the
    // handle (docs/milestones/M9.5-keyboard.md, 圖 1).
    QStyleOptionSlider option;
    initStyleOption(&option);
    const QRect handle =
        style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(CurrentTheme().accent, 2));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(QRectF(handle).adjusted(1, 1, -1, -1), 3, 3);
}

void PageSlider::mousePressEvent(QMouseEvent* event)
{
    // The mouse takes over from the keyboard: the drag below goes on as any.
    CancelKeyboard();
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
    if (isSliderDown() || keyboard_) {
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
