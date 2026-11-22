#pragma once

#include <QAbstractScrollArea>
#include <QHash>
#include <QList>
#include <QRectF>
#include <QSize>

#include <memory>

#include "core/Interpolation.h"
#include "core/ReadingLayout.h"
#include "image/ImageCache.h"
#include "image/PageLoader.h"
#include "image/PageSizeScanner.h"
#include "image/ReadingLoader.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

class QPainter;

namespace tsuzuku {

class ContentNavigator;
class ImageLoader;
class TaskScheduler;

// The reading mode (docs/milestones/M14-reading-mode.md): the pages of the
// current location one under another in a column (ReadingLayout), scrolled
// through. Only the pages in view are drawn; they are loaded first, then
// those around them (ReadingLoader), and kept in the page cache the preview
// mode shares. Their sizes are read in the background (PageSizeScanner): a
// page not known yet is laid out as estimated, and the view stays on what it
// shows when the sizes arrive or the view's size changes. A page not loaded
// yet is a block with its number. Positions are in physical pixels, as the
// layout's.
class ReadingPanel : public QAbstractScrollArea {
    Q_OBJECT

public:
    // The scheduler must outlive the panel: the loading uses it. Without a
    // cache, the panel keeps one of its own.
    ReadingPanel(ContentNavigator& navigator, const ImageLoader& loader, TaskScheduler& scheduler,
                 std::shared_ptr<ImageCache> cache, QWidget* parent = nullptr);

    // The page of path, of the current location, at the top of the view: once
    // the location is listed when it is not yet. The pages are read and
    // loaded from now on, until Clear().
    void ShowPage(const VfsPath& path);
    // Shows nothing: drops the loading and the pages kept for the view
    // (leaving the reading mode); the cache keeps what it has.
    void Clear();
    // The page of index at the top of the view; nothing out of range.
    void GoToPage(int index);

    // The pages: the images of the current location, in sort order.
    const QList<VfsNode>& GetPages() const { return pages_; }
    int GetPageCount() const { return static_cast<int>(pages_.size()); }
    // The page at the middle of the view (目前的頁); -1 without pages.
    int GetCurrentPage() const { return current_; }
    // Its image; empty without pages.
    VfsPath GetCurrentPath() const;

    // The column (頁面寬度): width_percent of the view's width (20–100, 100
    // unless set), no wider than max_width logical pixels (0, the default:
    // no limit), gap logical pixels between the pages (0 unless set). The
    // view stays on what it shows.
    void SetWidthPercent(int percent);
    int GetWidthPercent() const { return width_percent_; }
    void SetMaxWidth(int pixels);
    void SetPageGap(int pixels);
    // How the pages are scaled (the preview mode's interpolation, shared):
    // Bilinear unless set. The pages in view and around are loaded again.
    void SetInterpolation(Interpolation interpolation);
    Interpolation GetInterpolation() const { return loader_.GetInterpolation(); }
    // The pages loaded on each side of those in view (cache.preload_pages):
    // none unless set.
    void SetPreloadPages(int pages);

    // The top of the view in the column, in physical pixels, within it
    // (ReadingLayout::ClampScroll()).
    qint64 GetScroll() const { return scroll_; }
    void SetScroll(qint64 scroll);
    const ReadingLayout& GetLayout() const { return layout_; }
    // The page as loaded for the view; null when it is not (yet). Valid
    // until the panel changes.
    const LoadedPage* GetLoadedPage(int page) const;
    // Whether the band of a page enlarged in bands (ReadingLoader) is scaled
    // and kept for the view.
    bool HasBand(int page, int band) const;

signals:
    // The page at the middle of the view changed, or the pages did.
    void CurrentPageChanged();
    // The view moved, or the column changed.
    void ViewChanged();
    // The location listed has no images.
    void NoPages();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    // Not with scroll bars: the panel scrolls itself.
    void scrollContentsBy(int dx, int dy) override;

private:
    void OnLocationChanged();
    void OnItemsReady();
    void OnShapesRead();
    void OnPageLoaded(int page, const LoadedPage& loaded);
    void OnBandScaled(int page, int band, QSize size, const QImage& image);
    int IndexOf(const VfsPath& path) const;
    // The view's size, and the column's options, in physical pixels; the
    // view stays on what it shows.
    void UpdateLayoutOptions();
    // The pages' sizes as known now; the view stays on what it shows (its
    // top, at the same point of the same page).
    void UpdateLayout();
    // After the view moved or the column changed: the page at its middle,
    // the pages to load, drawn again.
    void UpdateView();
    // Asks for the pages in view and around them, nearest first, keeping
    // them in the cache; lets go of those further.
    void LoadPagesAround();
    // Asks for the bands of the pages enlarged in bands within a view above
    // and below the view, those in view first; lets go of those further:
    // what they take stays within three views.
    void ScaleBandsAround();
    // Whether page, as loaded, can be shown as the column is now: scaled to
    // its width with the interpolation, or its image as wide or, at its full
    // size, narrower (enlarged as it is drawn); or a failure that lasts.
    bool IsUsable(const LoadedPage& page) const;
    // What is known of the page's size: as loaded, as cached, as read from
    // its header; empty when nothing is.
    QSize GetKnownSize(int index) const;
    // Physical pixels per logical pixel of the view.
    qreal GetRatio() const;
    // The view's height in physical pixels.
    qint64 GetViewHeight() const;
    void DrawPage(QPainter& painter, int index, const QRectF& rect) const;
    // The part in view of image, shown at rect: its bands scaled where they
    // are, enlarged as it is drawn elsewhere.
    void DrawImage(QPainter& painter, int index, const QImage& image, const QRectF& rect) const;
    // The part of image within part (of rect, where it is shown), enlarged
    // as it is drawn.
    void DrawPart(QPainter& painter, const QImage& image, const QRectF& rect,
                  const QRectF& part) const;
    // A page not loaded yet, or one that failed: a block with its number.
    void DrawBlock(QPainter& painter, int index, const QRectF& rect, const QString& text) const;

    ContentNavigator& navigator_;
    ReadingLoader loader_;
    PageSizeScanner scanner_;
    std::shared_ptr<ImageCache> cache_;
    QList<VfsNode> pages_;
    bool active_ = false;  // between ShowPage() and Clear()
    VfsPath wanted_;       // the page ShowPage() asked for, until it is listed
    ReadingLayout layout_;
    qint64 scroll_ = 0;
    int current_ = -1;
    QHash<int, LoadedPage> loaded_;  // the pages in view and around them
    // The bands scaled of a page enlarged in bands, shown at size with
    // interpolation.
    struct Bands {
        QSize size;
        Interpolation interpolation = Interpolation::Bilinear;
        QHash<int, QImage> images;
    };
    QHash<int, Bands> bands_;
    int width_percent_ = 100;
    int max_width_ = 0;
    int gap_ = 0;
    int preload_pages_ = 0;
};

}  // namespace tsuzuku
