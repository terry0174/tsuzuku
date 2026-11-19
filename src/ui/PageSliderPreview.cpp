#include "ui/PageSliderPreview.h"

#include <QEvent>
#include <QFontMetrics>
#include <QPainter>
#include <QStyle>
#include <QTransform>

#include <algorithm>
#include <cmath>

#include "core/SettingSteps.h"
#include "image/ThumbnailService.h"
#include "ui/Appearance.h"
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
      error_icon_(ThemedIcon(QStringLiteral("image-error")))
{
    setObjectName(QStringLiteral("pageSliderPreview"));
    // Only shown: the mouse stays with the page slider being dragged.
    setAttribute(Qt::WA_TransparentForMouseEvents);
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
    target_ = pages_.isEmpty() ? 0 : std::clamp(index, 0, static_cast<int>(pages_.size()) - 1);
    Request();
    update();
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
    for (int offset = -side_count; offset <= side_count; ++offset) {
        const int page = target_ + offset;
        places.append(page >= 0 && page < pages_.size() ? page : -1);
    }
    return places;
}

QRect PageSliderPreview::GetPlaceRect(int place) const
{
    const int offset = place - GetSideCount();
    const int target_width = CellWidth(target_size_);
    const int target_left = (width() - target_width) / 2;
    if (offset == 0) {
        return {target_left, kPadding, target_width, target_size_};
    }
    // Level with the middle of the target.
    const int side_size = GetSideSize();
    const int side_width = CellWidth(side_size);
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

QSize PageSliderPreview::sizeHint() const
{
    QFont bold = font();
    bold.setBold(true);
    return {CellWidth(target_size_) + 2 * kPadding,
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
    // The drag ended: the page shown next, rather than thumbnails no longer
    // wanted. Those being decoded are kept, in the cache, for the next drag.
    if (service_ != nullptr) {
        service_->Request({}, GetThumbnailBox());
    }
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
    for (int place = 0; place < places.size(); ++place) {
        if (places.at(place) >= 0) {
            DrawPlace(painter, GetPlaceRect(place), places.at(place));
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
    const int room = (width() - 2 * kPadding - CellWidth(target_size_)) / 2;
    return room > 0 ? room / (CellWidth(GetSideSize()) + kGap) : 0;
}

void PageSliderPreview::Request()
{
    if (service_ == nullptr || pages_.isEmpty()) {
        return;
    }
    QList<VfsNode> nodes;
    const auto add = [this, &nodes](int page) {
        if (page >= 0 && page < pages_.size()) {
            nodes.append(pages_.at(page));
        }
    };
    add(target_);
    // The next page before the previous one: dragging on is more usual.
    const int side_count = GetSideCount();
    for (int distance = 1; distance <= side_count; ++distance) {
        add(target_ + distance);
        add(target_ - distance);
    }
    service_->Request(nodes, GetThumbnailBox());
}

void PageSliderPreview::OnThumbnailChanged(const VfsPath& path)
{
    for (const int page : GetPlaces()) {
        if (page >= 0 && pages_.at(page).path == path) {
            update();
            return;
        }
    }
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
        // Being made, or failed: an icon in the middle. The target's place
        // is framed all the same.
        const bool failed = thumbnail != nullptr;
        const int side = std::clamp(cell.height() / 4, kSmallestIcon, kLargestIcon);
        (failed ? error_icon_ : loading_icon_)
            .paint(&painter,
                   QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, QSize(side, side), cell),
                   Qt::AlignCenter, failed ? QIcon::Normal : QIcon::Disabled);
        if (is_target) {
            DrawFrame(painter, cell, std::round(kTargetFrame * scale), colors.accent);
        }
    }
    // The number under it, the target's in bold, on one line for all.
    QFont number_font = font();
    number_font.setBold(is_target);
    painter.setFont(number_font);
    painter.setPen(colors.text);
    const int number_width = cell.width() + kGap;
    const QRect number(cell.left() + (cell.width() - number_width) / 2, GetNumberTop(),
                       number_width, QFontMetrics(number_font).height());
    painter.drawText(number, Qt::AlignHCenter | Qt::AlignTop | Qt::TextDontClip,
                     QString::number(page + 1));
}

int PageSliderPreview::GetNumberTop() const
{
    return kPadding + target_size_ + kNumberGap;
}

}  // namespace tsuzuku
