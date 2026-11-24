#include "ui/LoadingIndicator.h"

#include <QEvent>
#include <QPainter>
#include <QPen>

#include "ui/Appearance.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

constexpr int kSize = 40;     // logical pixels, square
constexpr int kMargin = 12;   // from the edges of the content, as the toasts
constexpr qreal kRadius = 6;  // of the corners, as the toasts
constexpr int kArcInset = 11;
constexpr int kStepMs = 50;
constexpr int kStepDegrees = 30;

}  // namespace

LoadingIndicator::LoadingIndicator(QWidget* content)
    : QWidget(content->parentWidget()), content_(content)
{
    setObjectName(QStringLiteral("loadingIndicator"));
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFixedSize(kSize, kSize);
    delay_.setSingleShot(true);
    delay_.setInterval(kDelayMs);
    // As long as asked on every platform: a coarse timer (the default) may
    // end 5 % early on macOS and Linux.
    delay_.setTimerType(Qt::PreciseTimer);
    connect(&delay_, &QTimer::timeout, this, [this] { SetShown(IsWaiting()); });
    idle_.setSingleShot(true);
    idle_.setInterval(0);
    connect(&idle_, &QTimer::timeout, this, [this] {
        if (!IsWaiting()) {
            delay_.stop();
            SetShown(false);
        }
    });
    turn_.setInterval(kStepMs);
    connect(&turn_, &QTimer::timeout, this, [this] {
        angle_ = (angle_ + kStepDegrees) % 360;
        update();
    });
    content->installEventFilter(this);
    hide();
}

void LoadingIndicator::SetWaiting(Wait wait, bool waiting)
{
    if (!waiting) {
        waits_ &= ~Bit(wait);
        if (!IsWaiting()) {
            idle_.start();
        }
        return;
    }
    waits_ |= Bit(wait);
    idle_.stop();  // one wait handed to another: still waited for
    if (wait == Wait::Animation) {
        SetShown(true);  // it has waited its 0.2 s already
    } else if (!shown_ && !delay_.isActive()) {
        delay_.start();  // the time counts from the first wait
    }
}

void LoadingIndicator::SetShown(bool shown)
{
    if (shown == shown_) {
        return;
    }
    shown_ = shown;
    if (shown) {
        delay_.stop();
        Place();
        raise();  // over the content and what covers it (FrozenView)
        show();
        turn_.start();
    } else {
        turn_.stop();
        hide();
    }
}

bool LoadingIndicator::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == content_ && (event->type() == QEvent::Resize || event->type() == QEvent::Move)) {
        Place();
    }
    return QWidget::eventFilter(watched, event);
}

void LoadingIndicator::paintEvent(QPaintEvent* /*event*/)
{
    const ThemeColors& colors = CurrentTheme();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(colors.tooltip_border, 1));
    painter.setBrush(colors.tooltip_background);
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
    QPen arc(colors.text, 3);
    arc.setCapStyle(Qt::RoundCap);
    painter.setPen(arc);
    painter.setBrush(Qt::NoBrush);
    // Three quarters of a circle, turning clockwise (Qt counts anticlockwise,
    // in sixteenths of a degree).
    painter.drawArc(QRectF(rect()).adjusted(kArcInset, kArcInset, -kArcInset, -kArcInset),
                    -angle_ * 16, 270 * 16);
}

void LoadingIndicator::Place()
{
    if (content_ != nullptr) {
        const QRect area = content_->geometry();
        move(area.left() + kMargin, area.bottom() + 1 - height() - kMargin);
    }
}

}  // namespace tsuzuku
