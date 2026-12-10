#include "ui/DirectionPicture.h"

#include <QColor>
#include <QLinearGradient>
#include <QPainter>
#include <QPen>
#include <QPolygonF>

#include <algorithm>
#include <cmath>

#include "ui/Appearance.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// The picture's height in lines of the font: the two pictures fit in the
// room the preview mode tab had below its settings at the system's font,
// the dialog as large as before (圖 2).
constexpr qreal kLines = 3.6;
// A page's width to its height, as a manga's (B6: 128 × 182 mm).
constexpr qreal kPageAspect = 0.7;
// Where the point of the arrow's head is, past the end of the line or the
// arc, of the head's length: the end hidden under the head.
constexpr qreal kHeadOverlap = 0.6;

// color at alpha: over what is behind the picture, which the style may draw
// in a colour of its own (Windows 11's tab pages, lighter in the dark theme).
QColor Translucent(QColor color, float alpha)
{
    color.setAlphaF(alpha);
    return color;
}

}  // namespace

DirectionPicture::DirectionPicture(Kind kind, QWidget* parent) : QWidget(parent), kind_(kind)
{
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void DirectionPicture::SetLeftToRight(bool left_to_right)
{
    if (left_to_right != left_to_right_) {
        left_to_right_ = left_to_right;
        update();
    }
}

QSize DirectionPicture::sizeHint() const
{
    const int height = qRound(fontMetrics().height() * kLines);
    return {2 * qRound((height - 1) * kPageAspect) + 1, height};
}

QRectF DirectionPicture::GetPage(bool left) const
{
    // From the left edge, as the setting above it; the half pixels put the
    // 1-pixel frame on whole pixels.
    const qreal height = this->height() - 1.0;
    const qreal width = std::round(height * kPageAspect);
    return {left ? 0.5 : 0.5 + width, 0.5, width, height};
}

QPointF DirectionPicture::GetStart() const
{
    return GetPath().pointAtPercent(0.0);
}

QPointF DirectionPicture::GetEnd() const
{
    // Both end going down.
    return GetPath().currentPosition() + QPointF(0.0, GetHeadLength() * kHeadOverlap);
}

qreal DirectionPicture::GetLineWidth() const
{
    return std::max(1.5, height() / 24.0);
}

qreal DirectionPicture::GetHeadLength() const
{
    return GetLineWidth() * 2.6;
}

QPainterPath DirectionPicture::GetPath() const
{
    const QRectF first = GetPage(left_to_right_);  // read first, or turned
    const QRectF other = GetPage(!left_to_right_);
    QPainterPath path;
    if (kind_ == Kind::Reading) {
        const qreal top = first.top() + first.height() * 0.2;
        const qreal bottom = first.top() + first.height() * 0.8;
        path.moveTo(first.center().x(), top);
        path.lineTo(first.center().x(), bottom);
        path.lineTo(other.center().x(), top);
        path.lineTo(other.center().x(), bottom - GetHeadLength() * kHeadOverlap);
    } else {
        // Half a circle over the spine, from the middle of the page turned
        // to the other's, ending downwards.
        const qreal radius = first.width() * 0.52;
        const QPointF center(GetPage(true).right(), first.top() + first.height() * 0.6);
        const QRectF circle(center.x() - radius, center.y() - radius, 2 * radius, 2 * radius);
        const qreal start = left_to_right_ ? 180.0 : 0.0;
        path.arcMoveTo(circle, start);
        path.arcTo(circle, start, left_to_right_ ? -180.0 : 180.0);
    }
    return path;
}

void DirectionPicture::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const ThemeColors& theme = CurrentTheme();
    const QRectF left = GetPage(true);
    const QRectF book = left.united(GetPage(false));
    const qreal spine = left.right();

    // The pages, of the colour behind them, framed lighter than the
    // secondary text. The page turned has its outer corner at the bottom
    // folded up: cut from the pages, its back on the page.
    QPainterPath pages;
    const qreal corner_radius = left.width() * 0.07;
    pages.addRoundedRect(book, corner_radius, corner_radius);
    QPolygonF flap;
    if (kind_ == Kind::PageTurn) {
        const QRectF turned = GetPage(left_to_right_);
        const QPointF corner = left_to_right_ ? turned.bottomLeft() : turned.bottomRight();
        const qreal inwards = left_to_right_ ? 1.0 : -1.0;
        const qreal fold = turned.width() * 0.3;
        const QPointF along = corner + QPointF(inwards * fold, 0.0);
        const QPointF up = corner + QPointF(0.0, -fold);
        QPainterPath cut;  // what is past the fold, outside the pages too
        cut.addPolygon(QPolygonF{up, corner + QPointF(-inwards * fold, -fold),
                                 corner + QPointF(-inwards * fold, fold),
                                 along + QPointF(0.0, fold), along});
        cut.closeSubpath();
        pages = pages.subtracted(cut);
        flap = QPolygonF{along, up, corner + QPointF(inwards * fold, -fold)};
    }
    // Translucent: each line drawn once, not darker where two would meet.
    const QPen frame(Translucent(theme.text_secondary, 0.45F), 1.0, Qt::SolidLine, Qt::FlatCap,
                     Qt::RoundJoin);
    painter.setPen(frame);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(pages);

    // The pages bent into the spine: a shade along it, and the spine
    // between the frame's top and bottom.
    const qreal shade_width = left.width() * 0.25;
    QColor shade(Qt::black);
    shade.setAlphaF(theme.dark ? 0.35F : 0.09F);
    QColor clear = shade;
    clear.setAlpha(0);
    QLinearGradient gradient(spine - shade_width, 0.0, spine + shade_width, 0.0);
    gradient.setColorAt(0.0, clear);
    gradient.setColorAt(0.5, shade);
    gradient.setColorAt(1.0, clear);
    painter.fillRect(
        QRectF(spine - shade_width, book.top() + 0.5, 2 * shade_width, book.height() - 1.0),
        gradient);
    painter.drawLine(QPointF(spine, book.top() + 0.5), QPointF(spine, book.bottom() - 0.5));
    if (!flap.isEmpty()) {
        // Its fold is the pages' frame.
        painter.setPen(Qt::NoPen);
        painter.setBrush(Translucent(theme.text_secondary, 0.15F));
        painter.drawPolygon(flap);
        painter.setPen(frame);
        painter.drawPolyline(QPolygonF{flap.at(1), flap.at(2), flap.at(0)});
    }

    // The line or the arc, from a dot to an arrow, in the links' colour: the
    // accent's, lighter in the dark theme to stand out on the pages.
    const qreal line = GetLineWidth();
    const QPainterPath path = GetPath();
    painter.setPen(QPen(theme.link, line, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(path);
    painter.setPen(Qt::NoPen);
    painter.setBrush(theme.link);
    painter.drawEllipse(path.pointAtPercent(0.0), line * 1.15, line * 1.15);
    const QPointF point = GetEnd();
    const qreal length = GetHeadLength();
    const qreal half = line * 1.6;
    painter.setPen(QPen(theme.link, line * 0.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPolygon(
        QPolygonF{point, point + QPointF(-half, -length), point + QPointF(half, -length)});
}

}  // namespace tsuzuku
