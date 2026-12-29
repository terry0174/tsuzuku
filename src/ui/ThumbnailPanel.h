#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QPersistentModelIndex>
#include <QPixmap>
#include <QPointer>
#include <QSet>
#include <QSize>
#include <QTimer>
#include <QWidget>

#include <map>
#include <optional>
#include <utility>

#include "core/KeyAction.h"
#include "core/NameFilter.h"
#include "core/SearchOptions.h"
#include "diagnostics/LoadError.h"
#include "library/ReadingHistory.h"
#include "ui/DropTarget.h"
#include "vfs/ContentNavigator.h"

class QAction;
class QContextMenuEvent;
class QLabel;
class QMenu;
class QLineEdit;
class QMouseEvent;
class QStackedLayout;

namespace tsuzuku {

class KeyboardShortcutManager;
class PageErrorView;
class FolderImagesCheck;
class SearchBar;
class SubfolderSearch;
class ThumbnailDelegate;
class ThumbnailListView;
class ThumbnailModel;
class ThumbnailService;
class WelcomeView;

// The thumbnail view (docs/project_plan.md, 縮圖模式; M3 figures 1 to 3): the
// items of the current location in a grid, or a message when there is nothing
// to show. It follows the navigator; what an activated item opens is up to the
// main window.
//
// The thumbnails are asked for as the view moves (docs/milestones/
// M5-thumbnails.md, 延遲載入與取消): those in view first, left to right and top
// to bottom, then the next page and the previous one. Each new request drops
// the jobs that have not started for what scrolled away.
class ThumbnailPanel : public QWidget, public IDropTarget {
    Q_OBJECT

public:
    // thumbnail_size: the side of the square in logical pixels
    // (viewer.thumbnail_mode.thumbnail_size).
    ThumbnailPanel(ContentNavigator& navigator, int thumbnail_size, QWidget* parent = nullptr);
    // A name still edited is not asked for: see the definition.
    ~ThumbnailPanel() override;

    // Where the thumbnails come from; null shows the system's icons only.
    void SetThumbnailService(ThumbnailService* service);

    // Creates the actions of the thumbnail view's shortcuts (docs/project_plan.md,
    // 快速鍵管理系統: select up, down, left and right, open, select all) on this
    // panel: they work while it has the focus and follow the shortcuts the user
    // changes. Called once, by the main window.
    void SetShortcuts(KeyboardShortcutManager& shortcuts);
    // The action of a thumbnail-mode KeyAction, for the menus; null before
    // SetShortcuts() and for the actions of other contexts.
    QAction* GetAction(KeyAction action) const;

    // Changes the size of the cells; the columns follow the width, and the
    // thumbnails are made again for the new size. Ctrl+=, Ctrl+- and
    // Ctrl+wheel go through the steps in SettingSteps.h.
    void SetThumbnailSize(int size);
    int GetThumbnailSize() const { return thumbnail_size_; }

    // Shows or hides the names under the thumbnails
    // (viewer.thumbnail_mode.show_filenames); hidden, they are in the tooltip.
    void SetShowFilenames(bool show);
    // The size of the names in points; 0: the interface's. The cells
    // follow at once.
    void SetFilenameFontSize(int point_size);
    // A cell for the thumbnail size and the names' font, before the width of
    // a row is shared among its cells (FitCellsToWidth(); the grid's size is
    // as tall, and as wide or wider).
    QSize GetCellSize() const { return cell_; }
    // The width the cells of a row share (FitCellsToWidth()): the list's
    // layout, which keeps room for the vertical scroll bar whether it is
    // shown or not.
    int GetRowWidth() const;

    // The box of the thumbnails in pixels: the thumbnail size times the scale
    // of the screen (200 at 150% is 300), so that they are sharp.
    static QSize BoxFor(int thumbnail_size, qreal scale);
    QSize GetThumbnailBox() const;

    // The items to make thumbnails for, in order: those in view (in_view of
    // them, when given), then the next page, then the previous page (nearest
    // first).
    QList<VfsNode> GetWantedNodes(int* in_view = nullptr) const;

    // Asks for the thumbnails of GetWantedNodes(). Done after scrolling,
    // resizing and listing, once those settle; public for tests.
    void RequestThumbnails();

    // Drops the thumbnails of the items, so that they are made again with the
    // next listing (refresh, F5).
    void RefreshThumbnails();
    // The same for nodes only, by their paths: made again once shown (an
    // archive's cover, after another encoding of its names).
    void RefreshThumbnails(const QList<VfsNode>& nodes);
    // The covers of the folders and archives listed here and shown (the
    // results of a search of the subfolders too) made again: another order
    // of the names (docs/milestones/M29-search-covers-sort.md, 設計重點 5).
    void RefreshContainerThumbnails();
    // Asks again for the thumbnails in view not made yet: those a file
    // operation held off (FileActions::HoldEnded(); docs/milestones/
    // M25-fixes-and-release.md). Not while the folder is being listed again:
    // its items are asked for once listed, not those gone.
    void RequestThumbnailsAgain();

    // The welcome screen in place of the items: there is no location
    // (docs/milestones/M30-startup-history.md, 設計重點 2). The keys with it
    // when the panel had them.
    void ShowWelcome();
    bool IsShowingWelcome() const;
    // The welcome screen, for the window to fill and follow.
    WelcomeView* GetWelcomeView() const { return welcome_; }

    // The item with the focus: what Enter opens, and what a refresh or a new
    // sort order keeps in view; nullptr when none.
    const VfsNode* GetCurrentNode() const;
    // The selected items, in the order of the view; several can be selected
    // with Ctrl, Shift, a rubber band or select all.
    QList<VfsNode> GetSelectedNodes() const;
    // What is selected, without listing the items: for what follows every
    // change of the selection (the status bar, the actions), which a rubber
    // band changes at every move of the mouse.
    struct SelectionSummary {
        qsizetype count = 0;
        qint64 file_bytes = 0;  // of the files: a folder has no size of its own
        bool has_files = false;
        const VfsNode* single = nullptr;  // the item when only one is selected
    };
    SelectionSummary GetSelectionSummary() const;
    bool HasSelection() const;
    // Whether the current item is selected too (Ctrl+click can take it out).
    bool IsCurrentNodeSelected() const;
    // Edits the name of the selected item in its cell, when only one is
    // (rename, M6-05); RenameRequested() follows when a new name is
    // confirmed. False when nothing could be edited.
    bool EditSelectedName();

    // Selects the items at paths, the first one the current item: what was
    // just pasted (in the file system), the page left in the preview mode
    // (in an archive too). Paths not listed are left out.
    void SelectItems(const QStringList& paths);
    void SelectItems(const QList<VfsPath>& paths);
    // The items cut to be moved (from the clipboard): drawn faint.
    void SetCutPaths(const QStringList& paths);
    // The book read last: its item shows the page read to (ThumbnailModel::
    // SetLastRead()).
    void SetLastRead(std::optional<ReadingHistory::Entry> entry);

    // What the shortcuts do; public for the menus.
    void SelectAll();
    // Emits ItemActivated() for the current item.
    void ActivateCurrent();

    // From a new location until the thumbnails in view are made (or failed).
    bool IsFirstScreenPending() const { return first_screen_pending_; }

    // The search (docs/milestones/M16.6-thumbnail-search.md): only the items
    // whose names hold every word of text are shown, in their order
    // (NameFilter); no words show them all. The selected items still shown
    // stay selected and the current one current, or else the first one shown
    // is current, not selected, at the top. The navigator keeps every item.
    // The search stays while the location is listed again or sorted; it is
    // dropped when the location changes, and when an item to select is hidden
    // by it (SelectItems(), the navigator's selection), so that it is seen.
    void SetFilterText(const QString& text);
    const QString& GetFilterText() const { return filter_text_; }
    // The search bar's conditions (docs/milestones/M29-search-covers-sort.md,
    // 設計重點 2.1, M29-01): set from outside (the settings) without
    // SearchOptionsChanged(). The kind filters the search, with a text only;
    // so do the folders without images left out, a folder shown once known
    // to hold images of its own (SetFolderImagesCheck()).
    void SetSearchOptions(const SearchOptions& options);
    SearchOptions GetSearchOptions() const { return search_options_; }
    // The search bar's conditions shown under its field (M29-01): set from
    // outside (the settings) without SearchConditionsShownChanged().
    void SetShowSearchConditions(bool shown);
    bool IsShowingSearchConditions() const;
    bool IsFiltered() const { return !filter_.IsEmpty(); }
    // The items shown: the location's, or those the search lets through.
    const QList<VfsNode>& GetShownNodes() const;

    // The search of the subfolders (docs/milestones/M29-search-covers-sort.md,
    // 設計重點 2): the walk, which the window keeps and which outlives the
    // panel; set once. The search bar open with its subfolders toggle lit
    // walks the location (the bar opened so, or the toggle lit there), and a
    // text typed then shows what was found that it lets through, in the order
    // of the results, each with the folder it is in under its name; no text,
    // the location's items. The bar closed, the toggle put out or another
    // location, the walk is stopped and what it found forgotten.
    void SetSubfolderSearch(SubfolderSearch* search);
    // Looks into the folders a search with the folders without images left
    // out lets through, whose items no walk has listed (docs/milestones/
    // M29-search-covers-sort.md, M29-01): the location's own, and those of a
    // search of the subfolders below its levels. The window keeps it; set
    // once. What it found is kept until a search begins (the bar opened),
    // also for a search shown again coming back; looked into again, shown as
    // it was meanwhile, as F5 lists the location again, and a file
    // operation's folders as their items change (FolderImagesCheck::
    // Recheck()). While the results of a search are browsed and no search
    // is shown, their folders not known yet are looked into (M29-02).
    void SetFolderImagesCheck(FolderImagesCheck* check);
    // Folders found are being looked into for the search (the folders
    // without images left out): the search goes on.
    bool IsLookingIntoFolders() const;
    // How many levels below the location a search of the subfolders goes
    // (viewer.search.levels). What was found went as far as the levels
    // before: walked again (RefreshSubfolderSearch()).
    void SetSearchLevels(int levels);
    // Going elsewhere keeps the search of the subfolders with its place in
    // the history (設計重點 2.7, 2.8): going back or forward there shows it
    // again, the bar, the text, the toggles, the selection and the scroll as
    // they were; what was found shown again, not walked again, unless a
    // search walked elsewhere since (the latest is kept), or the levels
    // changed. The walk goes on meanwhile. Closed, it is not kept.
    // F5 (設計重點 2.7): walks again, the view kept as it is once walked;
    // not showing the results, what is kept for going back is walked again
    // then (the hidden items shown or not, 設計重點 2.7).
    void RefreshSubfolderSearch();
    // A file operation renamed from to to (FileActions::PathMoved()): the
    // selection in the results follows it once what was found does (設計重點
    // 2.7); so do the searches kept for going back.
    void RenamePaths(const QString& from, const QString& to);

    // The results of a search of the subfolders grouped (docs/milestones/
    // M29-search-covers-sort.md, 設計重點 2.5): a group for each folder,
    // under a header with the folder and how many, in the order of the tree
    // of the folders (the location's first), reversed when descending; in
    // each, the order of the results. A header clicked folds or unfolds its
    // group, whose items are hidden then: the arrow keys, Select All and the
    // rubber band pass them by, and what was selected in it is not any more.
    // Folded groups are kept with the search (going back), not for the next.
    void SetSearchGrouping(const SearchGrouping& grouping);
    SearchGrouping GetSearchGrouping() const { return grouping_; }
    // The results shown in groups.
    bool IsGrouped() const { return IsShowingSubfolderResults() && grouping_.by_folder; }

    // Browsing the results of a search (docs/milestones/
    // M29-search-covers-sort.md, M29-02): the folders and archives the search
    // shows, in their order, those in folded groups left out; nothing
    // without a search.
    QList<VfsPath> GetResultStops() const;
    // One of them is opened, browsing them: the search is kept with its place
    // in the history (a search of the location alone too), to be shown again
    // coming back; and, a search of the subfolders, the results browsed
    // follow what its walk finds meanwhile (ContentNavigator::SetResults()).
    // Its place's history tag.
    quint64 KeepSearchForBrowsing();
    // The search shown again coming back (ContentNavigator::
    // GoBackToResults()) selects path, the result left, in place of the one
    // selected before; until the location changes again.
    void SelectOnReturn(const VfsPath& path);
    // The groups shown, in their order.
    int GetGroupCount() const { return int(groups_.size()); }
    VfsPath GetGroupFolder(int group) const;
    // The group of folder's items now; -1 when none.
    int GroupOf(const VfsPath& folder) const;
    // image, a result of a search of the subfolders: its page among its
    // folder's images as the search listed them, and how many; none when it
    // is not one (docs/milestones/M31-bug-fixes.md).
    std::optional<std::pair<int, int>> GetResultPage(const VfsPath& image) const;
    bool IsGroupFolded(int group) const;
    void SetGroupFolded(int group, bool folded);
    void ExpandAllGroups();
    void CollapseAllGroups();
    // Unfolds group alone, its header at the top.
    void ExpandOnlyGroup(int group);
    // Unfolds group and selects its items.
    void SelectGroup(int group);
    // Its folder, the search kept for coming back; the location's own, the
    // search closed.
    void OpenGroupFolder(int group);
    // The menu of group's header: "actionExpandOnlyGroup",
    // "actionExpandAllGroups", "actionCollapseAllGroups", "actionSelectGroup",
    // "actionOpenGroupFolder".
    QMenu* CreateGroupMenu(int group, QWidget* parent);
    // A group's header, in the viewport of the list (for tests).
    QRect GetGroupHeaderRect(int group) const;
    // The walk of the subfolders is this search's (started for it).
    bool IsSearchingSubfolders() const { return searching_subfolders_; }
    // The items shown are what was found in the subfolders.
    bool IsShowingSubfolderResults() const { return searching_subfolders_ && IsFiltered(); }
    // That a search of the subfolders stopped at the limit (docs/milestones/
    // M29-search-covers-sort.md, 設計重點 2.3, M29-20): the window's notice,
    // and under "none found" when nothing was found in what it found.
    static QString LimitNotice();

    // The search bar (docs/milestones/M16.6-thumbnail-search.md, 搜尋列):
    // shown over the thumbnails at their top right, the keys in it, its text
    // selected (Ctrl+F, Edit → Search). Its text is the search
    // (SetFilterText()); Enter goes to the first item found.
    void OpenSearch();
    // The texts searched for, newest first, for Up and Down in the bar
    // (SearchBar::SetHistory(); docs/milestones/M29-search-covers-sort.md,
    // 設計重點 2.6).
    void SetSearchHistory(const QStringList& entries);
    // Closes it, showing every item again; the keys go to the items (Esc and
    // its ×). Also when the search is dropped (SetFilterText()).
    void CloseSearch();
    bool IsSearchOpen() const;
    // Its field, whose keys the window leaves to it (as the location's).
    QLineEdit* GetSearchField() const;

    // Dragging items (docs/milestones/M18.3-thumbnail-drag.md): an item
    // pressed and moved far enough starts a drag of the selected items
    // (DragRequested()); a press on the empty space still selects with a
    // rubber band. Whether those dragged can be let go on a folder here, to
    // move them there: not while another file operation runs.
    void SetMoveEnabled(bool enabled);

    // A place of the program's drags (IDropTarget, M18.3): the items dragged
    // (ThumbnailModel::kMimeType) go into a folder of the file system shown
    // here (MoveRequested() when let go), framed while the drag is over it;
    // not into one of them or a folder in one, the folder they are in (the
    // folder tree's items, M28.5-19), an archive or a folder in one, and
    // items in an archive, or not movable, go nowhere. Over one of them, or
    // the empty space, there is nothing for them; the other items refuse
    // them (M18.3-02), and let go there, MoveRefused(). Near the top and
    // bottom edges the view scrolls.
    QWidget* GetDropArea() const override;
    DropAnswer DragOver(const QMimeData& payload, const QPoint& global) override;
    void DragLeft() override;
    void Drop(const QMimeData& payload, const QPoint& global) override;
    void DropRefused(const QMimeData& payload, const QPoint& global) override;
    // Whether a drag near the top or bottom edge scrolls the view now (for
    // the tests).
    bool IsDragScrolling() const { return drag_scroll_timer_.isActive(); }

signals:
    // Double-click or Enter on an item.
    void ItemActivated(const tsuzuku::VfsNode& node);
    // The name of node was edited to name in its cell and confirmed; the
    // name differs, spaces at the ends aside.
    void RenameRequested(const tsuzuku::VfsNode& node, const QString& name);
    // The selection or the current item changed.
    void SelectionChanged();
    // The thumbnail size changed, by the shortcuts, Ctrl+wheel or
    // SetThumbnailSize().
    void ThumbnailSizeChanged(int size);
    // A context menu at global_pos, for the selected items (on_item) or for
    // the empty space: a right click on an item that is not selected selects
    // it alone first, one on the empty space clears the selection; the menu
    // key and Shift+F10 show it at the current item.
    void ContextMenuRequested(const QPoint& global_pos, bool on_item);
    // The thumbnails in view of a new location are made, or failed, or there
    // are none: once per location.
    void FirstScreenShown();
    // The thumbnail of an image of the current location failed: once per
    // visit, also when it comes from the cache.
    void ThumbnailFailed(const tsuzuku::LoadError& error);
    // The text of the search changed, or the search was dropped; the items
    // shown follow it already.
    void FilterChanged();
    // The results of a search of the subfolders shown again (more found, a
    // folder listed again): the error list follows them (docs/milestones/
    // M31-bug-fixes.md).
    void ResultsShown();
    // A condition of the search bar was changed: to be saved.
    void SearchOptionsChanged();
    // The search bar's conditions were shown or hidden: to be saved.
    void SearchConditionsShownChanged();
    // The text searched for was used, to be kept in the history (設計重點
    // 2.6, M29-06): Enter in the bar, or an item opened while it shows
    // them; typing paused for kKeepSearchMs, or the field left for another
    // widget, not when the bar closes. replacing: the text kept before in
    // this search (since the bar was opened), which this one was typed on
    // from (「特」, then 「特典」), to take the place of; empty when none.
    void SearchUsed(const QString& text, const QString& replacing);
    // An item was pressed and moved far enough (M18.3): a drag of nodes,
    // the selected items in the order of the view (the one pressed, when it
    // was not selected, is selected alone first), is to start, image beside
    // the mouse at global. The program's drag goes on from there (the main
    // window starts it); the moves and the release are its own.
    void DragRequested(const QList<tsuzuku::VfsNode>& nodes, const QPixmap& image,
                       const QPoint& global);
    // Items dragged were let go on folder, a folder of the file system shown
    // here: to move them there.
    void MoveRequested(const QList<tsuzuku::VfsPath>& items, const tsuzuku::VfsPath& folder);
    // Items dragged were let go where they were refused (DropRefused()).
    void MoveRefused(const QList<tsuzuku::VfsPath>& items);

protected:
    void changeEvent(QEvent* event) override;
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void OnLocationChanged();
    void OnItemsReady();
    void ShowList();
    // The message page in place of the list, the keys with it (M18-01).
    void ShowMessagePage();
    // page in place of the list or the message: the keys with it when one of
    // the pages had them, or nothing did.
    void ShowPage(QWidget* page);
    void ShowMessage(const QString& message);
    // Why the location cannot be listed, under title, as a page's error
    // (PageErrorView): detail is the library's or system's message, empty
    // when the reason says it.
    void ShowError(const QString& title, const VfsError& error, const QString& detail);
    void UpdateCellSize();
    // The cells as many in a row as fit at their size, the width left shared
    // among them (docs/milestones/M29-search-covers-sort.md, 設計重點 4): the
    // thumbnails stay as they are, centred in wider cells.
    void FitCellsToWidth();
    void OnContextMenu(const QContextMenuEvent& event);
    // Goes steps sizes up, or down when negative, keeping the item under
    // mouse (or else the current item) at the same height in the view.
    void StepThumbnailSize(int steps, std::optional<QPoint> mouse = std::nullopt);

    // The first and last rows in view; first > last when none.
    std::pair<int, int> VisibleRows() const;
    void ScheduleRequests();
    void OnThumbnailChanged(const VfsPath& path);
    // A thumbnail held off by a file operation (ThumbnailService::
    // ThumbnailHeldOff()): asked for again in a moment (held_off_timer_).
    void OnThumbnailHeldOff(const VfsPath& path);
    void ReportIfFailed(const VfsNode& node);
    // Ends the first screen once its thumbnails are all made.
    void CheckFirstScreen();
    void FinishFirstScreen();

    // The items the search lets through, in their order: all of them without
    // one. The names are normalized once per listing.
    QList<VfsNode> Filter(const QList<VfsNode>& items);

    // The search of the subfolders: walks the location, when the bar is open
    // with the subfolders toggle lit and nothing walks for it yet.
    void StartSubfolderSearch();
    // Stops the walk and forgets what it found; false when there was none.
    bool DropSubfolderSearch();
    // More found, or ordered again: shown at most so often while walking
    // (results_timer_).
    void OnSubfolderFound();
    // The walk ended.
    void OnSubfolderFinished();
    // Why the results are shown again.
    enum class ResultsUpdate {
        Now,    // at once: the search, or the location's listing, changed
        Typed,  // the text: when there are many, once typing pauses
        Found,  // more found while walking: keeping the view where it is
        // The walk ended, or the folders looked into (M29-01): the last found
        // at once, the view kept.
        Walked,
        // What was found changed (a file operation): at once, the view kept;
        // the current item renamed, followed (RenamePaths()); gone, the one
        // in its place.
        Changed,
    };
    void UpdateResults(ResultsUpdate why);
    // The indexes of the items found that the search lets through, in the
    // order of the results; the folders matched not known to hold images
    // asked for (the folders without images left out).
    QList<int> MatchResults();
    // A walk for a search of options' kind keeps the folders and archives
    // only (docs/milestones/M29-search-covers-sort.md, M29-10).
    static bool WalksContainersOnly(const SearchOptions& options);
    // What the walk found, or is finding, suits a search of options' kind;
    // walked again for it otherwise.
    bool WalkSuits(const SearchOptions& options) const;
    // The folders without images are left out: the condition, for a kind
    // that can find folders.
    bool ExcludesFoldersWithoutImages() const;
    // Shows those matched, keeping the selection; keep_view keeps the item
    // at the top of the view there, else the current one is scrolled to.
    void ShowResults(const QList<int>& matches, bool keep_view, bool changed = false);
    // The cells with a line more under the names, for the folders of the
    // results (ThumbnailDelegate::SetShowFolders()).
    void SetResultsLayout(bool results);
    // The groups shown laid out again, folded or not (folded_), the view
    // where it is; what is hidden no longer selected.
    void ApplyGroupLayouts();
    // Deselects what a folded group hides (a range selected with Shift).
    void DropHiddenSelection();
    // Not grouped any more: the location's items, or no results.
    void ClearGroups();
    // Expand All and Collapse All only while grouped.
    void UpdateGroupActions();
    // A search of the subfolders, as left (and as shown again).
    struct ParkedSearch {
        VfsPath root;
        QString text;
        SearchOptions options;
        QList<VfsPath> selected;
        std::optional<VfsPath> current;
        int scroll = 0;
        QSet<VfsPath> folded;
        quint64 left = 0;  // when it was left, the order of being kept
    };
    // The search shown, as it is now.
    ParkedSearch SearchAsItIs() const;
    // Left for another location: kept with its place in the history.
    void ParkSubfolderSearch();
    // A search left kept under tag, the latest kMaxParked.
    void Park(quint64 tag, ParkedSearch parked);
    // Back at the place of search tag, listed.
    void RestoreSubfolderSearch(quint64 tag, const ParkedSearch& parked);
    // So, a search of the location alone, kept for browsing (M29-02).
    void RestoreFolderSearch(quint64 tag, const ParkedSearch& parked);
    // The indexes of the items found that filter and options let through, in
    // the order of the results; the folders not known to hold images added
    // to unknown (when given), not let through.
    QList<int> MatchItems(const NameFilter& filter, const SearchOptions& options,
                          QList<VfsPath>* unknown) const;
    // The folders and archives of matches, in the order shown, the groups'
    // in folded left out (M29-02).
    QList<VfsPath> StopsOf(const QList<int>& matches, const QSet<VfsPath>& folded) const;
    // The results browsed follow what the walk found and the folders looked
    // into (M29-02): the search browsed kept for coming back, the latest
    // walk's; and asks for its folders not known yet while no search is
    // shown.
    void UpdateBrowsedResults();
    // The folders to look into (M29-01): unknown, the search shown's; none
    // shown, those of the results browsed (M29-02).
    void RequestFolderImages(const QList<VfsPath>& unknown);
    // Whether folder was looked into (M29-01): then *holds_images, and
    // *stale when it is to be looked into again; false before, or without
    // the folders looked into.
    bool LookedInto(const VfsPath& folder, bool* holds_images, bool* stale) const;
    // Shows Filter() of the navigator's items, keeping the selection;
    // keep_view keeps the item at the top of the view there (more found:
    // the folders looked into), else the current one is scrolled to.
    void ApplyFilter(bool keep_view = false);
    // The message in place of the items when the search lets none through:
    // that it goes on while it does, else that none matches.
    void ShowSearchMessage();
    // What the folders looked into hold, forgotten: a search begins.
    void ForgetFolderImages();
    // The text searched for kept (SearchUsed()): always (Enter, a result
    // opened), or when it is not the one kept last.
    void KeepSearchText(bool always);
    // A search begins or ends: what was kept in it forgotten.
    void ForgetKeptSearchText();
    // Forgets the search and closes its bar, without showing the items again;
    // false when there was no text. FilterChanged() is for the caller to
    // emit, once it shows them.
    bool DropSearch();
    void ShowNoMatch();
    // Over the thumbnails (or the message in their place) at the top right,
    // left of the scroll bar, as far from the edges as the toasts.
    void PlaceSearchBar();
    // Enter in the search bar: the keys to the first item found.
    void OnSearchAccepted();
    // The keys to the items: the list, or the message in its place.
    void FocusItems();

    // The left button on the viewport: pressed on an item and moved far
    // enough, a drag (DragRequested()); its moves until then are taken, so
    // that the selection stays. True when the event is taken.
    bool OnViewportMouse(QMouseEvent* event);
    // The image of a drag: the cell of pressed (in view, which the first
    // selected may not be), with how many when count > 1.
    QPixmap DragImageOf(const QModelIndex& pressed, qsizetype count) const;
    // Whether items can be moved into a folder here: moving on, the items
    // shown, none in an archive.
    bool CanMove(const QList<VfsPath>& items) const;
    // The row of the folder at pos (in the viewport) that items would go
    // into; -1 when none, and when they are not movable.
    int DropRowAt(const QList<VfsPath>& items, bool movable, const QPoint& pos) const;
    // A drag near the top or bottom edge: a step scrolled, the folder under
    // it again.
    void ScrollForDrag();

    ContentNavigator& navigator_;
    int thumbnail_size_;
    bool show_filenames_ = true;
    int filename_font_size_ = 0;  // 0: the interface's
    QSize cell_;                  // GetCellSize()
    int wheel_delta_ = 0;         // Ctrl+wheel turned by less than a step so far
    ThumbnailModel* model_ = nullptr;
    ThumbnailDelegate* delegate_ = nullptr;
    ThumbnailListView* list_ = nullptr;
    std::map<KeyAction, QAction*> actions_;  // the shortcuts' actions, children of this panel
    QWidget* message_page_ = nullptr;
    QLabel* message_ = nullptr;
    PageErrorView* error_view_ = nullptr;  // in place of message_ (M17-01)
    WelcomeView* welcome_ = nullptr;       // no location (M30)
    QStackedLayout* pages_ = nullptr;

    QPointer<ThumbnailService> service_;
    QTimer request_timer_;  // gathers the changes of one pass of the event loop
    // The thumbnails held off by a file operation are asked for again after
    // it (docs/milestones/M25-fixes-and-release.md, code review).
    static constexpr int kHeldOffRetryMs = 250;
    QTimer held_off_timer_;
    QSet<VfsPath> reported_;  // the failed images reported in this visit
    bool first_screen_pending_ = false;
    bool first_screen_known_ = false;  // the items in view have been taken
    QList<VfsNode> first_screen_;
    QElapsedTimer first_screen_timer_;

    QPersistentModelIndex press_index_;  // the item pressed on, while the button is held
    QPoint press_pos_;                   // where, in the viewport
    bool drag_requested_ = false;        // DragRequested() until the button is let go
    bool ignoring_press_ = false;        // moved from an item taken out with Ctrl: no drag
    bool move_enabled_ = true;           // SetMoveEnabled()
    QList<VfsPath> drag_items_;          // what the drag over it carries
    QPoint drag_pos_;                    // where it is, in the viewport
    QTimer drag_scroll_timer_;           // ScrollForDrag()

    SearchBar* search_bar_ = nullptr;
    QString filter_text_;  // as typed
    // The text kept in this search (KeepSearchText()), and whether it was not
    // in the history before: a text typed on from it takes its place.
    static constexpr int kKeepSearchMs = 1000;  // typing paused this long: kept
    QTimer keep_timer_;
    QString kept_;
    bool kept_new_ = false;
    QStringList history_entries_;  // SetSearchHistory()
    bool dropping_ = false;        // DropSearch() closes the bar: nothing kept
    NameFilter filter_;
    SearchOptions search_options_;                 // SetSearchOptions()
    SubfolderSearch* subfolder_search_ = nullptr;  // SetSubfolderSearch()
    FolderImagesCheck* folder_images_ = nullptr;   // SetFolderImagesCheck()
    int search_levels_ = 5;                        // SetSearchLevels()
    bool searching_subfolders_ = false;            // IsSearchingSubfolders()
    bool results_layout_ = false;                  // SetResultsLayout()
    // The results shown again later: once typing pauses (kTypingPauseMs),
    // or a batch found while walking, at most so often (kResultsMs, longer
    // when showing them takes long).
    QTimer results_timer_;
    bool results_keep_view_ = false;  // only batches found wait for results_timer_
    bool results_changed_ = false;    // a file operation's change waits for it too
    QElapsedTimer since_results_;     // since the results were last shown
    qint64 results_cost_ms_ = 0;      // how long that took
    // The left button held over the view, and when it was last pressed
    // (IsViewBusy()).
    mutable bool left_held_ = false;  // IsViewBusy() drops it once let go
    QElapsedTimer last_press_;
    // The searches left, by the tags of their places in the history; the
    // latest kMaxParked.
    static constexpr int kMaxParked = 20;
    QHash<quint64, ParkedSearch> parked_;
    quint64 search_tag_ = 0;   // the place of the search shown
    quint64 walk_tag_ = 0;     // the place whose walk the search object holds
    quint64 last_tag_ = 0;     // the tags given so far
    quint64 last_parked_ = 0;  // ParkedSearch::left given so far
    // Back at a place with a search parked: shown once listed.
    std::optional<std::pair<quint64, ParkedSearch>> restoring_;
    // A search of the location alone kept for browsing its results
    // (KeepSearchForBrowsing()): its place's tag, 0 when none, and the
    // location, to keep it as it is left.
    quint64 folder_search_tag_ = 0;
    VfsPath folder_search_root_;
    // Its folders and archives matched, those of browsed (M29-02).
    struct BrowsedFolderSearch {
        quint64 tag = 0;
        bool exclude = false;  // the folders without images left out
        QList<VfsNode> candidates;
    };
    BrowsedFolderSearch browsed_folders_;
    // The folders of the results browsed not known to hold images yet.
    QList<VfsPath> browsed_unknown_;
    std::optional<VfsPath> select_on_return_;  // SelectOnReturn()
    // The selection and the scroll to show the results with once walked
    // (shown again, or walked again).
    std::optional<ParkedSearch> results_view_;
    // RenamePaths(), until the results change.
    QList<std::pair<QString, QString>> renamed_;
    SearchGrouping grouping_;  // SetSearchGrouping()
    // A group of the results shown.
    struct ResultGroup {
        VfsPath folder;
        QString title;
        int first = 0;  // its first row
        int count = 0;
    };
    QList<ResultGroup> groups_;  // shown, in order; none when not grouped
    // Whether a and b are the same groups (ShowResults()).
    static bool SameGroups(const QList<ResultGroup>& a, const QList<ResultGroup>& b);
    // In use: a name edited, the left button held over the view, or between
    // the clicks of a double click; results found in the background wait
    // (docs/milestones/M31-bug-fixes.md).
    bool IsViewBusy() const;
    // The items in view, each with how far above the view's top it is; none
    // at the top (ShowResults(), ApplyFilter()).
    QList<std::pair<VfsPath, int>> ItemsInView() const;
    // The first of items still shown (not folded away), its row and how far
    // above the top; -1 when none.
    std::pair<int, int> FirstStillShown(const QList<std::pair<VfsPath, int>>& items) const;
    QSet<VfsPath> folded_;          // the groups folded, by their folders
    bool dropping_hidden_ = false;  // DropHiddenSelection() deselecting
    bool header_pressed_ = false;   // a header took the press: its release too
    // From a new location until it is listed: what the navigator selects
    // then (the folder left, going up or back) was not asked for, and does
    // not end a search typed meanwhile.
    bool listing_new_location_ = false;
    // The names of normalized_of_, the navigator's items when last searched,
    // normalized for the search (NameFilter::Normalize()). The list is shared
    // with the navigator's, not copied: a new listing is a new list.
    QList<VfsNode> normalized_of_;
    QStringList normalized_names_;
};

}  // namespace tsuzuku
