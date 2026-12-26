#include "ui/PageSliderPreview.h"

#include <QApplication>
#include <QEvent>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/SettingSteps.h"
#include "image/ThumbnailService.h"
#include "ui/Appearance.h"
#include "ui/ErrorText.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// Around the thumbnails, between them, and between them and the numbers.
constexpr int kPadding = 8;
constexpr int kGap = 8;
constexpr int kNumberGap = 4;

// How opaque the background is (of 255): the page shows through a little.
constexpr int kBackgroundAlpha = 230;

// The frame of the target, in logical pixels; the others' is a physical pixel.
constexpr int kTargetFrame = 2;

// The box lit under the mouse, as the thumbnails' (ThumbnailDelegate).
constexpr double kHoverRadius = 4.0;

// The icon of a thumbnail being made or failed: a quarter of its height,
// within these.
constexpr int kSmallestIcon = 16;
constexpr int kLargestIcon = 32;

// A place is as wide as a page of 3:4, the shape of most comics: a page fills
// it, a spread is shown smaller.
int CellWidth(int height)
{
    return height * 3 / 4;
}

// rect, in whole physical pixels of the painter's device.
QRectF ToDevicePixels(const QPainter& painter, const QRectF& rect)
{
    const QRectF device = painter.deviceTransform().mapRect(rect);
    return QRectF(QPointF(std::round(device.left()), std::round(device.top())),
                  QPointF(std::round(device.right()), std::round(device.bottom())));
}

// Draws image, made for the physical pixels of the screen, in the middle of
// cell: at its size, or smaller to fit (never enlarged). Returns where it went,
// in the painter's coordinates.
QRectF DrawImage(QPainter& painter, const QRect& cell, const QImage& image)
{
    const QTransform to_device = painter.deviceTransform();
    const QRectF cell_device = to_device.mapRect(QRectF(cell));
    QSizeF size = image.size();
    const bool smaller = size.width() > cell_device.width() || size.height() > cell_device.height();
    if (smaller) {
        size.scale(cell_device.size(), Qt::KeepAspectRatio);
        size = QSizeF(std::max(1.0, std::floor(size.width())),
                      std::max(1.0, std::floor(size.height())));
    }
    const QRectF device(
        std::floor(cell_device.left() + (cell_device.width() - size.width()) / 2.0),
        std::floor(cell_device.top() + (cell_device.height() - size.height()) / 2.0), size.width(),
        size.height());
    const QRectF target = to_device.inverted().mapRect(device);
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, smaller);
    painter.drawImage(target, image);
    painter.restore();
    return target;
}

// A frame width physical pixels wide just outside rect.
void DrawFrame(QPainter& painter, const QRectF& rect, double width, const QColor& colour)
{
    const QTransform to_logical = painter.deviceTransform().inverted();
    const QRectF device = ToDevicePixels(painter, rect);
    const QRectF bars[] = {
        {device.left() - width, device.top() - width, device.width() + 2 * width, width},
        {device.left() - width, device.bottom(), device.width() + 2 * width, width},
        {device.left() - width, device.top(), width, device.height()},
        {device.right(), device.top(), width, device.height()},
    };
    for (const QRectF& bar : bars) {
        painter.fillRect(to_logical.mapRect(bar), colour);
    }
}

}  // namespace

PageSliderPreview::PageSliderPreview(QWidget* parent)
    : QWidget(parent),
      loading_icon_(ThemedIcon(QStringLiteral("image"))),
      error_icon_(ThemedIcon(QStringLiteral("image-error"))),
      unsupported_icon_(ThemedIcon(QStringLiteral("unsupported"))),
      too_large_icon_(ThemedIcon(QStringLiteral("too-large"))),
      cloud_icon_(ThemedIcon(QStringLiteral("cloud")))
{
    setObjectName(QStringLiteral("pageSliderPreview"));
    // Only shown: the mouse stays with the page slider being dragged.
    setAttribute(Qt::WA_TransparentForMouseEvents);
}

void PageSliderPreview::SetClickable(bool clickable)
{
    clickable_ = clickable;
    setAttribute(Qt::WA_TransparentForMouseEvents, !clickable);
    setMouseTracking(clickable);
    pressed_ = -1;
    press_position_.reset();
    dragging_ = false;
    // Lit once the mouse moves over them: Qt gives them the mouse then.
    hovered_ = -1;
    unsetCursor();
    update();
}

int PageSliderPreview::PlaceAt(const QPoint& pos) const
{
    const QList<int> places = GetPlaces();
    for (int place = 0; place < places.size(); ++place) {
        if (places.at(place) >= 0 && GetPlaceArea(place).contains(pos)) {
            return place;
        }
    }
    return -1;
}

QRect PageSliderPreview::GetPlaceArea(int place) const
{
    const QRect cell = GetPlaceRect(place);
    QFont bold = font();
    bold.setBold(true);
    const int half = kGap / 2;
    const int top = cell.top() - half;
    const int bottom = GetNumberTop() + QFontMetrics(bold).height() + half;
    return {cell.left() - half, top, cell.width() + 2 * half, bottom - top};
}

void PageSliderPreview::SetHovered(int place)
{
    if (place == hovered_) {
        return;
    }
    hovered_ = place;
    if (place >= 0) {
        setCursor(Qt::PointingHandCursor);
    } else {
        unsetCursor();
    }
    update();
}

void PageSliderPreview::leaveEvent(QEvent* event)
{
    QWidget::leaveEvent(event);
    SetHovered(-1);
}

void PageSliderPreview::EndPress(const QPoint& pos)
{
    pressed_ = -1;
    press_position_.reset();
    dragging_ = false;
    hovered_ = -1;
    unsetCursor();
    SetHovered(PlaceAt(pos));
    update();
}

void PageSliderPreview::mouseMoveEvent(QMouseEvent* event)
{
    const QPoint pos = event->position().toPoint();
    if (clickable_ && press_position_ && event->buttons().testFlag(Qt::LeftButton)) {
        // Far enough from where it was pressed: dragged, a place at a time
        // for each side place's width and gap the mouse goes across, the
        // thumbnails following it (docs/milestones/M29.5-tree-jump-redo.md,
        // M29.5-01). Leftwards brings the next pages to the middle.
        if (!dragging_ &&
            (pos - *press_position_).manhattanLength() >= QApplication::startDragDistance()) {
            dragging_ = true;
            pressed_ = -1;
            hovered_ = -1;
            setCursor(Qt::ClosedHandCursor);
            update();
        }
        if (dragging_) {
            const int step = std::max(1, GetPlaceWidth(GetSideSize()) + kGap);
            const int places = static_cast<int>(
                std::lround(static_cast<double>(press_position_->x() - pos.x()) / step));
            const int last = std::max(0, GetPlaceCount() - 1);
            const int target = std::clamp(press_target_ + places, 0, last);
            if (target != target_) {
                emit TargetDragged(target);
            }
            event->accept();
            return;
        }
    }
    if (clickable_) {
        SetHovered(PlaceAt(pos));
    }
    QWidget::mouseMoveEvent(event);
}

void PageSliderPreview::mousePressEvent(QMouseEvent* event)
{
    if (clickable_ && event->button() == Qt::LeftButton) {
        pressed_ = PlaceAt(event->position().toPoint());
        press_position_ = event->position().toPoint();
        press_target_ = target_;
        dragging_ = false;
        update();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void PageSliderPreview::mouseReleaseEvent(QMouseEvent* event)
{
    if (clickable_ && event->button() == Qt::LeftButton) {
        const QPoint pos = event->position().toPoint();
        const bool dragged = dragging_;
        const bool pressed_here = press_position_.has_value();
        const int pressed = pressed_;
        EndPress(pos);
        event->accept();
        if (dragged || !pressed_here) {
            return;  // a drag clicks nothing
        }
        // Let go on the place pressed: as a button, moved away it is not
        // clicked. Pressed where there is none, and let go: elsewhere.
        const QList<int> places = GetPlaces();
        if (pressed >= 0) {
            if (pressed == PlaceAt(pos) && pressed < places.size() && places.at(pressed) >= 0) {
                emit PlaceClicked(places.at(pressed));
            }
        } else {
            emit EmptyClicked();
        }
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void PageSliderPreview::SetThumbnailService(ThumbnailService* service)
{
    if (service_ != nullptr) {
        disconnect(service_, nullptr, this, nullptr);
    }
    service_ = service;
    if (service_ != nullptr) {
        connect(service_, &ThumbnailService::ThumbnailChanged, this,
                &PageSliderPreview::OnThumbnailChanged);
    }
}

void PageSliderPreview::SetPages(const QList<VfsNode>& pages, int target)
{
    pages_ = pages;
    SetTarget(target);
}

void PageSliderPreview::SetTarget(int index)
{
    const int count = GetPlaceCount();
    target_ = count == 0 ? 0 : std::clamp(index, 0, count - 1);
    // Under the mouse, the places moved: the one lit may be empty now.
    if (hovered_ >= 0 && (hovered_ >= GetPlaces().size() || GetPlaces().at(hovered_) < 0)) {
        SetHovered(-1);
    }
    Request();
    update();
}

void PageSliderPreview::SetSpreads(const QList<Spread>& spreads, ReadingDirection direction)
{
    if (spreads == spreads_ && direction == direction_) {
        return;
    }
    spreads_ = spreads;
    direction_ = direction;
    updateGeometry();  // places of another width
    SetTarget(target_);
}

int PageSliderPreview::GetPlaceCount() const
{
    return static_cast<int>(spreads_.isEmpty() ? pages_.size() : spreads_.size());
}

int PageSliderPreview::GetPlaceWidth(int height) const
{
    return spreads_.isEmpty() ? CellWidth(height) : 2 * CellWidth(height);
}

QList<int> PageSliderPreview::GetPagesOfPlace(int place_index) const
{
    QList<int> pages;
    if (spreads_.isEmpty()) {
        if (place_index >= 0 && place_index < pages_.size()) {
            pages.append(place_index);
        }
        return pages;
    }
    if (place_index >= 0 && place_index < spreads_.size()) {
        const Spread& spread = spreads_.at(place_index);
        for (int page = spread.first_page; page <= spread.GetLastPage(); ++page) {
            if (page >= 0 && page < pages_.size()) {
                pages.append(page);
            }
        }
    }
    return pages;
}

QString PageSliderPreview::GetPlaceText(int place) const
{
    const QList<int> places = GetPlaces();
    if (place < 0 || place >= places.size() || places.at(place) < 0) {
        return QString();
    }
    return GetTextOf(places.at(place));
}

QString PageSliderPreview::GetTextOf(int place_index) const
{
    const QList<int> pages = GetPagesOfPlace(place_index);
    if (pages.isEmpty()) {
        return QString();
    }
    return pages.size() == 1 ? QString::number(pages.first() + 1)
                             : QStringLiteral("%1–%2").arg(pages.first() + 1).arg(pages.last() + 1);
}

QList<QRectF> PageSliderPreview::GetPageRects(int place) const
{
    const QList<int> places = GetPlaces();
    if (spreads_.isEmpty() || place < 0 || place >= places.size() || places.at(place) < 0) {
        return {};
    }
    return GetPageRectsOf(place, places.at(place));
}

QList<QRectF> PageSliderPreview::GetPageRectsOf(int place, int place_index) const
{
    const Spread& spread = spreads_.at(place_index);
    const int slot_count = spread.GetSlotCount();
    // Each page's shape: its thumbnail's, 3:4 until it is made; the blank
    // page's the other page's.
    QList<double> aspects(slot_count, -1.0);
    for (int slot = 0; slot < slot_count; ++slot) {
        const int page = spread.GetPageAt(slot);
        if (page < 0 || page >= pages_.size()) {
            continue;
        }
        aspects[slot] = 0.75;
        const Thumbnail* thumbnail =
            service_ != nullptr ? service_->Find(pages_.at(page), GetBoxOfPlace(place_index))
                                : nullptr;
        if (thumbnail != nullptr && !thumbnail->image_size.isEmpty()) {
            aspects[slot] =
                static_cast<double>(thumbnail->image_size.width()) / thumbnail->image_size.height();
        }
    }
    for (int slot = 0; slot < slot_count; ++slot) {
        if (aspects[slot] < 0) {
            aspects[slot] = slot_count == 2 && aspects[1 - slot] > 0 ? aspects[1 - slot] : 0.75;
        }
    }
    // As high as the place, lower when they are too wide for it; side by
    // side in the middle, the first on the right when right to left.
    const QRect cell = GetPlaceRect(place);
    double total = 0.0;
    for (const double aspect : aspects) {
        total += aspect;
    }
    const double height = std::min<double>(cell.height(), cell.width() / total);
    double left = cell.left() + (cell.width() - total * height) / 2.0;
    const double top = cell.top() + (cell.height() - height) / 2.0;
    QList<QRectF> rects(slot_count);
    for (int i = 0; i < slot_count; ++i) {
        const int slot = direction_ == ReadingDirection::RightToLeft ? slot_count - 1 - i : i;
        rects[slot] = QRectF(left, top, aspects[slot] * height, height);
        left += aspects[slot] * height;
    }
    return rects;
}

int PageSliderPreview::TargetSizeFor(int view_height)
{
    int size = kMinTargetSize;
    for (const int step : kThumbnailSizeSteps) {
        if (step <= kMaxTargetSize && step <= view_height / 4) {
            size = std::max(size, step);
        }
    }
    return size;
}

void PageSliderPreview::SetTargetSize(int size)
{
    size = std::clamp(size, kMinTargetSize, kMaxTargetSize);
    if (size == target_size_) {
        return;
    }
    target_size_ = size;
    updateGeometry();
    Request();  // for another box
    update();
}

QList<int> PageSliderPreview::GetPlaces() const
{
    QList<int> places;
    const int side_count = GetSideCount();
    const int count = GetPlaceCount();
    for (int offset = -side_count; offset <= side_count; ++offset) {
        const int index = target_ + offset;
        places.append(index >= 0 && index < count ? index : -1);
    }
    return places;
}

QRect PageSliderPreview::GetPlaceRect(int place) const
{
    const int offset = place - GetSideCount();
    const int target_width = GetPlaceWidth(target_size_);
    const int target_left = (width() - target_width) / 2;
    if (offset == 0) {
        return {target_left, kPadding, target_width, target_size_};
    }
    // Level with the middle of the target.
    const int side_size = GetSideSize();
    const int side_width = GetPlaceWidth(side_size);
    const int top = kPadding + (target_size_ - side_size) / 2;
    const int step = side_width + kGap;
    const int left = offset > 0 ? target_left + target_width + kGap + (offset - 1) * step
                                : target_left - kGap - side_width + (offset + 1) * step;
    return {left, top, side_width, side_size};
}

QSize PageSliderPreview::GetThumbnailBox() const
{
    const int side = qRound(target_size_ * devicePixelRatioF());
    return {side, side};
}

QSize PageSliderPreview::GetAloneThumbnailBox() const
{
    const qreal ratio = devicePixelRatioF();
    return {qRound(2 * CellWidth(target_size_) * ratio), qRound(target_size_ * ratio)};
}

QSize PageSliderPreview::GetBoxOfPlace(int place_index) const
{
    if (place_index >= 0 && place_index < spreads_.size() &&
        spreads_.at(place_index).GetSlotCount() == 1) {
        return GetAloneThumbnailBox();
    }
    return GetThumbnailBox();
}

QSize PageSliderPreview::sizeHint() const
{
    QFont bold = font();
    bold.setBold(true);
    return {GetPlaceWidth(target_size_) + 2 * kPadding,
            GetNumberTop() + QFontMetrics(bold).height() + kPadding};
}

void PageSliderPreview::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        updateGeometry();  // the numbers' height
        update();
    }
}

void PageSliderPreview::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    // Hidden while pressed or dragged (Esc): the press ends with them.
    pressed_ = -1;
    press_position_.reset();
    dragging_ = false;
    // The drag ended: the page shown next, rather than thumbnails no longer
    // wanted. Those being decoded are kept, in the cache, for the next drag.
    if (service_ != nullptr) {
        service_->Request({}, GetThumbnailBox());
    }
}

void PageSliderPreview::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    // A drag begins. The pages shown since the last one were read, so
    // downloaded if they were only in the cloud: what is only in the cloud
    // is checked again (docs/milestones/M25-fixes-and-release.md, M25-01).
    if (service_ != nullptr) {
        service_->ForgetOnlyInTheCloud();
    }
    Request();
}

void PageSliderPreview::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(this);
    const ThemeColors& colors = CurrentTheme();
    QColor background = colors.chrome;
    background.setAlpha(kBackgroundAlpha);
    painter.fillRect(rect(), background);
    // A line along the top, as between the bars: where the thumbnails begin
    // shows over a white page too.
    painter.fillRect(QRect(0, 0, width(), 1), colors.border);
    const QList<int> places = GetPlaces();
    // The place under the mouse while they can be clicked: lit as a toolbar
    // button, pressed too (the title of the left bar's panel, M28.5-16).
    const int lit = pressed_ >= 0 ? pressed_ : hovered_;
    if (clickable_ && lit >= 0 && lit < places.size() && places.at(lit) >= 0) {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(pressed_ >= 0 && pressed_ == hovered_ ? colors.pressed : colors.hover);
        painter.drawRoundedRect(QRectF(GetPlaceArea(lit)), kHoverRadius, kHoverRadius);
        painter.restore();
    }
    for (int place = 0; place < places.size(); ++place) {
        if (places.at(place) < 0) {
            continue;
        }
        if (spreads_.isEmpty()) {
            DrawPlace(painter, GetPlaceRect(place), places.at(place));
        } else {
            DrawSpread(painter, place, places.at(place));
        }
    }
}

void PageSliderPreview::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    Request();  // more or fewer places
}

int PageSliderPreview::GetSideCount() const
{
    const int room = (width() - 2 * kPadding - GetPlaceWidth(target_size_)) / 2;
    return room > 0 ? room / (GetPlaceWidth(GetSideSize()) + kGap) : 0;
}

void PageSliderPreview::Request()
{
    if (service_ == nullptr || pages_.isEmpty()) {
        return;
    }
    QList<ThumbnailRequest> requests;
    const auto add = [this, &requests](int place_index) {
        const QSize box = GetBoxOfPlace(place_index);
        for (const int page : GetPagesOfPlace(place_index)) {
            requests.append({pages_.at(page), box});
        }
    };
    add(target_);
    // The next page (spread) before the previous one: dragging on is more
    // usual.
    const int side_count = GetSideCount();
    for (int distance = 1; distance <= side_count; ++distance) {
        add(target_ + distance);
        add(target_ - distance);
    }
    service_->Request(requests);
}

void PageSliderPreview::OnThumbnailChanged(const VfsPath& path)
{
    for (const int place_index : GetPlaces()) {
        for (const int page : GetPagesOfPlace(place_index)) {
            if (pages_.at(page).path == path) {
                update();
                return;
            }
        }
    }
}

void PageSliderPreview::DrawSpread(QPainter& painter, int place, int index) const
{
    const ThemeColors& colors = CurrentTheme();
    const Spread& spread = spreads_.at(index);
    const bool is_target = index == target_;
    const QList<QRectF> rects = GetPageRectsOf(place, index);
    const qreal scale = painter.device()->devicePixelRatioF();
    QRectF all;  // the pages together, framed as one
    for (int slot = 0; slot < rects.size(); ++slot) {
        const QRectF rect = ToDevicePixels(painter, rects.at(slot));
        const QRectF logical = painter.deviceTransform().inverted().mapRect(rect);
        all = all.isNull() ? logical : all.united(logical);
        const int page = spread.GetPageAt(slot);
        if (page < 0 || page >= pages_.size()) {
            // The blank page as the page shows it (docs/milestones/
            // M30-startup-history.md, M30-22; M30-19): white on the strip of
            // the dark theme, black on a light one.
            painter.fillRect(logical, ColorsOfPages(colors.chrome, palette()).blank);
            continue;
        }
        const Thumbnail* thumbnail =
            service_ != nullptr ? service_->Find(pages_.at(page), GetBoxOfPlace(index)) : nullptr;
        if (thumbnail != nullptr && !thumbnail->image.isNull()) {
            painter.save();
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(logical, thumbnail->image);
            painter.restore();
        } else {
            // Being made (faint), failed or only in the cloud: an icon in the
            // middle of its place.
            const bool being_made = thumbnail == nullptr;
            const QRect cell = logical.toAlignedRect();
            const int side = std::clamp(cell.height() / 4, kSmallestIcon, kLargestIcon);
            IconOf(thumbnail).paint(
                &painter,
                QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, QSize(side, side), cell),
                Qt::AlignCenter, being_made ? QIcon::Disabled : QIcon::Normal);
        }
    }
    if (!all.isNull()) {
        DrawFrame(painter, all, is_target ? std::round(kTargetFrame * scale) : 1.0,
                  is_target ? colors.accent : colors.thumbnail_border);
    }
    DrawNumber(painter, GetPlaceRect(place), GetTextOf(index), is_target);
}

void PageSliderPreview::DrawNumber(QPainter& painter, const QRect& cell, const QString& text,
                                   bool bold) const
{
    // Under the place, the target's in bold, on one line for all.
    QFont number_font = font();
    number_font.setBold(bold);
    painter.setFont(number_font);
    painter.setPen(CurrentTheme().text);
    const int number_width = cell.width() + kGap;
    const QRect number(cell.left() + (cell.width() - number_width) / 2, GetNumberTop(),
                       number_width, QFontMetrics(number_font).height());
    painter.drawText(number, Qt::AlignHCenter | Qt::AlignTop | Qt::TextDontClip, text);
}

void PageSliderPreview::DrawPlace(QPainter& painter, const QRect& cell, int page) const
{
    const ThemeColors& colors = CurrentTheme();
    const bool is_target = page == target_;
    const Thumbnail* thumbnail =
        service_ != nullptr ? service_->Find(pages_.at(page), GetThumbnailBox()) : nullptr;
    const qreal scale = painter.device()->devicePixelRatioF();
    if (thumbnail != nullptr && !thumbnail->image.isNull()) {
        const QRectF image = DrawImage(painter, cell, thumbnail->image);
        if (is_target) {
            DrawFrame(painter, image, std::round(kTargetFrame * scale), colors.accent);
        } else {
            DrawFrame(painter, image, 1.0, colors.thumbnail_border);
        }
    } else {
        // Being made (faint), failed or only in the cloud: an icon in the
        // middle. The target's place is framed all the same.
        const bool being_made = thumbnail == nullptr;
        const int side = std::clamp(cell.height() / 4, kSmallestIcon, kLargestIcon);
        IconOf(thumbnail).paint(
            &painter,
            QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, QSize(side, side), cell),
            Qt::AlignCenter, being_made ? QIcon::Disabled : QIcon::Normal);
        if (is_target) {
            DrawFrame(painter, cell, std::round(kTargetFrame * scale), colors.accent);
        }
    }
    DrawNumber(painter, cell, QString::number(page + 1), is_target);
}

const QIcon& PageSliderPreview::IconOf(const Thumbnail* thumbnail) const
{
    if (thumbnail == nullptr) {
        return loading_icon_;
    }
    if (thumbnail->only_in_the_cloud) {
        return cloud_icon_;  // not read, and not failed (M25-01)
    }
    // The error icon only for what was not expected (M25-02).
    if (thumbnail->error && IsUnsupported(*thumbnail->error)) {
        return unsupported_icon_;
    }
    return thumbnail->error && IsTooLarge(*thumbnail->error) ? too_large_icon_ : error_icon_;
}

int PageSliderPreview::GetNumberTop() const
{
    return kPadding + target_size_ + kNumberGap;
}

}  // namespace tsuzuku
