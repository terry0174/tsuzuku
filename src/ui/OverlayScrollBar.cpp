#include "ui/OverlayScrollBar.h"

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointingDevice>
#include <QScrollBar>
#include <QWheelEvent>

#include <QList>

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
    // The dark theme's light bar over a white page: seen by its edge, dark
    // enough there (docs/milestones/M30-startup-history.md, M30-06).
    return dark ? QColor(0, 0, 0, 180) : QColor(255, 255, 255, 150);
}

QColor TrackColor(bool dark)
{
    return dark ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 24);
}

// Every bar: whether one is in use (IsAnyInUse()), the moves they watch.
QList<OverlayScrollBar*>& AllBars()
{
    static QList<OverlayScrollBar*> bars;
    return bars;
}

}  // namespace

// The moves of the mouse, for the whole application: those over a scroll
// area's page reach no filter on its viewport (the page covers it, and Qt
// drops a move with no button where the widget does not track the mouse);
// and a bar under the mouse lets go once the mouse moves over anything else
// (code review of M30). One for every bar.
class OverlayMouseWatch : public QObject {
public:
    static void Install()
    {
        static OverlayMouseWatch* watch = nullptr;
        if (watch == nullptr && QCoreApplication::instance() != nullptr) {
            watch = new OverlayMouseWatch;
            watch->setParent(QCoreApplication::instance());
            QCoreApplication::instance()->installEventFilter(watch);
        }
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::MouseMove) {
            if (auto* receiver = qobject_cast<QWidget*>(watched)) {
                const auto* mouse = static_cast<QMouseEvent*>(event);
                for (OverlayScrollBar* bar : std::as_const(AllBars())) {
                    bar->OnMouseMove(receiver, mouse);
                }
            }
        }
        return false;
    }
};

OverlayScrollBar::OverlayScrollBar(Qt::Orientation orientation, QWidget* content, QWidget* parent)
    : QWidget(parent), orientation_(orientation), content_(content)
{
    setObjectName(orientation == Qt::Vertical ? QStringLiteral("overlayVerticalScrollBar")
                                              : QStringLiteral("overlayHorizontalScrollBar"));
    // The mouse the content's until it comes over the strip (eventFilter());
    // the content's own cursor not over the bar.
    setAttribute(Qt::WA_TransparentForMouseEvents);
    // Its moves without a button too: a drag whose release went elsewhere
    // ends at the next one (M30-06).
    setMouseTracking(true);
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
    AllBars().append(this);
    OverlayMouseWatch::Install();
}

OverlayScrollBar::~OverlayScrollBar()
{
    AllBars().removeOne(this);
}

bool OverlayScrollBar::IsAnyInUse(const QWidget* window)
{
    return std::any_of(AllBars().cbegin(), AllBars().cend(), [window](const OverlayScrollBar* bar) {
        return bar->IsWide() && bar->isVisible() && bar->window() == window;
    });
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
    if (quiet_ == 0) {
        ShowForAWhile();
    }
    update();
}

void OverlayScrollBar::BeginQuietChange()
{
    if (quiet_++ == 0) {
        quiet_from_ = value_;
    }
}

void OverlayScrollBar::EndQuietChange()
{
    if (quiet_ > 0 && --quiet_ == 0 && std::abs(value_ - quiet_from_) >= 0.5) {
        ShowForAWhile();  // scrolled after all
    }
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

bool OverlayScrollBar::event(QEvent* event)
{
    // Its window no longer the active one (Alt+Tab, a dialog) while dragged
    // or under the mouse: the release, the leave may not come (M30-06).
    if (event->type() == QEvent::WindowDeactivate && (dragging_ || hovered_)) {
        dragging_ = false;
        LetGo();
    }
    return QWidget::event(event);
}

bool OverlayScrollBar::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == content_) {
        switch (event->type()) {
            case QEvent::Leave:
                // The mouse gone from the content: from the strip too, unless
                // it came onto the bar (its enter comes right after, M30-06).
                if (hovered_ && !dragging_) {
                    QMetaObject::invokeMethod(
                        this,
                        [this] {
                            if (hovered_ && !dragging_ && !entered_) {
                                LetGo();
                            }
                        },
                        Qt::QueuedConnection);
                }
                break;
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
    entered_ = true;
    TakeTheMouse();
}

void OverlayScrollBar::leaveEvent(QEvent* event)
{
    QWidget::leaveEvent(event);
    entered_ = false;
    hovered_ = false;
    if (!dragging_) {
        LetTheMouseThrough();
    }
    update();
}

void OverlayScrollBar::OnMouseMove(QWidget* receiver, const QMouseEvent* event)
{
    if (receiver == this || content_ == nullptr || !isVisible() || receiver->window() != window()) {
        return;  // its own, or of another window
    }
    // The content, what is in it, or what holds it (a move the content did
    // not take goes on up to them): where the mouse is says. Anything else
    // (beside it, or over it as a floating bar): elsewhere.
    const bool about_content = receiver == content_ || content_->isAncestorOf(receiver) ||
                               receiver->isAncestorOf(content_);
    if (about_content && IsOverStrip(content_->mapFromGlobal(event->globalPosition()))) {
        // Over the strip, no button held (not a drag of the content), not
        // made from a touch (a tap on a touch screen moves the mouse there
        // first, then presses: the content's, M30-06): the mouse its from
        // now on, the bar wide.
        const QPointingDevice* device = event->pointingDevice();
        const bool touched =
            event->source() == Qt::MouseEventSynthesizedBySystem ||
            (device != nullptr && device->type() == QInputDevice::DeviceType::TouchScreen);
        if (event->buttons() == Qt::NoButton && !touched) {
            TakeTheMouse();
        }
    } else if (hovered_ && !dragging_) {
        LetGo();  // moved away before it had a move of its own (M30-06)
    }
}

void OverlayScrollBar::LetGo()
{
    hovered_ = false;
    LetTheMouseThrough();
    update();
}

bool OverlayScrollBar::IsOverStrip(const QPointF& pos) const
{
    // Not rounded: on a screen scaled 200%, the last column of pixels is at
    // width - 0.5 (M30-06).
    return isVisible() && content_ != nullptr && parentWidget() != nullptr &&
           QRectF(geometry()).contains(content_->mapTo(parentWidget(), pos));
}

void OverlayScrollBar::Forward(QMouseEvent* event)
{
    // Not on to the scroll area holding the bar, which drops them (M30-06):
    // the content's, there, and on from it as its own would go.
    event->accept();
    if (content_ == nullptr) {
        return;
    }
    const QPointF global = event->globalPosition();
    QMouseEvent forwarded(event->type(), content_->mapFromGlobal(global),
                          content_->window()->mapFromGlobal(global), global, event->button(),
                          event->buttons(), event->modifiers(), event->source(),
                          event->pointingDevice());
    forwarded.setTimestamp(event->timestamp());
    QCoreApplication::sendEvent(content_, &forwarded);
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
        forwarded_ |= event->button();
        Forward(event);  // the content's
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
    drag_start_ = at - grab_;
    drag_screen_ = ScreenAlong(event);
    ShowForAWhile();
    update();
}

void OverlayScrollBar::mouseMoveEvent(QMouseEvent* event)
{
    if (dragging_) {
        if (!event->buttons().testFlag(Qt::LeftButton)) {
            // Its release went elsewhere (a dialog came up meanwhile): no
            // longer dragged (M30-06).
            dragging_ = false;
            if (!hovered_) {
                LetTheMouseThrough();
            }
            update();
            return;
        }
        Request(ValueAt(drag_start_ + ScreenAlong(event) - drag_screen_));
        return;
    }
    if (forwarded_ != Qt::NoButton) {
        Forward(event);
        return;
    }
    event->accept();  // over it: not on to the scroll area holding it
}

void OverlayScrollBar::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && dragging_) {
        dragging_ = false;
        if (!hovered_) {
            LetTheMouseThrough();  // let go outside it
        }
        update();
        return;
    }
    // Only the release of a press it sent on: not one whose press the
    // content never had (a drag cut short by a dialog, code review).
    if (!forwarded_.testFlag(event->button())) {
        event->accept();
        return;
    }
    forwarded_ &= ~event->button();
    Forward(event);
}

void OverlayScrollBar::wheelEvent(QWheelEvent* event)
{
    // The content scrolls: sent on to it, not to the scroll area holding the
    // bar, which drops it (M30-06), and on from it as its own would go.
    event->accept();
    if (content_ == nullptr) {
        return;
    }
    const QPointF global = event->globalPosition();
    QWheelEvent forwarded(content_->mapFromGlobal(global), global, event->pixelDelta(),
                          event->angleDelta(), event->buttons(), event->modifiers(), event->phase(),
                          event->inverted(), event->source(), event->pointingDevice());
    forwarded.setTimestamp(event->timestamp());
    QCoreApplication::sendEvent(content_, &forwarded);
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
        entered_ = false;
        dragging_ = false;
        forwarded_ = Qt::NoButton;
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

double OverlayScrollBar::ScreenAlong(const QMouseEvent* event) const
{
    return Along(event->globalPosition());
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
