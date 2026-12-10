#include "core/PageGeometry.h"

#include <algorithm>
#include <cmath>
#include <utility>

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

// Where the point at fraction of a page is once the page is turned by
// quarter_turns quarters (clockwise when positive), in fractions of the
// turned page.
QPointF TurnedFraction(QPointF fraction, int quarter_turns)
{
    for (int i = 0; i < (quarter_turns % 4 + 4) % 4; ++i) {
        // A quarter turn clockwise takes the point at (u, v) of the page to
        // (1 - v, u) of the turned page.
        fraction = QPointF(1.0 - fraction.y(), fraction.x());
    }
    return fraction;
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
    Refit(size, device_pixel_ratio, shrink_only_);
}

void PageGeometry::Refit(QSize viewport, qreal device_pixel_ratio, bool shrink_only)
{
    if (!HasPage()) {
        viewport_ = viewport;
        device_pixel_ratio_ = device_pixel_ratio;
        shrink_only_ = shrink_only;
        UpdateScale();
        return;
    }

    // Where the page is: the point at the centre, and the edges it is at.
    QPointF fraction = GetFractionAt(GetViewportCentre());
    const QPointF old_max_scroll = GetMaxScroll();
    Edge edge_x = EdgeOf(scroll_.x(), old_max_scroll.x());
    Edge edge_y = EdgeOf(scroll_.y(), old_max_scroll.y());

    viewport_ = viewport;
    device_pixel_ratio_ = device_pixel_ratio;
    shrink_only_ = shrink_only;
    // Turned automatically another way: the point at the centre stays, as
    // Rotate() keeps it; the edges it was at are other sides of it now.
    if (const int rotation = GetJudgedRotation(); rotation != rotation_) {
        fraction = TurnedFraction(fraction, rotation - rotation_);
        TurnMirror(rotation);
        rotation_ = rotation;
        edge_x = Edge::None;
        edge_y = Edge::None;
    }
    UpdateScale();
    PlaceFractionAt(fraction, GetViewportCentre());
    const QPointF max_scroll = GetMaxScroll();
    scroll_ = QPointF(KeepEdge(scroll_.x(), max_scroll.x(), edge_x),
                      KeepEdge(scroll_.y(), max_scroll.y(), edge_y));
}

void PageGeometry::SetPage(QSize image_size)
{
    SetPages({image_size});
}

void PageGeometry::SetPages(const QList<QSize>& image_sizes)
{
    slots_.clear();
    const QList<QSize> sizes = image_sizes.first(std::min<qsizetype>(image_sizes.size(), 2));
    if (std::any_of(sizes.cbegin(), sizes.cend(), [](QSize size) { return !size.isEmpty(); })) {
        for (const QSize size : sizes) {
            slots_.append(size.isEmpty() ? QSize() : size);
        }
    }
    rotated_by_hand_ = false;
    rotation_ = GetJudgedRotation();
    flipped_horizontally_ = false;
    flipped_vertically_ = false;
    manual_ = false;
    UpdateScale();
    if (new_page_at_end_) {
        ScrollToEnd();
    } else {
        ScrollToStart();
    }
}

void PageGeometry::SetDisplayMode(DisplayMode mode)
{
    mode_ = mode;
    manual_ = false;
    UpdateScale();
    ScrollToStart();
}

void PageGeometry::SetShrinkOnly(bool shrink_only)
{
    if (shrink_only != shrink_only_) {
        Refit(viewport_, device_pixel_ratio_, shrink_only);
    }
}

void PageGeometry::SetCustomScale(double scale, QPointF anchor)
{
    custom_scale_ = std::clamp(scale, kMinScale, kMaxScale);
    if (mode_ != DisplayMode::CustomScale || manual_) {
        return;
    }
    if (!HasPage()) {
        UpdateScale();  // the scale the next page is shown at
        return;
    }
    const QPointF fraction = GetFractionAt(anchor);
    scale_ = custom_scale_;
    PlaceFractionAt(fraction, anchor);
}

void PageGeometry::FixScale()
{
    mode_ = DisplayMode::CustomScale;
    manual_ = false;
    if (!HasPage()) {
        // No scale shown to fix: the custom scale stays (code review), the
        // scale the next page is shown at.
        UpdateScale();
        return;
    }
    custom_scale_ = std::clamp(scale_, kMinScale, kMaxScale);
    if (custom_scale_ != scale_) {
        const QPointF centre = GetViewportCentre();
        const QPointF fraction = GetFractionAt(centre);
        scale_ = custom_scale_;
        PlaceFractionAt(fraction, centre);
    }
}

void PageGeometry::SetReadingDirection(ReadingDirection direction)
{
    direction_ = direction;
}

void PageGeometry::SetNewPageAtEnd(bool at_end)
{
    new_page_at_end_ = at_end;
}

void PageGeometry::SetAutoRotation(AutoRotation rotation)
{
    auto_rotation_ = rotation;
    if (HasPage()) {
        TurnTo(GetJudgedRotation());
    }
}

void PageGeometry::Rotate(int quarter_turns)
{
    const int turns = (quarter_turns % 4 + 4) % 4;  // clockwise
    if (!HasPage() || turns == 0) {
        return;
    }
    rotated_by_hand_ = true;
    TurnTo((rotation_ + turns) % 4);
}

void PageGeometry::Flip(Qt::Orientation orientation)
{
    if (!HasPage()) {
        return;
    }
    // The point of the page at the centre stays there: mirrored, it is as
    // far from the other edge.
    QPointF fraction = GetFractionAt(GetViewportCentre());
    if (orientation == Qt::Horizontal) {
        flipped_horizontally_ = !flipped_horizontally_;
        fraction.setX(1.0 - fraction.x());
    } else {
        flipped_vertically_ = !flipped_vertically_;
        fraction.setY(1.0 - fraction.y());
    }
    PlaceFractionAt(fraction, GetViewportCentre());
}

bool PageGeometry::IsFlipped(Qt::Orientation orientation) const
{
    return orientation == Qt::Horizontal ? flipped_horizontally_ : flipped_vertically_;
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

void PageGeometry::ScrollToEnd()
{
    // As the preview panel goes on a screen at a time: down a page higher
    // than the viewport, not sideways (also when it is wider too); along one
    // only wider, in the reading direction.
    const QPointF max_scroll = GetMaxScroll();
    const bool right_to_left = direction_ == ReadingDirection::RightToLeft;
    if (max_scroll.y() > 0) {
        scroll_ = QPointF(right_to_left ? max_scroll.x() : 0.0, max_scroll.y());
    } else {
        scroll_ = QPointF(right_to_left ? 0.0 : max_scroll.x(), 0.0);
    }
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
    return Rotated(GetScaledUnturned(), rotation_);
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
    return Mirrored(part.intersected(QRect(QPoint(0, 0), GetScaledSize())));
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
    // Whatever the viewport, even before it has a size.
    if (mode_ == DisplayMode::CustomScale) {
        return custom_scale_;
    }
    QSizeF page = GetUnscaledSize();
    if (rotation_ % 2 != 0) {
        page.transpose();
    }
    const QSizeF viewport = GetPhysicalViewport();
    if (page.isEmpty() || viewport.isEmpty()) {
        return 1.0;
    }
    const double width_scale = viewport.width() / page.width();
    const double height_scale = viewport.height() / page.height();
    double scale = 1.0;
    switch (mode_) {
        case DisplayMode::OriginalSize:
            return 1.0;
        case DisplayMode::FitWidth:
            scale = width_scale;
            break;
        case DisplayMode::FitHeight:
            scale = height_scale;
            break;
        case DisplayMode::FitWindow:
            scale = std::min(width_scale, height_scale);
            break;
        case DisplayMode::CustomScale:
            break;  // above
    }
    // Only shrinking: a page smaller than the viewport at its original size.
    return shrink_only_ ? std::min(scale, 1.0) : scale;
}

void PageGeometry::UpdateScale()
{
    if (!manual_) {
        scale_ = GetFitScale();
    }
}

int PageGeometry::GetJudgedRotation() const
{
    if (rotated_by_hand_) {
        return rotation_;
    }
    // A page alone, wider than high (as it is shown, its orientation
    // applied), in a viewport higher than wide.
    if (auto_rotation_ == AutoRotation::None || GetSlotCount() != 1 ||
        viewport_.height() <= viewport_.width() || slots_[0].width() <= slots_[0].height()) {
        return 0;
    }
    return auto_rotation_ == AutoRotation::Clockwise ? 1 : 3;
}

void PageGeometry::TurnTo(int rotation)
{
    if (rotation == rotation_) {
        return;
    }
    const QPointF fraction =
        TurnedFraction(GetFractionAt(GetViewportCentre()), rotation - rotation_);
    TurnMirror(rotation);
    rotation_ = rotation;
    UpdateScale();
    PlaceFractionAt(fraction, GetViewportCentre());
}

void PageGeometry::TurnMirror(int rotation)
{
    // Mirrored left to right, then turned a quarter as seen: mirrored up and
    // down, turned. A half turn changes neither (it is mirroring both ways).
    if ((rotation - rotation_) % 2 != 0) {
        std::swap(flipped_horizontally_, flipped_vertically_);
    }
}

QRect PageGeometry::Mirrored(const QRect& rect) const
{
    const QSize size = GetScaledSize();
    return QRect(flipped_horizontally_ ? size.width() - rect.x() - rect.width() : rect.x(),
                 flipped_vertically_ ? size.height() - rect.y() - rect.height() : rect.y(),
                 rect.width(), rect.height());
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

bool PageGeometry::IsSlotBlank(int slot) const
{
    return slot >= 0 && slot < GetSlotCount() && slots_[slot].isEmpty();
}

QSize PageGeometry::GetSlotImageSize(int slot) const
{
    return slot >= 0 && slot < GetSlotCount() ? slots_[slot] : QSize();
}

double PageGeometry::GetSlotScale(int slot) const
{
    return slot >= 0 && slot < GetSlotCount() ? scale_ * GetRelativeScale(slot) : 0.0;
}

QSize PageGeometry::GetSlotScaledSize(int slot) const
{
    if (slot < 0 || slot >= GetSlotCount()) {
        return {};
    }
    return Rotated(GetSlotScaledUnturned(slot), rotation_);
}

QRectF PageGeometry::GetSlotRect(int slot) const
{
    if (slot < 0 || slot >= GetSlotCount()) {
        return {};
    }
    // Within all of them, on whole physical pixels: their top left is.
    const QRect part = Mirrored(Rotated(GetSlotRectUnturned(slot), GetScaledUnturned(), rotation_));
    const QRectF all = GetPageRect();
    return QRectF(all.topLeft() + QPointF(part.topLeft()) / device_pixel_ratio_,
                  QSizeF(part.size()) / device_pixel_ratio_);
}

QRect PageGeometry::GetSlotPartInView(int slot, double margin) const
{
    if (slot < 0 || slot >= GetSlotCount()) {
        return {};
    }
    const QRect all = GetPartInView(margin);
    const QRect page = Rotated(GetSlotRectUnturned(slot), GetScaledUnturned(), rotation_);
    return all.intersected(page).translated(-page.topLeft());
}

int PageGeometry::GetSlotAt(QPointF point) const
{
    for (int slot = 0; slot < GetSlotCount(); ++slot) {
        if (GetSlotRect(slot).contains(point)) {
            return slot;
        }
    }
    return -1;
}

int PageGeometry::GetFirstPageSlot() const
{
    for (int slot = 0; slot < GetSlotCount(); ++slot) {
        if (!slots_[slot].isEmpty()) {
            return slot;
        }
    }
    return -1;
}

QSize PageGeometry::GetShownImageSize(int slot) const
{
    if (!slots_[slot].isEmpty()) {
        return slots_[slot];
    }
    return GetSlotCount() == 2 ? slots_[1 - slot] : QSize();
}

double PageGeometry::GetRelativeScale(int slot) const
{
    if (mode_ == DisplayMode::OriginalSize) {
        return 1.0;
    }
    const int first = GetShownImageSize(GetFirstPageSlot()).height();
    return static_cast<double>(first) / GetShownImageSize(slot).height();
}

QSizeF PageGeometry::GetUnscaledSize() const
{
    QSizeF size(0, 0);
    for (int slot = 0; slot < GetSlotCount(); ++slot) {
        const QSize image = GetShownImageSize(slot);
        const double relative = GetRelativeScale(slot);
        size.rwidth() += image.width() * relative;
        size.rheight() = std::max(size.height(), image.height() * relative);
    }
    return size;
}

QSize PageGeometry::GetSlotScaledUnturned(int slot) const
{
    const QSize image = GetShownImageSize(slot);
    // In the fitting modes exactly as high as the first page.
    const int height = mode_ == DisplayMode::OriginalSize
                           ? image.height()
                           : GetShownImageSize(GetFirstPageSlot()).height();
    const auto scaled = [](double length) {
        return std::max(1, static_cast<int>(std::lround(std::min(length, kMaxScaledLength))));
    };
    // As wide as between its edges, each rounded once: the pages together
    // are as wide as the spread scaled, not a pixel wider for rounding each
    // on its own (code review: the view then scrolled a pixel).
    double before = 0.0;
    for (int other = 0; other < slot; ++other) {
        before += GetShownImageSize(other).width() * GetRelativeScale(other);
    }
    const double width = image.width() * GetRelativeScale(slot);
    const auto edge = [this](double length) {
        return std::lround(std::min(length * scale_, kMaxScaledLength));
    };
    return QSize(std::max(1, static_cast<int>(edge(before + width) - edge(before))),
                 scaled(height * scale_));
}

QRect PageGeometry::GetSlotRectUnturned(int slot) const
{
    // Left to right: the first page on the right when the pages go right to
    // left; the lower page centred beside the other.
    int left = 0;
    for (int other = 0; other < GetSlotCount(); ++other) {
        const bool left_of =
            direction_ == ReadingDirection::RightToLeft ? other > slot : other < slot;
        if (left_of) {
            left += GetSlotScaledUnturned(other).width();
        }
    }
    const QSize page = GetSlotScaledUnturned(slot);
    return QRect(left, (GetScaledUnturned().height() - page.height()) / 2, page.width(),
                 page.height());
}

QSize PageGeometry::GetScaledUnturned() const
{
    QSize size(0, 0);
    for (int slot = 0; slot < GetSlotCount(); ++slot) {
        const QSize page = GetSlotScaledUnturned(slot);
        size.rwidth() += page.width();
        size.rheight() = std::max(size.height(), page.height());
    }
    return size;
}

}  // namespace tsuzuku
