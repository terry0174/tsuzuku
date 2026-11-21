#include "ui/BufferingIndicator.h"

#include <QEvent>
#include <QPainter>
#include <QPen>

#include "ui/Appearance.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

constexpr int kSize = 40;     // logical pixels, square
constexpr int kMargin = 12;   // from the edges of the view, as the toasts
constexpr qreal kRadius = 6;  // of the corners, as the toasts
constexpr int kArcInset = 11;
constexpr int kStepMs = 50;
constexpr int kStepDegrees = 30;

}  // namespace

BufferingIndicator::BufferingIndicator(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("bufferingIndicator"));
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFixedSize(kSize, kSize);
    timer_.setInterval(kStepMs);
    connect(&timer_, &QTimer::timeout, this, [this] {
        angle_ = (angle_ + kStepDegrees) % 360;
        update();
    });
    parent->installEventFilter(this);
    hide();
}

void BufferingIndicator::SetShown(bool shown)
{
    if (shown) {
        Place();
        raise();
        show();
        timer_.start();
    } else {
        timer_.stop();
        hide();
    }
}

bool BufferingIndicator::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize) {
        Place();
    }
    return QWidget::eventFilter(watched, event);
}

void BufferingIndicator::paintEvent(QPaintEvent* /*event*/)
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

void BufferingIndicator::Place()
{
    if (parentWidget() != nullptr) {
        move(kMargin, parentWidget()->height() - height() - kMargin);
    }
}

}  // namespace tsuzuku
