#include "core/PageGeometry.h"

#include <algorithm>
#include <cmath>

namespace tsuzuku {

static_assert(PageGeometry::kMinScale == PageGeometry::kZoomStepPercents.front() / 100.0);
static_assert(PageGeometry::kMaxScale == PageGeometry::kZoomStepPercents.back() / 100.0);

namespace {

// A zoom step this close to a scale, relative to it, counts as the scale
// itself.
constexpr double kStepTolerance = 0.01;

// The longest side the scaled page may have, far beyond any screen: a page of
// one pixel by a million fitted to a wide window would overflow an int.
constexpr double kMaxScaledLength = 1 << 30;

constexpr double ScaleOf(int percent)
{
    return percent / 100.0;
}

// The edge an axis of the page is scrolled to.
enum class Edge { None, Start, End };

// The edge scroll is at; none when the axis does not scroll.
Edge EdgeOf(double scroll, double max_scroll)
{
    if (max_scroll <= 0) {
        return Edge::None;
    }
    if (scroll <= 0) {
        return Edge::Start;
    }
    if (scroll >= max_scroll) {
        return Edge::End;
    }
    return Edge::None;
}

// scroll, moved back to edge.
double KeepEdge(double scroll, double max_scroll, Edge edge)
{
    switch (edge) {
        case Edge::Start:
            return 0.0;
        case Edge::End:
            return max_scroll;
        case Edge::None:
            break;
    }
    return scroll;
}

}  // namespace

double PageGeometry::NextZoomStep(double scale)
{
    for (const int percent : kZoomStepPercents) {
        if (ScaleOf(percent) > scale * (1.0 + kStepTolerance)) {
            return ScaleOf(percent);
        }
    }
    return scale;
}

double PageGeometry::PreviousZoomStep(double scale)
{
    for (auto it = kZoomStepPercents.rbegin(); it != kZoomStepPercents.rend(); ++it) {
        if (ScaleOf(*it) < scale * (1.0 - kStepTolerance)) {
            return ScaleOf(*it);
        }
    }
    return scale;
}

QSize PageGeometry::Rotated(QSize size, int quarter_turns)
{
    return quarter_turns % 2 != 0 ? size.transposed() : size;
}

QRect PageGeometry::Rotated(const QRect& rect, QSize size, int quarter_turns)
{
    // A point (x, y) of a w x h image turned a quarter clockwise is at
    // (h - y, x), and its pixel edges with it.
    const int w = size.width();
    const int h = size.height();
    switch ((quarter_turns % 4 + 4) % 4) {
        case 1:
            return QRect(h - rect.y() - rect.height(), rect.x(), rect.height(), rect.width());
        case 2:
            return QRect(w - rect.x() - rect.width(), h - rect.y() - rect.height(), rect.width(),
                         rect.height());
        case 3:
            return QRect(rect.y(), w - rect.x() - rect.width(), rect.height(), rect.width());
        default:
            return rect;
    }
}

void PageGeometry::SetViewport(QSize size, qreal device_pixel_ratio)
{
    size = size.expandedTo(QSize(0, 0));
    if (!(device_pixel_ratio > 0)) {
        device_pixel_ratio = 1.0;
    }
    if (size == viewport_ && qFuzzyCompare(device_pixel_ratio, device_pixel_ratio_)) {
        return;
    }
    if (!HasPage()) {
        viewport_ = size;
        device_pixel_ratio_ = device_pixel_ratio;
        UpdateScale();
        return;
    }

    // Where the page is: the point at the centre, and the edges it is at.
    const QPointF fraction = GetFractionAt(GetViewportCentre());
    const QPointF old_max_scroll = GetMaxScroll();
    const Edge edge_x = EdgeOf(scroll_.x(), old_max_scroll.x());
    const Edge edge_y = EdgeOf(scroll_.y(), old_max_scroll.y());

    viewport_ = size;
    device_pixel_ratio_ = device_pixel_ratio;
    UpdateScale();
    PlaceFractionAt(fraction, GetViewportCentre());
    const QPointF max_scroll = GetMaxScroll();
    scroll_ = QPointF(KeepEdge(scroll_.x(), max_scroll.x(), edge_x),
                      KeepEdge(scroll_.y(), max_scroll.y(), edge_y));
}

void PageGeometry::SetPage(QSize image_size)
{
    image_size_ = image_size.isEmpty() ? QSize() : image_size;
    rotation_ = 0;
    manual_ = false;
    UpdateScale();
    ScrollToStart();
}

void PageGeometry::SetDisplayMode(DisplayMode mode)
{
    mode_ = mode;
    manual_ = false;
    UpdateScale();
    ScrollToStart();
}

void PageGeometry::SetReadingDirection(ReadingDirection direction)
{
    direction_ = direction;
}

void PageGeometry::Rotate(int quarter_turns)
{
    const int turns = (quarter_turns % 4 + 4) % 4;  // clockwise
    if (!HasPage() || turns == 0) {
        return;
    }
    QPointF fraction = GetFractionAt(GetViewportCentre());
    for (int i = 0; i < turns; ++i) {
        // A quarter turn clockwise takes the point at (u, v) of the page to
        // (1 - v, u) of the turned page.
        fraction = QPointF(1.0 - fraction.y(), fraction.x());
    }
    rotation_ = (rotation_ + turns) % 4;
    UpdateScale();
    PlaceFractionAt(fraction, GetViewportCentre());
}

void PageGeometry::ZoomTo(double scale, QPointF anchor)
{
    if (!HasPage()) {
        return;
    }
    const QPointF fraction = GetFractionAt(anchor);
    manual_ = true;
    scale_ = std::clamp(scale, kMinScale, kMaxScale);
    PlaceFractionAt(fraction, anchor);
}

void PageGeometry::ZoomIn(QPointF anchor)
{
    const double next = NextZoomStep(scale_);
    if (next > scale_) {
        ZoomTo(next, anchor);
    }
}

void PageGeometry::ZoomOut(QPointF anchor)
{
    const double previous = PreviousZoomStep(scale_);
    if (previous < scale_) {
        ZoomTo(previous, anchor);
    }
}

void PageGeometry::ScrollToStart()
{
    const QPointF max_scroll = GetMaxScroll();
    scroll_ = QPointF(direction_ == ReadingDirection::RightToLeft ? max_scroll.x() : 0.0, 0.0);
}

void PageGeometry::SetScroll(QPointF scroll)
{
    const QPointF max_scroll = GetMaxScroll();
    scroll_ = QPointF(std::clamp(scroll.x(), 0.0, max_scroll.x()),
                      std::clamp(scroll.y(), 0.0, max_scroll.y()));
}

QSize PageGeometry::GetScaledSize() const
{
    if (!HasPage()) {
        return {};
    }
    const QSize page = Rotated(image_size_, rotation_);
    const auto scaled = [this](int length) {
        return std::max(1,
                        static_cast<int>(std::lround(std::min(length * scale_, kMaxScaledLength))));
    };
    return QSize(scaled(page.width()), scaled(page.height()));
}

QSizeF PageGeometry::GetPageSize() const
{
    if (!HasPage()) {
        return {};
    }
    return QSizeF(GetScaledSize()) / device_pixel_ratio_;
}

QRectF PageGeometry::GetPageRect() const
{
    if (!HasPage()) {
        return {};
    }
    const QSizeF page(GetScaledSize());
    const QSizeF viewport = GetPhysicalViewport();
    // On whole physical pixels, so that the image scaled to GetScaledSize()
    // is drawn 1:1.
    const auto place = [this](double page_length, double viewport_length, double scroll) {
        const double physical = page_length <= viewport_length
                                    ? std::floor((viewport_length - page_length) / 2)
                                    : -std::round(scroll * device_pixel_ratio_);
        return physical / device_pixel_ratio_;
    };
    return QRectF(place(page.width(), viewport.width(), scroll_.x()),
                  place(page.height(), viewport.height(), scroll_.y()),
                  page.width() / device_pixel_ratio_, page.height() / device_pixel_ratio_);
}

QRect PageGeometry::GetPartInView(double margin) const
{
    const QSizeF viewport = GetPhysicalViewport();
    if (!HasPage() || viewport.isEmpty()) {
        return QRect();
    }
    // The page's top left in the viewport is on a whole physical pixel.
    const QPointF top_left = GetPageRect().topLeft() * device_pixel_ratio_;
    const double left = -std::round(top_left.x()) - viewport.width() * margin;
    const double top = -std::round(top_left.y()) - viewport.height() * margin;
    const double right = left + viewport.width() * (1 + 2 * margin);
    const double bottom = top + viewport.height() * (1 + 2 * margin);
    const QRect part(
        QPoint(static_cast<int>(std::floor(left)), static_cast<int>(std::floor(top))),
        QPoint(static_cast<int>(std::ceil(right)) - 1, static_cast<int>(std::ceil(bottom)) - 1));
    return part.intersected(QRect(QPoint(0, 0), GetScaledSize()));
}

QPointF PageGeometry::GetMaxScroll() const
{
    if (!HasPage()) {
        return {};
    }
    const QSizeF page(GetScaledSize());
    const QSizeF viewport = GetPhysicalViewport();
    return QPointF(std::max(0.0, page.width() - viewport.width()) / device_pixel_ratio_,
                   std::max(0.0, page.height() - viewport.height()) / device_pixel_ratio_);
}

QSizeF PageGeometry::GetPhysicalViewport() const
{
    // The tolerance keeps a product like 700 × 1.15 = 804.999... at 805.
    constexpr double kTolerance = 1e-6;
    return QSizeF(std::floor(viewport_.width() * device_pixel_ratio_ + kTolerance),
                  std::floor(viewport_.height() * device_pixel_ratio_ + kTolerance));
}

double PageGeometry::GetFitScale() const
{
    const QSize page = Rotated(image_size_, rotation_);
    const QSizeF viewport = GetPhysicalViewport();
    if (page.isEmpty() || viewport.isEmpty()) {
        return 1.0;
    }
    const double width_scale = viewport.width() / page.width();
    const double height_scale = viewport.height() / page.height();
    switch (mode_) {
        case DisplayMode::OriginalSize:
            return 1.0;
        case DisplayMode::FitWidth:
            return width_scale;
        case DisplayMode::FitHeight:
            return height_scale;
        case DisplayMode::FitWindow:
            return std::min(width_scale, height_scale);
    }
    return 1.0;
}

void PageGeometry::UpdateScale()
{
    if (!manual_) {
        scale_ = GetFitScale();
    }
}

QPointF PageGeometry::GetViewportCentre() const
{
    return QPointF(viewport_.width() / 2.0, viewport_.height() / 2.0);
}

QPointF PageGeometry::GetOrigin() const
{
    const QSizeF page(GetScaledSize());
    const QSizeF viewport = GetPhysicalViewport();
    const auto origin = [this](double page_length, double viewport_length, double scroll) {
        return page_length <= viewport_length
                   ? (viewport_length - page_length) / 2 / device_pixel_ratio_
                   : -scroll;
    };
    return QPointF(origin(page.width(), viewport.width(), scroll_.x()),
                   origin(page.height(), viewport.height(), scroll_.y()));
}

QPointF PageGeometry::GetFractionAt(QPointF point) const
{
    const QSizeF size = GetPageSize();
    if (size.isEmpty()) {
        return QPointF(0.5, 0.5);
    }
    const QPointF origin = GetOrigin();
    return QPointF((point.x() - origin.x()) / size.width(),
                   (point.y() - origin.y()) / size.height());
}

void PageGeometry::PlaceFractionAt(QPointF fraction, QPointF point)
{
    const QSizeF size = GetPageSize();
    SetScroll(
        QPointF(fraction.x() * size.width() - point.x(), fraction.y() * size.height() - point.y()));
}

}  // namespace tsuzuku
