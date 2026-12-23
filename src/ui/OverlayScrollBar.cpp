#include "ui/OverlayScrollBar.h"

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#include "ui/Appearance.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// The strip it is: the wide bar and its insets.
constexpr int kThickness = OverlayScrollBar::kWideWidth + 2 * OverlayScrollBar::kInset;

// The colours (M29-16, as the mock-ups the owner chose): the bar, a little
// more opaque when wide; its edge; the track under the wide bar.
QColor KnobColor(bool dark, bool wide)
{
    return dark ? QColor(205, 205, 205, wide ? 175 : 150) : QColor(60, 60, 60, wide ? 170 : 140);
}

QColor EdgeColor(bool dark)
{
    return dark ? QColor(0, 0, 0, 120) : QColor(255, 255, 255, 150);
}

QColor TrackColor(bool dark)
{
    return dark ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 24);
}

}  // namespace

OverlayScrollBar::OverlayScrollBar(Qt::Orientation orientation, QWidget* content, QWidget* parent)
    : QWidget(parent), orientation_(orientation), content_(content)
{
    setObjectName(orientation == Qt::Vertical ? QStringLiteral("overlayVerticalScrollBar")
                                              : QStringLiteral("overlayHorizontalScrollBar"));
    // The mouse the content's until it comes over the strip (eventFilter());
    // the content's own cursor not over the bar.
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setCursor(Qt::ArrowCursor);
    setFocusPolicy(Qt::NoFocus);
    fade_delay_.setSingleShot(true);
    fade_delay_.setInterval(kFadeDelayMs);
    connect(&fade_delay_, &QTimer::timeout, this, [this] {
        fade_.stop();
        fade_.setStartValue(opacity_);
        fade_.setEndValue(0.0);
        fade_.start();
    });
    fade_.setDuration(kFadeMs);
    connect(&fade_, &QVariantAnimation::valueChanged, this,
            [this](const QVariant& value) { SetOpacity(value.toDouble()); });
    if (content_ != nullptr) {
        content_->installEventFilter(this);
        content_->setMouseTracking(true);  // its moves without a button too
    }
    hide();
}

void OverlayScrollBar::SetRange(double maximum, double page)
{
    maximum_ = std::max(0.0, maximum);
    page_ = std::max(0.0, page);
    value_ = std::clamp(value_, 0.0, maximum_);
    UpdateShown();
    update();
}

void OverlayScrollBar::SetValue(double value)
{
    value = std::clamp(value, 0.0, maximum_);
    if (std::abs(value - value_) < 0.5) {
        return;  // not scrolled
    }
    value_ = value;
    ShowForAWhile();
    update();
}

double OverlayScrollBar::GetPage() const
{
    return followed_ != nullptr ? followed_->pageStep() : page_;
}

void OverlayScrollBar::Follow(QScrollBar* bar)
{
    if (followed_ != nullptr) {
        disconnect(followed_, nullptr, this, nullptr);
    }
    followed_ = bar;
    if (bar == nullptr) {
        return;
    }
    const auto range = [this] {
        SetRange(followed_->maximum() - followed_->minimum(), followed_->pageStep());
    };
    connect(bar, &QScrollBar::rangeChanged, this, range);
    connect(bar, &QScrollBar::valueChanged, this,
            [this](int value) { SetValue(value - followed_->minimum()); });
    range();
    value_ = bar->value() - bar->minimum();  // as it is: not scrolled
    update();
}

void OverlayScrollBar::SetSuppressed(bool suppressed)
{
    suppressed_ = suppressed;
    UpdateShown();
}

QRect OverlayScrollBar::GetTrackRect() const
{
    return orientation_ == Qt::Vertical ? QRect(0, kInset, width(), height() - 2 * kInset)
                                        : QRect(kInset, 0, width() - 2 * kInset, height());
}

QRectF OverlayScrollBar::GetKnobRect() const
{
    const QRect track = GetTrackRect();
    const double length_of_track = orientation_ == Qt::Vertical ? track.height() : track.width();
    const double page = GetPage();
    const double whole = maximum_ + page;
    double length = whole > 0 ? length_of_track * page / whole : length_of_track;
    length = std::clamp(length, std::min<double>(kMinKnob, length_of_track), length_of_track);
    const double travel = length_of_track - length;
    const double start = maximum_ > 0 ? travel * value_ / maximum_ : 0.0;
    const double thickness = IsWide() ? kWideWidth : kThinWidth;
    if (orientation_ == Qt::Vertical) {
        return {width() - kInset - thickness, track.top() + start, thickness, length};
    }
    return {track.left() + start, height() - kInset - thickness, length, thickness};
}

bool OverlayScrollBar::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == content_) {
        switch (event->type()) {
            case QEvent::MouseMove: {
                // Over the strip, no button held (not a drag of the content):
                // the mouse its from now on, the bar drawn wide.
                const auto* mouse = static_cast<QMouseEvent*>(event);
                if (mouse->buttons() == Qt::NoButton && isVisible() && parentWidget() != nullptr &&
                    geometry().contains(
                        content_->mapTo(parentWidget(), mouse->position().toPoint()))) {
                    TakeTheMouse();
                }
                break;
            }
            case QEvent::Move:
            case QEvent::Resize:
                Place();
                break;
            case QEvent::Show:
            case QEvent::Hide:
                UpdateShown();
                break;
            default:
                break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void OverlayScrollBar::contextMenuEvent(QContextMenuEvent* event)
{
    // The content's menu, where the mouse is over it.
    if (content_ == nullptr) {
        event->ignore();
        return;
    }
    QContextMenuEvent forwarded(event->reason(), content_->mapFromGlobal(event->globalPos()),
                                event->globalPos(), event->modifiers());
    QCoreApplication::sendEvent(content_, &forwarded);
    event->setAccepted(forwarded.isAccepted());
}

void OverlayScrollBar::enterEvent(QEnterEvent* event)
{
    QWidget::enterEvent(event);
    TakeTheMouse();
}

void OverlayScrollBar::leaveEvent(QEvent* event)
{
    QWidget::leaveEvent(event);
    hovered_ = false;
    if (!dragging_) {
        LetTheMouseThrough();
    }
    update();
}

void OverlayScrollBar::TakeTheMouse()
{
    setAttribute(Qt::WA_TransparentForMouseEvents, false);
    hovered_ = true;
    ShowForAWhile();
    update();
}

void OverlayScrollBar::LetTheMouseThrough()
{
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    if (opacity_ > 0) {
        fade_delay_.start();
    }
}

void OverlayScrollBar::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        event->ignore();  // the content's
        return;
    }
    event->accept();
    const QRectF knob = GetKnobRect();
    const double at = Along(event->position());
    const double knob_start = orientation_ == Qt::Vertical ? knob.top() : knob.left();
    const double knob_length = orientation_ == Qt::Vertical ? knob.height() : knob.width();
    dragging_ = true;
    if (at >= knob_start && at < knob_start + knob_length) {
        grab_ = at - knob_start;
    } else {
        // On the track (5-3 B): there at once, the bar's middle under the
        // mouse, dragged on from there.
        grab_ = knob_length / 2;
        Request(ValueAt(at - grab_));
    }
    ShowForAWhile();
    update();
}

void OverlayScrollBar::mouseMoveEvent(QMouseEvent* event)
{
    if (!dragging_) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    Request(ValueAt(Along(event->position()) - grab_));
}

void OverlayScrollBar::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton || !dragging_) {
        event->ignore();
        return;
    }
    dragging_ = false;
    if (!hovered_) {
        LetTheMouseThrough();  // let go outside it
    }
    update();
}

void OverlayScrollBar::wheelEvent(QWheelEvent* event)
{
    event->ignore();  // the content scrolls
}

void OverlayScrollBar::paintEvent(QPaintEvent* /*event*/)
{
    if (opacity_ <= 0) {
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(opacity_);
    const bool dark = CurrentTheme().dark;
    const bool wide = IsWide();
    const QRectF knob = GetKnobRect();
    const double radius = (orientation_ == Qt::Vertical ? knob.width() : knob.height()) / 2;
    if (wide) {
        const QRect track = GetTrackRect();
        const QRectF lane = orientation_ == Qt::Vertical
                                ? QRectF(knob.left(), track.top(), knob.width(), track.height())
                                : QRectF(track.left(), knob.top(), track.width(), knob.height());
        painter.setPen(Qt::NoPen);
        painter.setBrush(TrackColor(dark));
        painter.drawRoundedRect(lane, radius, radius);
    }
    painter.setPen(QPen(EdgeColor(dark), 1));
    painter.setBrush(KnobColor(dark, wide));
    painter.drawRoundedRect(knob.adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5, radius - 0.5);
}

void OverlayScrollBar::Place()
{
    if (content_ == nullptr || parentWidget() == nullptr) {
        return;
    }
    const QRect area(content_->mapTo(parentWidget(), QPoint(0, 0)), content_->size());
    if (orientation_ == Qt::Vertical) {
        setGeometry(area.right() + 1 - kThickness, area.top(), kThickness, area.height());
    } else {
        setGeometry(area.left(), area.bottom() + 1 - kThickness, area.width(), kThickness);
    }
}

void OverlayScrollBar::UpdateShown()
{
    const bool shown = !suppressed_ && maximum_ > 0 && content_ != nullptr &&
                       content_->isVisibleTo(parentWidget());
    if (shown == isVisibleTo(parentWidget())) {
        return;
    }
    if (shown) {
        Place();
        setVisible(true);
        raise();  // over the content
    } else {
        setVisible(false);
        hovered_ = false;
        dragging_ = false;
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        fade_delay_.stop();
        fade_.stop();
        opacity_ = 0;
    }
}

void OverlayScrollBar::ShowForAWhile()
{
    if (!isVisibleTo(parentWidget())) {
        return;
    }
    fade_.stop();
    SetOpacity(1.0);
    if (hovered_ || dragging_) {
        fade_delay_.stop();
    } else {
        fade_delay_.start();
    }
}

void OverlayScrollBar::SetOpacity(double opacity)
{
    if (opacity == opacity_) {
        return;
    }
    opacity_ = opacity;
    update();
}

double OverlayScrollBar::Along(const QPointF& pos) const
{
    return orientation_ == Qt::Vertical ? pos.y() : pos.x();
}

double OverlayScrollBar::ValueAt(double start) const
{
    const QRect track = GetTrackRect();
    const QRectF knob = GetKnobRect();
    const double track_start = orientation_ == Qt::Vertical ? track.top() : track.left();
    const double travel = orientation_ == Qt::Vertical ? track.height() - knob.height()
                                                       : track.width() - knob.width();
    if (travel <= 0 || maximum_ <= 0) {
        return 0;
    }
    return std::clamp((start - track_start) / travel * maximum_, 0.0, maximum_);
}

void OverlayScrollBar::Request(double value)
{
    emit ValueRequested(value);
    if (followed_ != nullptr) {
        followed_->setValue(followed_->minimum() + static_cast<int>(std::lround(value)));
    }
}

}  // namespace tsuzuku
