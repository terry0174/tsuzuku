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

    // Preview mode (some also in reading mode)
    NextImage,
    PreviousImage,
    FirstImage,
    LastImage,
    GoToPage,
    NextFolder,
    PreviousFolder,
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
