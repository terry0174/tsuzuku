#pragma once

#include <optional>

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include "archive/FilenameDecoder.h"
#include "core/AtLastPage.h"
#include "core/AutoRotation.h"
#include "core/DisplayMode.h"
#include "core/DoublePageAnimation.h"
#include "core/ExternalProgram.h"
#include "core/Interpolation.h"
#include "core/KeyAction.h"
#include "core/MouseInput.h"
#include "core/PageBackground.h"
#include "core/ReadingDirection.h"
#include "core/SearchOptions.h"
#include "core/Startup.h"
#include "core/ThemePreference.h"
#include "core/ViewMode.h"
#include "core/WindowLayout.h"
#include "diagnostics/LogLevel.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

// The settings in settings.json (docs/project_plan.md, 設定項目).
//
// The whole JSON document is kept, so keys this version does not know, written
// by an older or newer version, survive a save. Each known key is checked when
// loading; a missing or invalid value falls back to its default. The setters
// keep the values valid: numbers out of range are clamped to it. Only the keys
// in use have accessors so far; later milestones add the rest.
class Settings {
public:
    // What Load() found. The caller reports it: at startup the logger is not
    // running yet when the settings are loaded.
    struct LoadResult {
        bool file_existed = false;
        QString backup_file;   // where an unreadable file was moved; empty if none
        QStringList warnings;  // problems found, in English (for the log)
    };

    // What Load() does with a file that cannot be parsed.
    enum class Invalid {
        MoveAside,  // renamed to settings.json.bad-<date>-<time>
        // Left as it is, and saving refused: for a start that only says that
        // the running program does not respond (M24), whose file it is.
        Keep,
    };

    explicit Settings(QString file_path);

    // Reads the file. A missing file means all defaults. A file that cannot be
    // parsed is renamed to settings.json.bad-<date>-<time> (or kept, as
    // invalid says) and the defaults are used.
    LoadResult Load(Invalid invalid = Invalid::MoveAside);

    // Writes every known key and the unknown ones atomically (QSaveFile), creating
    // the folder if needed. Refused before Load(), and after a file could not be
    // read or moved aside, so that the file is not replaced.
    bool Save(QString* error = nullptr);
    // Save() refuses: the file could not be read or moved aside (Load()).
    bool IsSaveRefused() const { return save_refused_; }

    QString GetFilePath() const { return file_path_; }

    // ui.language: "system" (the default: the system's language, resolved
    // by EffectiveUiLanguage()), "en", "zh-TW" or "zh-CN"
    QString GetLanguage() const;
    void SetLanguage(const QString& language);

    // ui.window_geometry: QWidget::saveGeometry() data, empty by default
    QByteArray GetWindowGeometry() const;
    void SetWindowGeometry(const QByteArray& geometry);

    // diagnostics.log_level: "debug", "info" (default) or "warning"
    LogLevel GetLogLevel() const;
    void SetLogLevel(LogLevel level);

    // diagnostics.max_log_files: 1-100, default 10
    int GetMaxLogFiles() const;
    void SetMaxLogFiles(int count);

    // diagnostics.show_debug_overlay: the debug overlay of the preview mode
    // (F12, docs/milestones/M8-cache-and-timing.md), default false
    bool GetShowDebugOverlay() const;
    void SetShowDebugOverlay(bool show);

    // diagnostics.write_crash_dump: a minidump in the log folder when the
    // program crashes (Windows; docs/milestones/M10-progress-diagnostics.md),
    // on unless set.
    bool GetWriteCrashDump() const;
    void SetWriteCrashDump(bool write);

    // ui.font_size: the size of the whole UI in points, 8-32; 0 (the
    // default) keeps the system's size. Setting 0 or less returns to it.
    int GetFontSize() const;
    void SetFontSize(int point_size);

    // ui.theme: "dark" (default), "light" or "system" (follows the operating
    // system)
    ThemePreference GetTheme() const;
    void SetTheme(ThemePreference theme);

    // viewer.sort: key "name" (default), "modified" or "size"; descending
    SortOptions GetSortOptions() const;
    void SetSortOptions(const SortOptions& sort);

    // viewer.last_location: where the program was when it closed (host and
    // inner apart); an empty host when there is none
    VfsPath GetLastLocation() const;
    void SetLastLocation(const VfsPath& location);
    // viewer.last_location's mode ("thumbnail", the default, "preview" or
    // "reading"), page_name, page_index (from 0) and selected: how it was
    // shown (docs/milestones/M30-startup-history.md, 設計重點 1.2)
    LastView GetLastView() const;
    void SetLastView(const LastView& view);
    // viewer.startup: "welcome", "last_folder" (the default, as before) or
    // "last_location" (設計重點 1.1)
    StartupOpen GetStartupOpen() const;
    void SetStartupOpen(StartupOpen open);

    // viewer.thumbnail_mode.thumbnail_size: 64-512 logical pixels, default 200
    // (the steps are in SettingSteps.h; values between them are valid too)
    int GetThumbnailSize() const;
    void SetThumbnailSize(int size);

    // ui.show_bookmarks_bar: the bookmarks bar below the toolbar
    // (docs/milestones/M18-bookmarks.md), default false (M18-08)
    bool GetShowBookmarksBar() const;
    void SetShowBookmarksBar(bool show);

    // viewer.thumbnail_mode.show_filenames: the names under the thumbnails,
    // default true
    bool GetShowFilenames() const;
    void SetShowFilenames(bool show);

    // viewer.thumbnail_mode.filename_font_size: the size of the names under
    // the thumbnails in points, 8-32; 0 (the default): the interface's
    // (ui.font_size). The setter clamps like SetFontSize().
    int GetFilenameFontSize() const;
    void SetFilenameFontSize(int point_size);

    // viewer.preview_mode.slider_thumbnails: the thumbnails of the page the
    // page slider is dragged to and the pages around it, default true
    bool GetSliderThumbnails() const;
    void SetSliderThumbnails(bool show);

    // ui.layout.top_bar, ui.layout.bottom_bar, ui.layout.left_bar: how each
    // bar shows in the preview and the reading modes (docs/milestones/
    // M28-layout.md, 設計重點 1; the thumbnail mode's always), "show" or
    // "auto_hide" (taking no room, floating over the pages when the mouse is
    // at its place). Shown by default, the left one auto-hidden
    // (docs/milestones/M28.5-left-bar.md, 設計重點 2.4). Load() takes 1.3.0's
    // auto-hiding of the two modes over once (M28's 設計重點 2).
    BarMode GetBarMode(LayoutBar bar) const;
    void SetBarMode(LayoutBar bar, BarMode mode);

    // The left bar's panel (docs/milestones/M28.5-left-bar.md, 設計重點
    // 3.11). ui.left_panel.pinned: whether it closes by itself, default
    // false. ui.left_panel.open: the panel open while pinned, opened again at
    // the start, "folder_tree" or "" (none, the default). ui.left_panel.width:
    // its width in pixels; 0, the default, by the interface's font. The
    // setter clamps it to 0 and kLargestLeftPanelWidth.
    static constexpr int kLargestLeftPanelWidth = 10000;
    bool GetLeftPanelPinned() const;
    void SetLeftPanelPinned(bool pinned);
    LeftPanel GetOpenLeftPanel() const;
    void SetOpenLeftPanel(LeftPanel panel);
    int GetLeftPanelWidth() const;
    void SetLeftPanelWidth(int width);

    // viewer.preview_mode.display_mode: how the preview mode shows a page,
    // "original_size", "fit_width", "fit_height", "fit_window" (the default)
    // or "custom_scale" (at GetPreviewCustomScale(), M14)
    DisplayMode GetPreviewDisplayMode() const;
    void SetPreviewDisplayMode(DisplayMode mode);

    // viewer.preview_mode.at_last_page: what turning on from the last page
    // does, "next_folder" (the default), "first_page" or "stay"
    AtLastPage GetAtLastPage() const;
    void SetAtLastPage(AtLastPage at_last_page);
    // viewer.preview_mode.previous_folder_page: where turning back from the
    // first page opens the previous folder (M27-01), "first_page" (the
    // default) or "last_page"; only when at_last_page is "next_folder"
    PreviousFolderPage GetPreviousFolderPage() const;
    void SetPreviousFolderPage(PreviousFolderPage page);

    // viewer.preview_mode.interpolation: how the preview mode scales its
    // pages, "auto" (the default), "nearest", "bilinear", "bicubic" or
    // "lanczos"
    Interpolation GetPreviewInterpolation() const;
    void SetPreviewInterpolation(Interpolation interpolation);

    // viewer.preview_mode.animation_autoplay, animation_loop: whether
    // animations play when shown, and play on after their last frame
    // whatever the file says (else they end on it); both default true.
    // animation_speed: how fast they play, one of kAnimationSpeeds, default 1
    // (docs/milestones/M12-animation.md).
    bool GetPreviewAnimationAutoplay() const;
    void SetPreviewAnimationAutoplay(bool autoplay);
    bool GetPreviewAnimationLoop() const;
    void SetPreviewAnimationLoop(bool loop);
    double GetPreviewAnimationSpeed() const;
    void SetPreviewAnimationSpeed(double speed);
    // viewer.preview_mode.animation_frames_at_once: how many frames are
    // decoded at once when each can be decoded on its own (WebP of whole
    // frames), 0 (the default) for as many as the processors allow
    // (AnimationPlayer::FramesAtOnceFor()), up to 8 (M12-06).
    int GetPreviewAnimationFramesAtOnce() const;
    void SetPreviewAnimationFramesAtOnce(int count);
    // viewer.preview_mode.animation_too_slow: "stop" (the default): an
    // animation decoded while it plays whose frames decode slower than they
    // play does not play by itself, with a notice; "play": it does, waiting
    // for its frames (M12-08).
    bool GetPreviewAnimationStopWhenTooSlow() const;
    void SetPreviewAnimationStopWhenTooSlow(bool stop);
    // viewer.preview_mode.animation_double_page: what the double page does
    // when both pages of a spread are animations, "play_both" (the default),
    // "in_order" or "single" (M13)
    DoublePageAnimation GetPreviewAnimationDoublePage() const;
    void SetPreviewAnimationDoublePage(DoublePageAnimation animation);

    // viewer.reading_direction: which way the pages go, "right_to_left" (the
    // default) or "left_to_right"; the order of the content, not of the keys
    ReadingDirection GetReadingDirection() const;
    void SetReadingDirection(ReadingDirection direction);
    // viewer.arrow_keys: which way the preview mode's → and ← turn the pages,
    // "right_next" (the default), "left_next" or "by_reading_direction"
    // (ArrowKeyTurn; M26.5)
    ArrowKeyTurn GetArrowKeyTurn() const;
    void SetArrowKeyTurn(ArrowKeyTurn turn);
    // viewer.shrink_only: the fitting display modes of the preview mode and
    // the reading mode's width in percent show a page at most at its
    // original size, a smaller one at it (M27); default false
    bool GetShrinkOnly() const;
    void SetShrinkOnly(bool shrink_only);
    // viewer.background: the colour beside and under the pages of the
    // preview and reading modes (M27), "theme" (the default), "black",
    // "white", "gray", or a colour of the user's as "#rrggbb" (written in
    // lower case, read in either)
    PageBackground GetPageBackground() const;
    void SetPageBackground(const PageBackground& background);
    // viewer.preview_mode.auto_rotate: which way the preview mode turns a
    // page wider than high, shown alone, in a view higher than wide (M27),
    // "none" (the default), "clockwise" or "counterclockwise"
    AutoRotation GetAutoRotation() const;
    void SetAutoRotation(AutoRotation rotation);

    // viewer.double_page.enabled: whether the preview mode shows two pages
    // side by side (D), default false. first_page_single, wide_page_single:
    // whether the first page and a wide page (a spread) are shown alone, both
    // default true (docs/milestones/M13-double-page.md). wide_page_ratio: a
    // page is wide when its width ÷ height is above it (M27), 1.00-2.00 to
    // two decimals, default 1.00 (wider than high); a number out of the
    // range, also one in the file, is taken as the nearest bound (設計重點
    // 4); the setter rounds to two decimals.
    bool GetDoublePage() const;
    void SetDoublePage(bool enabled);
    bool GetDoublePageFirstPageSingle() const;
    void SetDoublePageFirstPageSingle(bool single);
    bool GetDoublePageWidePageSingle() const;
    void SetDoublePageWidePageSingle(bool single);
    double GetDoublePageWidePageRatio() const;
    void SetDoublePageWidePageRatio(double ratio);

    // viewer.preview_mode.custom_scale: the scale of the display mode
    // "custom_scale" in percent, 10-800, default 100 (M14, M12-R2). The
    // setter clamps.
    int GetPreviewCustomScale() const;
    void SetPreviewCustomScale(int percent);

    // viewer.reading_mode (docs/milestones/M14-reading-mode.md):
    // max_width_percent: the pages' width in percent of the width that fits,
    // 20-400 (M14-01: 100 before), default 100; max_width_px: the width that
    // fits no wider than this many pixels, 100 to 20000, 0 (the default) for
    // no limit; page_gap: the pixels between two
    // pages, 0-100, default 0. The setters clamp (a width of 0 or below is no
    // limit).
    int GetReadingWidthPercent() const;
    void SetReadingWidthPercent(int percent);
    // width_mode: "original_size" shows each page as large as it is, in place
    // of the percent; "fit_width" (the default) the percent (M14-01).
    bool GetReadingOriginalSize() const;
    void SetReadingOriginalSize(bool original);
    int GetReadingMaxWidth() const;
    void SetReadingMaxWidth(int pixels);
    int GetReadingPageGap() const;
    void SetReadingPageGap(int pixels);
    // smooth_scrolling: scrolling glides to where it goes, default true
    bool GetReadingSmoothScrolling() const;
    void SetReadingSmoothScrolling(bool smooth);
    // viewer.open_image_mode: an image opened (a double click or Enter in
    // the thumbnail mode, the command line, dropped, Open File) shows in
    // the preview mode (the default) or the reading mode; the thumbnails
    // are taken for the preview mode (M14-08).
    ViewMode GetOpenImageMode() const;
    void SetOpenImageMode(ViewMode mode);
    // viewer.open_folder_mode: a folder (or an archive) opened that has
    // images shows its first one in this mode: the thumbnails, the preview
    // (the default) or the reading mode; one without images, the thumbnails
    // (M14-07).
    ViewMode GetOpenFolderMode() const;
    void SetOpenFolderMode(ViewMode mode);
    // viewer.search: subfolders (default false), kind ("all", the default,
    // "images" or "folders_and_archives") and exclude_folders_without_images
    // (default false), the search bar's conditions (docs/milestones/
    // M29-search-covers-sort.md, 設計重點 2.1, M29-01)
    SearchOptions GetSearchOptions() const;
    void SetSearchOptions(const SearchOptions& options);
    // viewer.search.show_conditions: the search bar's conditions shown under
    // the field (its ⋯ button); default false (M29-01)
    bool GetShowSearchConditions() const;
    void SetShowSearchConditions(bool show);
    // viewer.search.levels: how far below the location a search of the
    // subfolders goes, 1 to 20, default 5 (設計重點 2.3)
    int GetSearchLevels() const;
    void SetSearchLevels(int levels);
    // viewer.search.group_by_folder (default true) and group_descending
    // (default false): the results of a search of the subfolders grouped
    // by folder, the groups in the reverse order (設計重點 2.5)
    SearchGrouping GetSearchGrouping() const;
    void SetSearchGrouping(const SearchGrouping& grouping);
    // viewer.reading_history.max_entries: how many books the reading history
    // keeps, 10 to 1000, default 200 (docs/milestones/M30-startup-history.md,
    // 設計重點 3.1)
    int GetReadingHistoryLimit() const;
    void SetReadingHistoryLimit(int entries);
    // viewer.show_hidden_items: the hidden files and folders listed too, in
    // the thumbnails, the folder tree and the pages, drawn faint; default
    // false (docs/milestones/M29-search-covers-sort.md, 設計重點 6).
    bool GetShowHiddenItems() const;
    void SetShowHiddenItems(bool show);

    // mouse.preview_wheel: what the wheel does in the preview mode,
    // "turn_page" (the default) or "zoom"; Ctrl+wheel does the other
    bool GetPreviewWheelZooms() const;
    void SetPreviewWheelZooms(bool zooms);

    // mouse.preview_click_to_turn: whether a click on the page turns pages,
    // default true (since 1.0; the halves are GetPreviewClickLayout()'s)
    bool GetPreviewClickToTurn() const;
    void SetPreviewClickToTurn(bool turn);

    // mouse.preview_click_layout with mouse.preview_click_to_turn (M26): how
    // a click turns pages in the preview mode, default by the reading
    // direction (M26-05). ClickLayout::None sets 1.0's switch off and keeps
    // the layout for when it is on again, in 1.0.x too; the others set both.
    ClickLayout GetPreviewClickLayout() const;
    void SetPreviewClickLayout(ClickLayout layout);

    // mouse.<mode>_<input> (M26), for the preview and the reading mode
    // (KeyContext::PreviewMode, ReadingMode): the action of a mouse input, one
    // of the mode or a global one (docs/project_plan.md, 滑鼠操作). nullopt is
    // none, and for the right button the context menu: it has no none. An
    // action of another mode is set as the default, as loading would read it;
    // other contexts have nothing.
    std::optional<KeyAction> GetMouseAction(KeyContext mode, MouseInput input) const;
    void SetMouseAction(KeyContext mode, MouseInput input, std::optional<KeyAction> action);

    // performance.max_image_megapixels: images with more pixels (in millions)
    // are not decoded; 10-1000, default 100 (about 10,000 x 10,000, 400 MB
    // decoded)
    int GetMaxImageMegapixels() const;
    void SetMaxImageMegapixels(int megapixels);

    // performance.thread_count: the threads that decode images, 1-64; 0 (the
    // default) for one per processor
    int GetThreadCount() const;
    void SetThreadCount(int count);

    // performance.read_thread_count: the threads that read the files, in
    // order, 1-8, default 2 (fewer is faster on a hard disk)
    int GetReadThreadCount() const;
    void SetReadThreadCount(int count);

    // performance.decode_memory_limit_mb: how much memory the images being
    // decoded and the files waiting to be decoded may take together
    // (docs/milestones/M18.5-memory.md, 解碼的記憶體預算), 64-1024 MB,
    // default 128; an image larger than that decodes alone
    int GetDecodeMemoryLimitMb() const;
    void SetDecodeMemoryLimitMb(int megabytes);

    // cache.thumbnail_memory_limit_mb: how much memory the thumbnails kept in
    // memory may take, 64-4096 MB, default 128 (256 until M8)
    int GetThumbnailMemoryLimitMb() const;
    void SetThumbnailMemoryLimitMb(int megabytes);

    // cache.memory_limit_mb: how much memory the pages of the preview mode
    // kept in memory may take (the page cache, docs/milestones/
    // M8-cache-and-timing.md), 64-4096 MB, default 256
    int GetPageMemoryLimitMb() const;
    void SetPageMemoryLimitMb(int megabytes);

    // cache.archive_memory_limit_mb: how much memory what solid archives
    // decompressed on the way may take (the ArchiveDataCache, docs/
    // milestones/M17-rar-7z.md, solid 壓縮檔; configurable since
    // M18.5-memory.md), 64-4096 MB, default 256
    int GetArchiveMemoryLimitMb() const;
    void SetArchiveMemoryLimitMb(int megabytes);

    // cache.preload_pages: the pages preloaded on each side of the page
    // shown, 0-10, default 3; 0 for none
    int GetPreloadPages() const;
    void SetPreloadPages(int pages);

    // archive.detect_filename_encoding: whether the names in an archive that
    // are not UTF-8 are taken as Shift-JIS, Big5 or GBK as they suggest,
    // default true (docs/project_plan.md, 檔名編碼)
    bool GetDetectFilenameEncoding() const;
    void SetDetectFilenameEncoding(bool detect);

    // archive.fallback_filename_encoding: "cp932" (Shift-JIS), "cp950"
    // (Big5), "cp936" (GBK) or "cp949" (EUC-KR); a new file's by the
    // system's language (FallbackEncodingForSystem(), M33). Preferred when
    // detection cannot tell, always used without it. Utf8 is not a choice:
    // set as Shift-JIS.
    FilenameDecoder::Encoding GetFallbackFilenameEncoding() const;
    void SetFallbackFilenameEncoding(FilenameDecoder::Encoding encoding);

    // file_operations.confirm_move_to_trash: ask before moving items to the
    // trash, default true (deleting for good always asks)
    bool GetConfirmMoveToTrash() const;
    void SetConfirmMoveToTrash(bool confirm);

    // file_operations.use_trash: deleting moves the items to the trash
    // (default); false deletes them for good
    bool GetUseTrash() const;
    void SetUseTrash(bool use);

    // file_operations.external_programs: the programs to open files with, in
    // order, each an object with its name and its path (docs/milestones/
    // M30-startup-history.md, 設計重點 4): the first is the one "Open with
    // External Program" starts; with none (the default), the program the
    // system associates with the file. A program without a name is named by
    // its file. Without the list (1.5.0's settings), the one program of
    // file_operations.external_program is its first; that key is written
    // with the list's first (or empty), for 1.5.0 to start it.
    QList<ExternalProgram> GetExternalPrograms() const;
    void SetExternalPrograms(const QList<ExternalProgram>& programs);

    // keyboard_shortcuts: the shortcuts the user changed, by context and
    // action; KeyboardShortcutManager checks the entries
    QJsonObject GetKeyboardShortcuts() const;
    void SetKeyboardShortcuts(const QJsonObject& shortcuts);

    // The value of a setting (its path, e.g. "ui.theme") as settings.json
    // has it, as text: the log of a change says what the file says, not the
    // words of the interface (M15, 待處理清單 M11-R1). Empty for none.
    QString GetText(const QString& key) const;

private:
    QString file_path_;
    QJsonObject root_;
    bool save_refused_ = false;
    bool loaded_ = false;  // Save() before Load() would replace the file with defaults
};

}  // namespace tsuzuku
