#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QPointer>
#include <QSet>
#include <QSize>
#include <QTimer>
#include <QWidget>

#include <utility>

#include "diagnostics/LoadError.h"
#include "vfs/ContentNavigator.h"

class QLabel;
class QListView;
class QStackedLayout;

namespace tsuzuku {

class ThumbnailDelegate;
class ThumbnailModel;
class ThumbnailService;

// The thumbnail view (docs/project_plan.md, 縮圖模式; M3 figures 1 to 3): the
// items of the current location in a grid, or a message when there is nothing
// to show. It follows the navigator; what an activated item opens is up to the
// main window.
//
// The thumbnails are asked for as the view moves (docs/milestones/
// M5-thumbnails.md, 延遲載入與取消): those in view first, left to right and top
// to bottom, then the next page and the previous one. Each new request drops
// the jobs that have not started for what scrolled away.
class ThumbnailPanel : public QWidget {
    Q_OBJECT

public:
    // thumbnail_size: the side of the square in logical pixels
    // (viewer.thumbnail_mode.thumbnail_size).
    ThumbnailPanel(ContentNavigator& navigator, int thumbnail_size, QWidget* parent = nullptr);

    // Where the thumbnails come from; null shows the system's icons only.
    void SetThumbnailService(ThumbnailService* service);

    // Changes the size of the cells; the columns follow the width, and the
    // thumbnails are made again for the new size.
    void SetThumbnailSize(int size);
    int GetThumbnailSize() const { return thumbnail_size_; }
    QSize GetCellSize() const;

    // The box of the thumbnails in pixels: the thumbnail size times the scale
    // of the screen (200 at 150% is 300), so that they are sharp.
    static QSize BoxFor(int thumbnail_size, qreal scale);
    QSize GetThumbnailBox() const;

    // The items to make thumbnails for, in order: those in view, then the
    // next page, then the previous page (nearest first).
    QList<VfsNode> GetWantedNodes() const;

    // Asks for the thumbnails of GetWantedNodes(). Done after scrolling,
    // resizing and listing, once those settle; public for tests.
    void RequestThumbnails();

    // Drops the thumbnails of the items, so that they are made again with the
    // next listing (refresh, F5).
    void RefreshThumbnails();

    // The prompt to open something: there is no location yet.
    void ShowWelcome();

    // The selected item; nullptr when none.
    const VfsNode* GetSelectedNode() const;

    // From a new location until the thumbnails in view are made (or failed).
    bool IsFirstScreenPending() const { return first_screen_pending_; }

signals:
    // Double-click or Enter on an item.
    void ItemActivated(const tsuzuku::VfsNode& node);
    void SelectedNodeChanged();
    // The thumbnails in view of a new location are made, or failed, or there
    // are none: once per location.
    void FirstScreenShown();
    // The thumbnail of an image of the current location failed: once per
    // visit, also when it comes from the cache.
    void ThumbnailFailed(const tsuzuku::LoadError& error);

protected:
    void changeEvent(QEvent* event) override;
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void OnLocationChanged();
    void OnItemsReady();
    void OnLoadingDelayElapsed();
    void ShowList();
    void ShowMessage(const QString& message, const QString& detail = QString());
    void UpdateCellSize();
    void ActivateCurrent();

    // The first and last rows in view; first > last when none.
    std::pair<int, int> VisibleRows() const;
    void ScheduleRequests();
    void OnThumbnailChanged(const VfsPath& path);
    void ReportIfFailed(const VfsNode& node);
    // Ends the first screen once its thumbnails are all made.
    void CheckFirstScreen();
    void FinishFirstScreen();

    ContentNavigator& navigator_;
    int thumbnail_size_;
    ThumbnailModel* model_ = nullptr;
    ThumbnailDelegate* delegate_ = nullptr;
    QListView* list_ = nullptr;
    QWidget* message_page_ = nullptr;
    QLabel* message_ = nullptr;
    QLabel* detail_ = nullptr;
    QStackedLayout* pages_ = nullptr;
    QTimer loading_delay_;

    QPointer<ThumbnailService> service_;
    QTimer request_timer_;    // gathers the changes of one pass of the event loop
    QSet<VfsPath> reported_;  // the failed images reported in this visit
    bool first_screen_pending_ = false;
    bool first_screen_known_ = false;  // the items in view have been taken
    QList<VfsNode> first_screen_;
    QElapsedTimer first_screen_timer_;
};

}  // namespace tsuzuku
