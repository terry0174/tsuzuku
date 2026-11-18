#pragma once

#include <QAbstractScrollArea>
#include <QImage>
#include <QList>
#include <QSize>
#include <QString>
#include <QTimer>

#include "core/PageGeometry.h"
#include "image/PageLoader.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

class QPainter;

namespace tsuzuku {

class ContentNavigator;
class ImageLoader;
class TaskScheduler;

// The view of the preview mode (docs/milestones/M7-preview-mode.md): one page
// at a time, of the images of the current location in the order of the
// thumbnail view. A page is loaded in the background (PageLoader) and drawn
// where PageGeometry places it, from the image scaled down for the screen; at
// 100% or more, from the whole image. The page shown stays until the next one
// is ready, and "Loading…" shows when that takes more than half a second.
class PreviewPanel : public QAbstractScrollArea {
    Q_OBJECT

public:
    // How long a page may take to load before "Loading…" shows.
    static constexpr int kLoadingNoticeDelayMs = 500;

    // The scheduler must outlive the panel: the loading uses it.
    PreviewPanel(ContentNavigator& navigator, const ImageLoader& loader, TaskScheduler& scheduler,
                 QWidget* parent = nullptr);

    // Shows the image at path, of the current location; which page it is is
    // known once the location is listed. The page shown stays until it is
    // ready.
    void ShowPage(const VfsPath& path);
    // Loads the page shown again (refreshing).
    void Reload();
    // Shows nothing: drops the loading and lets the page go (leaving the
    // preview mode).
    void Clear();

    // The pages: the images of the current location, in sort order.
    int GetPageCount() const { return static_cast<int>(pages_.size()); }
    // The page shown or being loaded: -1 when it is not among the pages (yet).
    int GetPageIndex() const { return index_; }
    // Its image; empty when there is none.
    VfsPath GetPagePath() const { return path_; }
    // A page asked for is not shown yet.
    bool IsLoading() const { return loader_.IsLoading(); }

    // What is shown (tests): the notice on the page ("Loading…"), the page
    // loaded, the image drawn for it, and where.
    QString GetNotice() const { return notice_; }
    const LoadedPage& GetPage() const { return page_; }
    const QImage& GetScaledImage() const { return scaled_; }
    const PageGeometry& GetGeometry() const { return geometry_; }

signals:
    // The page asked for is shown, or failed: --screenshot waits for this.
    void PageShown();
    // The page asked for, its number or the number of pages changed.
    void PageChanged();
    // The location has no images (any more): no page to show.
    void NoPages();
    // Esc: back to the thumbnails.
    void LeaveRequested();

protected:
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void OnLocationChanged();
    void OnItemsReady();
    void OnPageLoaded(const LoadedPage& page);
    void OnPageScaled(const QImage& image, int quarter_turns, QSize size);
    void OnLoadingDelayElapsed();
    // Loads path_ for the viewport as it is.
    void Load();
    // The viewport changed: the page is placed again, and scaled again when
    // needed.
    void UpdateViewport();
    // Asks for the page scaled to its size on the screen, unless the image
    // drawn is that already, or the page is drawn from the whole image.
    void ScaleIfNeeded();
    int IndexOf(const VfsPath& path) const;
    void DrawPage(QPainter& painter) const;
    void DrawNotice(QPainter& painter) const;

    ContentNavigator& navigator_;
    PageLoader loader_;
    PageGeometry geometry_;
    QList<VfsNode> pages_;
    int index_ = -1;
    VfsPath path_;     // the page asked for
    LoadedPage page_;  // the page shown
    // The page scaled down for the screen, turned by scaled_turns_. Until a
    // new size arrives (the window was resized), the one before, stretched.
    QImage scaled_;
    int scaled_turns_ = 0;
    // The scaling asked for last, not to ask for it twice.
    QSize requested_size_;
    int requested_turns_ = 0;
    QTimer loading_delay_;
    QString notice_;
};

}  // namespace tsuzuku
