#pragma once

#include <optional>

namespace tsuzuku {

class Settings;

// The performance presets (docs/milestones/M32-performance-settings.md,
// 待確認問題 2): each a set of fixed values, not worked out from the computer
// (the memory budgets stay as the settings give them, M18.5). Standard is the
// defaults. Not kept in the settings: the preset is the one the values match,
// Custom when none does, so that an older version and a changed value both
// leave nothing to undo.
enum class PerformancePreset {
    SaveMemory,
    Standard,
    HighPerformance,
    Custom,
};

// What a preset sets. The image size limit is not one of them: it decides
// which images open at all.
struct PerformanceValues {
    int thumbnail_memory_mb = 0;       // cache.thumbnail_memory_limit_mb
    int page_memory_mb = 0;            // cache.memory_limit_mb
    int archive_memory_mb = 0;         // cache.archive_memory_limit_mb
    int decode_memory_mb = 0;          // performance.decode_memory_limit_mb
    int preload_pages = 0;             // cache.preload_pages
    int read_threads = 0;              // performance.read_thread_count
    int decode_threads = 0;            // performance.thread_count; 0: automatic
    int animation_frames_at_once = 0;  // viewer.preview_mode.animation_frames_at_once; 0: automatic

    friend bool operator==(const PerformanceValues&, const PerformanceValues&) = default;
};

// A preset's values; none for Custom.
std::optional<PerformanceValues> ValuesOf(PerformancePreset preset);
// The values the settings have.
PerformanceValues ValuesOf(const Settings& settings);
void SetValues(Settings& settings, const PerformanceValues& values);
// The preset whose values the settings have; Custom when none.
PerformancePreset PresetOf(const Settings& settings);

}  // namespace tsuzuku
