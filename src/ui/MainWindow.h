#pragma once

#include <QDeadlineTimer>
#include <QIcon>
#include <QMainWindow>
#include <QPointer>
#include <QSet>
#include <QTimer>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>

#include "core/KeyboardShortcutManager.h"
#include "core/MouseInput.h"
#include "core/PagePairing.h"
#include "core/Startup.h"
#include "core/ThemePreference.h"
#include "core/WindowLayout.h"
#include "diagnostics/ErrorCenter.h"
#include "diagnostics/LogLevel.h"
#include "image/ImageLoader.h"
#include "library/BookmarkStore.h"
#include "library/ReadingHistory.h"
#include "library/SearchHistory.h"
#include "ui/BookmarkBar.h"
#include "ui/FolderTreeModel.h"
#include "vfs/ArchiveBackend.h"
#include "vfs/ContentNavigator.h"
#include "vfs/FileSystemBackend.h"
#include "vfs/FolderImagesCheck.h"
#include "vfs/SubfolderSearch.h"
#include "vfs/Vfs.h"

class QAction;
class QActionGroup;
class QBoxLayout;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QMenu;
class QStackedWidget;
class QToolBar;
class QToolButton;

namespace tsuzuku {

class AppPaths;
class BookmarkManagerDialog;
class ElidedLabel;
class ErrorListDialog;
class FileActions;
class FolderTreeView;
class FrozenView;
class IconBar;
class PanelShadow;
class ReadingHistoryDialog;
class SidePanel;
class TreeFindBar;
class ImageInfoDialog;
class IBookmarkPrompts;
class IFileActionsUi;
class IFileClipboard;
class IFileSystemShell;
class LoadingIndicator;
class PageSlider;
class PageSliderPreview;
class PreviewPanel;
class ReadingPanel;
class ResultsTag;
class Settings;
class TaskScheduler;
class ToastStack;
class ThumbnailPanel;
class MemoryWatch;
class ThumbnailService;

// The main window (docs/milestones/M3-file-browsing.md, figure 1): menus, the
// navigation tool bar with the current location, the stack of views (the
// thumbnail view and the preview mode's, docs/milestones/M7-preview-mode.md)
// with the preview mode's page slider under it, and the status bar with the
// item counts, or the page number, name and zoom. It owns the
// virtual file system and the navigator that the views follow, what makes the
// thumbnails (docs/milestones/M5-thumbnails.md), the file operations
// (docs/milestones/M6-thumbnail-mode.md) and the errors of the current
// location. The window size and position, the sort order and the view's
// options are saved in the settings.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(Settings& settings, const AppPaths& paths, QWidget* parent = nullptr);
    ~MainWindow() override;

    // Tells the user that the settings file could not be read, so the defaults
    // are used, and where the old file was moved.
    void ShowSettingsResetNotice(const QString& backup_file);
    // Tells the user that the program crashed the last time, and that the
    // dump (its name) and the log are in the log folder; until clicked.
    void ShowCrashNotice(const QString& dump_name);

    ContentNavigator& GetNavigator() { return navigator_; }
    // Where a search of the subfolders stopped at the limit searched in part,
    // for the status bar (docs/milestones/M29-search-covers-sort.md, M29-20):
    // the drive, the folder, or the archive (root itself in_archive).
    static QString PartlySearched(const VfsPath& root, bool in_archive);
    SubfolderSearch& GetSubfolderSearch() { return subfolder_search_; }
    FileActions& GetFileActions() { return *file_actions_; }
    // For tests: the folder tree's roots (the system's by default), so that
    // a test's folders are under one (docs/milestones/M28.5-left-bar.md).
    void SetFolderTreeRoots(QList<FolderTreeModel::Root> roots);
    // For tests: where the roots come from when they are read again (F5, a
    // drive connected or removed, a location on a drive the tree does not
    // have; docs/milestones/M31-bug-fixes.md), the system's drives by
    // default; read once now.
    void SetFolderTreeRootsSource(std::function<QList<FolderTreeModel::Root>()> source);
    FolderTreeModel& GetFolderTreeModel() { return *folder_model_; }
    // For tests: whether the auto-hidden bar floats in a moment, the mouse
    // having stopped at its place (docs/milestones/M28.5-left-bar.md,
    // 設計重點 2.5).
    bool IsAboutToFloat(LayoutBar which) const;
    // For tests: whether the floating bar hides in a moment, the mouse
    // having left it (docs/milestones/M28.5-left-bar.md, 設計重點 2.6).
    bool IsAboutToHide(LayoutBar which) const;
    // The keyboard shortcuts (the settings change them).
    KeyboardShortcutManager& GetShortcuts() { return shortcuts_; }

    // The load errors of the current location: the images whose thumbnails
    // failed. Cleared when the location changes or is refreshed.
    ErrorCenter& GetErrorCenter() { return errors_; }

    // The folders read last in the preview mode, with their pages
    // (docs/milestones/M10-progress-diagnostics.md, 閱讀歷史).
    ReadingHistory& GetReadingHistory() { return history_; }
    // How long the page shown as a book opens is seen before it is recorded
    // (HoldFirstPage()); set by tests.
    int GetFirstPageRecordDelay() const { return first_page_timer_.interval(); }
    void SetFirstPageRecordDelay(int ms) { first_page_timer_.setInterval(ms); }

    // The bookmarks (docs/milestones/M18-bookmarks.md).
    BookmarkStore& GetBookmarks() { return bookmarks_; }
    // The new bookmarks a drag of nodes from the thumbnails makes
    // (StartItemDrag()): folders, archives and folders in them; an image, its
    // page, in the mode images open in.
    QList<BookmarkBar::NewBookmark> BookmarksForDrag(const QList<VfsNode>& nodes) const;
    // The texts searched for in the thumbnails (docs/milestones/
    // M29-search-covers-sort.md, 設計重點 2.6).
    SearchHistory& GetSearchHistory() { return search_history_; }
    // The texts found in the folder tree (M29.5-07), apart from the
    // thumbnails' searches.
    SearchHistory& GetTreeFindHistory() { return tree_find_history_; }

    // From opening a location until it is listed and the thumbnails in view
    // are made, or in the preview mode until the page is shown too
    // (--screenshot waits for this); LoadingFinished() ends it.
    bool IsLoading() const;

    // Opens what the user gave (command line, drag and drop, the Open dialogs)
    // by the rules in docs/milestones/M3-file-browsing.md (開啟路徑的規則),
    // as they are since M14 (OpenLocation()). Only the first path is opened;
    // the others are logged.
    void OpenPaths(const QStringList& paths);

    // Whether the preview mode is shown, rather than the thumbnails or the
    // reading mode.
    bool IsPreviewMode() const;
    // Whether the reading mode is shown (docs/milestones/M14-reading-mode.md).
    bool IsReadingMode() const;

    // In full screen, the preview and the reading modes hide the mouse
    // pointer once it has stood still over the page a while (M16, 4.2-6):
    // the timer's. Hides it now, unless the pointer may be in use: a menu or
    // a dialog open, the bars shown over the page (it is on them), a button
    // held, the pointer over another window of the program; then it is tried
    // again after a while. A move, a press or the wheel shows it again.
    void HideCursorIfIdle();

    // At startup without a path, as viewer.startup says (docs/milestones/
    // M30-startup-history.md, 設計重點 1): the welcome screen; the location
    // of the last session in the thumbnails; or that location as it was
    // shown, in its mode at its page, or with the item chosen then. When it
    // is gone or cannot be read (an external drive that is not connected),
    // the welcome screen and a toast instead of an error.
    void OpenLastLocation();

    // Shows the window in front, restored if it was minimized: another start
    // handed its paths over (SingleInstance).
    void BringToFront();

    // The context menu of the thumbnail view (docs/milestones/
    // M6-thumbnail-mode.md, 圖 2 and 3): for the selected items, or for the
    // empty space. The caller owns it. On an archive, and on the empty space
    // in one, the encoding of its names too (docs/milestones/M17-rar-7z.md,
    // 圖 1): the submenu "menuNameEncoding".
    QMenu* CreateContextMenu(bool on_item);
    // The context menu of the preview mode (docs/milestones/M7-preview-mode.md,
    // 圖 7). The caller owns it. Opened at global_pos over a page beside
    // another (M13), its file operations and the image information are of
    // that page while it is open.
    QMenu* CreatePreviewContextMenu(std::optional<QPoint> global_pos = std::nullopt);
    // The context menu of the reading mode (docs/milestones/
    // M14-reading-mode.md, 圖 4). The caller owns it. Opened at global_pos
    // over a page, its file operations and the image information are of
    // that page while it is open.
    QMenu* CreateReadingContextMenu(std::optional<QPoint> global_pos = std::nullopt);
    // The folder tree's context menu on its item at index (docs/milestones/
    // M28.5-left-bar.md, 設計重點 9.1～9.3, 圖 7); none elsewhere. The
    // caller owns it.
    QMenu* CreateFolderTreeMenu(const QModelIndex& index);

    // Applies the settings as they are now (the settings dialog changed
    // them): what changed is applied at once, and they are saved shortly.
    // The language and the number of log files apply after a restart.
    void ApplySettings();

    // What the settings reach (tests).
    const TaskScheduler& GetScheduler() const;
    const ThumbnailService& GetThumbnailService() const;
    // When memory is low, the caches let go (docs/milestones/
    // M19-linux-cross-platform.md, 系統記憶體不足時).
    MemoryWatch& GetMemoryWatch() { return *memory_watch_; }
    const ImageLoader& GetImageLoader() const { return image_loader_; }
    const ArchiveBackend& GetArchiveBackend() const { return archives_; }
    // When it goes off, the top bar floating over the page hides, unless it
    // is used (tests: what keeps it, M14-10).
    const QTimer& GetTopBarHideTimer() const { return top_bar_.hide_timer; }
    // When it goes off, HideCursorIfIdle() (tests: when it is tried again).
    const QTimer& GetCursorTimer() const { return cursor_timer_; }
    // The window's loading indicator (tests).
    LoadingIndicator& GetLoadingIndicator() { return *loading_; }

    // None: Qt's menu of the toolbars would hide the toolbar, which the
    // control bars of the preview mode show and hide by the settings
    // (docs/milestones/M7-preview-mode.md, 控制列的隱藏).
    QMenu* createPopupMenu() override { return nullptr; }

signals:
    void LoadingFinished();
    // The user chose to restart now, for settings that apply after a
    // restart (M6.5-01): main() closes the window and starts the program
    // again.
    void RestartRequested();

protected:
    // Asks whether to restart now for settings (their names) that apply
    // after a restart; true to restart. Tests answer it themselves.
    virtual bool AskToRestart(const QStringList& settings);

    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
#ifdef Q_OS_WIN
    // A drive connected or removed (WM_DEVICECHANGE): the folder tree's
    // drives read again (docs/milestones/M31-bug-fixes.md).
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override;
#endif

private:
    void CreateActions();
    void CreateMenus();
    void CreateToolBar();
    // The toolbar icons follow the font: 16 pixels, or the largest step of 8
    // that fits in a line of a larger font; the number of errors' in the
    // status bar too (M18.5-01).
    void UpdateIconSizes();
    void CreateStatusBar();
    // OpenPaths() for a path parsed: a folder or an archive opened as folders
    // are (M14-07), an image in the mode set for images, another file
    // selected in its folder.
    void OpenLocation(const VfsPath& location);
    void OnLocationChanged();
    void OnItemsReady();
    void OnSelectionChanged();
    void OnItemActivated(const VfsNode& node);
    // Esc and back in the modes of pages: to the thumbnails; to the results
    // of a search of the subfolders, for an image opened from them in its
    // folder (docs/milestones/M29-search-covers-sort.md, 設計重點 2.8). The
    // thumbnail mode's action too (its key 1, the toolbar's button) and Back
    // to Thumbnails of the context menus (M32.5). Nothing in the thumbnail
    // mode.
    void LeaveViewerBack();
    // Browsing the results of a search (docs/milestones/
    // M29-search-covers-sort.md, M29-02): the tag at the location field
    // shown while browsing them, saying where; the menus' next and previous
    // folder named for them.
    void UpdateResultsBrowsing();
    // The tag clicked: back to the results, in the thumbnails, the one left
    // selected. False when not browsing them, or their place is gone: not
    // browsing them any more then.
    bool BackToResults();
    // The preview mode (docs/milestones/M7-preview-mode.md, 進入與離開預覽模式):
    // shows the image at path of the current location; the reading mode
    // leaves.
    void EnterPreview(const VfsPath& path);
    // The reading mode (docs/milestones/M14-reading-mode.md, 進入與離開): the
    // image at path of the current location at the top of the view; the
    // preview mode leaves.
    void EnterReading(const VfsPath& path);
    // An image opened (a double click or Enter in the thumbnails, a path
    // given): in the preview mode, or in the reading mode as the settings
    // say (viewer.open_image_mode, M14-08).
    void EnterImage(const VfsPath& path);
    // Key 2 (M14-09): from the thumbnails, GetImageToEnter(); from the reading mode,
    // the page at the middle of its view.
    void SwitchToPreview();
    // Key 3: from the thumbnails, GetImageToEnter(); from the preview mode,
    // its page (in the double page, the first of the spread).
    void SwitchToReading();
    // The current item of the thumbnail view when it is an image, otherwise
    // the first image of the location; none (said so) without images.
    std::optional<VfsPath> GetImageToEnter();
    // An image of the thumbnails entered by enter (EnterImage(),
    // EnterPreview(), EnterReading()); a result of a search of the subfolders
    // in another folder, in the pages of its folder, back to the results
    // after (docs/milestones/M31-bug-fixes.md).
    void EnterThumbnailImage(const VfsPath& path, const std::function<void(const VfsPath&)>& enter);
    // Back to the thumbnails, with the page just seen selected.
    void LeaveViewer();
    // Back to Thumbnails of a context menu with the first key of leaving
    // context, the mode (M26: Esc, fixed before, is a shortcut); none
    // without one.
    void ShowKeyOfLeaving(KeyContext context);
    // The preview or the reading mode left for another: what it shows goes
    // (its loading stops), and so does the use of the page slider. The page
    // it was at; empty when none.
    VfsPath ClearViewer();
    // The image opened in the preview or the reading mode is shown and its
    // location listed.
    void FinishOpeningViewer();
    // The other viewer mode switched to shows its page (or it failed): the
    // view as it was before is no longer over it (frozen_view_).
    void ThawViewIfShown();
    // Whether the pages of the mode shown are waited for (the loading
    // indicator).
    void UpdatePageWait();
    // Whether the animation of the mode shown waits for its frames.
    void UpdateAnimationWait();
    // A folder opened, listed: its first image in the mode set, when it has
    // images (M14-07); else the thumbnails stay.
    void ShowOpenedFolder();
    // The book read last opened from the thumbnails, listed: at the page of
    // entry, in the mode folders open in; in the thumbnails, that page chosen
    // (docs/milestones/M30-startup-history.md, M30-14).
    void ContinueReading(const ReadingHistory::Entry& entry);
    // The page shown in the preview mode, or the page at the middle of the
    // view in the reading mode, goes into the reading history with the
    // mode, once its place among the pages is known; not the page shown as
    // a book is opened (HoldFirstPage()).
    void RecordPage();
    // A location gone to, or the preview or the reading mode entered from
    // the thumbnails: the first page shown is not where the book was read
    // to (opened again at its first page, docs/milestones/
    // M30-startup-history.md, M30-08). Recorded once another page is
    // shown, or it was seen kFirstPageRecordMs.
    void HoldFirstPage();
    // The thumbnails mark the book read last, the first entry of the
    // reading history, with the page read to.
    void UpdateLastRead();
    // The image the image information is about (docs/milestones/
    // M10-progress-diagnostics.md, 圖片資訊): the page in the preview mode
    // (in the double page, the first page of the spread), the current item of
    // the thumbnail view; none when that is not an image.
    std::optional<VfsNode> GetCurrentImage() const;
    // What the image information window shows: the page it was opened for
    // from a context menu while that page is shown (M13-04), else the
    // current image.
    std::optional<VfsNode> GetInfoImage() const;
    // Ctrl+I: the image information about the current image, in its window;
    // from the context menu over a page beside another, about that page.
    // Open already, the key closes it (R2-U160, M31.5).
    void ToggleImageInfo();
    // The current image may have changed: the window, while open, follows it,
    // and the action is there only for an image.
    void UpdateImageInfo();
    // The action is there for an image, and while the window is open (its
    // key closes it).
    void UpdateImageInfoKey();
    // The count in the status bar: the error list (docs/milestones/
    // M10-progress-diagnostics.md, 錯誤清單) in its window.
    void ShowErrorList();
    // Ctrl+E: the error list, or closed when open (R2-U160, M31.5).
    void ToggleErrorList();
    // The error list follows the location: listed (or not yet). Its rows
    // only: the items of the location stay (the results of a search shown).
    void UpdateErrorList();
    void UpdateErrorListRows();
    // The items the listing left out, their names not UTF-8 (Linux; docs/
    // milestones/M31-bug-fixes.md): told at the bottom right once a visit,
    // again when there are more.
    void TellNamesNotUtf8();
    // While the error list is shown, the items whose thumbnails are not made
    // yet are checked in the background (ThumbnailService::Check()).
    void UpdateErrorCheck();
    // The number of errors in the status bar, after the item counts or the
    // page number; hidden without any.
    void OnErrorCountChanged(int count);
    // A row of the error list was double-clicked: its item selected, or in
    // the preview mode its page shown when it is one.
    void ShowErrorItem(const VfsPath& path);
    // Puts the crash handler back where another module replaced it, and logs
    // each such module once (CrashHandler::Reinstall(), M10-02).
    void KeepCrashHandler();
    // The Reading History menu (docs/milestones/M10-progress-diagnostics.md,
    // 圖 4), made again each time it opens: the newest entries (ten, docs/
    // milestones/M30-startup-history.md, 設計重點 3.2), with the page read
    // to, then the whole history and the item that clears it.
    void UpdateHistoryMenu();
    // The whole reading history (設計重點 3.3): made the first time, then
    // shown again. An entry opened there as one of the menu.
    void ShowAllHistory();
    // The whole history cleared, once confirmed.
    void ClearHistory();
    // The Bookmarks menu (docs/milestones/M18-bookmarks.md, 圖 3): its
    // actions, then every bookmark, its folders as submenus.
    void UpdateBookmarksMenu();
    // An entry of the menu: its location, and once listed its page in the
    // mode it was read in (ShowHistoryPage()).
    void OpenHistoryEntry(const ReadingHistory::Entry& entry);
    // The location of entry is listed: its page by its name, in the mode it
    // was read in; renamed or deleted since, the page now at its place.
    void ShowHistoryPage(const ReadingHistory::Entry& entry);
    // The location field: the location, or the page in the preview and the
    // reading modes; not while a path is typed there (M14-10), until the
    // location changes.
    void UpdateLocationField();

    // What a bookmark made now keeps (docs/milestones/M18-bookmarks.md,
    // 書籤記什麼): the location field's location, the folder or archive in the
    // thumbnail mode, or the page shown with its book and mode; none
    // without a location.
    struct BookmarkTarget {
        VfsPath location;
        std::optional<BookmarkStore::Page> page;
        QString name;  // the bookmark's at first
    };
    std::optional<BookmarkTarget> GetBookmarkTarget() const;
    // The name of a page's bookmark: the book's and the page, index of
    // count (M18-13: "第01卷 (3/10)").
    static QString PageBookmarkName(const VfsPath& book, qsizetype index, qsizetype count);
    // The thumbnails' items dragged (docs/milestones/M18.3-thumbnail-drag.md):
    // the bookmarks bar's drag of them, as new bookmarks (folders, archives
    // and folders in them; an image, its page, in the mode images open in)
    // and their paths for the thumbnails' folders.
    void StartItemDrag(const QList<VfsNode>& nodes, const QPixmap& image, const QPoint& global);
    // The folder tree's item at index dragged (docs/milestones/
    // M28.5-left-bar.md, 設計重點 9.9, M28.5-19): as the thumbnails', a
    // bookmark of it on the bookmarks bar, moved onto a folder; a drive, the
    // location and the folders holding it only bookmarked.
    void StartTreeDrag(const QModelIndex& index, const QPixmap& image, const QPoint& global);
    // Items let go where a folder refused them: why, when one is the
    // location or a folder holding it (M28.5-19).
    void OnMoveRefused(const QList<VfsPath>& items);
    // The star at the end of the location field: filled when the location
    // is bookmarked; disabled, with Ctrl+D, without a location.
    void UpdateBookmarkStar();
    // The star or Ctrl+D: the location bookmarked, in the bubble below the
    // star (Bookmark()).
    void BookmarkCurrentLocation();
    // target bookmarked in the folder chosen last, or its bookmark edited
    // (not bookmarked twice); in the bubble below the star, or with its top
    // left at top_left (the thumbnails' context menu).
    void Bookmark(const BookmarkTarget& target, std::optional<QPoint> top_left);
    // The bubble of bookmark id (just added or not): with its top left at
    // top_left; else below the star, or at the top right of the view when the
    // toolbar is hidden.
    void ShowBookmarkBubble(BookmarkStore::Id id, bool added,
                            std::optional<QPoint> top_left = std::nullopt);
    // Bookmark id chosen (the bar, its menus): a folder or an archive as
    // when opened (OpenLocation()), a page in its mode once its folder is
    // listed (as the reading history's).
    void OpenBookmark(BookmarkStore::Id id);
    // The bookmark manager (docs/milestones/M18-bookmarks.md, 圖 4): made
    // the first time, then shown as it was left. Closed as it opens a
    // bookmark: in front of the window, it would hide what is opened.
    void ShowBookmarkManager();
    // Enter in the location field: the path typed opened as one given by the
    // user (Vfs::ParseTyped(), OpenLocation()), the keys back to the view;
    // nothing typed, only the keys back.
    void OnLocationEntered();
    // Esc, or the focus elsewhere in the window: the text typed in the
    // location field goes, and the location is shown again.
    void RestoreLocationField();
    // The keys to the view shown: the thumbnails, or the page.
    void FocusView();
    // Full screen (docs/milestones/M7-preview-mode.md, 全螢幕), or back to
    // the window as it was, maximized or not. In immersive mode: out of it.
    void ToggleFullScreen();
    // Immersive mode (docs/milestones/M28.5-left-bar.md, 設計重點 11): full
    // screen, every bar of the modes of pages auto-hidden whatever the
    // layout (the thumbnail mode's shown as always: full screen there,
    // M28.5-17); out of it, the window (full screen or not) and the bars as
    // before. Kept between the modes; not remembered.
    void SetImmersive(bool immersive);
    // A mouse input in the preview or the reading mode (mode): the action set
    // for it (docs/project_plan.md, 滑鼠操作; M26), when it can be used now,
    // as its keys.
    void DoMouseAction(KeyContext mode, MouseInput input);
    // The QAction of action as a mouse input in mode does it: the mode's, or
    // the global one.
    QAction* FindAction(KeyContext mode, KeyAction action) const;
    // The pointer moved, pressed or turned the wheel: shown, and hidden
    // again after a while in full screen over the page (HideCursorIfIdle()).
    void WakeCursor();

    // The control bars (docs/milestones/M7-preview-mode.md, 控制列的隱藏;
    // M28-layout.md): the top one, the menu bar, the toolbar and the
    // bookmarks bar; the bottom one, the page slider (the page modes') and
    // the status bar; the left one, the icon bar (docs/milestones/
    // M28.5-left-bar.md).
    struct ControlBar {
        explicit ControlBar(LayoutBar bar) : which(bar) {}
        const LayoutBar which;
        bool floating = false;  // auto-hidden, and shown over the view now
        QTimer show_timer;      // the mouse at its place: shown after a moment
        QTimer hide_timer;      // the mouse away from it: hidden after a while
        // Its while gone by as another floating one held them
        // (docs/milestones/M28.5-left-bar.md, 設計重點 2.6): hidden with
        // them, not timed again as the mouse moves elsewhere.
        bool waiting = false;
        // Floated by Tab: it stays until Tab again, or until the mouse has
        // been over it and left it (R2-U107, M31.5).
        bool by_tab = false;
    };
    // The three of them.
    std::array<ControlBar*, 3> AllControlBars() { return {&top_bar_, &bottom_bar_, &left_bar_}; }
    std::array<const ControlBar*, 3> AllControlBars() const
    {
        return {&top_bar_, &bottom_bar_, &left_bar_};
    }
    // None floating: each as the layout has it (another mode, the window or
    // the settings changed).
    void UnfloatControlBars();
    // Whether it takes no room now: in the preview and the reading modes by
    // the layout, in full screen too (docs/milestones/M28-layout.md, 設計重點
    // 3), all of them in immersive mode (M28.5); never in the thumbnail mode
    // (M28-01).
    bool IsAutoHidden(const ControlBar& bar) const;
    // Whether pos (in the window) is where the bar is when shown.
    bool IsAtPlaceOf(const ControlBar& bar, QPoint pos) const;
    // Whether it shows now: by the layout, or floating.
    bool IsShown(const ControlBar& bar) const { return !IsAutoHidden(bar) || bar.floating; }
    // Whether the mouse at pos (in the window), at the hidden bar's place,
    // calls it out (docs/milestones/M28.5-left-bar.md, 設計重點 2.5): not
    // over another bar shown there; the left one not at the top and the
    // bottom ones' places, the left edge's ends theirs.
    bool IsCalledOutAt(const ControlBar& bar, QPoint pos) const;
    // How tall the top bars are when shown: their place at the window's top.
    int GetTopBarHeight() const;
    // Shows or hides the bars as they are to be; while some float, the page
    // or the thumbnails keep their place under them.
    void UpdateControlBars();
    // The left bar (docs/milestones/M28.5-left-bar.md): its icon bar
    // (設計重點 1, 2) and its panel (設計重點 3), at the content's left edge,
    // out of its layout, as high as the content with its page slider. The
    // icon bar beside the content while it shows always, over it while it
    // floats; the panel beside it when pinned with the bar shown always,
    // over the content otherwise; the layout's left margin is the room of
    // those beside it.
    void CreateLeftBar();
    void UpdateLeftBar();
    // Opens a panel (its button checked) or closes them (設計重點 3.1); with
    // focus, the keys go to it (opened by the keys or the menu, 設計重點
    // 3.10). Closed with the focus in it, the focus back to the view. Pinned,
    // the one open is remembered (設計重點 3.9). Opened with the bar
    // auto-hidden, the bar floats with it (設計重點 10.2).
    void SetOpenPanel(LeftPanel panel, bool focus = false);
    // The panel open, not pinned and shown: a press of the mouse outside it,
    // or Esc, closes it (設計重點 3.3).
    bool IsPanelClosingByItself() const;
    // How wide the panel is: as dragged (remembered), else about 15
    // characters of the font; at least as its title bar needs, at most half
    // the window (設計重點 3.5).
    int GetPanelWidth() const;
    // The folder tree's items from roots, read_label naming the drives
    // (FolderTreeModel); the model before deleted, waiting for its listings.
    void MakeFolderTreeModel(QList<FolderTreeModel::Root> roots,
                             FolderTreeModel::LabelReader read_label = {});
    // The location in the folder tree (設計重點 6): its network share as the
    // last root; revealed while the tree shows (not listing anything while
    // it does not, 設計重點 5.6); its name the panel's title (設計重點 8.1).
    void UpdateFolderTree();
    // The folder tree's roots read again (tree_roots_): F5, a drive connected or
    // removed, a location on a drive it does not have.
    void RefreshTreeRoots();
    void RevealLocationInTree();
    // An item of the folder tree double-clicked or opened from its menu
    // (by_mouse), or Enter pressed on it (設計重點 7, M28.5-04): gone to,
    // as a folder of the thumbnails is opened in the thumbnail mode
    // (待確認問題 4 的 B), as the folders beside are in the modes of pages;
    // the location's own item does nothing. By the mouse, the keys back to
    // the view (設計重點 3.10).
    void OpenFromTree(const QModelIndex& index, bool by_mouse);
    // The folder tree's file operations (設計重點 9.2, 9.3): its item
    // deleted, asked first; its name edited in the tree; a folder made in
    // its item, its name then edited. Neither renamed nor deleted, the
    // location and the folders holding it (HoldsLocation(), M28.5-18): a
    // hint why instead.
    void DeleteFromTree(const QModelIndex& index);
    void RenameInTree(const QModelIndex& index);
    // The folder tree's find bar (docs/milestones/M29.5-tree-jump-redo.md,
    // 設計重點 2): opened, the keys in it; a folder that matches its text
    // selected, the next one (forward) or the one before, from the current
    // one too when the text changed (typed); closed, the keys back in the
    // tree when they were in the bar.
    void OpenTreeFind();
    void FindInTree(bool forward, bool from_current);
    void CloseTreeFind();
    // The tree's find: its count and the parts of the names it matches
    // shown, while its bar is open with a text (M29.5-03).
    void UpdateTreeFind();
    void NewFolderInTree(const QModelIndex& index);
    // Whether path is the location or a folder holding it (docs/milestones/
    // M28.5-left-bar.md, 設計重點 9.3): not renamed, deleted or moved in
    // Tsuzuku (M28.5-18).
    bool HoldsLocation(const VfsPath& path) const;
    // A folder or file renamed (or back): the folder tree, the history and
    // the pages named so, the location in it too (設計重點 9.3; since
    // M28.5-18 only for what another program renamed it to, F5); the folder
    // tree's folder holding it listed again.
    void OnPathMoved(const QString& from, const QString& to);
    // The location renamed (ContentNavigator::LocationRenamed()): the same
    // place, named so (the title, the location field, the folder tree).
    void OnLocationRenamed();
    // Shows an auto-hidden bar over the page, or hides it again, at once.
    void SetFloating(ControlBar& bar, bool floating);
    // Tab: the auto-hidden bars over the page, or hidden again
    // (docs/milestones/M28-layout.md, 設計重點 5.1).
    void ToggleControlBars();
    // The mouse at pos (in the window), or out of it: the bars it is at the
    // place of float after a moment, those it left hide after a while; the
    // top and the bottom ones with the left one while it floats
    // (docs/milestones/M28.5-left-bar.md, 設計重點 2.6). None floats while a
    // menu is open (設計重點 2.7).
    void OnMouseOverWindow(std::optional<QPoint> pos);
    // A popup of this window (a menu, the list of a combo box): opened from
    // it, or from another of them.
    bool IsPopupOfThisWindow(const QWidget* widget) const;
    void OnHideTimeout(ControlBar& bar);
    // The floating bar is in use, which keeps it, not the others (R2-U108,
    // M31.5): the top one with the keys in the menu bar or the location field
    // (to type a path there, M14-10), the bottom one while the slider is
    // dragged or the keys operate it or the scale is typed, the left one with
    // the keys in its panel. Any while a menu is open, or a scroll bar over
    // the content is used (the content would move under the mouse).
    bool IsInUse(const ControlBar& bar) const;
    // Alt for the menus (docs/milestones/M7-preview-mode.md, 控制列的隱藏):
    // the auto-hidden top bar floats as Alt is released with no other key
    // pressed meanwhile, the menu bar with the keys, as Windows enters it;
    // not for the other keys with Alt, Alt+↓ say (R2-U100, M31.5). A menu's
    // letter with Alt floats it at once, for the menu to open.
    void OnAltKeys(QEvent::Type type, const QKeyEvent& key);
    bool IsMenuLetter(const QKeyEvent& key) const;
    void FloatTopBarForMenus();
    // Qt's menu bar takes the keys as Alt is released only when it saw Alt
    // pressed while shown (qmenubar.cpp, Qt 6.12.1): told so, shown now.
    void EnterMenuBarByKeys();
    // Whether button pressed over under does something on the page of the
    // mode (R2-U150, M31.5): the left one, and the others with an action;
    // the right one opening the page's menu does not.
    bool ActsOnThePage(Qt::MouseButton button, const QWidget* under) const;
    // A hint at the bottom-right of the content (docs/milestones/
    // M9.5-keyboard.md, 提示): a toast for a few seconds, or until clicked
    // when lasting; the status bar shows none.
    void ShowToast(const QString& text, bool lasting = false);
    // The preview mode's bars (docs/milestones/M7-preview-mode.md, 圖 1): the
    // page slider in a row of its own above the status bar, and in the status
    // bar the page number, the name of the image and the zoom.
    void CreatePreviewBars();
    // They follow the page shown, unless the slider is being dragged or the
    // keys operate it. In the reading mode, UpdateReadingStatus().
    void UpdatePreviewStatus();
    // In the reading mode: the number and the name of the page at the middle
    // of the view, the page slider at it, the page width where the preview
    // mode's zoom is (docs/milestones/M14-reading-mode.md, 圖 1).
    void UpdateReadingStatus();
    // The page width's button: the percent, or the original size (M14-01).
    QString GetPageWidthText() const;
    // On an animation, play or pause in the toolbar and the frame in the
    // status bar (docs/milestones/M12-animation.md, 圖 1).
    void UpdateAnimationStatus();
    // "Page 12 of 180" for the page of index (from 0): the page shown, or the
    // one the slider is dragged or moved to.
    void ShowPageNumber(int index);
    // The slider let go, or Enter, at position (from 1): that page is shown;
    // cancelled (none), the page shown stays. Either way the thumbnails go,
    // the status follows the page shown again, and a floating bottom bar
    // hides once the mouse is away from it (shown for the keys, it may never
    // have been there).
    void EndSliderOperation(std::optional<int> position);
    // The slider pressed, or its keys started, at position: the thumbnails
    // of the pages (the spreads) around it, over the bottom of the page
    // against the slider, unless they are turned off
    // (viewer.preview_mode.slider_thumbnails).
    void ShowSliderThumbnails(int position);
    // Their size and place for the window as it is now.
    void PlaceSliderThumbnails();
    // The frame the file operations copy: of the animation of their page,
    // as it is shown now.
    void UpdatePreviewFrame();
    // The page slider's positions: a page each, or in the double page a
    // spread each, as paired when it was last set (docs/milestones/
    // M13-double-page.md, 頁面滑桿與跳頁時的縮圖). The first page of the
    // position's spread; the position of the spread holding the page.
    int PageOfSliderPosition(int position) const;
    int SliderPositionOfPage(int index) const;
    // The page the slider operated is at: the page number typed, or the
    // first page of the position's spread.
    int GetSliderTarget(int position) const;
    // The pages of the mode shown, preview or reading, that the page slider
    // goes through; going to one.
    const QList<VfsNode>& GetViewerPages() const;
    void GoToViewerPage(int index);
    // Ctrl+G, or a click on the page number (跳頁, docs/milestones/
    // M9.5-keyboard.md): the keys operate the page slider, with the
    // thumbnails as when it is dragged, until Enter goes to the page.
    void StartGoingToPage();
    // A click on the zoom in the status bar, or the key of InputZoom
    // (docs/milestones/M14-reading-mode.md, 圖 6): it becomes a field with
    // the scale shown (the page width in the reading mode), all selected;
    // the range and the keys show where the name is.
    void StartZoomInput();
    // Enter (apply): the custom scale typed, or the page width, clamped to
    // its range; Esc, or the focus elsewhere: nothing. The keys back to the
    // pages, unless a click into the location field took them (M14-10).
    void EndZoomInput(bool apply);
    // Shows the bars and labels of the mode shown, hides the other mode's.
    void UpdateModeWidgets();
    // The current mode's zoom and folder keys with the focus in the folder
    // tree too (R2-U158, M31.5): the shortcuts page lists them as global,
    // but they are the panels' own.
    void UpdateTreeKeys();
    // 「檢視 → 版面」 (docs/milestones/M28-layout.md, 設計重點 6): a bar of a
    // layout set as chosen, saved and applied at once; the choices checked
    // as set (also when the settings changed).
    void SetLayoutBar(LayoutBar bar, BarMode mode);
    void UpdateLayoutMenu();
    // Ctrl+L, Alt+D (docs/milestones/M28-layout.md, 設計重點 8): the keys to
    // the location field, its text selected; the top bar shown meanwhile.
    void FocusLocationField();
    // The toolbar buttons' tooltips: their names with their first keys
    // (M26); the zoom buttons' of the mode shown, the thumbnails' size in the
    // thumbnail mode. The drop-down buttons' are their names only.
    void UpdateToolBarTips();
    // Of what the three modes each do by the same keys (zooming in and out):
    // the action of the mode shown, which the toolbar's buttons of them
    // trigger.
    QAction* GetShownAction(KeyAction action) const;
    // The preview mode's settings (docs/milestones/M7-preview-mode.md, 圖 8)
    // to the page; the display mode only when it is another, as setting it
    // ends a zoom.
    void ApplyPreviewSettings();
    // The reading mode's (docs/milestones/M14-reading-mode.md, 設定), and what
    // it shares with the preview mode: the interpolation, the pages
    // preloaded, what going on past the last page does.
    void ApplyReadingSettings();
    // A page that failed, shown in the preview or the reading mode: to the
    // error list once for each visit of its location, from either mode.
    void ReportPageError(const LoadError& error);
    // Whether the preview or the reading mode is shown: a mode of pages.
    bool IsViewerMode() const;
    void OnSortChanged();
    // 分組方式 toggled: the results grouped so, and saved.
    void OnGroupingChanged();
    // The submenu of 分組方式, in the View menu and the context menu of the
    // thumbnails' empty space: its items only while the results of a search
    // of the subfolders are shown, expanding and collapsing while grouped.
    QMenu* AddGroupMenu(QMenu* menu);
    void UpdateGroupActions();
    void OnContextMenuRequested(const QPoint& global_pos, bool on_item);
    // On a folder or an archive (docs/milestones/M18-bookmarks.md, 待確認問題
    // 6): bookmarked without being opened, the bubble where the menu was
    // opened; "actionBookmarkItem".
    void AddBookmarkItemAction(QMenu* menu);
    // On a result of a search of the subfolders (docs/milestones/
    // M29-search-covers-sort.md, 設計重點 2.8.5): its folder, the item
    // selected there; "actionOpenContainingFolder".
    void AddContainingFolderAction(QMenu* menu);
    // The submenu of the encodings of the names of the archive at host, as
    // far as they are known (ArchiveBackend::GetNameEncoding()).
    void AddNameEncodingMenu(QMenu* menu, const QString& host);
    // The names of the archive at host in encoding (nothing: the settings')
    // for this run: listed again from its top when it is the location, its
    // cover made again.
    void SetNameEncoding(const QString& host, std::optional<FilenameDecoder::Encoding> encoding);
    // The view's thumbnail size changed: saved, and checked in the menu.
    void OnThumbnailSizeChanged(int size);
    // Saves the settings shortly after they change; changes in a row are
    // saved once.
    void ScheduleSave();
    void SaveSettings();
    void UpdateItemCounts();
    void UpdateNavigationActions();
    std::optional<VfsPath> GetCurrentPath() const;
    void OnOpenFile();
    void OnOpenFolder();
    // Where the Open dialogs start: the current folder, or the home folder.
    QString GetDialogFolder() const;
    void OnOpenLogFolder();
    void OnAbout();
    void OnSettings();
    // How the location is shown now, to be shown so again at the next start
    // (docs/milestones/M30-startup-history.md, 設計重點 1.2).
    LastView GetShownView() const;
    // The settings dialog, on the keyboard shortcuts' tab when shortcuts_tab
    // (the welcome screen's link, docs/milestones/M30-startup-history.md,
    // 設計重點 2.2).
    void OpenSettings(bool shortcuts_tab);
    // The user guide on GitHub, of this version, in the interface's language
    // (待確認問題 5): in the browser.
    void OpenUserGuide();
    // The welcome screen's buttons, books and links (設計重點 2); its books
    // follow the reading history, its link's key the shortcut.
    void ConnectWelcome();

    Settings& settings_;
    const AppPaths& paths_;
    FileSystemBackend file_system_;
    ArchiveBackend archives_;
    Vfs vfs_{file_system_, archives_};
    ContentNavigator navigator_{vfs_};
    // The latest search of the subfolders (docs/milestones/
    // M29-search-covers-sort.md, 設計重點 2.7), the thumbnails'.
    SubfolderSearch subfolder_search_{vfs_};
    // The folders a search lets through whose items no walk listed, looked
    // into when the folders without images are left out (docs/milestones/
    // M29-search-covers-sort.md, M29-01).
    FolderImagesCheck folder_images_check_{vfs_};
    // The scheduler waits for its tasks when destroyed: declared after what
    // they use (the loader and the file system, the file actions to which the
    // copied images go), so that it goes first.
    ImageLoader image_loader_{vfs_};
    std::unique_ptr<IFileSystemShell> shell_;
    std::unique_ptr<IFileClipboard> file_clipboard_;
    std::unique_ptr<IFileActionsUi> file_actions_ui_;
    std::unique_ptr<FileActions> file_actions_;
    // The page a context menu of the preview mode was opened over, beside
    // another (M13), or of the reading mode: its file operations, while
    // open. Its path: the pages may be listed again meanwhile (M23).
    std::optional<VfsPath> context_page_;
    // The page the image information was opened for from that menu
    // (M13-04): shown there until another spread is, or Ctrl+I.
    std::optional<VfsPath> info_page_;
    // The spreads the page slider has a position each for, in the double
    // page; none otherwise (a page each). Kept while it is operated.
    QList<Spread> slider_spreads_;
    // A page number typed while the keys operate the slider (from 0), and
    // the position it took the handle to: that page is gone to, in the
    // spread holding it then (the pages may be paired again meanwhile).
    // Until the handle moves elsewhere.
    struct TypedPage {
        int page = 0;
        int position = 0;
    };
    std::optional<TypedPage> slider_typed_;
    std::unique_ptr<TaskScheduler> scheduler_;
    std::unique_ptr<ThumbnailService> thumbnail_service_;
    MemoryWatch* memory_watch_ = nullptr;
    ErrorCenter errors_;
    ReadingHistory history_;
    BookmarkStore bookmarks_;
    SearchHistory search_history_;
    SearchHistory tree_find_history_;  // the folder tree's find bar's (M29.5-07)
    KeyboardShortcutManager shortcuts_;

    QStackedWidget* views_ = nullptr;
    // The views' room in the content: its left margin the left bar's, the
    // page slider under it as wide as the window (docs/milestones/
    // M28.5-left-bar.md, 設計重點 1.1).
    QBoxLayout* views_room_ = nullptr;
    ToastStack* toasts_ = nullptr;  // over the bottom-right of the views
    // Over the bottom-left of the views: what is waited for (docs/milestones/
    // M16.5-loading-and-reading-animation.md, 載入提示).
    LoadingIndicator* loading_ = nullptr;
    QString file_progress_;  // the toast of a file operation going on
    ThumbnailPanel* thumbnails_ = nullptr;
    PreviewPanel* preview_ = nullptr;
    ReadingPanel* reading_ = nullptr;
    // Between the preview and the reading modes, the view as it was stays over
    // the other until its page is shown, at most kLongestFreezeMs (M16,
    // 4.2-1): no empty view between the two.
    FrozenView* frozen_view_ = nullptr;
    QToolBar* toolbar_ = nullptr;
    QLineEdit* location_ = nullptr;
    QAction* bookmark_star_ = nullptr;       // at the end of location_ (M18)
    ResultsTag* results_tag_ = nullptr;      // before location_ (M29-02)
    QAction* results_tag_action_ = nullptr;  // its place in the toolbar
    QToolBar* bookmarks_toolbar_ = nullptr;  // the row of the bookmarks bar
    BookmarkBar* bookmark_bar_ = nullptr;
    // What organizing the bookmarks asks (the manager; the bar's menu).
    std::unique_ptr<IBookmarkPrompts> bookmark_prompts_;
    BookmarkManagerDialog* bookmark_manager_ = nullptr;  // made the first time
    QIcon star_icon_;
    QIcon filled_star_icon_;
    // Clicked into, it has the keys (M14-10): where the press was, until the
    // button is let go.
    bool location_clicked_into_ = false;
    QPoint location_pressed_at_;
    // The thumbnail view's search field (M16.6): its keys edit the text, as
    // the location field's.
    QLineEdit* search_field_ = nullptr;
    QAction* animation_separator_ = nullptr;
    QAction* animation_button_action_ = nullptr;        // the toolbar's, shown on animations
    QToolButton* animation_button_ = nullptr;           // its button: the mode's action
    QToolButton* animation_autoplay_button_ = nullptr;  // the mode's actions too
    QToolButton* animation_loop_button_ = nullptr;
    // Its autoplay, loop and speed (M13-03), shown with it.
    QAction* animation_autoplay_action_ = nullptr;
    QAction* animation_loop_action_ = nullptr;
    QToolButton* animation_speed_button_ = nullptr;
    QAction* animation_speed_action_ = nullptr;
    QToolButton* display_mode_button_ = nullptr;
    QToolButton* page_width_button_ = nullptr;  // the reading mode's (M14)
    QAction* zoom_out_ = nullptr;
    QAction* zoom_in_ = nullptr;
    QLabel* item_counts_ = nullptr;
    QLabel* selection_ = nullptr;
    QWidget* page_slider_bar_ = nullptr;
    PageSlider* page_slider_ = nullptr;
    PageSliderPreview* slider_thumbnails_ = nullptr;
    QToolButton* page_number_ = nullptr;
    ElidedLabel* page_name_ = nullptr;
    QLabel* animation_frame_ = nullptr;
    QString animation_widest_;  // the text animation_frame_'s width is for
    QLabel* zoom_ = nullptr;
    QLineEdit* zoom_input_ = nullptr;  // in its place while it is typed in (M14)
    bool zoom_input_active_ = false;

    ControlBar top_bar_{LayoutBar::Top};
    ControlBar bottom_bar_{LayoutBar::Bottom};
    ControlBar left_bar_{LayoutBar::Left};  // the icon bar (M28.5)
    IconBar* icon_bar_ = nullptr;
    // The folder tree's button on the icon bar: checked while its panel is
    // open (docs/milestones/M28.5-left-bar.md, 設計重點 1.2).
    QAction* folder_tree_action_ = nullptr;
    bool icon_clicked_ = false;  // the button, not the keys or the menu, opening it
    // The folder tree's panel, the shadow beside it over the content, the
    // panel open, its width as dragged (0: by the font).
    SidePanel* folder_panel_ = nullptr;
    PanelShadow* panel_shadow_ = nullptr;
    LeftPanel open_panel_ = LeftPanel::None;
    int panel_width_ = 0;
    // The folder tree in the panel, and its items (deleted before the file
    // system it lists with, a member).
    FolderTreeView* folder_tree_ = nullptr;
    FolderTreeModel* folder_model_ = nullptr;
    // Its find bar and Ctrl+F there (docs/milestones/M29.5-tree-jump-redo.md,
    // 設計重點 2).
    TreeFindBar* tree_find_bar_ = nullptr;
    QAction* tree_find_action_ = nullptr;
    // A folder made in the tree: its name edited once it is listed there.
    std::optional<VfsPath> edit_when_listed_;
    // The press that closed the panel did nothing else: nor does its
    // release (設計重點 3.7).
    bool swallow_release_ = false;
    // A thumbnail of the page slider clicked (M29.5): where they were, and
    // until when the second click of a double-click there does nothing.
    QRect thumbnail_clicked_area_;
    QDeadlineTimer thumbnail_clicked_;
    // The tree's own (設計重點 8.4, 8.5): in its menu (M28.5-16; on the
    // panel's title bar before), the title clicked as the first.
    QAction* locate_ = nullptr;
    QAction* collapse_all_ = nullptr;
    std::optional<QPoint> mouse_pos_;  // the last known, in the window; none when out of it
    // Alt pressed with no other key since, the top bar hidden (OnAltKeys()).
    bool alt_alone_ = false;
    bool entering_menus_ = false;  // EnterMenuBarByKeys() telling the menu bar
    // A menu of this window opened, the mouse not moved since: this window
    // left meanwhile is the menu taking the mouse (eventFilter(), M28.5-08).
    QPointer<QWidget> menu_before_moves_;
    // The image selected alone: its size shows once its thumbnail is made.
    std::optional<VfsPath> selected_image_;
    bool opening_last_location_ = false;
    // What TellNamesNotUtf8() saw last: where, and how many.
    VfsPath names_not_utf8_location_;
    int names_not_utf8_told_ = 0;
    // The entry of the Reading History menu chosen, until its location is
    // listed; going elsewhere first drops it.
    std::optional<ReadingHistory::Entry> history_jump_;
    // The book read last, opened from the thumbnails (M30-14), until it is
    // listed; going elsewhere first drops it.
    std::optional<ReadingHistory::Entry> continue_from_;
    // The item chosen in the thumbnails as the program closed, chosen again
    // once the last location is listed (M30); going elsewhere first drops it.
    std::optional<QString> last_selected_;
    // From entering the preview or the reading mode until its pages are
    // shown and its location listed: LoadingFinished() is due.
    bool opening_viewer_ = false;
    // The first page shown since a book was opened, not recorded yet
    // (HoldFirstPage()): which it is once shown (the page, as its place
    // comes once its folder is listed), and the while it is seen.
    bool first_page_held_ = false;
    // The reading mode's view at the end of the book, as last seen (M30-15:
    // reached or left, the page is recorded again).
    bool reading_at_the_end_ = false;
    std::optional<VfsPath> first_page_;
    QTimer first_page_timer_;
    // A folder or an archive opened (OpenPaths(), entered from the
    // thumbnails), not yet listed: then its first image in the mode set
    // (viewer.open_folder_mode, M14-07). The next location resets it.
    bool opening_folder_ = false;
    // An image opened from the results of a search of the subfolders, shown
    // in its folder: Esc and back return to the results while still there
    // (LeaveViewerBack()).
    std::optional<VfsPath> results_viewer_folder_;
    // The pages that failed at this location, reported from either mode.
    QSet<VfsPath> reported_pages_;
    // What ApplySettings() compares with, to apply only what changed.
    QString startup_language_;       // the language in use: "system" resolved (M33)
    int startup_max_log_files_ = 0;  // the log rotation of this run
    ThemePreference applied_theme_ = ThemePreference::Dark;
    int applied_font_size_ = 0;
    LogLevel applied_log_level_ = LogLevel::Info;
    bool applied_write_crash_dump_ = true;     // as main() installed the crash handler
    QSet<QString> crash_handler_replaced_by_;  // the modules logged (KeepCrashHandler())
    // While the settings are open, the size of the interface font waits for
    // them to close (M6-02): the dialog does not grow while it is chosen.
    bool settings_open_ = false;

    // The global actions made here (CreateActions()); the file operations'
    // are file_actions_'s.
    std::map<KeyAction, QAction*> global_actions_;
    QAction* open_file_ = nullptr;
    QAction* settings_action_ = nullptr;
    QAction* open_folder_ = nullptr;
    QAction* quit_ = nullptr;
    QAction* go_back_ = nullptr;
    QAction* go_forward_ = nullptr;
    QAction* go_up_ = nullptr;
    QMenu* view_group_menu_ = nullptr;  // the View menu's Group By (M29-18)
    QAction* refresh_ = nullptr;
    QAction* add_bookmark_ = nullptr;
    QAction* bookmark_manager_action_ = nullptr;
    QAction* show_bookmarks_bar_ = nullptr;
    QActionGroup* modes_ = nullptr;
    QAction* preview_mode_ = nullptr;
    QAction* reading_mode_ = nullptr;
    QAction* thumbnail_mode_ = nullptr;
    QAction* full_screen_ = nullptr;
    QAction* immersive_mode_ = nullptr;
    bool immersive_ = false;
    bool full_screen_before_immersive_ = false;  // entered from full screen
    QAction* back_to_thumbnails_ = nullptr;      // the preview mode's context menu
    QMenu* display_mode_menu_ = nullptr;
    QMenu* page_width_menu_ = nullptr;
    QMenu* rotate_flip_menu_ = nullptr;  // the View menu's, and the page's menu's
    // The layout menu's checks: each bar shown always (M28-02).
    QAction* layout_top_bar_ = nullptr;
    QAction* layout_bottom_bar_ = nullptr;
    QAction* layout_left_bar_ = nullptr;  // M28.5
    // The menu items of one mode, hidden in the others (and their keys off);
    // of both modes of pages.
    QList<QAction*> preview_only_;
    QList<QAction*> reading_only_;
    QList<QAction*> viewer_only_;
    QList<QAction*> thumbnail_only_;
    QList<QAction*> tree_keys_;  // UpdateTreeKeys()
    QActionGroup* sort_keys_ = nullptr;
    QAction* sort_by_name_ = nullptr;
    QAction* sort_by_modified_ = nullptr;
    QAction* sort_by_size_ = nullptr;
    QAction* sort_descending_ = nullptr;
    QAction* sort_natural_ = nullptr;  // 自然排序 (M29, M29-11)
    // 分組方式 (docs/milestones/M29-search-covers-sort.md, 設計重點 2.5).
    QAction* group_by_folder_ = nullptr;
    QAction* group_descending_ = nullptr;
    QActionGroup* thumbnail_sizes_ = nullptr;  // the steps, with their size as data
    QAction* show_filenames_ = nullptr;
    QAction* debug_overlay_ = nullptr;  // F12, shown in the preview mode
    QMenu* history_menu_ = nullptr;
    QAction* all_history_action_ = nullptr;           // Ctrl+H (M30)
    QAction* user_guide_action_ = nullptr;            // F1 (M30-09)
    ReadingHistoryDialog* history_dialog_ = nullptr;  // made the first time
    QMenu* bookmarks_menu_ = nullptr;
    QAction* image_info_action_ = nullptr;   // Ctrl+I
    QAction* error_list_action_ = nullptr;   // Ctrl+E
    ImageInfoDialog* image_info_ = nullptr;  // made the first time
    ErrorListDialog* error_list_ = nullptr;  // counts while hidden
    QToolButton* error_count_ = nullptr;     // in the status bar
    QTimer save_timer_;
    bool settings_failing_ = false;  // the last save failed: told, until one succeeds
    // Where the folder tree's roots come from (SetFolderTreeRootsSource()).
    std::function<QList<FolderTreeModel::Root>()> tree_roots_;
    QTimer cursor_timer_;         // the pointer still: HideCursorIfIdle() (M16)
    bool cursor_hidden_ = false;  // the blank pointer set over the application
    QPoint cursor_position_;      // where it was last: a move that is none wakes nothing
    // The window of the program the pointer is over: the one its last event
    // went to (a dialog in front, a menu; none known yet).
    QPointer<QWidget> pointer_window_;
};

}  // namespace tsuzuku
