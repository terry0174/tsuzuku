#include "core/Settings.h"

#include "core/AnimationSpeed.h"
#include "core/KeyboardShortcutManager.h"
#include "core/UiLanguage.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <tuple>
#include <utility>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QList>
#include <QLocale>
#include <QSaveFile>

namespace tsuzuku {

namespace {

const QString kLanguage = QStringLiteral("ui.language");
const QString kWindowGeometry = QStringLiteral("ui.window_geometry");
const QString kLogLevel = QStringLiteral("diagnostics.log_level");
const QString kMaxLogFiles = QStringLiteral("diagnostics.max_log_files");
const QString kShowDebugOverlay = QStringLiteral("diagnostics.show_debug_overlay");
const QString kWriteCrashDump = QStringLiteral("diagnostics.write_crash_dump");
const QString kFontSize = QStringLiteral("ui.font_size");
const QString kTheme = QStringLiteral("ui.theme");
const QString kShowBookmarksBar = QStringLiteral("ui.show_bookmarks_bar");
// The bars of the layout of the preview and the reading modes (M28).
const QString kTopBar = QStringLiteral("ui.layout.top_bar");
const QString kBottomBar = QStringLiteral("ui.layout.bottom_bar");
const QString kLeftBar = QStringLiteral("ui.layout.left_bar");  // M28.5
// The left bar's panel (M28.5).
const QString kLeftPanelPinned = QStringLiteral("ui.left_panel.pinned");
const QString kLeftPanelOpen = QStringLiteral("ui.left_panel.open");
const QString kLeftPanelWidth = QStringLiteral("ui.left_panel.width");
const QString kSortKey = QStringLiteral("viewer.sort.key");
const QString kSortDescending = QStringLiteral("viewer.sort.descending");
const QString kSortNatural = QStringLiteral("viewer.sort.natural");  // M29
const QString kLastLocationHost = QStringLiteral("viewer.last_location.host");
const QString kLastLocationInner = QStringLiteral("viewer.last_location.inner");
// How it was shown there (M30), and what opens at startup.
const QString kLastLocationMode = QStringLiteral("viewer.last_location.mode");
const QString kLastLocationPageName = QStringLiteral("viewer.last_location.page_name");
const QString kLastLocationPageIndex = QStringLiteral("viewer.last_location.page_index");
const QString kLastLocationSelected = QStringLiteral("viewer.last_location.selected");
const QString kStartupOpen = QStringLiteral("viewer.startup");
const QString kThumbnailSize = QStringLiteral("viewer.thumbnail_mode.thumbnail_size");
const QString kShowFilenames = QStringLiteral("viewer.thumbnail_mode.show_filenames");
const QString kFilenameFontSize = QStringLiteral("viewer.thumbnail_mode.filename_font_size");
const QString kSliderThumbnails = QStringLiteral("viewer.preview_mode.slider_thumbnails");
// 1.3.0's auto-hiding of the preview and the reading modes (M7, M14), taken
// over into the view layout on loading (M28); not known any more.
const QString kAutoHideTopBar = QStringLiteral("viewer.preview_mode.auto_hide_top_bar");
const QString kAutoHideBottomBar = QStringLiteral("viewer.preview_mode.auto_hide_bottom_bar");
const QString kPreviewDisplayMode = QStringLiteral("viewer.preview_mode.display_mode");
const QString kAutoRotate = QStringLiteral("viewer.preview_mode.auto_rotate");  // M27
const QString kAtLastPage = QStringLiteral("viewer.preview_mode.at_last_page");
const QString kPreviousFolderPage =
    QStringLiteral("viewer.preview_mode.previous_folder_page");  // M27-01
const QString kPreviewInterpolation = QStringLiteral("viewer.preview_mode.interpolation");
const QString kPreviewAnimationAutoplay = QStringLiteral("viewer.preview_mode.animation_autoplay");
const QString kPreviewAnimationLoop = QStringLiteral("viewer.preview_mode.animation_loop");
const QString kPreviewAnimationSpeed = QStringLiteral("viewer.preview_mode.animation_speed");
const QString kPreviewAnimationFramesAtOnce =
    QStringLiteral("viewer.preview_mode.animation_frames_at_once");
const QString kPreviewAnimationTooSlow = QStringLiteral("viewer.preview_mode.animation_too_slow");
const QString kPreviewAnimationDoublePage =
    QStringLiteral("viewer.preview_mode.animation_double_page");
const QString kReadingDirection = QStringLiteral("viewer.reading_direction");
const QString kArrowKeys = QStringLiteral("viewer.arrow_keys");       // M26.5
const QString kShrinkOnly = QStringLiteral("viewer.shrink_only");     // M27
const QString kPageBackground = QStringLiteral("viewer.background");  // M27
const QString kDoublePage = QStringLiteral("viewer.double_page.enabled");
const QString kDoublePageFirstPageSingle = QStringLiteral("viewer.double_page.first_page_single");
const QString kDoublePageWidePageSingle = QStringLiteral("viewer.double_page.wide_page_single");
const QString kDoublePageWidePageRatio = QStringLiteral("viewer.double_page.wide_page_ratio");
const QString kPreviewCustomScale = QStringLiteral("viewer.preview_mode.custom_scale");
const QString kReadingWidthPercent = QStringLiteral("viewer.reading_mode.max_width_percent");
const QString kReadingWidthMode = QStringLiteral("viewer.reading_mode.width_mode");  // M14-01
const QString kReadingMaxWidth = QStringLiteral("viewer.reading_mode.max_width_px");
const QString kReadingPageGap = QStringLiteral("viewer.reading_mode.page_gap");
const QString kReadingSmoothScrolling = QStringLiteral("viewer.reading_mode.smooth_scrolling");
const QString kOpenImageMode = QStringLiteral("viewer.open_image_mode");  // M14-08
// Its place before (true: the reading mode), taken over on loading.
const QString kReadingOpenImages = QStringLiteral("viewer.reading_mode.open_images");
const QString kOpenFolderMode = QStringLiteral("viewer.open_folder_mode");     // M14-07
const QString kShowHiddenItems = QStringLiteral("viewer.show_hidden_items");   // M29
const QString kSearchSubfolders = QStringLiteral("viewer.search.subfolders");  // M29
const QString kSearchKind = QStringLiteral("viewer.search.kind");
const QString kSearchExcludeFoldersWithoutImages =
    QStringLiteral("viewer.search.exclude_folders_without_images");
const QString kSearchShowConditions = QStringLiteral("viewer.search.show_conditions");
const QString kSearchLevels = QStringLiteral("viewer.search.levels");
const QString kSearchGroupByFolder = QStringLiteral("viewer.search.group_by_folder");
const QString kSearchGroupDescending = QStringLiteral("viewer.search.group_descending");
const QString kReadingHistoryLimit = QStringLiteral("viewer.reading_history.max_entries");  // M30
// 1.3.0's, as the preview mode's (kAutoHideTopBar).
const QString kReadingAutoHideTopBar = QStringLiteral("viewer.reading_mode.auto_hide_top_bar");
const QString kReadingAutoHideBottomBar =
    QStringLiteral("viewer.reading_mode.auto_hide_bottom_bar");
const QString kPreviewWheel = QStringLiteral("mouse.preview_wheel");
const QString kPreviewClickToTurn = QStringLiteral("mouse.preview_click_to_turn");
const QString kPreviewClickLayout = QStringLiteral("mouse.preview_click_layout");  // M26

// The names of the display modes, what follows the last page, the
// interpolations, the reading directions and what the double page does with
// animations in settings.json.
constexpr std::pair<DisplayMode, const char*> kDisplayModeNames[] = {
    {DisplayMode::OriginalSize, "original_size"}, {DisplayMode::FitWidth, "fit_width"},
    {DisplayMode::FitHeight, "fit_height"},       {DisplayMode::FitWindow, "fit_window"},
    {DisplayMode::CustomScale, "custom_scale"},
};
constexpr std::pair<BarMode, const char*> kBarModeNames[] = {
    {BarMode::Shown, "show"},
    {BarMode::AutoHide, "auto_hide"},
};
constexpr std::pair<LeftPanel, const char*> kLeftPanelNames[] = {
    {LeftPanel::None, ""},
    {LeftPanel::FolderTree, "folder_tree"},
};

constexpr std::pair<ViewMode, const char*> kViewModeNames[] = {
    {ViewMode::Thumbnail, "thumbnail"},
    {ViewMode::Preview, "preview"},
    {ViewMode::Reading, "reading"},
};

constexpr std::pair<StartupOpen, const char*> kStartupOpenNames[] = {
    {StartupOpen::Welcome, "welcome"},
    {StartupOpen::LastFolder, "last_folder"},
    {StartupOpen::LastLocation, "last_location"},
};

constexpr std::pair<AtLastPage, const char*> kAtLastPageNames[] = {
    {AtLastPage::NextFolder, "next_folder"},
    {AtLastPage::FirstPage, "first_page"},
    {AtLastPage::Stay, "stay"},
};
// Where turning back from the first page opens the previous folder (M27-01).
constexpr std::pair<PreviousFolderPage, const char*> kPreviousFolderPageNames[] = {
    {PreviousFolderPage::FirstPage, "first_page"},
    {PreviousFolderPage::LastPage, "last_page"},
};
constexpr std::pair<Interpolation, const char*> kInterpolationNames[] = {
    {Interpolation::Auto, "auto"},         {Interpolation::NearestNeighbor, "nearest"},
    {Interpolation::Bilinear, "bilinear"}, {Interpolation::Bicubic, "bicubic"},
    {Interpolation::Lanczos, "lanczos"},
};
constexpr std::pair<ReadingDirection, const char*> kReadingDirectionNames[] = {
    {ReadingDirection::RightToLeft, "right_to_left"},
    {ReadingDirection::LeftToRight, "left_to_right"},
};
// Which way the preview mode's → and ← turn the pages (M26.5).
constexpr std::pair<ArrowKeyTurn, const char*> kArrowKeyTurnNames[] = {
    {ArrowKeyTurn::RightNext, "right_next"},
    {ArrowKeyTurn::LeftNext, "left_next"},
    {ArrowKeyTurn::ByReadingDirection, "by_reading_direction"},
};
// The pages' backgrounds with a name (M27); a colour of the user's is
// written as #rrggbb.
constexpr std::pair<PageBackground::Kind, const char*> kPageBackgroundNames[] = {
    {PageBackground::Kind::Theme, "theme"},
    {PageBackground::Kind::Black, "black"},
    {PageBackground::Kind::White, "white"},
    {PageBackground::Kind::Gray, "gray"},
};
// Which way the preview turns a wide page in a tall view (M27).
constexpr std::pair<AutoRotation, const char*> kAutoRotationNames[] = {
    {AutoRotation::None, "none"},
    {AutoRotation::Clockwise, "clockwise"},
    {AutoRotation::Counterclockwise, "counterclockwise"},
};
constexpr std::pair<DoublePageAnimation, const char*> kDoublePageAnimationNames[] = {
    {DoublePageAnimation::PlayBoth, "play_both"},
    {DoublePageAnimation::InOrder, "in_order"},
    {DoublePageAnimation::Single, "single"},
};
// The layouts of the clicks that turn pages (M26); none is
// mouse.preview_click_to_turn false.
constexpr std::pair<ClickLayout, const char*> kClickLayoutNames[] = {
    {ClickLayout::ByReadingDirection, "by_reading_direction"},
    {ClickLayout::AnywhereNext, "anywhere_next"},
};

// mouse.<mode>_<input> (M26) and their defaults (docs/project_plan.md,
// 滑鼠操作): the name of an action, "none", or for the right button
// "context_menu".
struct MouseKey {
    KeyContext mode;
    MouseInput input;
    const char* path;
    const char* default_value;
};
constexpr MouseKey kMouseKeys[] = {
    {KeyContext::PreviewMode, MouseInput::DoubleClick, "mouse.preview_double_click",
     "toggle_fullscreen"},
    {KeyContext::PreviewMode, MouseInput::MiddleClick, "mouse.preview_middle_click",
     "toggle_fullscreen"},
    {KeyContext::PreviewMode, MouseInput::RightClick, "mouse.preview_right_click", "context_menu"},
    {KeyContext::PreviewMode, MouseInput::BackButton, "mouse.preview_back_button", "go_back"},
    {KeyContext::PreviewMode, MouseInput::ForwardButton, "mouse.preview_forward_button", "none"},
    {KeyContext::ReadingMode, MouseInput::DoubleClick, "mouse.reading_double_click",
     "toggle_fullscreen"},
    {KeyContext::ReadingMode, MouseInput::MiddleClick, "mouse.reading_middle_click",
     "toggle_fullscreen"},
    {KeyContext::ReadingMode, MouseInput::RightClick, "mouse.reading_right_click", "context_menu"},
    {KeyContext::ReadingMode, MouseInput::BackButton, "mouse.reading_back_button", "go_back"},
    {KeyContext::ReadingMode, MouseInput::ForwardButton, "mouse.reading_forward_button", "none"},
};
const QString kMaxImageMegapixels = QStringLiteral("performance.max_image_megapixels");
const QString kThreadCount = QStringLiteral("performance.thread_count");
const QString kReadThreadCount = QStringLiteral("performance.read_thread_count");
const QString kDecodeMemoryLimit = QStringLiteral("performance.decode_memory_limit_mb");
const QString kThumbnailMemoryLimit = QStringLiteral("cache.thumbnail_memory_limit_mb");
const QString kPageMemoryLimit = QStringLiteral("cache.memory_limit_mb");
const QString kArchiveMemoryLimit = QStringLiteral("cache.archive_memory_limit_mb");
const QString kPreloadPages = QStringLiteral("cache.preload_pages");
const QString kDetectFilenameEncoding = QStringLiteral("archive.detect_filename_encoding");
const QString kFallbackFilenameEncoding = QStringLiteral("archive.fallback_filename_encoding");
const QString kConfirmMoveToTrash = QStringLiteral("file_operations.confirm_move_to_trash");
const QString kUseTrash = QStringLiteral("file_operations.use_trash");
// 1.5.0's one program, written with the first of the list since (M30).
const QString kExternalProgram = QStringLiteral("file_operations.external_program");
const QString kExternalPrograms = QStringLiteral("file_operations.external_programs");
const QString kKeyboardShortcuts = QStringLiteral("keyboard_shortcuts");

constexpr int kDefaultMaxLogFiles = 10;
constexpr int kLargestMaxLogFiles = 100;
constexpr int kDefaultSearchLevels = 5;  // M29
constexpr int kLargestSearchLevels = 20;
constexpr int kDefaultReadingHistoryLimit = 200;  // M30
constexpr int kSmallestReadingHistoryLimit = 10;
constexpr int kLargestReadingHistoryLimit = 1000;
constexpr int kSmallestFontSize = 8;
constexpr int kLargestFontSize = 32;
constexpr int kDefaultThumbnailSize = 200;
constexpr int kSmallestThumbnailSize = 64;
constexpr int kLargestThumbnailSize = 512;
constexpr int kDefaultMaxImageMegapixels = 100;
constexpr int kSmallestMaxImageMegapixels = 10;
constexpr int kLargestMaxImageMegapixels = 1000;
constexpr int kLargestThreadCount = 64;
constexpr int kDefaultReadThreadCount = 2;
constexpr int kLargestReadThreadCount = 8;
// The decoding memory budget, in MB (M18.5).
constexpr int kDefaultDecodeMemoryLimit = 128;
constexpr int kSmallestDecodeMemoryLimit = 64;
constexpr int kLargestDecodeMemoryLimit = 1024;
constexpr int kLargestAnimationFramesAtOnce = 8;
// The memory limits of the caches, in MB: the same range for all.
constexpr int kDefaultThumbnailMemoryLimit = 128;
constexpr int kDefaultPageMemoryLimit = 256;
constexpr int kDefaultArchiveMemoryLimit = 256;  // ArchiveDataCache's before M18.5
constexpr int kSmallestMemoryLimit = 64;
constexpr int kLargestMemoryLimit = 4096;
constexpr int kDefaultPreloadPages = 3;
constexpr int kLargestPreloadPages = 10;
// The reading mode (M14): the preview mode's custom scale, the width of the
// pages and the gap between them.
constexpr int kDefaultCustomScale = 100;
constexpr int kSmallestCustomScale = 10;
constexpr int kLargestCustomScale = 800;
constexpr int kSmallestReadingWidthPercent = 20;
constexpr int kLargestReadingWidthPercent = 400;  // M14-01: 100 before
constexpr int kDefaultReadingWidthPercent = 100;
constexpr int kSmallestReadingMaxWidth = 100;
constexpr int kLargestReadingMaxWidth = 20000;
constexpr int kLargestReadingPageGap = 100;
// The double page's threshold of wide pages, width ÷ height (M27).
constexpr double kDefaultWidePageRatio = 1.0;
constexpr double kSmallestWidePageRatio = 1.0;
constexpr double kLargestWidePageRatio = 2.0;

bool IsOneOf(const QJsonValue& value, std::initializer_list<const char*> allowed)
{
    if (!value.isString()) {
        return false;
    }
    const QString text = value.toString();
    for (const char* item : allowed) {
        if (text == QLatin1String(item)) {
            return true;
        }
    }
    return false;
}

// "system" for the system's language (docs/milestones/M33-interface-
// languages.md, 設計重點 1).
bool IsLanguage(const QJsonValue& value)
{
    return IsOneOf(value, {"system", "en", "zh-TW", "zh-CN"});
}

bool IsBase64(const QJsonValue& value)
{
    return value.isString() &&
           QByteArray::fromBase64Encoding(value.toString().toLatin1(),
                                          QByteArray::AbortOnBase64DecodingErrors)
                   .decodingStatus == QByteArray::Base64DecodingStatus::Ok;
}

bool IsLogLevel(const QJsonValue& value)
{
    return IsOneOf(value, {"debug", "info", "warning"});
}

// A whole number from low to high.
bool IsWholeNumber(const QJsonValue& value, int low, int high)
{
    if (!value.isDouble()) {
        return false;
    }
    const double number = value.toDouble();
    return number == std::floor(number) && number >= low && number <= high;
}

bool IsMaxLogFiles(const QJsonValue& value)
{
    return IsWholeNumber(value, 1, kLargestMaxLogFiles);
}

bool IsFontSize(const QJsonValue& value)
{
    return IsWholeNumber(value, 0, 0) || IsWholeNumber(value, kSmallestFontSize, kLargestFontSize);
}

bool IsTheme(const QJsonValue& value)
{
    return IsOneOf(value, {"dark", "light", "system"});
}

bool IsThumbnailSize(const QJsonValue& value)
{
    return IsWholeNumber(value, kSmallestThumbnailSize, kLargestThumbnailSize);
}

bool IsMaxImageMegapixels(const QJsonValue& value)
{
    return IsWholeNumber(value, kSmallestMaxImageMegapixels, kLargestMaxImageMegapixels);
}

bool IsThreadCount(const QJsonValue& value)
{
    return IsWholeNumber(value, 0, kLargestThreadCount);
}

bool IsReadThreadCount(const QJsonValue& value)
{
    return IsWholeNumber(value, 1, kLargestReadThreadCount);
}

bool IsMemoryLimit(const QJsonValue& value)
{
    return IsWholeNumber(value, kSmallestMemoryLimit, kLargestMemoryLimit);
}

bool IsDecodeMemoryLimit(const QJsonValue& value)
{
    return IsWholeNumber(value, kSmallestDecodeMemoryLimit, kLargestDecodeMemoryLimit);
}

bool IsPreloadPages(const QJsonValue& value)
{
    return IsWholeNumber(value, 0, kLargestPreloadPages);
}

bool IsSortKey(const QJsonValue& value)
{
    return IsOneOf(value, {"name", "modified", "size"});
}

bool IsSearchKind(const QJsonValue& value)
{
    return IsOneOf(value, {"all", "images", "folders_and_archives"});
}

bool IsSearchLevels(const QJsonValue& value)
{
    return IsWholeNumber(value, 1, kLargestSearchLevels);
}

bool IsReadingHistoryLimit(const QJsonValue& value)
{
    return IsWholeNumber(value, kSmallestReadingHistoryLimit, kLargestReadingHistoryLimit);
}

bool IsDisplayMode(const QJsonValue& value)
{
    return IsOneOf(value,
                   {"original_size", "fit_width", "fit_height", "fit_window", "custom_scale"});
}

bool IsReadingWidthMode(const QJsonValue& value)
{
    return IsOneOf(value, {"fit_width", "original_size"});
}

bool IsOpenImageMode(const QJsonValue& value)
{
    return IsOneOf(value, {"preview", "reading"});
}

bool IsBarMode(const QJsonValue& value)
{
    return IsOneOf(value, {"show", "auto_hide"});
}

// Where a bar of the layout is set.
const QString& BarKey(LayoutBar bar)
{
    switch (bar) {
        case LayoutBar::Top:
            return kTopBar;
        case LayoutBar::Bottom:
            return kBottomBar;
        case LayoutBar::Left:
            break;
    }
    return kLeftBar;
}

bool IsLeftPanel(const QJsonValue& value)
{
    return IsOneOf(value, {"", "folder_tree"});
}

bool IsLeftPanelWidth(const QJsonValue& value)
{
    return IsWholeNumber(value, 0, Settings::kLargestLeftPanelWidth);
}

bool IsViewMode(const QJsonValue& value)
{
    return IsOneOf(value, {"thumbnail", "preview", "reading"});
}

// file_operations.external_programs: objects with a path (not blank) and
// maybe a name, text both.
bool IsExternalPrograms(const QJsonValue& value)
{
    if (!value.isArray()) {
        return false;
    }
    const QJsonArray programs = value.toArray();
    return std::all_of(programs.begin(), programs.end(), [](const QJsonValue& program) {
        const QJsonObject object = program.toObject();
        const QJsonValue path = object.value(QStringLiteral("path"));
        const QJsonValue name = object.value(QStringLiteral("name"));
        return program.isObject() && path.isString() && !path.toString().trimmed().isEmpty() &&
               (name.isUndefined() || name.isString());
    });
}

// The name of a program with none: its file's, without the extension.
QString ProgramName(const QString& path)
{
    return QFileInfo(path).completeBaseName();
}

bool IsStartupOpen(const QJsonValue& value)
{
    return IsOneOf(value, {"welcome", "last_folder", "last_location"});
}

bool IsPageIndex(const QJsonValue& value)
{
    return IsWholeNumber(value, 0, std::numeric_limits<int>::max());
}

bool IsAtLastPage(const QJsonValue& value)
{
    return IsOneOf(value, {"next_folder", "first_page", "stay"});
}

bool IsPreviousFolderPage(const QJsonValue& value)
{
    return IsOneOf(value, {"first_page", "last_page"});
}

bool IsInterpolation(const QJsonValue& value)
{
    return IsOneOf(value, {"auto", "nearest", "bilinear", "bicubic", "lanczos"});
}

bool IsAnimationSpeed(const QJsonValue& value)
{
    return value.isDouble() && std::find(kAnimationSpeeds.begin(), kAnimationSpeeds.end(),
                                         value.toDouble()) != kAnimationSpeeds.end();
}

bool IsAnimationFramesAtOnce(const QJsonValue& value)
{
    return IsWholeNumber(value, 0, kLargestAnimationFramesAtOnce);
}

bool IsAnimationTooSlow(const QJsonValue& value)
{
    return IsOneOf(value, {"stop", "play"});
}

bool IsReadingDirection(const QJsonValue& value)
{
    return IsOneOf(value, {"right_to_left", "left_to_right"});
}

bool IsArrowKeyTurn(const QJsonValue& value)
{
    return IsOneOf(value, {"right_next", "left_next", "by_reading_direction"});
}

// #rrggbb, the digits in either case.
bool IsHexColor(const QString& text)
{
    constexpr qsizetype kLength = 7;
    if (text.size() != kLength || text.front() != QLatin1Char('#')) {
        return false;
    }
    return std::all_of(text.cbegin() + 1, text.cend(), [](QChar digit) {
        return (digit >= QLatin1Char('0') && digit <= QLatin1Char('9')) ||
               (digit >= QLatin1Char('a') && digit <= QLatin1Char('f')) ||
               (digit >= QLatin1Char('A') && digit <= QLatin1Char('F'));
    });
}

bool IsPageBackground(const QJsonValue& value)
{
    return IsOneOf(value, {"theme", "black", "white", "gray"}) ||
           (value.isString() && IsHexColor(value.toString()));
}

bool IsAutoRotation(const QJsonValue& value)
{
    return IsOneOf(value, {"none", "clockwise", "counterclockwise"});
}

bool IsDoublePageAnimation(const QJsonValue& value)
{
    return IsOneOf(value, {"play_both", "in_order", "single"});
}

// Any number: one out of the range is taken as the nearest bound
// (NearestWidePageRatio()).
bool IsWidePageRatio(const QJsonValue& value)
{
    return value.isDouble();
}

// The threshold of wide pages as used: in the range, to two decimals (M27,
// 設計重點 4). Not a number (only from a caller: JSON has none): the default.
double NearestWidePageRatio(double ratio)
{
    if (std::isnan(ratio)) {
        return kDefaultWidePageRatio;
    }
    return std::clamp(std::round(ratio * 100), kSmallestWidePageRatio * 100,
                      kLargestWidePageRatio * 100) /
           100;
}

bool IsCustomScale(const QJsonValue& value)
{
    return IsWholeNumber(value, kSmallestCustomScale, kLargestCustomScale);
}

bool IsReadingWidthPercent(const QJsonValue& value)
{
    return IsWholeNumber(value, kSmallestReadingWidthPercent, kLargestReadingWidthPercent);
}

// 0 is no limit.
bool IsReadingMaxWidth(const QJsonValue& value)
{
    return IsWholeNumber(value, 0, 0) ||
           IsWholeNumber(value, kSmallestReadingMaxWidth, kLargestReadingMaxWidth);
}

bool IsReadingPageGap(const QJsonValue& value)
{
    return IsWholeNumber(value, 0, kLargestReadingPageGap);
}

bool IsPreviewWheel(const QJsonValue& value)
{
    return IsOneOf(value, {"turn_page", "zoom"});
}

bool IsClickLayout(const QJsonValue& value)
{
    return IsOneOf(value, {"by_reading_direction", "anywhere_next"});
}

// The value of a mouse input without an action: for the right button the
// context menu, it has no none.
QLatin1String NoActionValue(MouseInput input)
{
    return input == MouseInput::RightClick ? QLatin1String("context_menu") : QLatin1String("none");
}

const MouseKey* FindMouseKey(KeyContext mode, MouseInput input)
{
    const auto* found = std::find_if(
        std::cbegin(kMouseKeys), std::cend(kMouseKeys),
        [mode, input](const MouseKey& key) { return key.mode == mode && key.input == input; });
    return found == std::cend(kMouseKeys) ? nullptr : found;
}

// Whether a mouse input in mode may do action: one of the mode, a global one,
// or in the preview and the reading mode the animation's (M26.5), as the
// shortcuts tab lists them.
bool IsMouseActionOf(KeyContext mode, KeyAction action)
{
    return KeyboardShortcutManager::ContextOf(mode, action).has_value();
}

bool IsMouseAction(const QJsonValue& value, KeyContext mode, MouseInput input)
{
    if (!value.isString()) {
        return false;
    }
    if (value.toString() == NoActionValue(input)) {
        return true;
    }
    const std::optional<KeyAction> action = KeyActionFromName(value.toString());
    return action.has_value() && IsMouseActionOf(mode, *action);
}

bool IsFilenameEncoding(const QJsonValue& value)
{
    return IsOneOf(value, {"cp932", "cp950", "cp936", "cp949"});
}

bool IsBool(const QJsonValue& value)
{
    return value.isBool();
}

bool IsString(const QJsonValue& value)
{
    return value.isString();
}

bool IsObject(const QJsonValue& value)
{
    return value.isObject();
}

// A setting this version knows: where it is, its default and how to check it.
struct KnownKey {
    QString path;
    QJsonValue default_value;
    std::function<bool(const QJsonValue&)> is_valid;
};

QList<KnownKey> MakeKnownKeys()
{
    QList<KnownKey> keys{
        // A new file's: the system's language and encoding (M33, 設計重點 2).
        {kLanguage, QStringLiteral("system"), IsLanguage},
        {kWindowGeometry, QString(), IsBase64},
        {kLogLevel, QStringLiteral("info"), IsLogLevel},
        {kMaxLogFiles, kDefaultMaxLogFiles, IsMaxLogFiles},
        {kShowDebugOverlay, false, IsBool},
        {kWriteCrashDump, true, IsBool},
        {kFontSize, 0, IsFontSize},
        {kTheme, QStringLiteral("dark"), IsTheme},
        {kShowBookmarksBar, false, IsBool},  // hidden at first, as Chrome's (M18-08)
        {kTopBar, QStringLiteral("show"), IsBarMode},
        {kBottomBar, QStringLiteral("show"), IsBarMode},
        {kLeftBar, QStringLiteral("auto_hide"), IsBarMode},  // M28.5, 設計重點 2.4
        {kLeftPanelPinned, false, IsBool},
        {kLeftPanelOpen, QString(), IsLeftPanel},
        {kLeftPanelWidth, 0, IsLeftPanelWidth},
        {kSortKey, QStringLiteral("name"), IsSortKey},
        {kSortDescending, false, IsBool},
        {kSortNatural, true, IsBool},
        {kLastLocationHost, QString(), IsString},
        {kLastLocationInner, QString(), IsString},
        {kLastLocationMode, QStringLiteral("thumbnail"), IsViewMode},
        {kLastLocationPageName, QString(), IsString},
        {kLastLocationPageIndex, 0, IsPageIndex},
        {kLastLocationSelected, QString(), IsString},
        {kStartupOpen, QStringLiteral("last_folder"), IsStartupOpen},
        {kThumbnailSize, kDefaultThumbnailSize, IsThumbnailSize},
        {kShowFilenames, true, IsBool},
        {kFilenameFontSize, 0, IsFontSize},
        {kSliderThumbnails, true, IsBool},
        {kPreviewDisplayMode, QStringLiteral("fit_window"), IsDisplayMode},
        {kAtLastPage, QStringLiteral("next_folder"), IsAtLastPage},
        {kPreviousFolderPage, QStringLiteral("first_page"), IsPreviousFolderPage},
        {kPreviewInterpolation, QStringLiteral("auto"), IsInterpolation},
        {kPreviewAnimationAutoplay, true, IsBool},
        {kPreviewAnimationLoop, true, IsBool},
        {kPreviewAnimationSpeed, 1.0, IsAnimationSpeed},
        {kPreviewAnimationFramesAtOnce, 0, IsAnimationFramesAtOnce},
        {kPreviewAnimationTooSlow, QStringLiteral("stop"), IsAnimationTooSlow},
        {kPreviewAnimationDoublePage, QStringLiteral("play_both"), IsDoublePageAnimation},
        {kReadingDirection, QStringLiteral("right_to_left"), IsReadingDirection},
        {kArrowKeys, QStringLiteral("right_next"), IsArrowKeyTurn},
        {kShrinkOnly, false, IsBool},
        {kPageBackground, QStringLiteral("theme"), IsPageBackground},
        {kAutoRotate, QStringLiteral("none"), IsAutoRotation},
        {kDoublePage, false, IsBool},
        {kDoublePageFirstPageSingle, true, IsBool},
        {kDoublePageWidePageSingle, true, IsBool},
        {kDoublePageWidePageRatio, kDefaultWidePageRatio, IsWidePageRatio},
        {kPreviewCustomScale, kDefaultCustomScale, IsCustomScale},
        {kReadingWidthPercent, kDefaultReadingWidthPercent, IsReadingWidthPercent},
        {kReadingWidthMode, QStringLiteral("fit_width"), IsReadingWidthMode},
        {kReadingMaxWidth, 0, IsReadingMaxWidth},
        {kReadingPageGap, 0, IsReadingPageGap},
        {kReadingSmoothScrolling, true, IsBool},
        {kOpenImageMode, QStringLiteral("preview"), IsOpenImageMode},
        {kOpenFolderMode, QStringLiteral("preview"), IsViewMode},
        {kShowHiddenItems, false, IsBool},
        {kSearchSubfolders, false, IsBool},
        {kSearchKind, QStringLiteral("all"), IsSearchKind},
        {kSearchExcludeFoldersWithoutImages, false, IsBool},
        {kSearchShowConditions, false, IsBool},
        {kSearchLevels, kDefaultSearchLevels, IsSearchLevels},
        {kSearchGroupByFolder, true, IsBool},
        {kSearchGroupDescending, false, IsBool},
        {kReadingHistoryLimit, kDefaultReadingHistoryLimit, IsReadingHistoryLimit},
        {kPreviewWheel, QStringLiteral("turn_page"), IsPreviewWheel},
        {kPreviewClickToTurn, true, IsBool},
        {kPreviewClickLayout, QStringLiteral("by_reading_direction"), IsClickLayout},
        {kMaxImageMegapixels, kDefaultMaxImageMegapixels, IsMaxImageMegapixels},
        {kThreadCount, 0, IsThreadCount},
        {kReadThreadCount, kDefaultReadThreadCount, IsReadThreadCount},
        {kDecodeMemoryLimit, kDefaultDecodeMemoryLimit, IsDecodeMemoryLimit},
        {kThumbnailMemoryLimit, kDefaultThumbnailMemoryLimit, IsMemoryLimit},
        {kPageMemoryLimit, kDefaultPageMemoryLimit, IsMemoryLimit},
        {kArchiveMemoryLimit, kDefaultArchiveMemoryLimit, IsMemoryLimit},
        {kPreloadPages, kDefaultPreloadPages, IsPreloadPages},
        {kDetectFilenameEncoding, true, IsBool},
        {kFallbackFilenameEncoding,
         FilenameDecoder::NameOf(FallbackEncodingForSystem(QLocale::system().uiLanguages())),
         IsFilenameEncoding},
        {kConfirmMoveToTrash, true, IsBool},
        {kUseTrash, true, IsBool},
        {kExternalProgram, QString(), IsString},
        {kExternalPrograms, QJsonArray(), IsExternalPrograms},
        {kKeyboardShortcuts, QJsonObject(), IsObject},
    };
    for (const MouseKey& mouse : kMouseKeys) {
        keys.append({QString::fromLatin1(mouse.path), QLatin1String(mouse.default_value),
                     [mouse](const QJsonValue& value) {
                         return IsMouseAction(value, mouse.mode, mouse.input);
                     }});
    }
    return keys;
}

const QList<KnownKey>& KnownKeys()
{
    static const QList<KnownKey> keys = MakeKnownKeys();
    return keys;
}

// Value at a dotted path such as "ui.language"; undefined when missing.
QJsonValue ValueAt(const QJsonObject& root, const QString& path)
{
    QJsonValue value = root;
    for (const QString& key : path.split(QLatin1Char('.'))) {
        if (!value.isObject()) {
            return QJsonValue(QJsonValue::Undefined);
        }
        value = value.toObject().value(key);
    }
    return value;
}

// Sets the value at a dotted path, creating the objects on the way. An
// undefined value removes the key.
void SetValueAt(QJsonObject& root, QStringView path, const QJsonValue& value)
{
    const qsizetype dot = path.indexOf(QLatin1Char('.'));
    if (dot < 0) {
        if (value.isUndefined()) {
            root.remove(path.toString());
        } else {
            root.insert(path.toString(), value);
        }
        return;
    }
    const QString key = path.left(dot).toString();
    QJsonObject child = root.value(key).toObject();
    SetValueAt(child, path.mid(dot + 1), value);
    root.insert(key, child);
}

// The stored value when it is valid, otherwise the default.
QJsonValue ValidValue(const QJsonObject& root, const QString& path)
{
    for (const KnownKey& key : KnownKeys()) {
        if (key.path == path) {
            const QJsonValue value = ValueAt(root, path);
            return key.is_valid(value) ? value : key.default_value;
        }
    }
    return {};
}

// A JSON value in short form for messages.
QString Describe(const QJsonValue& value)
{
    switch (value.type()) {
        case QJsonValue::String:
            return QLatin1Char('"') + value.toString() + QLatin1Char('"');
        case QJsonValue::Double:
            return QString::number(value.toDouble());
        case QJsonValue::Bool:
            return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
        case QJsonValue::Null:
            return QStringLiteral("null");
        case QJsonValue::Array:
            return QStringLiteral("[...]");
        case QJsonValue::Object:
            return QStringLiteral("{...}");
        case QJsonValue::Undefined:
            break;
    }
    return QStringLiteral("undefined");
}

}  // namespace

Settings::Settings(QString file_path) : file_path_(std::move(file_path)) {}

Settings::LoadResult Settings::Load(Invalid invalid)
{
    LoadResult result;
    root_ = {};
    save_refused_ = false;
    loaded_ = true;

    const QFileInfo info(file_path_);
    if (!info.exists()) {
        return result;
    }
    result.file_existed = true;
    const QString native_path = QDir::toNativeSeparators(file_path_);

    QFile file(file_path_);
    if (info.isDir() || !file.open(QIODevice::ReadOnly)) {
        result.warnings << QStringLiteral(
                               "cannot read the settings file %1 (%2); using the defaults and "
                               "not saving, so that the file is not replaced")
                               .arg(native_path, info.isDir() ? QStringLiteral("it is a folder")
                                                              : file.errorString());
        save_refused_ = true;
        return result;
    }

    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parse_error);
    file.close();
    if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
        const QString reason = parse_error.error != QJsonParseError::NoError
                                   ? QStringLiteral("%1 at offset %2")
                                         .arg(parse_error.errorString())
                                         .arg(parse_error.offset)
                                   : QStringLiteral("the top level is not a JSON object");
        if (invalid == Invalid::Keep) {
            result.warnings << QStringLiteral(
                                   "the settings file %1 is not valid (%2); using the defaults "
                                   "and not saving, so that the file is not replaced")
                                   .arg(native_path, reason);
            save_refused_ = true;
            return result;
        }
        const QString stamp =
            QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        QString backup = file_path_ + QStringLiteral(".bad-") + stamp;
        for (int n = 2; QFileInfo::exists(backup); ++n) {
            backup = file_path_ + QStringLiteral(".bad-") + stamp + QStringLiteral("-%1").arg(n);
        }
        if (QFile::rename(file_path_, backup)) {
            result.backup_file = backup;
            result.warnings << QStringLiteral(
                                   "the settings file %1 is not valid (%2); it was renamed to %3 "
                                   "and the defaults are used")
                                   .arg(native_path, reason, QDir::toNativeSeparators(backup));
        } else {
            result.warnings << QStringLiteral(
                                   "the settings file %1 is not valid (%2) and cannot be renamed; "
                                   "using the defaults and not saving, so that the file is not "
                                   "replaced")
                                   .arg(native_path, reason);
            save_refused_ = true;
        }
        return result;
    }

    root_ = document.object();
    // 1.5.0's one external program became the first of a list (docs/
    // milestones/M30-startup-history.md, 設計重點 4.3): taken over unless the
    // list is set, named by its file.
    if (const QJsonValue one = ValueAt(root_, kExternalProgram);
        ValueAt(root_, kExternalPrograms).isUndefined() && one.isString() &&
        !one.toString().trimmed().isEmpty()) {
        const QString path = one.toString().trimmed();
        SetValueAt(root_, kExternalPrograms,
                   QJsonArray{QJsonObject{{QStringLiteral("name"), ProgramName(path)},
                                          {QStringLiteral("path"), path}}});
    }
    // viewer.reading_mode.open_images became viewer.open_image_mode (M14-08):
    // taken over unless that is set, and not written again.
    if (const QJsonValue open_images = ValueAt(root_, kReadingOpenImages);
        !open_images.isUndefined()) {
        if (open_images.toBool() && ValueAt(root_, kOpenImageMode).isUndefined()) {
            SetValueAt(root_, kOpenImageMode, QStringLiteral("reading"));
        }
        SetValueAt(root_, kReadingOpenImages, QJsonValue(QJsonValue::Undefined));
    }
    // 1.3.0's auto-hiding of the preview and the reading modes became the
    // layout's bars, which the two share (docs/milestones/M28-layout.md,
    // 設計重點 2): either mode hiding a bar, the layout hides it, unless the
    // layout is set. 1.3.0's stay in the file, not read again (as other keys
    // not known).
    for (const auto& [layout_key, preview_key, reading_key] :
         {std::tuple{kTopBar, kAutoHideTopBar, kReadingAutoHideTopBar},
          std::tuple{kBottomBar, kAutoHideBottomBar, kReadingAutoHideBottomBar}}) {
        if (ValueAt(root_, layout_key).isUndefined() &&
            (ValueAt(root_, preview_key).toBool() || ValueAt(root_, reading_key).toBool())) {
            SetValueAt(root_, layout_key, QStringLiteral("auto_hide"));
        }
    }
    for (const KnownKey& key : KnownKeys()) {
        const QJsonValue value = ValueAt(root_, key.path);
        if (!value.isUndefined() && !key.is_valid(value)) {
            result.warnings << QStringLiteral(
                                   "setting %1 has an invalid value %2; using the default")
                                   .arg(key.path, Describe(value));
            SetValueAt(root_, key.path, QJsonValue(QJsonValue::Undefined));
        }
    }
    return result;
}

bool Settings::Save(QString* error)
{
    const auto fail = [error](const QString& message) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    };

    if (!loaded_) {
        return fail(QStringLiteral("the settings were not loaded, so the file is not replaced"));
    }
    if (save_refused_) {
        return fail(QStringLiteral("the settings file could not be read, so it is not replaced"));
    }
    // Write every known key, so that the file shows all the settings.
    for (const KnownKey& key : KnownKeys()) {
        SetValueAt(root_, key.path, ValidValue(root_, key.path));
    }
    const QString folder = QFileInfo(file_path_).absolutePath();
    if (!QDir().mkpath(folder)) {
        return fail(
            QStringLiteral("cannot create the folder %1").arg(QDir::toNativeSeparators(folder)));
    }
    QSaveFile file(file_path_);
    if (!file.open(QIODevice::WriteOnly)) {
        return fail(file.errorString());
    }
    file.write(QJsonDocument(root_).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        return fail(file.errorString());
    }
    return true;
}

QString Settings::GetLanguage() const
{
    return ValidValue(root_, kLanguage).toString();
}

void Settings::SetLanguage(const QString& language)
{
    SetValueAt(root_, kLanguage, language);
}

QByteArray Settings::GetWindowGeometry() const
{
    return QByteArray::fromBase64(ValidValue(root_, kWindowGeometry).toString().toLatin1());
}

void Settings::SetWindowGeometry(const QByteArray& geometry)
{
    SetValueAt(root_, kWindowGeometry, QString::fromLatin1(geometry.toBase64()));
}

LogLevel Settings::GetLogLevel() const
{
    const QString level = ValidValue(root_, kLogLevel).toString();
    if (level == QLatin1String("debug")) {
        return LogLevel::Debug;
    }
    if (level == QLatin1String("warning")) {
        return LogLevel::Warning;
    }
    return LogLevel::Info;
}

void Settings::SetLogLevel(LogLevel level)
{
    QString name = QStringLiteral("info");
    if (level == LogLevel::Debug) {
        name = QStringLiteral("debug");
    } else if (level == LogLevel::Warning) {
        name = QStringLiteral("warning");
    }
    SetValueAt(root_, kLogLevel, name);
}

int Settings::GetMaxLogFiles() const
{
    return ValidValue(root_, kMaxLogFiles).toInt();
}

void Settings::SetMaxLogFiles(int count)
{
    SetValueAt(root_, kMaxLogFiles, std::clamp(count, 1, kLargestMaxLogFiles));
}

bool Settings::GetShowDebugOverlay() const
{
    return ValidValue(root_, kShowDebugOverlay).toBool();
}

void Settings::SetShowDebugOverlay(bool show)
{
    SetValueAt(root_, kShowDebugOverlay, show);
}

bool Settings::GetWriteCrashDump() const
{
    return ValidValue(root_, kWriteCrashDump).toBool();
}

void Settings::SetWriteCrashDump(bool write)
{
    SetValueAt(root_, kWriteCrashDump, write);
}

int Settings::GetFontSize() const
{
    return ValidValue(root_, kFontSize).toInt();
}

void Settings::SetFontSize(int point_size)
{
    SetValueAt(root_, kFontSize,
               point_size <= 0 ? 0 : std::clamp(point_size, kSmallestFontSize, kLargestFontSize));
}

ThemePreference Settings::GetTheme() const
{
    const QString theme = ValidValue(root_, kTheme).toString();
    if (theme == QLatin1String("light")) {
        return ThemePreference::Light;
    }
    if (theme == QLatin1String("system")) {
        return ThemePreference::System;
    }
    return ThemePreference::Dark;
}

void Settings::SetTheme(ThemePreference theme)
{
    QString name = QStringLiteral("dark");
    if (theme == ThemePreference::Light) {
        name = QStringLiteral("light");
    } else if (theme == ThemePreference::System) {
        name = QStringLiteral("system");
    }
    SetValueAt(root_, kTheme, name);
}

SortOptions Settings::GetSortOptions() const
{
    SortOptions sort;
    const QString key = ValidValue(root_, kSortKey).toString();
    if (key == QLatin1String("modified")) {
        sort.key = SortKey::Modified;
    } else if (key == QLatin1String("size")) {
        sort.key = SortKey::Size;
    }
    sort.descending = ValidValue(root_, kSortDescending).toBool();
    sort.natural = ValidValue(root_, kSortNatural).toBool();
    return sort;
}

void Settings::SetSortOptions(const SortOptions& sort)
{
    QString key = QStringLiteral("name");
    if (sort.key == SortKey::Modified) {
        key = QStringLiteral("modified");
    } else if (sort.key == SortKey::Size) {
        key = QStringLiteral("size");
    }
    SetValueAt(root_, kSortKey, key);
    SetValueAt(root_, kSortDescending, sort.descending);
    SetValueAt(root_, kSortNatural, sort.natural);
}

VfsPath Settings::GetLastLocation() const
{
    return VfsPath{ValidValue(root_, kLastLocationHost).toString(),
                   ValidValue(root_, kLastLocationInner).toString()};
}

void Settings::SetLastLocation(const VfsPath& location)
{
    SetValueAt(root_, kLastLocationHost, location.host);
    SetValueAt(root_, kLastLocationInner, location.inner);
}

LastView Settings::GetLastView() const
{
    LastView view;
    const QString mode = ValidValue(root_, kLastLocationMode).toString();
    for (const auto& [each, name] : kViewModeNames) {
        if (mode == QLatin1String(name)) {
            view.mode = each;
        }
    }
    view.page_name = ValidValue(root_, kLastLocationPageName).toString();
    view.page_index = ValidValue(root_, kLastLocationPageIndex).toInt();
    view.selected = ValidValue(root_, kLastLocationSelected).toString();
    return view;
}

void Settings::SetLastView(const LastView& view)
{
    for (const auto& [each, name] : kViewModeNames) {
        if (each == view.mode) {
            SetValueAt(root_, kLastLocationMode, QLatin1String(name));
        }
    }
    SetValueAt(root_, kLastLocationPageName, view.page_name);
    SetValueAt(root_, kLastLocationPageIndex, std::max(view.page_index, 0));
    SetValueAt(root_, kLastLocationSelected, view.selected);
}

StartupOpen Settings::GetStartupOpen() const
{
    const QString name = ValidValue(root_, kStartupOpen).toString();
    for (const auto& [open, open_name] : kStartupOpenNames) {
        if (name == QLatin1String(open_name)) {
            return open;
        }
    }
    return StartupOpen::LastFolder;
}

void Settings::SetStartupOpen(StartupOpen open)
{
    for (const auto& [each, name] : kStartupOpenNames) {
        if (each == open) {
            SetValueAt(root_, kStartupOpen, QLatin1String(name));
        }
    }
}

int Settings::GetThumbnailSize() const
{
    return ValidValue(root_, kThumbnailSize).toInt();
}

void Settings::SetThumbnailSize(int size)
{
    SetValueAt(root_, kThumbnailSize,
               std::clamp(size, kSmallestThumbnailSize, kLargestThumbnailSize));
}

bool Settings::GetShowBookmarksBar() const
{
    return ValidValue(root_, kShowBookmarksBar).toBool();
}

void Settings::SetShowBookmarksBar(bool show)
{
    SetValueAt(root_, kShowBookmarksBar, show);
}

SearchOptions Settings::GetSearchOptions() const
{
    SearchOptions options;
    options.subfolders = ValidValue(root_, kSearchSubfolders).toBool();
    const QString kind = ValidValue(root_, kSearchKind).toString();
    if (kind == QLatin1String("images")) {
        options.kind = SearchKind::Images;
    } else if (kind == QLatin1String("folders_and_archives")) {
        options.kind = SearchKind::FoldersAndArchives;
    }
    options.exclude_folders_without_images =
        ValidValue(root_, kSearchExcludeFoldersWithoutImages).toBool();
    return options;
}

void Settings::SetSearchOptions(const SearchOptions& options)
{
    SetValueAt(root_, kSearchSubfolders, options.subfolders);
    QString kind = QStringLiteral("all");
    if (options.kind == SearchKind::Images) {
        kind = QStringLiteral("images");
    } else if (options.kind == SearchKind::FoldersAndArchives) {
        kind = QStringLiteral("folders_and_archives");
    }
    SetValueAt(root_, kSearchKind, kind);
    SetValueAt(root_, kSearchExcludeFoldersWithoutImages, options.exclude_folders_without_images);
}

bool Settings::GetShowSearchConditions() const
{
    return ValidValue(root_, kSearchShowConditions).toBool();
}

void Settings::SetShowSearchConditions(bool show)
{
    SetValueAt(root_, kSearchShowConditions, show);
}

int Settings::GetSearchLevels() const
{
    return ValidValue(root_, kSearchLevels).toInt();
}

void Settings::SetSearchLevels(int levels)
{
    SetValueAt(root_, kSearchLevels, std::clamp(levels, 1, kLargestSearchLevels));
}

SearchGrouping Settings::GetSearchGrouping() const
{
    return SearchGrouping{ValidValue(root_, kSearchGroupByFolder).toBool(),
                          ValidValue(root_, kSearchGroupDescending).toBool()};
}

int Settings::GetReadingHistoryLimit() const
{
    return ValidValue(root_, kReadingHistoryLimit).toInt();
}

void Settings::SetReadingHistoryLimit(int entries)
{
    SetValueAt(root_, kReadingHistoryLimit,
               std::clamp(entries, kSmallestReadingHistoryLimit, kLargestReadingHistoryLimit));
}

void Settings::SetSearchGrouping(const SearchGrouping& grouping)
{
    SetValueAt(root_, kSearchGroupByFolder, grouping.by_folder);
    SetValueAt(root_, kSearchGroupDescending, grouping.descending);
}

bool Settings::GetShowHiddenItems() const
{
    return ValidValue(root_, kShowHiddenItems).toBool();
}

void Settings::SetShowHiddenItems(bool show)
{
    SetValueAt(root_, kShowHiddenItems, show);
}

bool Settings::GetShowFilenames() const
{
    return ValidValue(root_, kShowFilenames).toBool();
}

void Settings::SetShowFilenames(bool show)
{
    SetValueAt(root_, kShowFilenames, show);
}

int Settings::GetFilenameFontSize() const
{
    return ValidValue(root_, kFilenameFontSize).toInt();
}

void Settings::SetFilenameFontSize(int point_size)
{
    SetValueAt(root_, kFilenameFontSize,
               point_size <= 0 ? 0 : std::clamp(point_size, kSmallestFontSize, kLargestFontSize));
}

bool Settings::GetSliderThumbnails() const
{
    return ValidValue(root_, kSliderThumbnails).toBool();
}

void Settings::SetSliderThumbnails(bool show)
{
    SetValueAt(root_, kSliderThumbnails, show);
}

BarMode Settings::GetBarMode(LayoutBar bar) const
{
    const QString name = ValidValue(root_, BarKey(bar)).toString();
    for (const auto& [mode, mode_name] : kBarModeNames) {
        if (name == QLatin1String(mode_name)) {
            return mode;
        }
    }
    return BarMode::Shown;
}

void Settings::SetBarMode(LayoutBar bar, BarMode mode)
{
    for (const auto& [each, name] : kBarModeNames) {
        if (each == mode) {
            SetValueAt(root_, BarKey(bar), QLatin1String(name));
        }
    }
}

bool Settings::GetLeftPanelPinned() const
{
    return ValidValue(root_, kLeftPanelPinned).toBool();
}

void Settings::SetLeftPanelPinned(bool pinned)
{
    SetValueAt(root_, kLeftPanelPinned, pinned);
}

LeftPanel Settings::GetOpenLeftPanel() const
{
    const QString name = ValidValue(root_, kLeftPanelOpen).toString();
    for (const auto& [panel, panel_name] : kLeftPanelNames) {
        if (name == QLatin1String(panel_name)) {
            return panel;
        }
    }
    return LeftPanel::None;
}

void Settings::SetOpenLeftPanel(LeftPanel panel)
{
    for (const auto& [each, name] : kLeftPanelNames) {
        if (each == panel) {
            SetValueAt(root_, kLeftPanelOpen, QLatin1String(name));
        }
    }
}

int Settings::GetLeftPanelWidth() const
{
    return ValidValue(root_, kLeftPanelWidth).toInt();
}

void Settings::SetLeftPanelWidth(int width)
{
    SetValueAt(root_, kLeftPanelWidth, std::clamp(width, 0, kLargestLeftPanelWidth));
}

DisplayMode Settings::GetPreviewDisplayMode() const
{
    const QString name = ValidValue(root_, kPreviewDisplayMode).toString();
    for (const auto& [mode, mode_name] : kDisplayModeNames) {
        if (name == QLatin1String(mode_name)) {
            return mode;
        }
    }
    return DisplayMode::FitWindow;
}

void Settings::SetPreviewDisplayMode(DisplayMode mode)
{
    for (const auto& [each, name] : kDisplayModeNames) {
        if (each == mode) {
            SetValueAt(root_, kPreviewDisplayMode, QLatin1String(name));
        }
    }
}

AtLastPage Settings::GetAtLastPage() const
{
    const QString name = ValidValue(root_, kAtLastPage).toString();
    for (const auto& [at_last_page, at_last_page_name] : kAtLastPageNames) {
        if (name == QLatin1String(at_last_page_name)) {
            return at_last_page;
        }
    }
    return AtLastPage::NextFolder;
}

void Settings::SetAtLastPage(AtLastPage at_last_page)
{
    for (const auto& [each, name] : kAtLastPageNames) {
        if (each == at_last_page) {
            SetValueAt(root_, kAtLastPage, QLatin1String(name));
        }
    }
}

PreviousFolderPage Settings::GetPreviousFolderPage() const
{
    const QString name = ValidValue(root_, kPreviousFolderPage).toString();
    for (const auto& [page, page_name] : kPreviousFolderPageNames) {
        if (name == QLatin1String(page_name)) {
            return page;
        }
    }
    return PreviousFolderPage::FirstPage;
}

void Settings::SetPreviousFolderPage(PreviousFolderPage page)
{
    for (const auto& [each, name] : kPreviousFolderPageNames) {
        if (each == page) {
            SetValueAt(root_, kPreviousFolderPage, QLatin1String(name));
        }
    }
}

Interpolation Settings::GetPreviewInterpolation() const
{
    const QString name = ValidValue(root_, kPreviewInterpolation).toString();
    for (const auto& [interpolation, interpolation_name] : kInterpolationNames) {
        if (name == QLatin1String(interpolation_name)) {
            return interpolation;
        }
    }
    return Interpolation::Auto;
}

void Settings::SetPreviewInterpolation(Interpolation interpolation)
{
    for (const auto& [each, name] : kInterpolationNames) {
        if (each == interpolation) {
            SetValueAt(root_, kPreviewInterpolation, QLatin1String(name));
        }
    }
}

bool Settings::GetPreviewAnimationAutoplay() const
{
    return ValidValue(root_, kPreviewAnimationAutoplay).toBool();
}

void Settings::SetPreviewAnimationAutoplay(bool autoplay)
{
    SetValueAt(root_, kPreviewAnimationAutoplay, autoplay);
}

bool Settings::GetPreviewAnimationLoop() const
{
    return ValidValue(root_, kPreviewAnimationLoop).toBool();
}

void Settings::SetPreviewAnimationLoop(bool loop)
{
    SetValueAt(root_, kPreviewAnimationLoop, loop);
}

double Settings::GetPreviewAnimationSpeed() const
{
    return ValidValue(root_, kPreviewAnimationSpeed).toDouble();
}

void Settings::SetPreviewAnimationSpeed(double speed)
{
    // One of the speeds: the nearest one up otherwise.
    SetValueAt(root_, kPreviewAnimationSpeed,
               IsAnimationSpeed(speed) ? speed : StepAnimationSpeed(speed, 1));
}

int Settings::GetPreviewAnimationFramesAtOnce() const
{
    return ValidValue(root_, kPreviewAnimationFramesAtOnce).toInt();
}

void Settings::SetPreviewAnimationFramesAtOnce(int count)
{
    SetValueAt(root_, kPreviewAnimationFramesAtOnce,
               std::clamp(count, 0, kLargestAnimationFramesAtOnce));
}

bool Settings::GetPreviewAnimationStopWhenTooSlow() const
{
    return ValidValue(root_, kPreviewAnimationTooSlow).toString() == QLatin1String("stop");
}

void Settings::SetPreviewAnimationStopWhenTooSlow(bool stop)
{
    SetValueAt(root_, kPreviewAnimationTooSlow,
               stop ? QStringLiteral("stop") : QStringLiteral("play"));
}

DoublePageAnimation Settings::GetPreviewAnimationDoublePage() const
{
    const QString name = ValidValue(root_, kPreviewAnimationDoublePage).toString();
    for (const auto& [animation, animation_name] : kDoublePageAnimationNames) {
        if (name == QLatin1String(animation_name)) {
            return animation;
        }
    }
    return DoublePageAnimation::PlayBoth;
}

void Settings::SetPreviewAnimationDoublePage(DoublePageAnimation animation)
{
    for (const auto& [each, name] : kDoublePageAnimationNames) {
        if (each == animation) {
            SetValueAt(root_, kPreviewAnimationDoublePage, QLatin1String(name));
        }
    }
}

ReadingDirection Settings::GetReadingDirection() const
{
    const QString name = ValidValue(root_, kReadingDirection).toString();
    for (const auto& [direction, direction_name] : kReadingDirectionNames) {
        if (name == QLatin1String(direction_name)) {
            return direction;
        }
    }
    return ReadingDirection::RightToLeft;
}

void Settings::SetReadingDirection(ReadingDirection direction)
{
    for (const auto& [each, name] : kReadingDirectionNames) {
        if (each == direction) {
            SetValueAt(root_, kReadingDirection, QLatin1String(name));
        }
    }
}

ArrowKeyTurn Settings::GetArrowKeyTurn() const
{
    const QString name = ValidValue(root_, kArrowKeys).toString();
    for (const auto& [turn, turn_name] : kArrowKeyTurnNames) {
        if (name == QLatin1String(turn_name)) {
            return turn;
        }
    }
    return ArrowKeyTurn::RightNext;
}

void Settings::SetArrowKeyTurn(ArrowKeyTurn turn)
{
    for (const auto& [each, name] : kArrowKeyTurnNames) {
        if (each == turn) {
            SetValueAt(root_, kArrowKeys, QLatin1String(name));
        }
    }
}

bool Settings::GetShrinkOnly() const
{
    return ValidValue(root_, kShrinkOnly).toBool();
}

void Settings::SetShrinkOnly(bool shrink_only)
{
    SetValueAt(root_, kShrinkOnly, shrink_only);
}

PageBackground Settings::GetPageBackground() const
{
    const QString value = ValidValue(root_, kPageBackground).toString();
    for (const auto& [kind, name] : kPageBackgroundNames) {
        if (value == QLatin1String(name)) {
            return PageBackground{.kind = kind};
        }
    }
    if (IsHexColor(value)) {
        return PageBackground{.kind = PageBackground::Kind::Custom,
                              .custom = QColor::fromString(value)};
    }
    return {};
}

void Settings::SetPageBackground(const PageBackground& background)
{
    if (background.kind == PageBackground::Kind::Custom) {
        // Without a colour, the theme's.
        const std::optional<QColor> color = background.GetColor();
        SetValueAt(root_, kPageBackground,
                   color ? color->name(QColor::HexRgb) : QStringLiteral("theme"));
        return;
    }
    for (const auto& [kind, name] : kPageBackgroundNames) {
        if (kind == background.kind) {
            SetValueAt(root_, kPageBackground, QLatin1String(name));
        }
    }
}

AutoRotation Settings::GetAutoRotation() const
{
    const QString name = ValidValue(root_, kAutoRotate).toString();
    for (const auto& [rotation, rotation_name] : kAutoRotationNames) {
        if (name == QLatin1String(rotation_name)) {
            return rotation;
        }
    }
    return AutoRotation::None;
}

void Settings::SetAutoRotation(AutoRotation rotation)
{
    for (const auto& [each, name] : kAutoRotationNames) {
        if (each == rotation) {
            SetValueAt(root_, kAutoRotate, QLatin1String(name));
        }
    }
}

bool Settings::GetDoublePage() const
{
    return ValidValue(root_, kDoublePage).toBool();
}

void Settings::SetDoublePage(bool enabled)
{
    SetValueAt(root_, kDoublePage, enabled);
}

bool Settings::GetDoublePageFirstPageSingle() const
{
    return ValidValue(root_, kDoublePageFirstPageSingle).toBool();
}

void Settings::SetDoublePageFirstPageSingle(bool single)
{
    SetValueAt(root_, kDoublePageFirstPageSingle, single);
}

bool Settings::GetDoublePageWidePageSingle() const
{
    return ValidValue(root_, kDoublePageWidePageSingle).toBool();
}

void Settings::SetDoublePageWidePageSingle(bool single)
{
    SetValueAt(root_, kDoublePageWidePageSingle, single);
}

double Settings::GetDoublePageWidePageRatio() const
{
    return NearestWidePageRatio(ValidValue(root_, kDoublePageWidePageRatio).toDouble());
}

void Settings::SetDoublePageWidePageRatio(double ratio)
{
    SetValueAt(root_, kDoublePageWidePageRatio, NearestWidePageRatio(ratio));
}

int Settings::GetPreviewCustomScale() const
{
    return ValidValue(root_, kPreviewCustomScale).toInt();
}

void Settings::SetPreviewCustomScale(int percent)
{
    SetValueAt(root_, kPreviewCustomScale,
               std::clamp(percent, kSmallestCustomScale, kLargestCustomScale));
}

int Settings::GetReadingWidthPercent() const
{
    return ValidValue(root_, kReadingWidthPercent).toInt();
}

void Settings::SetReadingWidthPercent(int percent)
{
    SetValueAt(root_, kReadingWidthPercent,
               std::clamp(percent, kSmallestReadingWidthPercent, kLargestReadingWidthPercent));
}

bool Settings::GetReadingOriginalSize() const
{
    return ValidValue(root_, kReadingWidthMode).toString() == QLatin1String("original_size");
}

void Settings::SetReadingOriginalSize(bool original)
{
    SetValueAt(root_, kReadingWidthMode,
               original ? QStringLiteral("original_size") : QStringLiteral("fit_width"));
}

int Settings::GetReadingMaxWidth() const
{
    return ValidValue(root_, kReadingMaxWidth).toInt();
}

void Settings::SetReadingMaxWidth(int pixels)
{
    SetValueAt(
        root_, kReadingMaxWidth,
        pixels <= 0 ? 0 : std::clamp(pixels, kSmallestReadingMaxWidth, kLargestReadingMaxWidth));
}

int Settings::GetReadingPageGap() const
{
    return ValidValue(root_, kReadingPageGap).toInt();
}

void Settings::SetReadingPageGap(int pixels)
{
    SetValueAt(root_, kReadingPageGap, std::clamp(pixels, 0, kLargestReadingPageGap));
}

bool Settings::GetReadingSmoothScrolling() const
{
    return ValidValue(root_, kReadingSmoothScrolling).toBool();
}

void Settings::SetReadingSmoothScrolling(bool smooth)
{
    SetValueAt(root_, kReadingSmoothScrolling, smooth);
}

ViewMode Settings::GetOpenImageMode() const
{
    const QString name = ValidValue(root_, kOpenImageMode).toString();
    return name == QLatin1String("reading") ? ViewMode::Reading : ViewMode::Preview;
}

ViewMode Settings::GetOpenFolderMode() const
{
    const QString name = ValidValue(root_, kOpenFolderMode).toString();
    for (const auto& [mode, mode_name] : kViewModeNames) {
        if (name == QLatin1String(mode_name)) {
            return mode;
        }
    }
    return ViewMode::Preview;
}

void Settings::SetOpenFolderMode(ViewMode mode)
{
    for (const auto& [each, name] : kViewModeNames) {
        if (each == mode) {
            SetValueAt(root_, kOpenFolderMode, QLatin1String(name));
        }
    }
}

void Settings::SetOpenImageMode(ViewMode mode)
{
    for (const auto& [each, name] : kViewModeNames) {
        if (each == (mode == ViewMode::Reading ? ViewMode::Reading : ViewMode::Preview)) {
            SetValueAt(root_, kOpenImageMode, QLatin1String(name));
        }
    }
}

bool Settings::GetPreviewWheelZooms() const
{
    return ValidValue(root_, kPreviewWheel).toString() == QLatin1String("zoom");
}

void Settings::SetPreviewWheelZooms(bool zooms)
{
    SetValueAt(root_, kPreviewWheel, zooms ? QStringLiteral("zoom") : QStringLiteral("turn_page"));
}

bool Settings::GetPreviewClickToTurn() const
{
    return ValidValue(root_, kPreviewClickToTurn).toBool();
}

void Settings::SetPreviewClickToTurn(bool turn)
{
    SetValueAt(root_, kPreviewClickToTurn, turn);
}

ClickLayout Settings::GetPreviewClickLayout() const
{
    if (!GetPreviewClickToTurn()) {
        return ClickLayout::None;
    }
    const QString name = ValidValue(root_, kPreviewClickLayout).toString();
    for (const auto& [layout, layout_name] : kClickLayoutNames) {
        if (name == QLatin1String(layout_name)) {
            return layout;
        }
    }
    return ClickLayout::ByReadingDirection;
}

void Settings::SetPreviewClickLayout(ClickLayout layout)
{
    SetPreviewClickToTurn(layout != ClickLayout::None);
    for (const auto& [each, name] : kClickLayoutNames) {
        if (each == layout) {
            SetValueAt(root_, kPreviewClickLayout, QLatin1String(name));
        }
    }
}

std::optional<KeyAction> Settings::GetMouseAction(KeyContext mode, MouseInput input) const
{
    const MouseKey* key = FindMouseKey(mode, input);
    if (key == nullptr) {
        return std::nullopt;
    }
    // "none" and "context_menu" name no action.
    return KeyActionFromName(ValidValue(root_, QString::fromLatin1(key->path)).toString());
}

void Settings::SetMouseAction(KeyContext mode, MouseInput input, std::optional<KeyAction> action)
{
    const MouseKey* key = FindMouseKey(mode, input);
    if (key == nullptr) {
        return;
    }
    QJsonValue value = NoActionValue(input);
    if (action.has_value()) {
        value = IsMouseActionOf(mode, *action) ? QJsonValue(KeyActionName(*action))
                                               : QJsonValue(QLatin1String(key->default_value));
    }
    SetValueAt(root_, QString::fromLatin1(key->path), value);
}

int Settings::GetMaxImageMegapixels() const
{
    return ValidValue(root_, kMaxImageMegapixels).toInt();
}

void Settings::SetMaxImageMegapixels(int megapixels)
{
    SetValueAt(root_, kMaxImageMegapixels,
               std::clamp(megapixels, kSmallestMaxImageMegapixels, kLargestMaxImageMegapixels));
}

int Settings::GetThreadCount() const
{
    return ValidValue(root_, kThreadCount).toInt();
}

void Settings::SetThreadCount(int count)
{
    SetValueAt(root_, kThreadCount, std::clamp(count, 0, kLargestThreadCount));
}

int Settings::GetReadThreadCount() const
{
    return ValidValue(root_, kReadThreadCount).toInt();
}

void Settings::SetReadThreadCount(int count)
{
    SetValueAt(root_, kReadThreadCount, std::clamp(count, 1, kLargestReadThreadCount));
}

int Settings::GetDecodeMemoryLimitMb() const
{
    return ValidValue(root_, kDecodeMemoryLimit).toInt();
}

void Settings::SetDecodeMemoryLimitMb(int megabytes)
{
    SetValueAt(root_, kDecodeMemoryLimit,
               std::clamp(megabytes, kSmallestDecodeMemoryLimit, kLargestDecodeMemoryLimit));
}

int Settings::GetThumbnailMemoryLimitMb() const
{
    return ValidValue(root_, kThumbnailMemoryLimit).toInt();
}

void Settings::SetThumbnailMemoryLimitMb(int megabytes)
{
    SetValueAt(root_, kThumbnailMemoryLimit,
               std::clamp(megabytes, kSmallestMemoryLimit, kLargestMemoryLimit));
}

int Settings::GetPageMemoryLimitMb() const
{
    return ValidValue(root_, kPageMemoryLimit).toInt();
}

void Settings::SetPageMemoryLimitMb(int megabytes)
{
    SetValueAt(root_, kPageMemoryLimit,
               std::clamp(megabytes, kSmallestMemoryLimit, kLargestMemoryLimit));
}

int Settings::GetArchiveMemoryLimitMb() const
{
    return ValidValue(root_, kArchiveMemoryLimit).toInt();
}

void Settings::SetArchiveMemoryLimitMb(int megabytes)
{
    SetValueAt(root_, kArchiveMemoryLimit,
               std::clamp(megabytes, kSmallestMemoryLimit, kLargestMemoryLimit));
}

int Settings::GetPreloadPages() const
{
    return ValidValue(root_, kPreloadPages).toInt();
}

void Settings::SetPreloadPages(int pages)
{
    SetValueAt(root_, kPreloadPages, std::clamp(pages, 0, kLargestPreloadPages));
}

bool Settings::GetDetectFilenameEncoding() const
{
    return ValidValue(root_, kDetectFilenameEncoding).toBool();
}

void Settings::SetDetectFilenameEncoding(bool detect)
{
    SetValueAt(root_, kDetectFilenameEncoding, detect);
}

FilenameDecoder::Encoding Settings::GetFallbackFilenameEncoding() const
{
    return FilenameDecoder::FromName(ValidValue(root_, kFallbackFilenameEncoding).toString())
        .value_or(FilenameDecoder::Encoding::ShiftJis);
}

void Settings::SetFallbackFilenameEncoding(FilenameDecoder::Encoding encoding)
{
    if (encoding == FilenameDecoder::Encoding::Utf8) {
        encoding = FilenameDecoder::Encoding::ShiftJis;
    }
    SetValueAt(root_, kFallbackFilenameEncoding, FilenameDecoder::NameOf(encoding));
}

bool Settings::GetConfirmMoveToTrash() const
{
    return ValidValue(root_, kConfirmMoveToTrash).toBool();
}

void Settings::SetConfirmMoveToTrash(bool confirm)
{
    SetValueAt(root_, kConfirmMoveToTrash, confirm);
}

bool Settings::GetUseTrash() const
{
    return ValidValue(root_, kUseTrash).toBool();
}

void Settings::SetUseTrash(bool use)
{
    SetValueAt(root_, kUseTrash, use);
}

QList<ExternalProgram> Settings::GetExternalPrograms() const
{
    QList<ExternalProgram> programs;
    for (const QJsonValue& value : ValidValue(root_, kExternalPrograms).toArray()) {
        const QJsonObject object = value.toObject();
        ExternalProgram program;
        program.path = object.value(QStringLiteral("path")).toString().trimmed();
        program.name = object.value(QStringLiteral("name")).toString().trimmed();
        if (program.name.isEmpty()) {
            program.name = ProgramName(program.path);
        }
        programs << program;
    }
    return programs;
}

void Settings::SetExternalPrograms(const QList<ExternalProgram>& programs)
{
    QJsonArray list;
    for (const ExternalProgram& program : programs) {
        list.append(QJsonObject{{QStringLiteral("name"), program.name},
                                {QStringLiteral("path"), program.path}});
    }
    SetValueAt(root_, kExternalPrograms, list);
    SetValueAt(root_, kExternalProgram,
               programs.isEmpty() ? QString() : programs.constFirst().path);
}

QJsonObject Settings::GetKeyboardShortcuts() const
{
    return ValidValue(root_, kKeyboardShortcuts).toObject();
}

QString Settings::GetText(const QString& key) const
{
    const QJsonValue value = ValueAt(root_, key);
    switch (value.type()) {
        case QJsonValue::String:
            return value.toString();
        case QJsonValue::Bool:
            return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
        case QJsonValue::Double:
            return QString::number(value.toDouble());
        case QJsonValue::Object:
            return QString::fromUtf8(
                QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
        case QJsonValue::Array:
            return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
        default:
            return {};
    }
}

void Settings::SetKeyboardShortcuts(const QJsonObject& shortcuts)
{
    SetValueAt(root_, kKeyboardShortcuts, shortcuts);
}

}  // namespace tsuzuku
