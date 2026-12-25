#include "core/KeyAction.h"

#include <array>
#include <utility>

namespace tsuzuku {

namespace {

constexpr std::array<std::pair<KeyAction, const char*>, 84> kActionNames{{
    {KeyAction::Quit, "quit"},
    {KeyAction::ToggleFullscreen, "toggle_fullscreen"},
    {KeyAction::OpenFile, "open_file"},
    {KeyAction::OpenFolder, "open_folder"},
    {KeyAction::Settings, "settings"},
    {KeyAction::TogglePreviewMode, "toggle_preview_mode"},
    {KeyAction::ToggleThumbnailMode, "toggle_thumbnail_mode"},
    {KeyAction::ToggleReadingMode, "toggle_reading_mode"},
    {KeyAction::GoBack, "go_back"},
    {KeyAction::GoForward, "go_forward"},
    {KeyAction::GoUp, "go_up"},
    {KeyAction::FocusLocation, "focus_location"},
    {KeyAction::Refresh, "refresh"},
    {KeyAction::ShowImageInfo, "show_image_info"},
    {KeyAction::ShowErrorList, "show_error_list"},
    {KeyAction::AllReadingHistory, "all_reading_history"},
    {KeyAction::UserGuide, "user_guide"},
    {KeyAction::ToggleDebugOverlay, "toggle_debug_overlay"},
    {KeyAction::CopyImage, "copy_image"},
    {KeyAction::Cut, "cut"},
    {KeyAction::Copy, "copy"},
    {KeyAction::Paste, "paste"},
    {KeyAction::Undo, "undo"},
    {KeyAction::Redo, "redo"},
    {KeyAction::ShowInExplorer, "show_in_explorer"},
    {KeyAction::OpenExternally, "open_externally"},
    {KeyAction::MoveToTrash, "move_to_trash"},
    {KeyAction::Rename, "rename"},
    {KeyAction::NewFolder, "new_folder"},
    {KeyAction::AddBookmark, "add_bookmark"},
    {KeyAction::BookmarkManager, "bookmark_manager"},
    {KeyAction::ToggleBookmarksBar, "toggle_bookmarks_bar"},
    {KeyAction::ToggleFolderTree, "toggle_folder_tree"},
    {KeyAction::ToggleImmersiveMode, "toggle_immersive_mode"},
    {KeyAction::LeaveMode, "leave_mode"},
    {KeyAction::NextImage, "next_image"},
    {KeyAction::PreviousImage, "previous_image"},
    {KeyAction::TurnPageRight, "turn_page_right"},  // M26.5
    {KeyAction::TurnPageLeft, "turn_page_left"},
    {KeyAction::FirstImage, "first_image"},
    {KeyAction::LastImage, "last_image"},
    {KeyAction::GoToPage, "go_to_page"},
    {KeyAction::NextFolder, "next_folder"},
    {KeyAction::PreviousFolder, "previous_folder"},
    {KeyAction::RotateClockwise, "rotate_clockwise"},
    {KeyAction::RotateCounterclockwise, "rotate_counterclockwise"},
    {KeyAction::FlipHorizontally, "flip_horizontally"},
    {KeyAction::FlipVertically, "flip_vertically"},
    {KeyAction::ZoomIn, "zoom_in"},
    {KeyAction::ZoomOut, "zoom_out"},
    {KeyAction::ZoomFit, "zoom_fit"},
    {KeyAction::ZoomOriginal, "zoom_original"},
    {KeyAction::InputZoom, "input_zoom"},
    {KeyAction::ToggleDoublePage, "toggle_double_page"},
    {KeyAction::ShiftPagePairing, "shift_page_pairing"},
    {KeyAction::ShiftPagePairingAfter, "shift_page_pairing_after"},
    {KeyAction::ToggleFirstPageSingle, "toggle_first_page_single"},
    {KeyAction::ToggleWidePageSingle, "toggle_wide_page_single"},
    {KeyAction::SwitchDisplayMode, "switch_display_mode"},
    {KeyAction::SwitchInterpolation, "switch_interpolation"},
    {KeyAction::ToggleControlBars, "toggle_control_bars"},
    {KeyAction::ToggleAnimation, "toggle_animation"},
    {KeyAction::NextFrame, "next_frame"},
    {KeyAction::PreviousFrame, "previous_frame"},
    {KeyAction::SpeedUpAnimation, "speed_up_animation"},
    {KeyAction::SlowDownAnimation, "slow_down_animation"},
    {KeyAction::ResetAnimationSpeed, "reset_animation_speed"},
    {KeyAction::ToggleAnimationAutoplay, "toggle_animation_autoplay"},
    {KeyAction::ToggleAnimationLoop, "toggle_animation_loop"},
    {KeyAction::SelectNext, "select_next"},
    {KeyAction::SelectPrevious, "select_previous"},
    {KeyAction::SelectUp, "select_up"},
    {KeyAction::SelectDown, "select_down"},
    {KeyAction::OpenSelected, "open_selected"},
    {KeyAction::SelectAll, "select_all"},
    {KeyAction::Search, "search"},
    {KeyAction::ExpandAllGroups, "expand_all_groups"},
    {KeyAction::CollapseAllGroups, "collapse_all_groups"},
    {KeyAction::ScrollDown, "scroll_down"},
    {KeyAction::ScrollUp, "scroll_up"},
    {KeyAction::PageDown, "page_down"},
    {KeyAction::PageUp, "page_up"},
    {KeyAction::ScrollToTop, "scroll_to_top"},
    {KeyAction::ScrollToBottom, "scroll_to_bottom"},
}};

constexpr std::array<std::pair<KeyContext, const char*>, 5> kContextNames{{
    {KeyContext::Global, "global"},
    {KeyContext::PreviewMode, "preview_mode"},
    {KeyContext::ThumbnailMode, "thumbnail_mode"},
    {KeyContext::ReadingMode, "reading_mode"},
    {KeyContext::Animation, "animation"},
}};

template <typename Value, std::size_t size>
QString NameOf(const std::array<std::pair<Value, const char*>, size>& names, Value value)
{
    for (const auto& [candidate, name] : names) {
        if (candidate == value) {
            return QString::fromLatin1(name);
        }
    }
    return {};
}

template <typename Value, std::size_t size>
std::optional<Value> ValueOf(const std::array<std::pair<Value, const char*>, size>& names,
                             const QString& name)
{
    for (const auto& [value, candidate] : names) {
        if (name == QLatin1String(candidate)) {
            return value;
        }
    }
    return std::nullopt;
}

}  // namespace

QString KeyActionName(KeyAction action)
{
    return NameOf(kActionNames, action);
}

QString KeyContextName(KeyContext context)
{
    return NameOf(kContextNames, context);
}

std::optional<KeyAction> KeyActionFromName(const QString& name)
{
    return ValueOf(kActionNames, name);
}

std::optional<KeyContext> KeyContextFromName(const QString& name)
{
    return ValueOf(kContextNames, name);
}

}  // namespace tsuzuku
