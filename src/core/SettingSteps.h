#pragma once

#include <array>
#include <span>

namespace tsuzuku {

// The steps that the numeric settings take in the sliders of the settings
// dialog and, for the thumbnail size, with Ctrl+=, Ctrl+- and Ctrl+wheel
// (docs/milestones/M6-thumbnail-mode.md, 設定介面). Each list is in ascending
// order, holds the setting's default, and every step is a valid value of the
// setting. Values between the steps stay valid in settings.json.

// viewer.thumbnail_mode.thumbnail_size, in logical pixels
inline constexpr std::array kThumbnailSizeSteps{64, 80, 96, 128, 160, 200, 256, 320, 400, 512};
// performance.read_thread_count
inline constexpr std::array kReadThreadCountSteps{1, 2, 3, 4, 5, 6, 7, 8};
// performance.thread_count; 0 is automatic (one per processor)
inline constexpr std::array kThreadCountSteps{0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64};
// cache.thumbnail_memory_limit_mb
inline constexpr std::array kThumbnailMemoryLimitMbSteps{64, 128, 256, 512, 1024, 2048, 4096};
// cache.memory_limit_mb: the same, and 3072 (M12-06)
inline constexpr std::array kPageMemoryLimitMbSteps{64, 128, 256, 512, 1024, 2048, 3072, 4096};
// cache.archive_memory_limit_mb: the page cache's (M18.5)
inline constexpr std::array kArchiveMemoryLimitMbSteps = kPageMemoryLimitMbSteps;
// viewer.preview_mode.animation_frames_at_once; 0 is automatic (M12-06)
inline constexpr std::array kAnimationFramesAtOnceSteps{0, 1, 2, 3, 4, 6, 8};
// cache.preload_pages; 0 is none
inline constexpr std::array kPreloadPagesSteps{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
// performance.decode_memory_limit_mb (M18.5)
inline constexpr std::array kDecodeMemoryLimitMbSteps{64, 128, 256, 512, 1024};
// performance.max_image_megapixels
inline constexpr std::array kMaxImageMegapixelsSteps{10, 20, 50, 100, 200, 500, 1000};
// diagnostics.max_log_files
inline constexpr std::array kMaxLogFilesSteps{1, 2, 5, 10, 20, 50, 100};
// viewer.search.levels (M29)
inline constexpr std::array kSearchLevelsSteps{1, 2, 3, 4, 5, 6, 8, 10, 15, 20};
// viewer.reading_history.max_entries (M30)
inline constexpr std::array kReadingHistoryLimitSteps{10, 20, 50, 100, 200, 500, 1000};

// The smallest step larger than value; the largest step when there is none.
// steps must not be empty.
int NextStep(std::span<const int> steps, int value);

// The largest step smaller than value; the smallest step when there is none.
int PreviousStep(std::span<const int> steps, int value);

// The index of the step nearest to value: where a slider shows a value that
// is not a step. The lower step when value is halfway.
int NearestStepIndex(std::span<const int> steps, int value);

}  // namespace tsuzuku
