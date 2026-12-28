#pragma once

#include <QAbstractScrollArea>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QList>
#include <QSet>
#include <QSize>
#include <QString>
#include <QTimer>

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <optional>

#include "core/AtLastPage.h"
#include "core/AutoRotation.h"
#include "core/DoublePageAnimation.h"
#include "core/Interpolation.h"
#include "core/KeyAction.h"
#include "core/MouseInput.h"
#include "core/PageBackground.h"
#include "core/PageGeometry.h"
#include "core/PagePairing.h"
#include "core/ReadingDirection.h"
#include "image/AnimationPlayer.h"
#include "image/ImageCache.h"
#include "image/PageLoader.h"
#include "image/PageSizeScanner.h"
#include "ui/DebugOverlay.h"
#include "ui/Theme.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

class QAction;
class QActionGroup;
class QPainter;

namespace tsuzuku {

class ContentNavigator;
struct SiblingResult;
class ImageLoader;
class KeyboardShortcutManager;
class OverlayScrollBar;
class PageErrorView;
class TaskScheduler;
class ThumbnailService;
class WindowSight;

// The view of the preview mode (docs/milestones/M7-preview-mode.md): one page
// at a time, of the images of the current location in the order of the
// thumbnail view. A page is loaded in the background (PageLoader) and drawn
// where PageGeometry places it, from the image scaled for the screen with the
// interpolation (docs/milestones/M11-interpolation.md): the whole page shrunk,
// or enlarged all in view, and of a page enlarged beyond the view the part in
// view; at 100%, or enlarged by nearest neighbour or bilinear, from the whole
// image. The page shown stays until the next one is ready; the window's
// loading indicator shows the wait (LoadingChanged()).
class PreviewPanel : public QAbstractScrollArea {
    Q_OBJECT

public:
    // How long a notice counts as the page's (GetNotice()). The toast that
    // shows it has a time of its own (ToastStack).
    static constexpr int kNoticeMs = 1500;
    // How long the interpolation stays the same before the pages around are
    // preloaded again with it (M8, docs/milestones/M8-cache-and-timing.md,
    // 快取的內容): pressing I to compare does not read them each time.
    static constexpr int kInterpolationPreloadDelayMs = 500;

    // The scheduler must outlive the panel: the loading uses it.
    PreviewPanel(ContentNavigator& navigator, const ImageLoader& loader, TaskScheduler& scheduler,
                 QWidget* parent = nullptr);

    // The keys of the preview mode, from shortcuts (they follow its changes),
    // added to the panel: they work while it has the focus. PageDown and
    // PageUp always turn to the next and previous page, and Esc asks to leave.
    void SetShortcuts(KeyboardShortcutManager& shortcuts);
    // The action of a key of the preview mode; null before SetShortcuts().
    QAction* GetAction(KeyAction action) const;
    // For the menus (docs/milestones/M7-preview-mode.md, 圖 7), named for
    // them. The display modes in the order of the menu (and of M), checked
    // as the page is shown: original size and fit in the window are the
    // keys' actions, the others have no key; none before SetShortcuts().
    QList<QAction*> GetDisplayModeActions() const;
    // The reading directions, checked as it is.
    QList<QAction*> GetReadingDirectionActions() const;
    // Auto-rotate's choices, checked as it is (docs/milestones/
    // M27-display-and-switching.md, 圖 4).
    QList<QAction*> GetAutoRotationActions() const;
    // Shrinking only, checked as it is: the reading mode's too (圖 4, 圖 5).
    QAction* GetShrinkOnlyAction() const { return shrink_only_action_; }
    // The interpolations in the order of the menu (docs/milestones/
    // M11-interpolation.md, 圖 1), checked as it is; none before
    // SetShortcuts().
    QList<QAction*> GetInterpolationActions() const;
    // The animation's playback speeds, one of them checked, for the menus
    // (docs/milestones/M12-animation.md, 圖 3); its autoplay and looping,
    // checkable.
    QList<QAction*> GetAnimationSpeedActions() const;
    QAction* GetAnimationAutoplayAction() const { return autoplay_action_; }
    QAction* GetAnimationLoopAction() const { return loop_action_; }

    // The order of the content: where a page wider than the view starts, and
    // which way Space and the wheel go along it. The keys turn the pages the
    // same way whichever it is (docs/milestones/M7-preview-mode.md, 翻頁的方
    // 向), but → and ← when they follow it (SetArrowKeyTurn()); the clicks as
    // their layout says (SetClickLayout()). Right to left unless set.
    void SetReadingDirection(ReadingDirection direction);
    ReadingDirection GetReadingDirection() const { return geometry_.GetReadingDirection(); }
    // Which way → and ← turn the pages (viewer.arrow_keys; M26.5): the
    // actions "Turn Page Left to Right" and "Turn Page Right to Left",
    // whatever their keys, also for a mouse button. → the next page unless
    // set.
    void SetArrowKeyTurn(ArrowKeyTurn turn) { arrow_key_turn_ = turn; }
    ArrowKeyTurn GetArrowKeyTurn() const { return arrow_key_turn_; }

    // Turning pages (docs/milestones/M7-preview-mode.md, 翻頁與前往下一個資料夾).
    // Past the last page, as SetAtLastPage() says: the next folder with
    // images opens at its first page, and its name shows for a moment; the
    // first page comes again; or the page stays. Before the first page, the
    // previous folder opens when the next one would, at its first page or
    // its last as SetPreviousFolderPage() says; otherwise the page stays. A
    // notice says when the page stays, or there is no other folder. Nothing
    // while the location is being listed.
    void NextPage();
    void PreviousPage();
    void FirstPage();
    void LastPage();
    // What turning on from the last page does (viewer.preview_mode.
    // at_last_page): going to the next folder unless set.
    void SetAtLastPage(AtLastPage at_last_page);
    AtLastPage GetAtLastPage() const { return at_last_page_; }
    // Where turning back from the first page opens the previous folder
    // (viewer.preview_mode.previous_folder_page; docs/milestones/
    // M27-display-and-switching.md, M27-01): at its first page unless set;
    // at its last, the spread holding it in the double page, from its start
    // as every page turned to. PreviousFolder() opens it at its first page.
    void SetPreviousFolderPage(PreviousFolderPage page) { previous_folder_page_ = page; }
    PreviousFolderPage GetPreviousFolderPage() const { return previous_folder_page_; }
    // The page of index, from 0 (the page slider, the go-to-page dialog);
    // nothing when it is the page asked for already, or out of range.
    void GoToPage(int index);
    // The first page of the next or previous folder with images.
    void NextFolder();
    void PreviousFolder();
    // The double page (docs/milestones/M13-double-page.md): the pages in
    // spreads of one or two side by side, paired by PagePairing with their
    // sizes read in the background (PageSizeScanner) or loaded; off unless
    // set. The pages of a spread show together once all have arrived.
    // Turning, the first and last pages go by spreads; the page gone to
    // (GetPageIndex()) stays when the pairing changes, in the spread that
    // holds it.
    void SetDoublePage(bool double_page);
    bool IsDoublePage() const { return double_page_; }
    // The rules of the pairing that can be turned off: all but the
    // animations' unless set.
    void SetPairingOptions(const PairingOptions& options);
    // C and W (M13-02): the cover alone and the wide pages alone, chosen
    // here: applied, said in a notice, PairingOptionsChosen().
    void ChoosePairingOptions(const PairingOptions& options);
    const PairingOptions& GetPairingOptions() const { return pairing_options_; }
    // Where the blank page of a shift goes, beside the page marked: before
    // it (Shift+D) or after it (Ctrl+Shift+D, M13-01).
    enum class BlankSide { Before, After };
    // A blank page before or after the first page of the spread shown, or
    // none any more; a notice says which. A page has one side: the other
    // replaces it. The marks last while the book is read: gone once another
    // is opened. Only in the double page, not before a page shown alone by
    // the rules (the cover, a spread), and only where the pairing changes: a
    // blank page that would be left out, alone or beside another, does
    // nothing (it would show once the other is taken back). Before the cover
    // beside its blank page (M30-16), it takes that one away, and puts it
    // back.
    void ToggleShift(BlankSide side = BlankSide::Before);
    bool CanShift(BlankSide side = BlankSide::Before) const;
    // The spreads of the pages as paired now: one page each without the
    // double page.
    const QList<Spread>& GetSpreads() const { return spreads_; }
    // The spread holding the page gone to, in GetSpreads(); -1 when none.
    int GetSpreadIndex() const;
    // Its pages, in their order (the page gone to alone without the double
    // page); none while it is not listed.
    QList<int> GetSpreadPages() const;
    // The page shown at pos, in the viewport; -1 beside the pages, or for the
    // blank page.
    int GetPageAt(const QPoint& pos) const;

    // How the page is shown (docs/milestones/M7-preview-mode.md, 顯示方式與
    // 縮放): from its start again, ending a manual zoom.
    void SetDisplayMode(DisplayMode mode);
    DisplayMode GetDisplayMode() const { return geometry_.GetDisplayMode(); }
    // M: the next display mode, in the order of the menu.
    void CycleDisplayMode();
    // Only shrinking (只縮小，不放大; docs/milestones/M27-display-and-
    // switching.md, 設計重點 1): the fitting display modes show a page at most
    // at its original size, a smaller one at it, centred; not unless set.
    // Shown at once, the place on the page kept, and the next pages so.
    void SetShrinkOnly(bool shrink_only);
    bool IsShrinkOnly() const { return geometry_.IsShrinkOnly(); }
    // Turning a page wider than high, shown alone, a quarter in a view higher
    // than wide (viewer.preview_mode.auto_rotate; docs/milestones/M27-display-
    // and-switching.md, 設計重點 3), not unless set: judged for each page and
    // as the view changes, until the page is turned by hand (R, Shift+R).
    // The page shown at once, and the next pages so.
    void SetAutoRotation(AutoRotation rotation);
    AutoRotation GetAutoRotation() const { return geometry_.GetAutoRotation(); }
    // The colour beside the pages and through their translucent parts
    // (viewer.background; docs/milestones/M27-display-and-switching.md,
    // 設計重點 2), the theme's unless set: drawn at once, why a page failed
    // in a text colour clear on it.
    void SetPageBackground(const PageBackground& background);
    const PageBackground& GetPageBackground() const { return background_; }
    // The colours the page is drawn on: the background's, or the theme's.
    PageColors GetPageColors() const;
    // The scale of the display mode CustomScale in percent (docs/milestones/
    // M14-reading-mode.md, 預覽模式的指定比例), clamped to 10–800, 100 unless
    // set: from the settings, shown at once in that mode, not told
    // (CustomScaleChanged()).
    void SetCustomScale(int percent);
    int GetCustomScale() const;
    // The menu's "Custom Scale": the scale shown, fitted or zoomed by hand,
    // becomes the custom scale and the display mode, for the next pages too
    // (DisplayModeChanged(), CustomScaleChanged()).
    void FixScale();
    // A scale typed in (docs/milestones/M14-reading-mode.md, 直接輸入比例):
    // the custom scale (clamped to 10–800) and the display mode
    // (DisplayModeChanged(), CustomScaleChanged()).
    void ChooseCustomScale(int percent);
    // How the pages are scaled (docs/milestones/M11-interpolation.md, 切換演算法):
    // bilinear unless set, the scaling before M11. The page shown is scaled
    // with it at once, from its whole image (read again when it had only its
    // scaled image, and kept while it is shown), drawn as it was meanwhile;
    // the pages around are preloaded again once it has not changed for a
    // moment (kInterpolationPreloadDelayMs).
    void SetInterpolation(Interpolation interpolation);
    Interpolation GetInterpolation() const { return interpolation_; }
    // I: the next interpolation, in the order of the menu, chosen as from
    // the menu: its name shows for a moment (a notice), and
    // InterpolationChanged() follows.
    void CycleInterpolation();
    // To the next zoom step, around the centre of the view; Ctrl+wheel zooms
    // around the mouse. Back to the display mode with SetDisplayMode(). In the
    // custom scale, the custom scale itself steps (CustomScaleChanged()).
    void ZoomIn();
    void ZoomOut();
    // Turns the page by quarter_turns quarters (clockwise when positive) from
    // where it is, turned automatically or not, until it is turned (旋轉).
    void Rotate(int quarter_turns);
    // Mirrors the page as it is seen, left to right (Qt::Horizontal) or up
    // and down, two pages together; again, back. Until the next page
    // (docs/milestones/M27-display-and-switching.md, 設計重點 6).
    void Flip(Qt::Orientation orientation);
    // ↓, ↑: scrolls a page larger than the view a little.
    void ScrollDown();
    void ScrollUp();
    // Space, Shift+Space: a screen on (back) in the page, and at its end the
    // next (previous) page. A page taller than the view goes down; one only
    // wider goes in the reading direction.
    void ScreenDown();
    void ScreenUp();

    // Shows the image at path, of the current location; which page it is is
    // known once the location is listed (IsSameLocation(): on Windows, in any
    // case), and GetPagePath() is then as listed. The page shown stays until
    // it is ready.
    void ShowPage(const VfsPath& path);
    // The folders whose items the program changed (FileActions::
    // FoldersChanged()): the location's own folder among them, the folders
    // beside looked up again (RD-04, M31.5; the click cursor's).
    void FoldersChanged(const QStringList& folders);
    // Loads the page shown again (refreshing, which clears the error list):
    // the pages that fail are reported again.
    void Reload();
    // The folder or file from renamed to (the folder holding the pages,
    // docs/milestones/M28.5-left-bar.md, 設計重點 9.3): the pages named as
    // they are now, so that the location listed again there keeps the page.
    void RenamePaths(const QString& from, const QString& to);
    // Shows nothing: drops the loading and lets the page go (leaving the
    // preview mode).
    void Clear();

    // While control bars float over the page (docs/milestones/
    // M7-preview-mode.md, 控制列的隱藏): the page keeps the size and place it
    // has in the window, laid out as if the viewport were as it is now,
    // however much of it is covered and taken away meanwhile; it is not
    // scaled again. Until false, once the viewport is as it was.
    void KeepPagePlace(bool keep);

    // The pages: the images of the current location, in sort order.
    const QList<VfsNode>& GetPages() const { return pages_; }
    int GetPageCount() const { return static_cast<int>(pages_.size()); }
    // The page shown or being loaded: -1 when it is not among the pages (yet).
    // Always one of the pages (M22: the main window reads them by it).
    int GetPageIndex() const { return index_ < GetPageCount() ? index_ : -1; }
    // Its image; empty when there is none.
    VfsPath GetPagePath() const { return path_; }
    // A page asked for is not shown yet.
    bool IsLoading() const { return loader_.IsLoading(); }

    // The mouse (docs/milestones/M7-preview-mode.md, 滑鼠). The wheel turns
    // the pages, scrolling a page larger than the view first, unless it zooms
    // (mouse.preview_wheel); Ctrl+wheel does the other. Only down and up
    // count: the wheel tilted or a touchpad swiped sideways (on Windows, Qt
    // makes Alt+wheel across too) does nothing, as in 1.0 (M26-08). A click
    // turns the pages as the layout says (mouse.preview_click_layout; M26),
    // its halves by the reading direction (M26-05): they meet at the spine of
    // two pages side by side while it is in view, otherwise in the middle of
    // the view. A double-click is a second click then; without turning, it
    // asks for its action (MouseActionRequested()).
    void SetWheelZooms(bool zooms) { wheel_zooms_ = zooms; }
    bool GetWheelZooms() const { return wheel_zooms_; }
    void SetClickLayout(ClickLayout layout);
    ClickLayout GetClickLayout() const { return click_layout_; }
    // Whether the right button opens the context menu (the default), or asks
    // for its action when let go (M26): then the menu comes with Shift held,
    // and from the keyboard (the menu key, Shift+F10).
    void SetRightButtonOpensMenu(bool opens) { right_button_opens_menu_ = opens; }
    bool GetRightButtonOpensMenu() const { return right_button_opens_menu_; }

    // The pages kept in memory and preloaded (docs/milestones/
    // M8-cache-and-timing.md, 快取的內容、預載、快取的釋放): a page turned to
    // from the cache shows at once. The pages preloaded on each side of the
    // page shown, 0-10 (cache.preload_pages): none unless set.
    void SetPreloadPages(int pages);
    int GetPreloadPages() const { return preload_pages_; }
    // How much memory the pages kept may take (cache.memory_limit_mb).
    void SetCacheMaxBytes(qint64 bytes);
    // Lets every page kept go (refreshing; Reload() does it too).
    void ClearCache();
    const ImageCache& GetCache() const { return *cache_; }
    // Memory low (MemoryWatch; docs/milestones/M19-linux-cross-platform.md,
    // 系統記憶體不足時): the cache keeps only the pages kept, and the
    // animations' frames have no room beyond them, decoded while they play.
    // The reading mode, which shares the cache, is told apart.
    void SetCacheLowMemory(bool low);
    // The cache itself, to share: the reading mode keeps its pages in it too,
    // within the same limit (docs/milestones/M14-reading-mode.md, 載入與記憶體).
    std::shared_ptr<ImageCache> GetSharedCache() const { return cache_; }
    // The pages around the page shown that the cache keeps, nearest first:
    // those preloaded (tests).
    const QList<int>& GetPreloadedPages() const { return preloaded_; }
    // Resizing the window: the first change of a steady size is scaled at
    // once; changes within the delay after it wait until the size stops
    // changing, stretched meanwhile (M7-R1, M19.5; tests).
    bool IsWaitingToScale() const { return rescale_delay_.isActive(); }
    // Whether a window in state, of window_size, is still to get the size of
    // its state: shown maximized or full screen at the start, it is told that
    // size after it is shown, and has its size when normal (normal_size)
    // until then. A page is loaded whole meanwhile, not for the size before,
    // which made an archive opened at the start read its first page twice
    // (M19.5). Not a share of the screen: on Wayland the screen's available
    // geometry includes the panels (code review).
    static bool IsWindowSizePending(Qt::WindowStates state, QSize window_size, QSize normal_size);
    // The size the page is being scaled to; invalid when none is asked (tests).
    QSize GetRequestedScaleSize(int slot = 0) const
    {
        return shown_[ClampedSlot(slot)].requested_size;
    }
    // The whole image of the page shown is being read (tests).
    bool IsLoadingOriginal() const { return loader_.IsLoadingOriginal(); }

    // The debug overlay (F12, docs/milestones/M8-cache-and-timing.md, 圖 1)
    // in the top left corner of the page: hidden unless set.
    void SetDebugOverlayVisible(bool visible);
    bool IsDebugOverlayVisible() const { return overlay_visible_; }
    // The thumbnails, whose cache the debug overlay shows; none unless set.
    void SetThumbnailService(ThumbnailService* service);
    // The last turn (效能計時): from turning to a page to drawing it, unknown
    // until then, and where the page came from.
    std::optional<double> GetTurnMs() const { return turn_ms_; }
    DebugOverlay::Source GetPageSource() const { return page_source_; }

    // What is shown (tests): the notice on the page, the page loaded, the
    // image drawn for it, and where.
    QString GetNotice() const { return notice_; }
    // Of the page in slot (of the geometry: the double page shows two),
    // slot 0's unless said.
    const LoadedPage& GetPage(int slot = 0) const { return shown_[ClampedSlot(slot)].page; }
    const QImage& GetScaledImage(int slot = 0) const { return shown_[ClampedSlot(slot)].scaled; }
    // Where the scaled image is in the page as shown: all of it, or the part
    // in view of a page enlarged beyond the view.
    QRect GetScaledPart(int slot = 0) const { return shown_[ClampedSlot(slot)].scaled_part; }
    const PageGeometry& GetGeometry() const { return geometry_; }
    // What a click on the page does where the mouse is, as its cursor shows
    // it (docs/milestones/M30-startup-history.md, M30-20): nothing shown (the
    // pointer: clicks turn nothing, the page is dragged, a page is being gone
    // to, or the mouse is elsewhere), a page turned, another folder, or back
    // to the first page; its arrow to the left or to the right.
    enum class ClickCursor { None, Turn, Folder, FirstPage };
    struct ShownClickCursor {
        ClickCursor kind = ClickCursor::None;
        bool left = false;
        friend bool operator==(const ShownClickCursor&, const ShownClickCursor&) = default;
    };
    ShownClickCursor GetClickCursor() const { return click_cursor_; }
    // Going to a page (Ctrl+G, the main window's): a click on the page ends
    // it, the pointer meanwhile (M30-20).
    void SetGoingToPage(bool going);
    // The mouse used: the cursor a key turning the page hid shown again
    // (M30-21). Also the main window's, for what it takes before the page
    // sees it: the side buttons, the wheel while a page is gone to with the
    // keys (code review).
    void ShowCursorAfterKeys();

    // The animations of the pages shown (docs/milestones/M12-animation.md;
    // the double page's two, M13-double-page.md, 雙頁時的動畫): a player for
    // each slot, which the main window follows for the controls.
    // GetAnimation() without a slot: the first page's that is one (the lower
    // page number), slot 0's when none is.
    AnimationPlayer& GetAnimation() { return *players_[GetFirstAnimationSlot()]; }
    const AnimationPlayer& GetAnimation() const { return *players_[GetFirstAnimationSlot()]; }
    AnimationPlayer& GetAnimation(int slot) { return *players_[ClampedSlot(slot)]; }
    const AnimationPlayer& GetAnimation(int slot) const { return *players_[ClampedSlot(slot)]; }
    // Those open, in the order of the pages.
    QList<const AnimationPlayer*> GetAnimations() const;
    // Whether a page shown is an animation, playing or not.
    bool IsAnimated() const;
    // Whether one plays, or waits to: P pauses then.
    bool IsAnimationPlaying() const;
    // As the settings have them: the menus follow, and nothing is said.
    void SetAnimationAutoplay(bool autoplay);
    void SetAnimationLoop(bool loop);
    void SetAnimationSpeed(double speed);
    bool GetAnimationAutoplay() const { return animation_autoplay_; }
    bool GetAnimationLoop() const { return animation_loop_; }
    double GetAnimationSpeed() const { return animation_speed_; }
    // Frames decoded at once when each can be (animation_frames_at_once, as
    // AnimationPlayer::FramesAtOnceFor() works it out).
    void SetAnimationFramesAtOnce(int count);
    // Whether an animation too slow to decode does not play by itself, with
    // a notice (animation_too_slow).
    void SetAnimationStopWhenTooSlow(bool stop);
    // How the double page's two animations play
    // (viewer.preview_mode.animation_double_page): both at once unless set.
    void SetAnimationDoublePage(DoublePageAnimation mode);
    DoublePageAnimation GetAnimationDoublePage() const { return animation_double_page_; }
    // The frame shown of the animation of the page at path; 0 when it is no
    // animation shown (the frame the file operations copy).
    int GetAnimationFrameOf(const VfsPath& path) const;
    // P, the period and the comma: play or pause, a frame on or back (a
    // toast says which). The double page's two animations together: paused
    // while one plays; taking turns, the one whose turn it is.
    void ToggleAnimation();
    void NextAnimationFrame();
    void PreviousAnimationFrame();
    // ] and [: a speed faster or slower, which a toast says.
    void ChangeAnimationSpeed(int steps);
    // How the frames are prepared for the page in slot as it is shown now:
    // scaled beforehand as the page is (M11), but as decoded when enlarged
    // beyond the view.
    FrameTarget GetFrameTarget(int slot = 0) const;
    // Whether an animation shown has waited for its frames long enough for
    // the window's loading indicator to show (AnimationPlayer::
    // IsIndicatorShown(); docs/milestones/M16.5-loading-and-reading-animation.md).
    bool IsAnimationWaiting() const;

signals:
    // The page asked for is shown, or failed: --screenshot waits for this.
    void PageShown();
    // The page asked for, its number or the number of pages changed.
    void PageChanged();
    // The location has no images (any more): no page to show.
    void NoPages();
    // Esc: back to the thumbnails.
    void LeaveRequested();
    // A mouse input on the page whose action is set for the mode (docs/
    // project_plan.md, 滑鼠操作; M26): a double click while clicking does not
    // turn the pages, the middle button pressed, the right button let go
    // unless it opens the menu.
    void MouseActionRequested(tsuzuku::MouseInput input);
    // A page could not be shown (for the error list, M10): once for each
    // page while its location stays. Also an animation found damaged, each
    // time (M24-01); the main window lists it once.
    void PageFailed(const tsuzuku::LoadError& error);
    // A page was read and shown (docs/milestones/M29-search-covers-sort.md,
    // M29-13): a failure of its thumbnail kept is to be forgotten.
    void PageRead(const tsuzuku::VfsPath& path);
    // The page is shown at another size or turn (the zoom in the status bar).
    void ViewChanged();
    // Ctrl+G: the keys are to operate the page slider (the window's).
    void GoToPageRequested();
    // The key of InputZoom (none unless set): the scale typed in (the
    // window's status bar).
    void ZoomInputRequested();
    // The context menu (a right click, the menu key), to show at global_pos.
    void ContextMenuRequested(const QPoint& global_pos);
    // Another reading direction was chosen (the menus).
    void ReadingDirectionChanged();
    // Shrinking only on or off, auto-rotate another (the menus, M27).
    void ShrinkOnlyChanged();
    void AutoRotationChanged();
    // Tab: the control bars hidden over the page, shown or hidden again.
    void ControlBarsToggleRequested();
    // Another display mode was chosen (M, the menus, the toolbar, the keys).
    void DisplayModeChanged();
    // The custom scale was changed here: FixScale(), and Ctrl+=, Ctrl+- and
    // Ctrl+wheel in that display mode (to save it).
    void CustomScaleChanged();
    // Another interpolation was chosen (I, the menus).
    void InterpolationChanged();
    // The animation of the page shown changed: opened or closed, played or
    // paused, its frame, its speed (the toolbar, the status bar, the menus).
    void AnimationChanged();
    // Its autoplay, looping or speed was chosen here (to save them).
    void AnimationSettingsChanged();
    // IsAnimationWaiting() changed.
    void AnimationWaitingChanged();
    // IsLoading() changed: the pages asked for are waited for, or no more
    // (the window's loading indicator).
    void LoadingChanged();
    // A notice for the window to show (docs/milestones/M9.5-keyboard.md,
    // 提示): the folder gone to, the ends; for its time. The page draws none.
    void NoticeShown(const QString& text);
    // The pairing of the pages changed (the page slider follows).
    void SpreadsChanged();
    // The rules of the pairing were chosen here (C, W, the menus): to save
    // them (M13-02).
    void PairingOptionsChosen();
    // The double page was turned on or off.
    void DoublePageChanged();

protected:
    void contextMenuEvent(QContextMenuEvent* event) override;
    bool event(QEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    bool viewportEvent(QEvent* event) override;
    // The keys' shortcuts of the actions turning the page (M30-21).
    bool eventFilter(QObject* watched, QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    // →, ← ("Turn Page Left to Right", "Turn Page Right to Left"; M26.5):
    // the next or the previous page, as the arrow keys turn
    // (SetArrowKeyTurn()).
    void TurnPageTowards(bool right);
    void OnLocationChanged();
    void OnItemsReady();
    void OnPageLoaded(const LoadedPage& page, int slot);
    void OnPagePreloaded(const LoadedPage& page);
    void OnOriginalLoaded(const LoadedPage& page, int slot);
    void OnPageScaled(const QImage& image, int quarter_turns, QSize size, double ms,
                      const QRect& part, int slot);
    // A notice shown for a while is over.
    void OnNoticeElapsed();
    // Goes to the next (step 1) or previous folder with images, to open at
    // its first page, or at its last when at_last_page, once the navigator
    // has found it in the background; the page stays meanwhile.
    void GoToFolder(int step, bool at_last_page = false);
    // The navigator found none: says so.
    void OnFolderNotFound(int step);
    // The navigator dropped the search (the encoding of names changed): no
    // folder comes, and the next search can start (M24).
    void OnFolderSearchCanceled();
    // The frames stepped to said, once each animation shows its own.
    void SayFrameOnceStepped();
    // The page at path, shown once ready: ShowPage() without a turn of its
    // own (a folder gone to is timed from when it was asked for).
    void LoadPage(const VfsPath& path);
    // A turn starts: timed until the page loaded for it is drawn.
    void StartTurn();
    void FinishTurn();
    // What the debug overlay shows, again, while it is shown.
    void UpdateDebugOverlay();
    // The page's notice, for kNoticeMs: NoticeShown().
    void ShowNotice(const QString& text);
    void ClearNotice();
    // The page moved or changed size: scaled again if needed (unless not
    // now), drawn again.
    void OnGeometryChanged(bool scale_now = true);
    // The page scrolled in the view: the part in view of a page enlarged
    // beyond the view is scaled again once the view leaves it; drawn again.
    void OnScrolled();
    // The scroll bars over the page as it is in the view now (docs/
    // milestones/M29.5-tree-jump-redo.md, 設計重點 6).
    void UpdateScrollBars();
    // Scrolls on (back) in the page: down a page taller than the view by
    // vertical_step, or along one only wider by horizontal_step, in the
    // reading direction. False at its end: it would move least or less (a
    // touchpad's swipe moves a part of a pixel too, R3-U55).
    bool ScrollAlong(bool forward, double vertical_step, double horizontal_step,
                     double least = 0.5);
    // Scrolls a page wider than the view sideways by angle (QWheelEvent::
    // angleDelta(), to the right negative), a tenth of the view (at least
    // kMinScrollStep) a step of the wheel, to its edge (docs/milestones/
    // M29.5-tree-jump-redo.md, M29.5-04).
    void ScrollAcross(int angle);
    // How far ↓ and ↑ scroll.
    double GetScrollStep() const;
    // Where the page is laid out and drawn, in the viewport's coordinates:
    // the viewport, or the place kept (KeepPagePlace()), which may reach
    // beyond it.
    QRect GetViewRect() const;
    // The middle of the view rect, in its coordinates (the page's).
    QPointF GetViewportCentre() const;
    // Where the halves of the view that clicks turn the pages by meet, across
    // the view rect from its left (docs/milestones/M26-shortcuts-and-mouse.md,
    // 設計重點 4.2): the spine of two pages side by side while it is in view,
    // otherwise the middle.
    double GetClickBorder() const;
    // Whether the page is larger than the view: it can be dragged.
    bool CanPan() const;
    // A hand over a page that can be dragged; closed while dragging. Else
    // what a click does where the mouse is (ClickCursorAt(), M30-20).
    void UpdateCursor();
    // Hidden by a key turning or scrolling the page while the mouse is over
    // it, so that the clicks' arrow is not taken for the keys'; shown again
    // once the mouse is used: moved, pressed, its wheel turned (M30-21;
    // ShowCursorAfterKeys()).
    void HideCursorForKeys();
    ShownClickCursor ClickCursorAt(QPointF pos) const;
    // The cursor of shown, made once for each kind, side and pixel ratio.
    const QCursor& CursorOf(const ShownClickCursor& shown);
    // Whether the spread shown is the first, the last.
    bool IsAtFirstSpread() const;
    bool IsAtLastSpread() const;
    // The folders beside the location, where a click at an end of the book
    // goes to one: looked up in the background as the reading mode's blocks
    // do (ContentNavigator::FindSibling()), one at a time; the folder cursor
    // once one is found there (M30-20).
    void LookUpFolderBeside();
    void OnSiblingFound(int step, const SiblingResult& result);
    void ForgetFoldersBeside();
    // Loads the spread holding path_ (path_ alone without the double page)
    // for the viewport as it is, or hands its pages over from the cache: they
    // show together once all have arrived.
    void Load();
    // How a page alone is loaded: for the viewport as it is (none before the
    // panel is shown or while its window's size is still to come,
    // IsWindowSizePending(), and the pages come whole) and the display mode.
    PageGeometry GetLoadGeometry() const;
    // How the pages of spread are loaded: as GetLoadGeometry(), side by side
    // with their sizes as known (GetKnownShape()); one not known yet as
    // large as the other, or as the page shown.
    PageGeometry GetLoadGeometry(const Spread& spread) const;
    // The page at index from the cache, when it is there as it is shown now
    // in slot of geometry; used (the most recently) unless only looked at.
    const LoadedPage* FindCached(int index, int slot, const PageGeometry& geometry, bool use);
    // Whether page, kept in the cache for the page at index, is as it would
    // be shown now: in its slot of the spread holding it.
    bool IsUsableAsShown(const LoadedPage& page, int index) const;
    // The slot of the page at index in spread; 0 when it is not in it.
    static int SlotOf(const Spread& spread, int index);
    // The pages of the spread asked for have all arrived: shown together.
    void ShowPending();
    // The spread holding the page at index; a page alone without the double
    // page, and when it is not paired (yet).
    Spread GetSpreadOf(int index) const;
    // Whether spread is the one shown, its pages as listed now in its slots:
    // listed again, a page beside the one gone to may be gone and another in
    // its place, the spread starting where it did (M23).
    bool ShowsSpread(const Spread& spread) const;
    // What is known of the page at index, for the pairing: its size and
    // whether it is an animation, loaded (from the cache) or read from its
    // header; an empty size when neither.
    PageShape GetKnownShape(int index) const;
    // Pairs the pages again (as known, with the marks and the options); true,
    // with SpreadsChanged(), when the spreads changed.
    bool UpdatePairing();
    // The spreads of the pages as known, with marks and the options.
    QList<Spread> PairPages(const QHash<QString, BlankSide>& marks, bool cover_blank) const;
    // Whether Shift+D (side Before) takes the cover's blank page away or puts
    // it back (M30-16): the cover shown, alone by its rule only.
    bool TogglesCoverBlank(BlankSide side) const;
    // The marks as ToggleShift(side) leaves them.
    QHash<QString, BlankSide> GetMarksToggled(BlankSide side) const;
    // Reads the sizes of the pages in the background in the double page,
    // those around near first (the page gone to unless given).
    void UpdateScanner(std::optional<int> near = std::nullopt);
    // More sizes were read: paired again, and the spread holding the page
    // shown loaded again when it changed.
    void OnShapesRead();
    // Places the error placeholder over the page that failed: over the view
    // for a page alone, over its slot beside another page.
    void UpdateErrorView();
    // D checked as the double page is; Shift+D enabled where it can be used.
    void UpdateDoublePageActions();
    // Keeps page, the page shown as loaded, in the cache as it is drawn.
    void CachePage(const LoadedPage& page);
    // The pages listed are the pages the cache may keep.
    void RetainCached();
    // The pages around the page shown, nearest first: the next, the one
    // before, the next ones, those before.
    QList<int> GetPreloadOrder() const;
    // Asks for the pages around the page shown that the cache does not have
    // as they are shown now, as many as fit in it with the page shown, and
    // keeps them in it (within its limit, docs/milestones/M18.5-memory.md,
    // 工作項目 5).
    void Preload();
    // What the page shown in slot takes as it is drawn now, as the cache
    // keeps a page (KeepOnlyWhatIsDrawn()): scaled down, its image scaled
    // whole; else its whole image.
    qint64 GetDrawnBytes(int slot) const;
    // Tells the cache what the pages shown hold besides what it keeps for
    // them (方案 B), for them to count in its limit (工作項目 5).
    void UpdateShownBytes();
    // The whole image of the page shown in slot from the cache, scaled down,
    // or decoded smaller: zoomed, turned or shown at another size, it is
    // drawn from it (方案 B, 縮小解碼).
    void RequestOriginal(int slot);
    // Whether the image kept for the page shown in slot is the whole image,
    // as large as the file's.
    bool HasWholeImage(int slot) const;
    // The viewport changed: the page is placed again, and scaled again when
    // needed.
    void UpdateViewport();
    // Whether the page in slot is drawn as it is shown now from an image
    // scaled for it beforehand: shrunk, or enlarged by an interpolation that
    // enlarges beforehand (not to the size of its image).
    bool IsScaledBeforehand(int slot) const;
    // Asks for each page shown scaled to its size on the screen with the
    // interpolation (of a page enlarged beyond the view, the part in view),
    // unless the image drawn is that already, or the page is drawn from the
    // whole image. A part asked for arrives before another is asked for: the
    // view moving on meanwhile is followed once it is there.
    void ScaleIfNeeded();
    void ScaleSlotIfNeeded(int slot);
    int IndexOf(const VfsPath& path) const;
    // slot, within the slots.
    static int ClampedSlot(int slot) { return std::clamp(slot, 0, PageLoader::kSlots - 1); }
    void DrawPage(QPainter& painter) const;
    void DrawPage(QPainter& painter, int slot) const;
    // The page in slot from its whole image, turned by turns, in target: the
    // part in view only is drawn.
    void DrawWholeImage(QPainter& painter, const QRectF& target, int turns, int slot) const;
    // image turned by turns, stretched into target.
    static void DrawTurned(QPainter& painter, const QRectF& target, int turns, const QImage& image);
    // The frame of the animation in slot, prepared for target: 1:1 when for
    // the page as shown, else stretched (and turned) until the next one is.
    void DrawFrame(QPainter& painter, const PreparedFrame& frame, const FrameTarget& target,
                   int slot) const;
    // The animations of the pages shown: played, with their frames from the
    // page cache if kept (by slot); or stopped, their frames kept in the
    // cache.
    void OpenAnimation(std::array<std::optional<KeptFrames>, PageLoader::kSlots> kept);
    void CloseAnimation();
    // The frame on (forward) or back of each animation shown; taking turns,
    // of the one whose turn it is.
    void StepAnimations(bool forward);
    // The animation in slot played, paused or ended: taking turns, the
    // other's turn once its round ended (docs/milestones/M13-double-page.md,
    // 雙頁時的動畫).
    void OnAnimationStateChanged(int slot);
    // The animation in slot found damaged, or not opened: taking turns and
    // its turn, found while it did not play (stepped), the turns end as when
    // found playing (M31.5, IMP-02).
    void OnAnimationDamaged(int slot);
    // Closed and opened again: they play as set now, their frames kept.
    void RestartAnimations();
    // The animation in slot does not play by itself: a notice says so, once
    // for the double page's two.
    void OnAnimationTooSlow(int slot, double needed_per_second, double decoded_per_second);
    // The view changed: its frames from now on for it.
    void UpdateAnimationTarget();
    // The memory their frames may take: the page cache's limit less the pages
    // kept (those not loaded yet as large as the page shown), the lower
    // page's first; the other has what it leaves.
    void UpdateAnimationRoom();
    qint64 GetAnimationRoom() const;
    // What the frames of the animations take.
    qint64 GetAnimationBytes() const;
    // The debug overlay's lines of the page in slot.
    DebugOverlay::Page GetOverlayPage(int slot) const;
    // The first slot with an animation open; 0 when none is.
    int GetFirstAnimationSlot() const;
    // The window out of sight (minimized, or not shown by the system: M19):
    // the animations pause, and play on once it is in sight again.
    void OnSightChanged();
    // The error placeholder (docs/milestones/M7-preview-mode.md, 圖 5): in
    // place of a page that could not be shown, why, in text that can be
    // selected and copied; reported once.
    void ShowError(const LoadError& error);
    // The menus' actions: the display mode, reading direction and
    // interpolation checked.
    void UpdateDisplayModeActions();
    // The flips checked as the page is mirrored as it is seen (M27).
    void UpdateFlipActions();
    // A zoom step in or out keeping the point at anchor (in the view) under
    // it: of the custom scale in that display mode, else by hand.
    void ZoomStep(bool in, QPointF anchor);
    void UpdateDirectionActions();
    void UpdateAutoRotationActions();
    void UpdateInterpolationActions();
    // interpolation chosen in the preview mode (I, the menus): set, its name
    // shown for a moment, InterpolationChanged().
    void ChooseInterpolation(Interpolation interpolation);
    // A speed chosen (the menu, the keys): applied, said and saved.
    void ChooseAnimationSpeed(double speed);
    // The animation's actions: enabled for an animation, play or pause, the
    // speed checked.
    void UpdateAnimationActions();
    void OnAnimationFrameChanged();

    ContentNavigator& navigator_;
    PageLoader loader_;
    PageGeometry geometry_;
    QList<VfsNode> pages_;
    int index_ = -1;
    VfsPath path_;  // the page asked for
    // What a slot of the geometry shows (two in the double page, M13).
    struct Shown {
        LoadedPage page;  // the page shown
        // The page scaled for the screen, turned by scaled_turns, with
        // scaled_interpolation (resolved): the part scaled_part of the page
        // scaled to scaled_size. Until a new size arrives (the window was
        // resized), the one before, stretched; at 100%, or enlarged as it is
        // drawn, not drawn.
        QImage scaled;
        int scaled_turns = 0;
        QSize scaled_size;
        QRect scaled_part;
        Interpolation scaled_interpolation = Interpolation::Bilinear;
        // The scaling asked for that has not arrived yet, not to ask for it
        // twice.
        QSize requested_size;
        int requested_turns = 0;
        QRect requested_part;
        Interpolation requested_interpolation = Interpolation::Bilinear;
        // The scaling that ran out of memory, not asked for again as the view
        // moves (the page is drawn from its image); empty when none did.
        QSize failed_size;
        int failed_turns = 0;
        Interpolation failed_interpolation = Interpolation::Bilinear;
        VfsPath original_path;         // the page whose whole image was asked for last
        bool original_failed = false;  // and could not be read: not asked for again
    };
    std::array<Shown, PageLoader::kSlots> shown_;
    Interpolation interpolation_ = Interpolation::Bilinear;
    QTimer interpolation_delay_;  // the interpolation changed: the pages around
    QString notice_;
    QTimer notice_timer_;
    bool opening_folder_ = false;        // a folder gone to, not listed yet
    bool opening_at_last_page_ = false;  // that folder, at its last page (M27-01)
    AtLastPage at_last_page_ = AtLastPage::NextFolder;
    std::map<KeyAction, QAction*> actions_;
    QActionGroup* display_modes_ = nullptr;
    std::map<DisplayMode, QAction*> display_mode_actions_;
    QAction* custom_scale_action_ = nullptr;  // named with the scale it fixes
    QActionGroup* directions_ = nullptr;
    QAction* right_to_left_ = nullptr;
    QAction* left_to_right_ = nullptr;
    QActionGroup* rotations_ = nullptr;  // auto-rotate's, its value as data
    QAction* shrink_only_action_ = nullptr;
    QActionGroup* interpolations_ = nullptr;
    std::map<Interpolation, QAction*> interpolation_actions_;
    QActionGroup* animation_speeds_ = nullptr;
    QAction* autoplay_action_ = nullptr;
    QAction* loop_action_ = nullptr;
    // Frames stepped to: their numbers are said once they are shown, the
    // frames on the way not (PV-03, M31.5: counted by the frames told, a key
    // held said one on the way).
    bool say_frame_ = false;
    // The left button: where it was pressed (on the screen) and the scroll
    // then; whether it moved too far for a click, and drags the page.
    bool pressed_ = false;
    bool moved_far_ = false;
    bool dragging_ = false;
    QPointF press_position_;
    QPointF press_scroll_;
    // The wheel (M7, M23): a touchpad's small steps, until they make a step
    // of the wheel, for scrolling and for zooming apart; when the last came
    // (QInputEvent::timestamp()). Until the swipe pauses (M26-02): whether
    // its amounts were all whole steps, as the wheel's (a touchpad's swipe
    // turns no page, M29.5-05).
    int wheel_delta_ = 0;
    int zoom_wheel_delta_ = 0;
    std::optional<quint64> wheel_time_;
    bool wheel_whole_ = true;
    // The way a touchpad's swipe goes on a page only wider than the view.
    std::optional<Qt::Orientation> wheel_axis_;
    bool wheel_zooms_ = false;
    ClickLayout click_layout_ = ClickLayout::ByReadingDirection;
    // Where the mouse is over the viewport, on the screen: the view may move
    // under it standing still (a bar shown beside it); none when it is
    // elsewhere.
    std::optional<QPointF> mouse_at_;
    ShownClickCursor click_cursor_;
    // The actions whose keys hide the cursor, and where the mouse stood when
    // they did (none: shown; M30-21).
    QSet<const QObject*> cursor_hiding_actions_;
    std::optional<QPointF> hidden_by_keys_at_;
    bool going_to_page_ = false;
    // Whether there is a folder before ([0]) and after ([1]) the location,
    // once looked up; the step looked up meanwhile (0 none).
    std::array<std::optional<bool>, 2> folder_beside_;
    int sibling_asked_ = 0;
    QHash<int, QCursor> click_cursors_;
    ArrowKeyTurn arrow_key_turn_ = ArrowKeyTurn::RightNext;                    // M26.5
    PreviousFolderPage previous_folder_page_ = PreviousFolderPage::FirstPage;  // M27-01
    bool right_button_opens_menu_ = true;
    PageErrorView* error_view_ = nullptr;  // over the viewport, shown for a page that failed
    // Over the viewport, a page larger than it scrolled (M29.5).
    OverlayScrollBar* vertical_bar_ = nullptr;
    OverlayScrollBar* horizontal_bar_ = nullptr;
    PageBackground background_;
    QSet<VfsPath> reported_;             // the pages that failed at this location, reported once
    std::optional<QRect> kept_place_;    // KeepPagePlace(), in the window's coordinates
    std::shared_ptr<ImageCache> cache_;  // shared with the reading mode (M14)
    int preload_pages_ = 0;
    QList<int> preloaded_;             // the pages around the page shown that the cache keeps
    QTimer preload_delay_;             // the viewport or the display mode changed
    QTimer rescale_delay_;             // the viewport changed (M7-R1)
    DebugOverlay* overlay_ = nullptr;  // over the viewport, in its top left corner
    std::array<std::unique_ptr<AnimationPlayer>, PageLoader::kSlots> players_;
    // How they play, as the settings have it.
    bool animation_autoplay_ = true;
    bool animation_loop_ = true;
    double animation_speed_ = 1.0;
    DoublePageAnimation animation_double_page_ = DoublePageAnimation::PlayBoth;
    std::array<bool, PageLoader::kSlots> too_slow_{};  // said not to play by itself
    // The double page's two taking turns (InOrder), a round each: the slot
    // whose turn it is, -1 when they do not; whether they took turns by
    // themselves so far (the second is judged at its first turn, as one
    // opened with autoplay), and whether it had its first turn.
    int turn_slot_ = -1;
    bool turns_by_itself_ = false;
    bool second_turned_ = false;
    WindowSight* sight_ = nullptr;  // the window out of sight: OnSightChanged()
    std::array<bool, PageLoader::kSlots> paused_out_of_sight_{};
    bool overlay_visible_ = false;
    ThumbnailService* thumbnail_service_ = nullptr;
    // The turn: timed until the page loaded for it (turn_path_, empty until
    // it is asked for) is shown and drawn.
    QElapsedTimer turn_timer_;
    bool turn_pending_ = false;
    bool turn_page_shown_ = false;
    bool view_painted_ = false;  // once: a step of the start (StartupTimeline)
    VfsPath turn_path_;
    std::optional<double> turn_ms_;
    DebugOverlay::Source page_source_ = DebugOverlay::Source::Read;
    // Of each page of the spread (the double page's two, M13).
    std::array<DebugOverlay::Source, PageLoader::kSlots> slot_sources_{};
    // The double page (M13).
    bool double_page_ = false;
    PairingOptions pairing_options_;
    QList<Spread> spreads_;
    // The shifts' marks: the names of the pages a blank page goes before or
    // after, in the book at shifted_location_.
    QHash<QString, BlankSide> shifted_names_;
    // The cover's blank page taken away (M30-16), in the same book.
    bool cover_blank_removed_ = false;
    VfsPath shifted_location_;
    PageSizeScanner scanner_;
    // The spread asked for: its pages arrive apart (none for the blank page)
    // and show together.
    struct Pending {
        bool active = false;
        Spread spread;
        std::array<VfsPath, PageLoader::kSlots> paths;
        std::array<std::optional<LoadedPage>, PageLoader::kSlots> pages;
    };
    Pending pending_;
    Spread shown_spread_{-1, 0};  // the spread shown
};

}  // namespace tsuzuku
