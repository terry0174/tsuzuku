#include "core/PerformancePreset.h"

#include "core/Settings.h"

namespace tsuzuku {

std::optional<PerformanceValues> ValuesOf(PerformancePreset preset)
{
    // docs/milestones/M32-performance-settings.md, 待確認問題 2 的 (2). The
    // decoding threads automatic in each: a thread takes little memory, the
    // images decoded at once are what the budget limits.
    switch (preset) {
        case PerformancePreset::SaveMemory:
            return PerformanceValues{64, 128, 128, 64, 1, 1, 0, 1};
        case PerformancePreset::Standard:
            return ValuesOf(Settings{QString()});  // never loaded: every value is the default
        case PerformancePreset::HighPerformance:
            return PerformanceValues{512, 1024, 512, 256, 6, 4, 0, 0};
        case PerformancePreset::Custom:
            break;
    }
    return std::nullopt;
}

PerformanceValues ValuesOf(const Settings& settings)
{
    return PerformanceValues{
        settings.GetThumbnailMemoryLimitMb(),
        settings.GetPageMemoryLimitMb(),
        settings.GetArchiveMemoryLimitMb(),
        settings.GetDecodeMemoryLimitMb(),
        settings.GetPreloadPages(),
        settings.GetReadThreadCount(),
        settings.GetThreadCount(),
        settings.GetPreviewAnimationFramesAtOnce(),
    };
}

void SetValues(Settings& settings, const PerformanceValues& values)
{
    settings.SetThumbnailMemoryLimitMb(values.thumbnail_memory_mb);
    settings.SetPageMemoryLimitMb(values.page_memory_mb);
    settings.SetArchiveMemoryLimitMb(values.archive_memory_mb);
    settings.SetDecodeMemoryLimitMb(values.decode_memory_mb);
    settings.SetPreloadPages(values.preload_pages);
    settings.SetReadThreadCount(values.read_threads);
    settings.SetThreadCount(values.decode_threads);
    settings.SetPreviewAnimationFramesAtOnce(values.animation_frames_at_once);
}

PerformancePreset PresetOf(const Settings& settings)
{
    const PerformanceValues values = ValuesOf(settings);
    for (const PerformancePreset preset :
         {PerformancePreset::SaveMemory, PerformancePreset::Standard,
          PerformancePreset::HighPerformance}) {
        if (ValuesOf(preset) == values) {
            return preset;
        }
    }
    return PerformancePreset::Custom;
}

}  // namespace tsuzuku
