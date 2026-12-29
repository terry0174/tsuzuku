#pragma once

#include <QList>
#include <QObject>
#include <QThreadPool>

#include <atomic>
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
    // How many items the listing left out because their names are not UTF-8
    // (VfsListing::names_not_utf8); 0 while a new location is being listed.
    int GetNamesNotUtf8() const { return names_not_utf8_; }

    // Between LocationChanged() (or Refresh()) and ItemsReady().
    bool IsListing() const { return listing_; }
    // Listing, finding the folder to go to (GoToNextSibling()) or sorting
    // again in the background (IsSorting()): what the user waits for
    // (docs/milestones/M16.5-loading-and-reading-animation.md, 載入提示).
    // FindSibling() looks in the background: not busy.
    bool IsBusy() const { return listing_ || finding_ || sorting_; }

    // The item to select when ItemsReady() arrives: the folder just left after
    // going up or back, or the one given to Navigate(), Refresh() or
    // SetSortOptions().
    std::optional<VfsPath> GetSelection() const { return selection_; }

    SortOptions GetSortOptions() const { return sort_; }

    // From as many items as sorting again takes long for, a frame or more
    // (docs/milestones/M32-performance-settings.md, VFS-09).
    static constexpr qsizetype kBackgroundSortItems = 1000;

    // Sorts the current items again, in memory, and emits ItemsReady(): at
    // once below kBackgroundSortItems items; from that many on a listing
    // thread, the items as they were until then (IsSorting()). A listing
    // started meanwhile drops the sort: its result has the new order. While
    // listing, the result is sorted with the new order when it arrives.
    // Without a location, only the order is kept for the next one.
    void SetSortOptions(const SortOptions& sort,
                        const std::optional<VfsPath>& select = std::nullopt);
    // Sorting again in the background (SetSortOptions()).
    bool IsSorting() const { return sorting_; }
    // While IsSorting(): path is the item to select once sorted, the current
    // item moved meanwhile (the thumbnails view tells). Nothing otherwise.
    void MoveSelection(const VfsPath& path);

    // Lists the current location again, keeping the current items until the
    // new ones are ready (no LocationChanged()).
    void Refresh(const std::optional<VfsPath>& select = std::nullopt);

    // One level up, selecting the folder left. False at a root. Up into one
    // of the results browsed (OpenResult()), from a folder in it: browsing
    // them there again.
    bool CanGoUp() const;
    bool GoUp();

    // Goes to the next or previous folder or archive in the parent, in the
    // order of List(): the next volume, in both modes. Every one, with images
    // or not, as in a file manager (docs/milestones/M9.5-keyboard.md,
    // 切換資料夾的規則). Found on a background thread, as the parent is
    // listed (M7-R5): once found, goes there as Navigate() does;
    // FolderNotFound() when there is none (at either end, or at a root).
    // False, without searching, when there is no location or a search is
    // running. Going anywhere else meanwhile, or CancelFolderSearch(), drops
    // the search.
    bool GoToNextSibling();
    bool GoToPreviousSibling();
    bool IsFindingFolder() const { return finding_; }
    // Why the last search found no folder (FolderNotFound()).
    const SiblingResult& GetFolderNotFound() const { return folder_not_found_; }
    void CancelFolderSearch();
    // Finds the next (step 1) or previous (step -1) folder or archive as
    // GoToNextSibling() would, without going there: SiblingFound() with what
    // was found, unless the location changes meanwhile or this is called
    // again. For the name of the next volume (docs/milestones/
    // M14-reading-mode.md, 一本的結尾). Nothing without a location.
    void FindSibling(int step);

    // The names in archives were decoded again (another encoding): the
    // paths in them may not be found. The locations in archives in the
    // history go to the archives' roots (merged when they are then the same
    // step), and what to select in archives is forgotten. In an archive, its
    // root is listed (LocationChanged()); elsewhere the location stays. With
    // host, only in that archive (an encoding chosen for it, M17).
    void ResetPathsInArchives(const QString& host = QString());

    // The folder or file from renamed to (the folder tree's, docs/
    // milestones/M28.5-left-bar.md, 設計重點 9.3): the history's locations
    // and what they select named as they are now (RenamedPath()). The
    // location in it is the same place: LocationRenamed(), not
    // LocationChanged(), and listed again as Refresh() lists it, what it
    // selects kept; its items renamed meanwhile.
    void RenamePaths(const QString& from, const QString& to);
    // A number a view gives the current place in the history, to know it
    // again going back or forward there: the thumbnails' search of the
    // subfolders (docs/milestones/M29-search-covers-sort.md, 設計重點 2.7).
    // 0: none, as a new place has; going to the location again (Refresh())
    // keeps it.
    void SetHistoryTag(quint64 tag);
    quint64 GetHistoryTag() const;

    // Going through the results of a search (docs/milestones/
    // M29-search-covers-sort.md, M29-02): results, the folders and archives
    // a search found, in the order it shows them; tag, the history tag of
    // the place that shows them (SetHistoryTag()); text, what was searched
    // for. Goes to result, one of them, as Navigate() goes, the place
    // reached browsing them: from there the next and previous folders are
    // the results' (GoToNextSibling(), FindSibling(); in_results), each a new
    // place in the history, browsing them too, and coming back to such a
    // place browses them again. Going anywhere else is not browsing them.
    // One search's results at a time: browsing another's, or
    // StopBrowsingResults(), ends it.
    void OpenResult(quint64 tag, const QString& text, const QList<VfsPath>& results,
                    const VfsPath& result);
    // More results found for tag meanwhile: those browsed from now on.
    void SetResults(quint64 tag, const QList<VfsPath>& results);
    // The results not browsed any more: the folders beside again.
    void StopBrowsingResults();
    // The location is one of the results browsed, reached browsing them.
    bool IsBrowsingResults() const { return GetResultIndex() >= 0; }
    // The results' tag (OpenResult()) and text; 0 and empty when none.
    quint64 GetResultsTag() const { return results_tag_; }
    const QString& GetResultsText() const { return results_text_; }
    // The location's place among the results browsed, 0 the first; -1 when
    // not browsing them. How many there are.
    int GetResultIndex() const;
    int GetResultCount() const { return int(results_.size()); }
    // Back to the place that shows the results browsed, as GoBack() goes
    // back: false when not browsing them, or that place is gone.
    bool GoBackToResults();
    // GoBackToResults() would go back.
    bool CanGoBackToResults() const { return FindResultsPlace() >= 0; }

    // The history of locations, like a web browser's.
    bool CanGoBack() const;
    bool CanGoForward() const;
    bool GoBack();
    bool GoForward();

    // Forgets the location, the items and the history: back to the state
    // before the first Navigate(). A listing still running is dropped.
    // Emits LocationChanged() with an empty location.
    void Clear();

    // For tests: waits until the listings, folder searches and sorts running
    // in the background have finished. Their results arrive with the next
    // pass of the event loop.
    void WaitForBackgroundListing();

signals:
    // A listing of location is about to start: the backend is not asked yet.
    // The window marks the archive being read then (docs/milestones/
    // M24-core-fixes.md); LocationChanged() comes after.
    void ListingStarts(const tsuzuku::VfsPath& location);
    // The location renamed (RenamePaths()): the same place by another name.
    void LocationRenamed(const tsuzuku::VfsPath& location);
    // The location changed and its listing started; the items are empty until
    // ItemsReady(). Also the moment the back, forward and up states may change.
    void LocationChanged(const tsuzuku::VfsPath& location);

    // The listing finished, or the items were sorted again; see GetError().
    void ItemsReady();

    // GoToNextSibling() (step 1) or GoToPreviousSibling() (step -1) found
    // none: the location is unchanged. GetFolderNotFound() says why.
    void FolderNotFound(int step);
    // CancelFolderSearch() dropped a search for a folder before it ended
    // (also through ResetPathsInArchives()): who waits for it waits no more
    // (docs/milestones/M24-core-fixes.md). Also told before another location
    // gone to drops it, or drops the folder found before it was listed
    // (RD-03, PV-01, M31.5): that location is not the one waited for.
    void FolderSearchCanceled();

    // What FindSibling(step) found beside the location.
    void SiblingFound(int step, const tsuzuku::SiblingResult& result);

    // IsBusy() changed: once for a folder found and then listed.
    void BusyChanged();
    // Browsing the results started or ended, or the location's place among
    // them or their number changed (IsBrowsingResults(), GetResultIndex(),
    // GetResultCount()).
    void ResultsBrowsingChanged();

private:
    struct HistoryEntry {
        VfsPath location;
        std::optional<VfsPath> selection;  // what to select when arriving here
        quint64 tag = 0;                   // SetHistoryTag()
        quint64 results = 0;               // reached browsing the results of this tag
        // In within_root, one of the results of this tag, reached from it
        // browsing them or from such a place: up into it browses them again
        // (GoUp()).
        quint64 within = 0;
        VfsPath within_root{};
    };

    // Navigate(), the place reached browsing the results of tag results (0:
    // none).
    void NavigateTo(const VfsPath& location, const std::optional<VfsPath>& select, quint64 results);
    // Moves to history_[index] and starts listing it. Back from a child, the
    // child is selected, unless a new step asked for another (selection_asked;
    // M31.5, VFS-06).
    void EnterHistoryEntry(qsizetype index, bool selection_asked = false);
    // The next (step 1) or previous result, or that there is none (AtEnd).
    SiblingResult ResultBeside(int step) const;
    // The place in the history before the location that shows the results
    // browsed; -1 when not browsing them, or that place is gone.
    qsizetype FindResultsPlace() const;
    // ResultsBrowsingChanged() when browsing is not as told last.
    void UpdateBrowsing();
    void StartListing(const std::optional<VfsPath>& select);
    // Sorts a copy of the items on a listing thread (SetSortOptions()).
    void StartSorting();
    void OnSorted(quint64 sorting, QList<VfsNode> nodes);
    // Drops a sort in the background: its result is not wanted.
    void DropSorting();
    void OnListed(quint64 request, const SortOptions& sort, VfsListing listing);
    bool GoToSibling(int step);
    void OnFolderFound(quint64 search, int step, const SiblingResult& result);
    // Drops the search for a folder beside, and the folder found gone to not
    // listed yet, without telling: whether either was (the caller tells).
    bool DropFolderSearch();
    // BusyChanged() when IsBusy() is not what was told last.
    void UpdateBusy();

    Vfs& vfs_;
    SortOptions sort_;
    QList<HistoryEntry> history_;
    qsizetype history_index_ = -1;
    QList<VfsNode> items_;
    std::optional<VfsError> error_;
    int names_not_utf8_ = 0;
    std::optional<VfsPath> selection_;
    bool listing_ = false;
    quint64 request_ = 0;  // the listing whose result is wanted
    bool sorting_ = false;
    // The sort whose result is wanted; read by the sorting thread too, which
    // skips one no longer wanted before it starts.
    std::atomic<quint64> sorting_request_{0};
    bool finding_ = false;
    // The folder found gone to, its listing not ready yet (RD-03, PV-01).
    bool arriving_ = false;
    quint64 search_ = 0;  // the folder search whose result is wanted
    quint64 lookup_ = 0;  // FindSibling()'s search whose result is wanted
    bool busy_ = false;   // IsBusy() as told last
    SiblingResult folder_not_found_;
    quint64 results_tag_ = 0;  // OpenResult()
    QString results_text_;
    QList<VfsPath> results_;
    // Browsing as told last: the place among the results, and how many.
    std::pair<int, int> browsing_{-1, 0};
    QThreadPool pool_;
    // Sorting again (StartSorting()): a thread of its own, not after the
    // listings and the looks beside (FindSibling()) on pool_ (the code review
    // of M32's first delivery). Last: gone first, its task with it, before
    // what the task reads.
    QThreadPool sort_pool_;
};

}  // namespace tsuzuku
