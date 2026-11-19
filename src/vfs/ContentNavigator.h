#pragma once

#include <QList>
#include <QObject>
#include <QThreadPool>

#include <atomic>
#include <memory>
#include <optional>

#include "vfs/Vfs.h"

namespace tsuzuku {

// The current location, the history and the navigation operations
// (docs/project_plan.md, ContentNavigator). The views show what it holds and
// call it to move around. Listing runs on background threads: the location
// changes at once (LocationChanged), the items follow (ItemsReady). When the
// location changes again before a listing finishes, that listing's result is
// dropped.
class ContentNavigator : public QObject {
    Q_OBJECT

public:
    // vfs must outlive this object.
    explicit ContentNavigator(Vfs& vfs, QObject* parent = nullptr);
    ~ContentNavigator() override;  // waits for the listings still running

    // Goes to a folder (or archive) and lists it. select: the item to select
    // once listed, for example an image opened from the command line. Going to
    // the current location lists it again, like Refresh().
    void Navigate(const VfsPath& location, const std::optional<VfsPath>& select = std::nullopt);

    // Empty before the first Navigate().
    VfsPath GetLocation() const;

    // The items of the current location in sort order, and only the images.
    // Empty while a new location is being listed, and when listing failed.
    QList<VfsNode> GetItems() const { return items_; }
    QList<VfsNode> GetImages() const;

    // Why the current location could not be listed; nothing when it was.
    std::optional<VfsError> GetError() const { return error_; }

    // Between LocationChanged() (or Refresh()) and ItemsReady().
    bool IsListing() const { return listing_; }

    // The item to select when ItemsReady() arrives: the folder just left after
    // going up or back, or the one given to Navigate(), Refresh() or
    // SetSortOptions().
    std::optional<VfsPath> GetSelection() const { return selection_; }

    SortOptions GetSortOptions() const { return sort_; }

    // Sorts the current items again, in memory, and emits ItemsReady() at once.
    // Without a location, only the order is kept for the next one.
    void SetSortOptions(const SortOptions& sort,
                        const std::optional<VfsPath>& select = std::nullopt);

    // Lists the current location again, keeping the current items until the
    // new ones are ready (no LocationChanged()).
    void Refresh(const std::optional<VfsPath>& select = std::nullopt);

    // One level up, selecting the folder left. False at a root.
    bool CanGoUp() const;
    bool GoUp();

    // The next or previous folder or archive in the parent (the next volume).
    // False when there is none. The parent is listed on the calling thread.
    bool GoToNextSibling();
    bool GoToPreviousSibling();

    // Goes to the nearest folder or archive after or before the location
    // that has images (Vfs::NearestFolderWithImages()): the next or previous
    // volume in the preview mode. Found on a background thread, as it lists
    // the parent and opens archives to look into them (M7-R5): once found,
    // goes there as Navigate() does; FolderNotFound() when there is none.
    // False, without searching, when there is no location or a search is
    // running. Going anywhere else meanwhile, or CancelFolderSearch(), drops
    // the search.
    bool GoToNextFolderWithImages();
    bool GoToPreviousFolderWithImages();
    bool IsFindingFolder() const { return finding_; }
    void CancelFolderSearch();

    // The names in archives were decoded again (another encoding): the
    // paths in them may not be found. The locations in archives in the
    // history go to the archives' roots (merged when they are then the same
    // step), and what to select in archives is forgotten. In an archive, its
    // root is listed (LocationChanged()); elsewhere the location stays.
    void ResetPathsInArchives();

    // The history of locations, like a web browser's.
    bool CanGoBack() const;
    bool CanGoForward() const;
    bool GoBack();
    bool GoForward();

    // Forgets the location, the items and the history: back to the state
    // before the first Navigate(). A listing still running is dropped.
    // Emits LocationChanged() with an empty location.
    void Clear();

    // For tests: waits until the listings (and folder searches) running in
    // the background have finished. Their results arrive with the next pass
    // of the event loop.
    void WaitForBackgroundListing();

signals:
    // The location changed and its listing started; the items are empty until
    // ItemsReady(). Also the moment the back, forward and up states may change.
    void LocationChanged(const tsuzuku::VfsPath& location);

    // The listing finished, or the items were sorted again; see GetError().
    void ItemsReady();

    // GoToNextFolderWithImages() (step 1) or GoToPreviousFolderWithImages()
    // (step -1) found none: the location is unchanged.
    void FolderNotFound(int step);

private:
    struct HistoryEntry {
        VfsPath location;
        std::optional<VfsPath> selection;  // what to select when arriving here
    };

    // Moves to history_[index] and starts listing it.
    void EnterHistoryEntry(qsizetype index);
    void StartListing(const std::optional<VfsPath>& select);
    void OnListed(quint64 request, const SortOptions& sort, VfsListing listing);
    bool GoToSibling(int step);
    bool GoToFolderWithImages(int step);
    void OnFolderFound(quint64 search, int step, const std::optional<VfsPath>& folder);

    Vfs& vfs_;
    SortOptions sort_;
    QList<HistoryEntry> history_;
    qsizetype history_index_ = -1;
    QList<VfsNode> items_;
    std::optional<VfsError> error_;
    std::optional<VfsPath> selection_;
    bool listing_ = false;
    quint64 request_ = 0;  // the listing whose result is wanted
    bool finding_ = false;
    quint64 search_ = 0;  // the folder search whose result is wanted
    QThreadPool pool_;
    // Set when the search running is dropped: it stops looking (the
    // destructor waits for it).
    std::shared_ptr<std::atomic<bool>> search_cancelled_;
};

}  // namespace tsuzuku
