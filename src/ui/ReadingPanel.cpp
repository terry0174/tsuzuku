#include "ui/ReadingPanel.h"

#include <QFont>
#include <QPaintEvent>
#include <QPainter>
#include <QResizeEvent>

#include <algorithm>
#include <cmath>
#include <utility>

#include "image/Resampler.h"
#include "ui/ErrorText.h"
#include "vfs/ContentNavigator.h"

namespace tsuzuku {

namespace {

// A little more than a physical pixel's rounding: a view 0.5 logical pixels
// short of a whole physical pixel at 1.5 is not one short.
constexpr qreal kTolerance = 1e-6;

}  // namespace

ReadingPanel::ReadingPanel(ContentNavigator& navigator, const ImageLoader& loader,
                           TaskScheduler& scheduler, std::shared_ptr<ImageCache> cache,
                           QWidget* parent)
    : QAbstractScrollArea(parent),
      navigator_(navigator),
      loader_(loader, scheduler),
      scanner_(loader, scheduler),
      cache_(cache ? std::move(cache) : std::make_shared<ImageCache>())
{
    setObjectName(QStringLiteral("readingPanel"));
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(&navigator_, &ContentNavigator::LocationChanged, this,
            &ReadingPanel::OnLocationChanged);
    connect(&navigator_, &ContentNavigator::ItemsReady, this, &ReadingPanel::OnItemsReady);
    connect(&scanner_, &PageSizeScanner::ShapesRead, this, &ReadingPanel::OnShapesRead);
    connect(&loader_, &ReadingLoader::PageLoaded, this, &ReadingPanel::OnPageLoaded);
    connect(&loader_, &ReadingLoader::BandScaled, this, &ReadingPanel::OnBandScaled);
    pages_ = navigator_.GetImages();
    UpdateLayoutOptions();
    UpdateLayout();
}

void ReadingPanel::ShowPage(const VfsPath& path)
{
    active_ = true;
    const int index = IndexOf(path);
    if (index < 0) {
        wanted_ = path;  // once listed
        return;
    }
    wanted_ = VfsPath();
    scanner_.Scan(pages_, index, /*animated_too=*/false);
    UpdateLayout();
    GoToPage(index);
}

void ReadingPanel::Clear()
{
    active_ = false;
    wanted_ = VfsPath();
    loader_.Cancel();
    scanner_.Stop();
    loaded_.clear();
    bands_.clear();
    cache_->SetKept({});
    viewport()->update();
}

void ReadingPanel::GoToPage(int index)
{
    if (index < 0 || index >= GetPageCount()) {
        return;
    }
    scroll_ = layout_.ClampScroll(layout_.GetPageTop(index));
    UpdateView();
}

VfsPath ReadingPanel::GetCurrentPath() const
{
    return current_ >= 0 && current_ < GetPageCount() ? pages_.at(current_).path : VfsPath();
}

void ReadingPanel::SetWidthPercent(int percent)
{
    width_percent_ = percent;
    UpdateLayoutOptions();
    UpdateView();
}

void ReadingPanel::SetMaxWidth(int pixels)
{
    max_width_ = std::max(pixels, 0);
    UpdateLayoutOptions();
    UpdateView();
}

void ReadingPanel::SetPageGap(int pixels)
{
    gap_ = std::max(pixels, 0);
    UpdateLayoutOptions();
    UpdateView();
}

void ReadingPanel::SetInterpolation(Interpolation interpolation)
{
    if (interpolation == loader_.GetInterpolation()) {
        return;
    }
    loader_.SetInterpolation(interpolation);
    UpdateView();  // scaled with it again
}

void ReadingPanel::SetPreloadPages(int pages)
{
    preload_pages_ = std::max(pages, 0);
    UpdateView();
}

void ReadingPanel::SetScroll(qint64 scroll)
{
    scroll_ = layout_.ClampScroll(scroll);
    UpdateView();
}

const LoadedPage* ReadingPanel::GetLoadedPage(int page) const
{
    const auto it = loaded_.constFind(page);
    return it != loaded_.cend() ? &*it : nullptr;
}

bool ReadingPanel::HasBand(int page, int band) const
{
    const auto it = bands_.constFind(page);
    return it != bands_.cend() && it->images.contains(band);
}

void ReadingPanel::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(viewport());
    painter.fillRect(viewport()->rect(), palette().color(QPalette::Base));
    const auto [first, last] = layout_.GetPagesBetween(scroll_, scroll_ + GetViewHeight());
    if (first < 0) {
        return;
    }
    const qreal ratio = GetRatio();
    const qreal left = layout_.GetColumnLeft() / ratio;
    const qreal width = layout_.GetColumnWidth() / ratio;
    for (int page = first; page <= last; ++page) {
        const qreal top = static_cast<qreal>(layout_.GetPageTop(page) - scroll_) / ratio;
        const qreal height = static_cast<qreal>(layout_.GetPageHeight(page)) / ratio;
        DrawPage(painter, page, QRectF(left, top, width, height));
    }
}

void ReadingPanel::resizeEvent(QResizeEvent* event)
{
    QAbstractScrollArea::resizeEvent(event);
    UpdateLayoutOptions();
    UpdateView();
}

void ReadingPanel::scrollContentsBy(int /*dx*/, int /*dy*/)
{
    // No scroll bars: nothing scrolls the viewport but the panel.
}

void ReadingPanel::OnLocationChanged()
{
    pages_.clear();
    loaded_.clear();
    bands_.clear();
    loader_.Cancel();
    scanner_.Stop();
    layout_.SetPages({});
    scroll_ = 0;
    if (current_ != -1) {
        current_ = -1;
        emit CurrentPageChanged();
    }
    viewport()->update();
}

void ReadingPanel::OnItemsReady()
{
    // The page at the top of the view, to stay there in the new list.
    const ReadingLayout::Anchor anchor = layout_.GetAnchor(scroll_);
    const VfsPath anchor_path =
        anchor.page >= 0 && anchor.page < GetPageCount() ? pages_.at(anchor.page).path : VfsPath();
    pages_ = navigator_.GetImages();
    loaded_.clear();  // their places may have changed
    bands_.clear();
    if (!active_) {
        UpdateLayout();
        return;
    }
    if (pages_.isEmpty()) {
        UpdateLayout();
        UpdateView();
        emit NoPages();
        return;
    }
    const int wanted = wanted_.host.isEmpty() ? -1 : IndexOf(wanted_);
    const int near = wanted >= 0 ? wanted : std::max(IndexOf(anchor_path), 0);
    scanner_.Scan(pages_, near, /*animated_too=*/false);
    UpdateLayout();
    if (wanted >= 0) {
        wanted_ = VfsPath();
        GoToPage(wanted);
        return;
    }
    if (const int index = IndexOf(anchor_path); index >= 0) {
        scroll_ = layout_.GetScrollOf({.page = index, .fraction = anchor.fraction});
    }
    UpdateView();
}

void ReadingPanel::OnShapesRead()
{
    UpdateLayout();
    UpdateView();
}

void ReadingPanel::OnPageLoaded(int page, const LoadedPage& loaded)
{
    if (page < 0 || page >= GetPageCount() || pages_.at(page).path != loaded.path) {
        return;  // of another listing
    }
    const QSize before = GetKnownSize(page);
    cache_->Insert(ImageCache::KeyFor(pages_.at(page)), loaded);
    loaded_.insert(page, loaded);
    if (!loaded.size.isEmpty() && loaded.size != before) {
        UpdateLayout();  // its size as decoded: the view stays where it is
        UpdateView();
        return;
    }
    ScaleBandsAround();  // enlarged in bands: those near the view
    viewport()->update();
}

void ReadingPanel::OnBandScaled(int page, int band, QSize size, const QImage& image)
{
    const auto it = bands_.find(page);
    if (it == bands_.end() || it->size != size || image.isNull()) {
        return;  // shown at another size since, or drawn from the image
    }
    it->images.insert(band, image);
    viewport()->update();
}

int ReadingPanel::IndexOf(const VfsPath& path) const
{
    if (path.host.isEmpty()) {
        return -1;
    }
    // On Windows, a path typed by the user may differ in case from the one
    // listed: the same file.
    for (int i = 0; i < GetPageCount(); ++i) {
        if (IsSameLocation(pages_.at(i).path, path)) {
            return i;
        }
    }
    return -1;
}

void ReadingPanel::UpdateLayoutOptions()
{
    const qreal ratio = GetRatio();
    const QSize view(static_cast<int>(std::floor(viewport()->width() * ratio + kTolerance)),
                     static_cast<int>(std::floor(viewport()->height() * ratio + kTolerance)));
    ReadingLayout::Options options;
    options.width_percent = width_percent_;
    options.max_width = max_width_ > 0 ? std::max(1, qRound(max_width_ * ratio)) : 0;
    options.gap = qRound(gap_ * ratio);
    const ReadingLayout::Anchor anchor = layout_.GetAnchor(scroll_);
    layout_.SetViewSize(view);
    layout_.SetOptions(options);
    scroll_ = anchor.page >= 0 ? layout_.GetScrollOf(anchor) : layout_.ClampScroll(scroll_);
}

void ReadingPanel::UpdateLayout()
{
    QList<QSize> sizes;
    sizes.reserve(GetPageCount());
    for (int i = 0; i < GetPageCount(); ++i) {
        sizes.append(GetKnownSize(i));
    }
    const ReadingLayout::Anchor anchor = layout_.GetAnchor(scroll_);
    layout_.SetPages(sizes);
    scroll_ = anchor.page >= 0 && anchor.page < GetPageCount() ? layout_.GetScrollOf(anchor)
                                                               : layout_.ClampScroll(scroll_);
}

void ReadingPanel::UpdateView()
{
    scroll_ = layout_.ClampScroll(scroll_);
    LoadPagesAround();
    ScaleBandsAround();
    viewport()->update();
    const int current = layout_.GetCurrentPage(scroll_);
    if (current != current_) {
        current_ = current;
        emit CurrentPageChanged();
    }
    emit ViewChanged();
}

void ReadingPanel::LoadPagesAround()
{
    if (!active_ || pages_.isEmpty()) {
        return;
    }
    auto [first, last] = layout_.GetPagesBetween(scroll_, scroll_ + GetViewHeight());
    if (first < 0) {
        // Below the last page (its end): as if the page at the middle were in
        // view.
        first = last = std::max(layout_.GetCurrentPage(scroll_), 0);
    }
    // Those in view from the top, then those around them, nearest first:
    // below before above, as the pages are read.
    QList<int> order;
    for (int page = first; page <= last; ++page) {
        order.append(page);
    }
    for (int step = 1; step <= preload_pages_; ++step) {
        if (last + step < GetPageCount()) {
            order.append(last + step);
        }
        if (first - step >= 0) {
            order.append(first - step);
        }
    }
    const int width = layout_.GetColumnWidth();
    QList<ReadingLoader::PageRequest> requests;
    QList<ImageCache::Key> kept;
    QHash<int, LoadedPage> keep;
    for (const int page : std::as_const(order)) {
        const VfsNode& node = pages_.at(page);
        const ImageCache::Key key = ImageCache::KeyFor(node);
        kept.append(key);
        const auto loaded = loaded_.constFind(page);
        const bool have = loaded != loaded_.cend() && loaded->path == node.path;
        if (have && IsUsable(*loaded)) {
            keep.insert(page, *loaded);
            continue;
        }
        if (const LoadedPage* cached = cache_->Find(key); cached != nullptr && IsUsable(*cached)) {
            keep.insert(page, *cached);
            continue;
        }
        if (have) {
            keep.insert(page, *loaded);  // drawn as it is until it arrives again
        }
        requests.append(ReadingLoader::PageRequest{.page = page,
                                                   .path = node.path,
                                                   .width = width,
                                                   .in_view = page >= first && page <= last});
    }
    loaded_ = std::move(keep);
    cache_->SetKept(kept);
    loader_.LoadPages(requests);
}

void ReadingPanel::ScaleBandsAround()
{
    if (!active_) {
        return;
    }
    const qint64 view = GetViewHeight();
    const qint64 top = scroll_ - view;
    const qint64 bottom = scroll_ + 2 * view;
    const int width = layout_.GetColumnWidth();
    const Interpolation interpolation = loader_.GetInterpolation();
    QList<ReadingLoader::BandRequest> requests;
    QHash<int, Bands> keep;
    const auto [first, last] = layout_.GetPagesBetween(std::max<qint64>(top, 0), bottom);
    for (int page = first; first >= 0 && page <= last; ++page) {
        const LoadedPage* loaded = GetLoadedPage(page);
        if (loaded == nullptr || !loaded->scaled.isNull() || !loaded->image ||
            loaded->image->image.isNull()) {
            continue;
        }
        const QImage& image = loaded->image->image;
        if (ReadingLoader::ScalingFor(image.width(), width, interpolation) !=
            ReadingLoader::Scaling::Bands) {
            continue;
        }
        const QSize size(width, static_cast<int>(layout_.GetPageHeight(page)));
        Bands bands = bands_.value(page);
        if (bands.size != size || bands.interpolation != interpolation) {
            bands = Bands{.size = size, .interpolation = interpolation, .images = {}};
        }
        const qint64 page_top = layout_.GetPageTop(page);
        for (int band = 0; band < ReadingLoader::GetBandCount(size); ++band) {
            const QRect rect = ReadingLoader::GetBandRect(size, band);
            const qint64 band_top = page_top + rect.top();
            const qint64 band_bottom = band_top + rect.height();
            if (band_bottom <= top || band_top >= bottom) {
                bands.images.remove(band);  // beyond a view: let go
                continue;
            }
            if (bands.images.contains(band)) {
                continue;
            }
            requests.append(ReadingLoader::BandRequest{
                .page = page,
                .band = band,
                .image = image,
                .size = size,
                .in_view = band_bottom > scroll_ && band_top < scroll_ + view});
        }
        keep.insert(page, std::move(bands));
    }
    bands_ = std::move(keep);
    // In view first, as the loader takes them.
    std::stable_partition(
        requests.begin(), requests.end(),
        [](const ReadingLoader::BandRequest& request) { return request.in_view; });
    loader_.ScaleBands(requests);
}

bool ReadingPanel::IsUsable(const LoadedPage& page) const
{
    if (page.error) {
        return ImageCache::IsLasting(*page.error);
    }
    const int width = layout_.GetColumnWidth();
    if (page.IsScaledWhole()) {
        return page.scaled_size.width() == width &&
               page.interpolation ==
                   Resampler::Resolve(loader_.GetInterpolation(), /*shrinking=*/true);
    }
    if (!page.image || page.image->image.isNull()) {
        return false;
    }
    // As wide as the column (decoded smaller to it, or as large), or its full
    // size narrower: drawn from it. Decoded smaller to a narrower column
    // before, it would be blurred: loaded again.
    const int image_width = page.image->image.width();
    return image_width == width || (image_width < width && image_width == page.size.width());
}

QSize ReadingPanel::GetKnownSize(int index) const
{
    if (const auto loaded = loaded_.constFind(index);
        loaded != loaded_.cend() && !loaded->size.isEmpty()) {
        return loaded->size;
    }
    if (const LoadedPage* cached = cache_->Peek(ImageCache::KeyFor(pages_.at(index)));
        cached != nullptr && !cached->size.isEmpty()) {
        return cached->size;
    }
    const QList<PageShape>& shapes = scanner_.GetShapes();
    return shapes.size() == pages_.size() ? shapes.at(index).size : QSize();
}

qreal ReadingPanel::GetRatio() const
{
    return viewport()->devicePixelRatioF();
}

qint64 ReadingPanel::GetViewHeight() const
{
    return static_cast<qint64>(std::floor(viewport()->height() * GetRatio() + kTolerance));
}

void ReadingPanel::DrawPage(QPainter& painter, int index, const QRectF& rect) const
{
    const auto it = loaded_.constFind(index);
    if (it == loaded_.cend()) {
        DrawBlock(painter, index, rect, QString());
        return;
    }
    const LoadedPage& page = *it;
    if (page.error) {
        DrawBlock(painter, index, rect, ReasonText(*page.error));
        return;
    }
    const qreal ratio = GetRatio();
    if (!page.scaled.isNull()) {
        QImage scaled = page.scaled;
        scaled.setDevicePixelRatio(ratio);
        if (page.scaled_size ==
            QSize(qRound(rect.width() * ratio), qRound(rect.height() * ratio))) {
            painter.drawImage(rect.topLeft(), scaled);  // 1:1
        } else {
            // Scaled for another width: stretched until it arrives again.
            painter.save();
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(rect, scaled);
            painter.restore();
        }
        return;
    }
    if (page.image && !page.image->image.isNull()) {
        DrawImage(painter, index, page.image->image, rect);
        return;
    }
    DrawBlock(painter, index, rect, QString());
}

void ReadingPanel::DrawImage(QPainter& painter, int index, const QImage& image,
                             const QRectF& rect) const
{
    const QRectF shown = rect.intersected(QRectF(viewport()->rect()));
    if (shown.isEmpty()) {
        return;
    }
    const qreal ratio = GetRatio();
    const auto bands = bands_.constFind(index);
    const QSize size(qRound(rect.width() * ratio), qRound(rect.height() * ratio));
    if (bands == bands_.cend() || bands->size != size) {
        DrawPart(painter, image, rect, shown);  // enlarged as it is drawn
        return;
    }
    // The bands in view, 1:1; one not scaled yet enlarged as it is drawn.
    const int first =
        static_cast<int>((shown.top() - rect.top()) * ratio) / ReadingLoader::kBandHeight;
    const int last = static_cast<int>(std::ceil((shown.bottom() - rect.top()) * ratio) - 1) /
                     ReadingLoader::kBandHeight;
    for (int band = std::max(first, 0); band <= last; ++band) {
        const QRect part = ReadingLoader::GetBandRect(size, band);
        if (part.isEmpty()) {
            continue;
        }
        const QRectF place(rect.left(), rect.top() + part.top() / ratio, rect.width(),
                           part.height() / ratio);
        const auto scaled = bands->images.constFind(band);
        if (scaled != bands->images.cend()) {
            QImage drawn = *scaled;
            drawn.setDevicePixelRatio(ratio);
            painter.drawImage(place.topLeft(), drawn);
        } else {
            DrawPart(painter, image, rect, place.intersected(shown));
        }
    }
}

void ReadingPanel::DrawPart(QPainter& painter, const QImage& image, const QRectF& rect,
                            const QRectF& part) const
{
    if (part.isEmpty()) {
        return;
    }
    const qreal sx = image.width() / rect.width();
    const qreal sy = image.height() / rect.height();
    const QRectF source((part.left() - rect.left()) * sx, (part.top() - rect.top()) * sy,
                        part.width() * sx, part.height() * sy);
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform,
                          loader_.GetInterpolation() != Interpolation::NearestNeighbor);
    painter.drawImage(part, image, source);
    painter.restore();
}

void ReadingPanel::DrawBlock(QPainter& painter, int index, const QRectF& rect,
                             const QString& text) const
{
    painter.save();
    painter.fillRect(rect, palette().color(QPalette::AlternateBase));
    QColor ink = palette().color(QPalette::Text);
    ink.setAlphaF(0.5);
    painter.setPen(ink);
    QFont font = painter.font();
    if (font.pointSizeF() > 0) {
        font.setPointSizeF(font.pointSizeF() * 1.5);
    } else if (font.pixelSize() > 0) {
        font.setPixelSize(font.pixelSize() * 3 / 2);
    }
    painter.setFont(font);
    // Within the part of the block in view, so that a tall page's number
    // shows wherever it is scrolled to.
    const QRectF shown = rect.intersected(QRectF(viewport()->rect()));
    const QString number = QString::number(index + 1);
    painter.drawText(shown, Qt::AlignCenter | Qt::TextWordWrap,
                     text.isEmpty() ? number : number + QLatin1Char('\n') + text);
    painter.restore();
}

}  // namespace tsuzuku
