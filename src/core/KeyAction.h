#pragma once

#include <QString>

#include <optional>

namespace tsuzuku {

// What a keyboard shortcut does (docs/project_plan.md, 快速鍵管理系統). Each
// action has a default shortcut in one or more contexts; see
// KeyboardShortcutManager. Grouped here as before M26.5, when zooming in and
// out and the folders beside became global and the animation's a context of
// their own.
enum class KeyAction {
    // Global
    Quit,
    ToggleFullscreen,
    OpenFile,
    OpenFolder,
    Settings,
    TogglePreviewMode,
    ToggleThumbnailMode,
    ToggleReadingMode,
    GoBack,
    GoForward,
    GoUp,
    FocusLocation,  // the location field's text selected, to type a path (M28)
    Refresh,
    ShowImageInfo,
    ShowErrorList,
    // The whole reading history (docs/milestones/M30-startup-history.md,
    // 設計重點 3.2).
    AllReadingHistory,
    // The user guide in the browser (docs/milestones/M30-startup-history.md,
    // M30-09).
    UserGuide,
    ToggleDebugOverlay,
    CopyImage,
    Cut,
    Copy,
    Paste,
    Undo,
    Redo,  // docs/milestones/M29.5-tree-jump-redo.md, 設計重點 5
    ShowInExplorer,
    OpenExternally,
    MoveToTrash,
    Rename,
    NewFolder,
    AddBookmark,  // the location shown, or edits its bookmark (M18)
    BookmarkManager,
    ToggleBookmarksBar,
    ToggleFolderTree,  // the folder tree's panel opened or closed (M28.5)
    // Full screen, every bar auto-hidden whatever the layout; out of it, the
    // window and the bars as before (M28.5).
    ToggleImmersiveMode,

    // Preview mode (some also in reading mode).
    // Out of full screen, or else out of the mode (M26; Esc, fixed before).
    LeaveMode,
    // The next and previous page and folder, whatever the reading direction
    // (docs/milestones/M7-preview-mode.md, 翻頁的方向).
    NextImage,
    PreviousImage,
    // The preview mode's → and ← (M26.5, M26-10): the next or the previous
    // page as viewer.arrow_keys says (ArrowKeyTurn).
    TurnPageRight,
    TurnPageLeft,
    FirstImage,
    LastImage,
    GoToPage,
    NextFolder,
    PreviousFolder,
    RotateClockwise,
    RotateCounterclockwise,
    // Mirrors the page as seen, left to right or up and down; checked while
    // it is (M27).
    FlipHorizontally,
    FlipVertically,
    ZoomIn,
    ZoomOut,
    ZoomFit,
    ZoomOriginal,
    // The scale typed in, or in the reading mode the page width (M14): no
    // key unless set.
    InputZoom,
    ToggleDoublePage,
    ShiftPagePairing,       // a blank page before the page (Shift+D)
    ShiftPagePairingAfter,  // after it (M13-01)
    // The rules of the pairing (M13-02): the cover alone, the wide pages
    // alone.
    ToggleFirstPageSingle,
    ToggleWidePageSingle,
    SwitchDisplayMode,
    SwitchInterpolation,
    ToggleControlBars,  // the auto-hidden bars over the page (Tab)
    // The animation of the page (M12): play or pause, a frame on or back,
    // faster, slower or back to 1x (M12-01).
    ToggleAnimation,
    NextFrame,
    PreviousFrame,
    SpeedUpAnimation,
    SlowDownAnimation,
    ResetAnimationSpeed,
    // Autoplay and loop (M13-03): no key unless set.
    ToggleAnimationAutoplay,
    ToggleAnimationLoop,

    // Thumbnail mode
    SelectNext,
    SelectPrevious,
    SelectUp,
    SelectDown,
    OpenSelected,
    SelectAll,
    Search,  // docs/milestones/M16.6-thumbnail-search.md
    // The groups of the results of a search of the subfolders (docs/
    // milestones/M29-search-covers-sort.md, 設計重點 2.5): no key at first.
    ExpandAllGroups,
    CollapseAllGroups,

    // Reading mode
    ScrollDown,
    ScrollUp,
    PageDown,
    PageUp,
    ScrollToTop,
    ScrollToBottom,
};

// Where a shortcut works: everywhere, only in one view, or in the views of
// the preview and the reading mode (the animation's, M26.5; see
// KeyboardShortcutManager::ContextsIn()).
enum class KeyContext {
    Global,
    PreviewMode,
    ThumbnailMode,
    ReadingMode,
    Animation,
};

// The names used in settings.json: "go_up", "thumbnail_mode".
QString KeyActionName(KeyAction action);
QString KeyContextName(KeyContext context);
std::optional<KeyAction> KeyActionFromName(const QString& name);
std::optional<KeyContext> KeyContextFromName(const QString& name);

}  // namespace tsuzuku
