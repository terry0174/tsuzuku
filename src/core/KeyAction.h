#pragma once

#include <QString>

#include <optional>

namespace tsuzuku {

// What a keyboard shortcut does (docs/project_plan.md, 快速鍵管理系統). Each
// action has a default shortcut in one or more contexts; see
// KeyboardShortcutManager.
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
    Refresh,
    ShowImageInfo,
    ShowErrorList,
    ToggleDebugOverlay,
    CopyImage,
    Cut,
    Copy,
    Paste,
    Undo,
    ShowInExplorer,
    OpenExternally,
    MoveToTrash,
    Rename,

    // Preview mode (some also in reading mode). The arrows go by the reading
    // direction: right to left, the page and the folder to the left are the
    // next ones (docs/milestones/M7-preview-mode.md, 翻頁的方向).
    PageLeft,
    PageRight,
    FirstImage,
    LastImage,
    GoToPage,
    FolderLeft,
    FolderRight,
    NextFolder,      // reading mode
    PreviousFolder,  // reading mode
    RotateClockwise,
    RotateCounterclockwise,
    ZoomIn,
    ZoomOut,
    ZoomFit,
    ZoomOriginal,
    ToggleDoublePage,
    ShiftPagePairing,
    SwitchDisplayMode,
    SwitchInterpolation,
    ToggleControlBars,  // the auto-hidden bars over the page (Tab)

    // Thumbnail mode
    SelectNext,
    SelectPrevious,
    SelectUp,
    SelectDown,
    OpenSelected,
    SelectAll,
    IncreaseSize,
    DecreaseSize,

    // Reading mode
    ScrollDown,
    ScrollUp,
    PageDown,
    PageUp,
    ScrollToTop,
    ScrollToBottom,
};

// Where a shortcut works: everywhere, or only in one view.
enum class KeyContext {
    Global,
    PreviewMode,
    ThumbnailMode,
    ReadingMode,
};

// The names used in settings.json: "go_up", "thumbnail_mode".
QString KeyActionName(KeyAction action);
QString KeyContextName(KeyContext context);
std::optional<KeyAction> KeyActionFromName(const QString& name);
std::optional<KeyContext> KeyContextFromName(const QString& name);

}  // namespace tsuzuku
