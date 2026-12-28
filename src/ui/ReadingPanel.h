#pragma once

#include <QAbstractScrollArea>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QSize>
#include <QTimer>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <utility>

#include "core/AtLastPage.h"
#include "core/Interpolation.h"
#include "core/KeyAction.h"
#include "core/MouseInput.h"
#include "core/PageBackground.h"
#include "core/ReadingLayout.h"
#include "diagnostics/LoadError.h"
#include "image/AnimationFrames.h"
#include "image/AnimationPlayer.h"
#include "image/ImageCache.h"
#include "image/PageLoader.h"
#include "image/PageSizeScanner.h"
#include "image/ReadingLoader.h"
#include "ui/DebugOverlay.h"
#include "ui/Theme.h"
#include "vfs/Vfs.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

class QAction;
class QActionGroup;
class QPainter;

namespace tsuzuku {

class ContentNavigator;
class ImageLoader;
class KeyboardShortcutManager;
class OverlayScrollBar;
class PageErrorView;
class TaskScheduler;
class WindowSight;

// The reading mode (docs/milestones/M14-reading-mode.md): the pages of the
// current location one under another in a column (ReadingLayout), scrolled
// through. Only the pages in view are drawn; they are loaded first, then
// those around them (ReadingLoader), and kept in the page cache the preview
// mode shares. Their sizes are read in the background (PageSizeScanner): a
// page not known yet is laid out as estimated, and the view stays on what it
// shows when the sizes arrive or the view's size changes. A page not loaded
// yet is a block with its number; one that failed, the preview mode's error
// placeholder. Positions are in physical pixels, as the layout's.
class ReadingPanel : public QAbstractScrollArea {
    Q_OBJECT

public:
    // The scheduler must outlive the panel: the loading uses it. Without a
    // cache, the panel keeps one of its own.
    ReadingPanel(ContentNavigator& navigator, const ImageLoader& loader, TaskScheduler& scheduler,
                 std::shared_ptr<ImageCache> cache, QWidget* parent = nullptr);

    // The keys of the reading mode (docs/milestones/M14-reading-mode.md,
    // 快速鍵), from shortcuts (they follow its changes), added to the panel:
    // they work while it has the focus. PageDown and PageUp always scroll a
    // screen, and Esc asks to leave. Named for the menus (圖 4).
    void SetShortcuts(KeyboardShortcutManager& shortcuts);
    // The action of a key of the reading mode; null before SetShortcuts().
    QAction* GetAction(KeyAction action) const;
    // The page width's menu (圖 4): 100% (the action of fitting, Ctrl+0),
    // 90% to 50%, the column's checked (none for another width); none before
    // SetShortcuts().
    QList<QAction*> GetWidthActions() const;

    // The page of path, of the current location, at the top of the view: once
    // the location is listed when it is not yet. The pages are read and
    // loaded from now on, until Clear().
    void ShowPage(const VfsPath& path);
    // Shows nothing: drops the loading and the pages kept for the view
    // (leaving the reading mode); the cache keeps what it has.
    void Clear();
    // The page of index at the top of the view, the current page while the
    // view stays there; nothing out of range.
    void GoToPage(int index);

    // The pages: the images of the current location, in sort order.
    const QList<VfsNode>& GetPages() const { return pages_; }
    int GetPageCount() const { return static_cast<int>(pages_.size()); }
    // The page at the middle of the view (目前的頁), or the page a jump went
    // to while the view is there; -1 without pages, and while the panel is
    // not shown (Clear()). Always one of the pages (M22: the main window
    // reads them by it).
    int GetCurrentPage() const { return current_ < GetPageCount() ? current_ : -1; }
    // Its image; empty without pages.
    VfsPath GetCurrentPath() const;

    // The column (頁面寬度): width_percent of the width that fits (20–400,
    // clamped; 100 unless set), the view's width no wider than max_width
    // logical pixels (0, the default: no limit; M14-01: before, the narrowest
    // of the view, the percent of it and the limit, 20–100), gap logical
    // pixels between the pages (0 unless set). The top of the view stays on
    // what it shows, across its middle. Set from the settings: not told
    // (WidthPercentChanged()).
    void SetWidthPercent(int percent);
    int GetWidthPercent() const { return width_percent_; }
    // The column to the next width wider or narrower: by 10% up to 100%,
    // then 125, 150, 200, 300 and 400% (Ctrl+= and Ctrl+-, Ctrl+wheel); the
    // width that fits (Ctrl+0); chosen from the menus or typed in.
    // WidthPercentChanged() follows when it changed.
    void ZoomIn();
    void ZoomOut();
    void ZoomFit();
    void ChooseWidthPercent(int percent);
    // The pages as large as they are (原始大小, M14-01): each as wide as its
    // image in physical pixels. Set from the settings: not told; chosen (the
    // menus, Ctrl+1; M back and forth), told (WidthPercentChanged()). A width
    // chosen ends it, the percent kept meanwhile.
    void SetOriginalSize(bool original);
    bool IsOriginalSize() const { return original_size_; }
    void ChooseOriginalSize();
    void ToggleOriginalSize();
    // Only shrinking (只縮小，不放大; docs/milestones/M27-display-and-
    // switching.md, 設計重點 1): in the width's percent, a page narrower than
    // the column as large as it is, not enlarged; not unless set. The top of
    // the view stays on what it shows.
    void SetShrinkOnly(bool shrink_only);
    bool IsShrinkOnly() const { return shrink_only_; }
    // The colour beside the pages, between them and in the end block
    // (viewer.background; docs/milestones/M27-display-and-switching.md,
    // 設計重點 2), the theme's unless set: drawn at once; the pages being
    // loaded or that failed a little lighter or darker, the text on it in a
    // colour clear on it.
    void SetPageBackground(const PageBackground& background);
    const PageBackground& GetPageBackground() const { return background_; }
    // The colours the pages are drawn on: the background's, or the theme's.
    PageColors GetPageColors() const;
    // The percent the pages are shown at: the width's; in the original size,
    // the page at the middle's (its width in that of the width that fits),
    // where Ctrl+= and Ctrl+- and the width typed in go on from.
    int GetShownWidthPercent() const;
    void SetMaxWidth(int pixels);
    void SetPageGap(int pixels);
    // How the pages are scaled (the preview mode's interpolation, shared):
    // Bilinear unless set. The pages in view and around are loaded again.
    void SetInterpolation(Interpolation interpolation);
    Interpolation GetInterpolation() const { return loader_.GetInterpolation(); }

    // The animation playing (docs/milestones/M16.5-loading-and-reading-animation.md,
    // 閱讀模式的動畫): one at a time, of the page at the middle of the view, or
    // else of the one in view nearest to it; kept while it is in view and no
    // other animation is at the middle. The others show their first frame,
    // as loaded.
    AnimationPlayer& GetAnimation() { return *player_; }
    const AnimationPlayer& GetAnimation() const { return *player_; }
    // The page of the animation open; -1 for none.
    int GetAnimationPage() const { return animation_page_; }
    bool IsAnimated() const { return animation_page_ >= 0; }
    // Whether the animation has waited for its frames long enough for the
    // window's loading indicator (AnimationPlayer::IsIndicatorShown()).
    bool IsAnimationWaiting() const { return player_->IsIndicatorShown(); }
    // The preview mode's settings ("動畫" tab; the double page's aside):
    // for the animation open and the next ones.
    void SetAnimationAutoplay(bool autoplay);
    void SetAnimationLoop(bool loop);
    void SetAnimationSpeed(double speed);
    void SetAnimationFramesAtOnce(int count);
    void SetAnimationStopWhenTooSlow(bool stop);
    // The page cache's room for the frames again: its limit changed (the
    // window sets it, through the preview mode, which shares it).
    void UpdateAnimationRoom();
    bool GetAnimationAutoplay() const { return player_->GetAutoplay(); }
    bool GetAnimationLoop() const { return player_->GetLoop(); }
    double GetAnimationSpeed() const { return player_->GetSpeed(); }
    // Its actions, as the preview mode's with keys of the reading mode (the
    // menus, the toolbar): a notice says what a step or a speed came to.
    void ToggleAnimation();
    void NextAnimationFrame();
    void PreviousAnimationFrame();
    void ChangeAnimationSpeed(int steps);
    void ChooseAnimationSpeed(double speed);
    // The frame shown of the animation of the page at path; 0 when it is not
    // the one playing (the frame the file operations copy).
    int GetAnimationFrameOf(const VfsPath& path) const;
    // The pages loaded on each side of those in view (cache.preload_pages):
    // none unless set.
    void SetPreloadPages(int pages);

    // The top of the view in the column, in physical pixels, within it
    // (ReadingLayout::ClampScroll()). Set, at once: a glide under way ends.
    qint64 GetScroll() const { return scroll_; }
    void SetScroll(qint64 scroll);
    // Across, the pages wider than the view (M14-01): the content's left
    // out of the view, in physical pixels (ReadingLayout::ClampScrollX()).
    // Set, at once.
    qint64 GetScrollX() const { return scroll_x_; }
    void SetScrollX(qint64 scroll_x);
    // Where the view goes: the end of the glide under way, or where it is.
    qint64 GetScrollTarget() const;

    // Scrolling (docs/milestones/M14-reading-mode.md, 捲動), from where the
    // view goes, within the column: gliding there, or at once with smooth
    // scrolling off; from further than two views, most of the way at once,
    // not through all the pages between. A tenth of the view, at least 20
    // logical pixels (↓ ↑).
    void ScrollDown();
    void ScrollUp();
    // A view but a tenth of it, which stays in view (Space; PageDown and
    // PageUp, always).
    void ScreenDown();
    void ScreenUp();
    // The top of the first page; the bottom of the last at the bottom of the
    // view (Home, End). Jumps, as GoToPage().
    void ScrollToTop();
    void ScrollToBottom();
    // Whether the view is at the end of the book, or going there: the last
    // page's bottom at the view's (M30-15: read to the end).
    bool IsAtTheEnd() const;
    // The top of the next page; of the page at the top of the view, or of
    // the one before when the view is at its top already (→ ←). Jumps, as
    // GoToPage().
    void NextPage();
    void PreviousPage();
    // Whether scrolling glides (viewer.reading_mode.smooth_scrolling): true
    // unless set. Turned off, a glide under way ends where it goes.
    void SetSmoothScrolling(bool smooth);
    bool GetSmoothScrolling() const { return smooth_scrolling_; }
    // Whether the right button opens the context menu (the default), or asks
    // for its action when let go (M26): then the menu comes with Shift held,
    // and from the keyboard (the menu key, Shift+F10).
    void SetRightButtonOpensMenu(bool opens) { right_button_opens_menu_ = opens; }
    bool GetRightButtonOpensMenu() const { return right_button_opens_menu_; }

    // The ends of a book (docs/milestones/M27-display-and-switching.md,
    // 設計重點 7, 圖 1, 圖 2; M27-02): a block after the last page says what
    // comes next (M14, 一本的結尾), and one before the first page, above it,
    // what came before: scrolled to (the view enters a folder at the top of
    // its first page, the block before it out of view). Scrolling stops at
    // them. Clicked, or the pages dragged on past them (pulled: let go once
    // full), the block after the last page does what at_last_page says
    // (viewer.preview_mode.at_last_page, shared with the preview mode): the
    // next folder or archive at the top of its first page (unless set), or
    // back to the first page; staying at the last page, nothing. The block
    // before the first page goes to the previous folder with the next folder
    // only, at its first page or its last as SetPreviousFolderPage() says (as
    // in the preview mode). With no folder there (known), nothing: the block
    // says why. A key scrolling on at an end says how to go on (a notice).
    void SetAtLastPage(AtLastPage at_last_page);
    // Where going on before the first page opens the previous folder
    // (viewer.preview_mode.previous_folder_page, shared with the preview
    // mode; docs/milestones/M27-display-and-switching.md, M27-01): at the top
    // of its first page unless set, or at the bottom of its last (M27-13).
    // PreviousFolder() opens it at its first page.
    void SetPreviousFolderPage(PreviousFolderPage page) { previous_folder_page_ = page; }
    PreviousFolderPage GetPreviousFolderPage() const { return previous_folder_page_; }
    // The keys of going on, as the notices name them (the menus' text of
    // the keys): ScrollDown() and ScrollUp(), held at the ends (M27-11;
    // pressed twice in M27-06); without them, NextFolder(), PreviousFolder()
    // (not with the previous folder gone to at its last page: it goes to its
    // first), and
    // ScrollToTop() for going back to the first page, in the block after the
    // last page too. None unless set. (The
    // initial values: GCC's -Wmissing-field-initializers with some named.)
    struct GoOnKeys {
        QString next_folder{};
        QString previous_folder{};
        QString first_page{};
        QString scroll_down{};
        QString scroll_up{};
    };
    void SetGoOnKeys(const GoOnKeys& keys);
    // The texts of the blocks after the last page and before the first. As
    // drawn in a view width wide (logical pixels): the folder's name elided,
    // on the line that goes there (code review, M27-02; M27-04).
    QString GetEndText(qreal width = 0) const;
    QString GetStartText(qreal width = 0) const;
    // The pull of the pages dragged on past an end, as shown: how far it is
    // pulled, 0 to 1 (full); let go before it is full, on the way back to 0.
    // The pages stay (M27-10; they moved with the drag before).
    double GetPullProgress() const { return pull_shown_.progress; }
    // What the pull shows over its progress: pulled full, what letting go
    // does; else nothing.
    QString GetPullText() const;
    // Where what the pull shows is drawn in the view (GetViewRect(), logical
    // pixels from its top left; M27-10): a layer over the pages, the icon on
    // it, and pulled full the text of letting go (none with no room for it);
    // empty, not drawn.
    struct PullDrawn {
        QRectF layer;
        QRectF icon;
        QRectF text;
    };
    PullDrawn GetPullDrawn() const;
    // For tests: the time from now(), in milliseconds, in place of the
    // steady clock (springing back), the timers running as they do.
    void SetClockForTesting(std::function<qint64()> now) { clock_for_testing_ = std::move(now); }
    // Alt+↓ and Alt+↑ (Ctrl+→ and Ctrl+← before M26.5): the next and
    // previous folder or archive, at the top of its first page; a notice when
    // there is none.
    void NextFolder();
    void PreviousFolder();
    // The folders whose items the program changed (FileActions::
    // FoldersChanged()): the location's own folder among them, the folders
    // beside looked up again (RD-04, M31.5).
    void FoldersChanged(const QStringList& folders);

    const ReadingLayout& GetLayout() const { return layout_; }
    // The page as loaded for the view; null when it is not (yet). Valid
    // until the panel changes.
    const LoadedPage* GetLoadedPage(int page) const;
    // Whether the band of a page enlarged in bands (ReadingLoader) is scaled
    // and kept for the view.
    bool HasBand(int page, int band) const;
    // Between ShowPage() and Clear(): whether the location (or a folder gone
    // to) is being listed, or a page in view is not loaded yet.
    bool IsLoading() const;
    // The page at pos of the viewport; -1 beside the column, between pages
    // and on the blocks at the ends.
    int GetPageAt(const QPoint& pos) const;
    // The debug overlay (F12; docs/milestones/M14-reading-mode.md, 測試的做法):
    // over the top left of the view, its lines a few times a second while it
    // is shown; hidden unless set.
    void SetDebugOverlayVisible(bool visible);
    bool IsDebugOverlayVisible() const { return overlay_visible_; }
    // What it shows (GetDebugInfo() a few times a second).
    DebugOverlay::ReadingInfo GetDebugInfo() const;
    // While the window's auto-hidden control bars float over the view (as in
    // the preview mode, docs/milestones/M7-preview-mode.md, 控制列的隱藏):
    // the pages keep their place where the view was in the window, and the
    // column its size; the bars cover what they are over.
    void KeepPagePlace(bool keep);
    // Refreshed: everything is read again, the pages kept in the cache too
    // (the files may have changed), and the failures are reported again (the
    // error list was cleared).
    void Reload();
    // The folder or file from renamed to (the folder holding the pages,
    // docs/milestones/M28.5-left-bar.md, 設計重點 9.3): the pages named as
    // they are now, so that the location listed again there keeps the view
    // where it is.
    void RenamePaths(const QString& from, const QString& to);

signals:
    // Esc: back to the thumbnails (out of full screen first).
    void LeaveRequested();
    // The keys the window answers: the page slider by the keys (Ctrl+G); the
    // next interpolation, shared with the preview mode (I); the width typed
    // in (InputZoom); the auto-hidden control bars (Tab).
    void GoToPageRequested();
    void InterpolationCycleRequested();
    void ZoomInputRequested();
    void ControlBarsToggleRequested();
    // A mouse input on the view whose action is set for the mode (docs/
    // project_plan.md, 滑鼠操作; M26): a double click (no clicks turn pages
    // here), the middle button pressed, the right button let go unless it
    // opens the menu.
    void MouseActionRequested(tsuzuku::MouseInput input);
    // The page at the middle of the view changed, or the pages did.
    void CurrentPageChanged();
    // The view moved, or the column changed.
    void ViewChanged();
    // The user changed the column's width (ZoomIn(), ChooseWidthPercent()):
    // to be kept in the settings.
    void WidthPercentChanged();
    // The location listed has no images.
    void NoPages();
    // The pages in view arrived (loaded, or failed) after they were being
    // loaded (IsLoading()): what opening the reading mode waits for.
    void PagesShown();
    // IsLoading() changed (the window's loading indicator, docs/milestones/
    // M16.5-loading-and-reading-animation.md): also when the mode is left.
    void LoadingChanged();
    // The animation changed: opened or closed, played or paused, its frame,
    // its speed (the toolbar, the status bar, the menus).
    void AnimationChanged();
    // IsAnimationWaiting() changed.
    void AnimationWaitingChanged();
    // Its autoplay, looping or speed was chosen here: to save them, for the
    // preview mode too.
    void AnimationSettingsChanged();
    // The window's context menu, at global_pos.
    void ContextMenuRequested(const QPoint& global_pos);
    // A page that failed came in view: once for each visit of its location
    // (the error list is cleared when it is left). Also an animation found
    // damaged (M24-01).
    void PageFailed(const tsuzuku::LoadError& error);
    // A page was read (M29-13): as the preview mode's.
    void PageRead(const tsuzuku::VfsPath& path);
    // A notice for the window to show, as the preview mode's: the folder
    // gone to, why there is none, back to the first page.
    void NoticeShown(const QString& text);

protected:
    // Moved to a screen of another scale: laid out again in its physical
    // pixels (the size in logical pixels may stay, with no resizeEvent()).
    bool event(QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    // Dragging the view with the left button scrolls it (a hand): the column
    // follows the mouse, and stops when let go; on past an end, it pulls
    // (SetAtLastPage()). A block at an end that goes on, under the mouse, is
    // lit (a pointing hand) and clicked, goes on; the second press of that
    // click is not a double click.
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    // The key pulling on past an end let go (KeyTowards()): pulled full,
    // goes on; else springs back, and how to go on said. The focus gone
    // (its key let go where the panel does not see it): springs back.
    void keyReleaseEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    // The mouse leaving the viewport: no block lit.
    bool viewportEvent(QEvent* event) override;
    // The mouse onto the text over a page that could not be read (a child
    // of the viewport: no Leave, nor moves, seen there): no block lit.
    bool eventFilter(QObject* watched, QEvent* event) override;
    // A step scrolls the system's lines (QApplication::wheelScrollLines()),
    // a line as in the web browsers on Windows: 100 logical pixels for 3; no
    // more than a screen. A touchpad's pixels at once. With Ctrl, the column
    // a step wider (away from the user) or narrower.
    void wheelEvent(QWheelEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    // The font: the height of the blocks at the ends.
    void changeEvent(QEvent* event) override;
    // Not with scroll bars: the panel scrolls itself.
    void scrollContentsBy(int dx, int dy) override;

private:
    void OnLocationChanged();
    void OnItemsReady();
    void OnShapesRead();
    void OnPageLoaded(int page, const LoadedPage& loaded);
    void OnBandScaled(int page, int band, QSize size, const QImage& image);
    // A tick of the glide under way: a part of the rest of the way.
    void OnScrollTick();
    void OnSiblingFound(int step, const SiblingResult& result);
    void OnFolderNotFound(int step);
    // The navigator dropped the search (the encoding of names changed): no
    // folder comes, and the next search can start (M24).
    void OnFolderSearchCanceled();
    // The blocks at the ends of the book: before the first page, after the
    // last.
    enum class EndBlock { None, Start, End };
    // Whether going on from an end (direction 1 the end, -1 the start) goes
    // anywhere now (SetAtLastPage()): its block is clicked and pulled.
    bool CanGoOn(int direction) const;
    // Goes on from that end, if it goes anywhere.
    void GoOn(int direction);
    // Whether the view is at that end (1 the end, -1 the start), or going
    // there.
    bool IsAtAnEnd(int direction) const;
    // A key towards an end (1 down, -1 up), moving the view as move does
    // (ScrollKey(): a scroll by step; NextPage(), PreviousPage(): a page's
    // top, M27-15): at that end, held there, it pulls on past it, if it
    // goes anywhere (M27-11; pressed twice in M27-06), let go as a drag
    // (keyReleaseEvent()); short of it, it moves, and moved there, held on,
    // the same once the view is there (the owner: as one press). Held on
    // after its pull was broken off, nothing until pressed again. Without
    // a key (an action of a mouse button, the page slider's wheel), how to
    // go on said there.
    void KeyTowards(int direction, const std::function<void()>& move);
    void ScrollKey(int direction, qint64 step);
    // The pull of a key held (KeyTowards()): once the view is there, held
    // there kKeyHoldMs, nothing shown (M27-16; at once, from what is shown,
    // a pull of a key let go springing back), then full in kKeyPullFullMs;
    // a step of it (the pull's timer, the glide's last), back once the view
    // is no longer at that end or it goes nowhere; let go; back (another
    // press, the focus gone). Let go before it pulls: pressed there, how to
    // go on said; moved there, nothing.
    void StartKeyPull(int direction, int key, quint32 scan, bool moved);
    void UpdateKeyPull();
    void LetGoOfTheKeyPull();
    void CancelKeyPull();
    // Whether key (and scan, its physical key; 0 when not told) is the key
    // pulling: the same physical key, whatever Qt's key is now (it changes
    // with the modifiers held: "!" pressed, "1" let go after Shift; code
    // review, M27-11). Without scan codes, the same Qt key.
    bool IsTheKeyPulling(int key, quint32 scan) const;
    // Whether key (its override) is a key of the actions towards an end, as
    // they are set (KeyTowards(): scrolling and turning the pages).
    bool IsKeyTowardsAnEnd(const QKeyEvent& key) const;
    // How to go on from that end said, if it goes anywhere.
    void TellHowToGoOn(int direction);
    // The pages dragged by step (physical pixels, down the column) from where
    // the drag holds them: scrolled within the column, on past an end pulled
    // if it goes on.
    void DragBy(qint64 step);
    // The drag let go: pulled full, goes on; else springs back. Let go where
    // the panel did not see it, it springs back (mouseMoveEvent()).
    void LetGoOfThePull();
    // The block at pos of the viewport (the whole width of the view).
    EndBlock GetBlockAt(const QPointF& pos) const;
    // The block under the mouse lit, as it goes on or not, and the pointer.
    void UpdateHover();
    // To the next (step 1) or previous folder, at its first page once listed,
    // or at its last when at_last_page.
    void GoToFolder(int step, bool at_last_page = false);
    // The pull's time: the steady clock's, or the test's (ms).
    qint64 Now() const;
    // Which way the pull goes (1 past the end, -1 before the start; 0, none)
    // and how far it is pulled (0 to 1), as shown: pulled, or springing back.
    struct PullShown {
        int direction = 0;
        double progress = 0.0;  // as GetPullProgress()
    };
    PullShown GetPullShown() const;
    // What letting go of the pull does, past the end (direction 1) or before
    // the start (-1): GetPullText() once full.
    QString GetReleaseText(int direction) const;
    // What the pull shows past the end (direction 1) or before the start
    // (-1), in logical pixels (圖 1, 圖 2; M27-10): the layer (size), the
    // icon on it, the gap between it and the text of letting go (no height
    // with no room for it), and how far the layer's far edge comes in from
    // the view's edge, full (stop).
    struct PullLayout {
        qreal icon = 0;  // high; as wide back to the top, else kPullBooksAspect times
        qreal icon_width = 0;
        QSizeF layer;
        qreal gap = 0;
        qreal text_width = 0;
        qreal text_height = 0;
        qreal stop = 0;
    };
    PullLayout GetPullLayout(int direction) const;
    // Whether a pull past the end (direction 1) goes back to the first page,
    // not to another folder (M27-09: its icon an arrow in a circle, not two
    // books side by side); before the start (-1), never.
    bool PullsBackToTheTop(int direction) const;
    // Let go: back from what was shown (from), over a moment.
    void SpringBack(const PullShown& from);
    // A tick of the pull's timer: a step of springing back.
    void OnPullTick();
    // The pull shown as it is now.
    void UpdatePullView();
    // The next folder's name for the end block: found in the background.
    void LookUpNextFolder();
    bool IsGliding() const { return scroll_timer_.isActive(); }
    // The page width's menu checked as the column is.
    void UpdateWidthActions();
    // PagesShown() once the loading is over.
    void CheckLoading();
    // The debug overlay's lines and place, while it is shown.
    void UpdateDebugOverlay();
    // Lets go of the frames drawn before the last second.
    void DropOldFrames() const;
    int IndexOf(const VfsPath& path) const;
    // Glides to target (or goes at once, smooth scrolling off), within the
    // column; from further than two views, most of the way at once. Whether
    // the view goes anywhere it did not.
    bool ScrollTo(qint64 target);
    // By distance from where the view goes.
    bool ScrollBy(qint64 distance);
    // Scrolls to scroll as ScrollTo(), for page: a jump to it.
    void JumpTo(int page, qint64 scroll);
    // The view is where the last jump went, or on its way there.
    bool IsAtJump() const;
    // After the column was laid out again, the view kept on the same place:
    // at_jump, it stays at the jump while the page jumped to is in view
    // there; else the page at the middle is the current page (M23). At a
    // jump to the last page's bottom, it goes to that bottom again (the
    // sizes read since, the view resized).
    void KeepJump(bool at_jump);
    // The previous folder gone to at its last page (M27-01): the view at its
    // bottom, as End puts it (M27-13; its top before), the last page the
    // current one; there while the view stays there (KeepJump()).
    void GoToTheLastPageBottom();
    // Where that is: the last page's bottom at the view's, no higher than the
    // first page's top (End, ScrollToBottom()).
    qint64 GetLastPageBottomScroll() const;
    // The glide under way ends where the view is.
    void StopScrolling();
    // In physical pixels: a tenth of the view, at least 20 logical pixels; a
    // view but a tenth; a step of the wheel.
    qint64 GetScrollStep() const;
    qint64 GetScreenStep() const;
    qint64 GetWheelStep() const;
    // A hand when the column scrolls, closed while dragged; pointing over a
    // block that goes on.
    void UpdateCursor();
    // Across: the point of the content at the middle of the view, as a part
    // of its width (a half when it is no wider than the view); and the view
    // put there again, after the layout changed.
    double GetMiddleAcross() const;
    void SetMiddleAcross(double fraction);
    // The pages that failed, blocks for the layout: as high as their error
    // at the column's width and a line above and below it (M14-02).
    QHash<int, qint64> GetErrorBlocks() const;
    // The error placeholders over each page that failed in view, over its
    // whole block (its text moves with it, M14-02); reports them.
    void UpdateErrorViews();
    // The scroll at anchor in the layout as it is now; scroll, within it,
    // when anchor is of no page.
    qint64 GetScrollOf(const ReadingLayout::Anchor& anchor, qint64 scroll) const;
    // The view's size, and the column's options, in physical pixels; the
    // view stays on what it shows.
    void UpdateLayoutOptions();
    // The pages' sizes as known now; the view stays on what it shows (its
    // top, at the same point of the same page), and a glide under way goes
    // to the same point.
    void UpdateLayout();
    // After the view moved or the column changed: the page at its middle,
    // the pages to load, drawn again.
    void UpdateView();
    // The scroll bars over the pages as they are in the view now (docs/
    // milestones/M29.5-tree-jump-redo.md, 設計重點 6): down the column by its
    // pixels (6-1 B), across the pages wider than the view.
    void UpdateScrollBars();
    // Asks for the pages in view where the view goes, those on the way there
    // and those around them, nearest first (more on the side it scrolls to),
    // keeping them in the cache; lets go of those further.
    void LoadPagesAround();
    // Asks for the bands of the pages enlarged in bands within a view above
    // and below where the view goes, those in view there first; keeps those
    // on the way there; lets go of those further: what they take stays
    // within three views, and those on the way.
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
    // Where the pages are shown, in the viewport's coordinates: the viewport,
    // or while its place is kept, where it was in the window.
    QRect GetViewRect() const;
    // The part of it in the viewport, in its own coordinates (from its top
    // left).
    QRectF GetShownRect() const;
    // Where the page of index is in the view (GetViewRect()), in logical
    // pixels from its top left.
    QRectF GetPageRect(int index) const;
    void DrawPage(QPainter& painter, int index, const QRectF& rect, const PageColors& colors) const;
    // The part in view of image, shown at rect: its bands scaled where they
    // are, enlarged as it is drawn elsewhere.
    void DrawImage(QPainter& painter, int index, const QImage& image, const QRectF& rect) const;
    // The animation's frame for the page in rect: 1:1 when made for it, else
    // stretched as the page would be.
    void DrawFrame(QPainter& painter, const PreparedFrame& frame, const QRectF& rect) const;
    // image at at, each of its pixels a device pixel (made for the view).
    void DrawUnscaled(QPainter& painter, const QPointF& at, const QImage& image) const;
    // The page whose animation plays now (GetAnimation()); -1 for none.
    int ChooseAnimationPage() const;
    // Opens the animation of the page chosen, closing the one open, or keeps
    // it with its frames made for its page as shown now.
    void UpdateAnimation();
    // Closes the animation open, its frames kept with its page in the cache.
    void CloseAnimation();
    // How the frames are made for page as shown: its size when shrunk, or
    // enlarged by an interpolation that enlarges beforehand; else as decoded.
    FrameTarget GetFrameTarget(int page) const;
    // The page cache's room left for the frames.
    qint64 GetAnimationRoom() const;
    void OnAnimationFrameChanged();
    void OnAnimationTooSlow(double needed_per_second, double decoded_per_second);
    // The window out of sight (minimized, or not shown by the system: M19):
    // the animation pauses, and plays on once it is in sight again.
    void OnSightChanged();
    // A frame on (forward) or back, said once shown.
    void StepAnimation(bool forward);
    // The animation's actions: what the play action does now, which apply.
    void UpdateAnimationActions();
    // The part of image within part (of rect, where it is shown), enlarged
    // as it is drawn.
    void DrawPart(QPainter& painter, const QImage& image, const QRectF& rect,
                  const QRectF& part) const;
    // A page not loaded yet: a block with its number.
    void DrawBlock(QPainter& painter, int index, const QRectF& rect,
                   const PageColors& colors) const;
    // The blocks at the ends, in physical pixels: room for their three lines
    // and as much again around them.
    int GetEndHeight() const;
    // Where they are in the view (GetViewRect()), in logical pixels from its
    // top left, across its width.
    QRectF GetStartRect() const;
    QRectF GetEndRect() const;
    // A block's text in the middle of it, at opacity (fading out as it is
    // pulled, M27-10); lit (the colour of the pages being loaded) under the
    // mouse when it goes on.
    void DrawEndBlock(QPainter& painter, const QRectF& rect, const QString& text, bool lit,
                      qreal opacity, const PageColors& colors) const;
    // What the pull shows (圖 1, 圖 2; GetPullDrawn()): a layer over the
    // pages coming in from the view's edge, the icon on it filling as far as
    // it is pulled (M27-10; on the background below the pages moved before,
    // M27-08, M27-09); pulled full, what letting go does.
    void DrawPull(QPainter& painter, const PageColors& colors) const;
    // The text colour of the error placeholders: on a background of its
    // own, one clear on it; not valid, the theme's.
    QColor GetErrorTextColor() const;

    ContentNavigator& navigator_;
    std::map<KeyAction, QAction*> actions_;
    QActionGroup* width_actions_ = nullptr;  // the page width's menu
    ReadingLoader loader_;
    std::unique_ptr<AnimationPlayer> player_;
    int animation_page_ = -1;
    bool paused_out_of_sight_ = false;
    bool step_awaited_ = false;  // a frame stepped to, to say once shown
    // The page shown at another size: the frames made again once it rests.
    QTimer retarget_delay_;
    WindowSight* sight_ = nullptr;  // the window out of sight: OnSightChanged()
    PageSizeScanner scanner_;
    std::shared_ptr<ImageCache> cache_;
    QList<VfsNode> pages_;
    bool active_ = false;  // between ShowPage() and Clear()
    VfsPath wanted_;       // the page ShowPage() asked for, until it is listed
    ReadingLayout layout_;
    // Over the viewport (M29.5).
    OverlayScrollBar* vertical_bar_ = nullptr;
    OverlayScrollBar* horizontal_bar_ = nullptr;
    qint64 scroll_ = 0;
    qint64 scroll_x_ = 0;  // across (GetScrollX())
    // A glide under way: where it goes, moved to at each tick of the timer by
    // a part of the rest of the way.
    qint64 target_ = 0;
    QTimer scroll_timer_;
    QElapsedTimer scroll_clock_;  // since the last tick
    bool smooth_scrolling_ = true;
    bool scrolling_down_ = true;  // the way it scrolled last: more preloaded there
    bool right_button_opens_menu_ = true;
    // The left button held on the view: a drag once it moved far enough.
    bool pressed_ = false;
    bool dragging_ = false;
    QPointF press_position_;  // global
    double drag_y_ = 0;       // where the mouse was, global
    double drag_rest_ = 0;    // the part of a physical pixel not scrolled yet
    double drag_x_ = 0;       // across, the same
    double drag_rest_x_ = 0;
    int zoom_delta_ = 0;      // a touchpad's small steps with Ctrl, until they make one
    double wheel_carry_ = 0;  // the part of a pixel the wheel's last steps left (RD-08)
    // The block pressed on (a click once let go on it again, not dragged),
    // the one lit under the mouse, and where the mouse is over the viewport
    // (none once it left).
    EndBlock pressed_block_ = EndBlock::None;
    EndBlock hovered_ = EndBlock::None;
    std::optional<QPointF> mouse_position_;
    // A block clicked went on: the second press of a double click is not one.
    bool clicked_on_ = false;
    // Of the key of the shortcut about to go, a key of the keys towards an
    // end (IsKeyTowardsAnEnd()): whether the system repeats it, and which
    // key it is (Qt::Key, 0 for none; and the physical key, the system's
    // scan code, 0 when not told), from its override (event()): until a key
    // handler takes them (M27-06), or that key is done with (code review).
    bool key_repeated_ = false;
    int override_key_ = 0;
    quint32 override_scan_ = 0;
    // The pull of a key held at an end (KeyTowards()): its end (0 for none),
    // its key (as override_key_ and override_scan_), since when it is held
    // there (Now(); -1 until the view is there), when its pull would have
    // started from nothing (-1 until it counts: held there kKeyHoldMs), and
    // whether its press moved there. None once let go, the panel goes on,
    // its pages go or it is left.
    struct KeyPull {
        int direction = 0;
        int key = 0;
        quint32 scan = 0;
        qint64 held_from = -1;
        qint64 start = -1;
        bool moved = false;
    };
    KeyPull key_pull_;
    // The pull: how far the drag went on past an end, in physical pixels
    // (above 0 past the end, below 0 before the start; PullMeter). Let go,
    // what it shows springs back, on its clock (Now()), the timer ticking.
    qint64 past_ = 0;
    QElapsedTimer pull_clock_;
    std::function<qint64()> clock_for_testing_;
    QTimer pull_timer_;
    PullShown pull_shown_;      // GetPullShown() when last shown
    PullShown spring_from_;     // springing back: what was shown when let go
    qint64 spring_start_ = -1;  // and when (Now()); -1 when not
    // That spring back is of a key's pull let go before full: the key pressed
    // again meanwhile pulls on from there. Broken off (another key, the
    // focus gone), from nothing: full at once otherwise (code review, M27-11).
    bool spring_of_a_key_ = false;
    AtLastPage at_last_page_ = AtLastPage::NextFolder;
    GoOnKeys go_on_keys_;
    std::optional<SiblingResult> next_folder_;  // beside the location, once found
    // Before it, looked up after next_folder_: the block before the first
    // page says it, and goes there.
    std::optional<SiblingResult> previous_folder_;
    bool opening_folder_ = false;        // a folder gone to: at its first page once listed
    bool opening_at_last_page_ = false;  // that folder, at its last page (M27-01)
    PreviousFolderPage previous_folder_page_ = PreviousFolderPage::FirstPage;
    bool loading_ = false;             // IsLoading() as last checked
    std::optional<QRect> kept_place_;  // KeepPagePlace(), in the window's coordinates
    DebugOverlay* overlay_ = nullptr;
    bool overlay_visible_ = false;
    QTimer overlay_timer_;  // its lines again while it is shown
    // The pages in view taken from the cache, not read for the view (the
    // debug overlay).
    QSet<int> from_cache_;
    // The times (ms) the view was drawn having moved, in the last second,
    // while the debug overlay is shown: the frames per second while it
    // scrolls.
    QElapsedTimer frame_clock_;
    mutable QList<qint64> frame_times_;
    qint64 last_painted_scroll_ = -1;
    int current_ = -1;
    // Its path: another page listed in its place (the page deleted) is
    // another current page (M23).
    VfsPath current_path_;
    // The page the last jump went to (GoToPage(), → ←, Home, End) and where
    // the view went for it: the current page while the view is there or on
    // its way, also when the line at the middle of the view is on another
    // page, as below a page shorter than half the view (code review); -1
    // once the view moved.
    int jumped_ = -1;
    qint64 jumped_scroll_ = 0;
    // That jump went to the last page's bottom (GoToTheLastPageBottom()):
    // there it stays while the view is at the jump, the pages laid out again.
    bool jumped_to_bottom_ = false;
    QHash<int, LoadedPage> loaded_;  // the pages in view and around them
    // The width and the interpolation each of those was last asked for at,
    // and whether it arrived for them: what arrived not as wanted (a failure
    // that may pass; a page that could not be scaled) is not asked for again
    // while it stays near (code review), but when it comes near again.
    struct Asked {
        int width = 0;
        Interpolation interpolation = Interpolation::Bilinear;
        bool arrived = false;
    };
    QHash<int, Asked> asked_;
    // The bands scaled of a page enlarged in bands, shown at size with
    // interpolation.
    struct Bands {
        QSize size;
        Interpolation interpolation = Interpolation::Bilinear;
        QHash<int, QImage> images;
    };
    QHash<int, Bands> bands_;
    // Over the pages that failed in view; those not needed now hidden, to be
    // used again (not deleted while the mouse may be held on one).
    QHash<int, PageErrorView*> error_views_;
    // Never shown: measures the errors' heights (GetErrorBlocks()), each
    // once for a width (in logical pixels; code review: the layout is
    // updated as each page arrives). Forgotten when the font, the screen or
    // the listing changes.
    PageErrorView* measure_ = nullptr;
    mutable QHash<std::pair<VfsPath, int>, int> error_heights_;
    QList<PageErrorView*> spare_error_views_;
    QSet<VfsPath> reported_;  // the pages that failed at this location, reported once
    int width_percent_ = 100;
    bool original_size_ = false;
    bool shrink_only_ = false;
    PageBackground background_;
    int max_width_ = 0;
    int gap_ = 0;
    int preload_pages_ = 0;
};

}  // namespace tsuzuku
