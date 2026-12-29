#include <QTest>

#include <algorithm>
#include <optional>
#include <span>

#include "core/MemoryEstimate.h"
#include "core/PerformancePreset.h"
#include "core/SettingSteps.h"
#include "core/Settings.h"

namespace tsuzuku {

namespace {

constexpr PerformancePreset kPresets[] = {
    PerformancePreset::SaveMemory,
    PerformancePreset::Standard,
    PerformancePreset::HighPerformance,
};

bool IsStep(std::span<const int> steps, int value)
{
    return std::find(steps.begin(), steps.end(), value) != steps.end();
}

}  // namespace

// The performance presets (docs/milestones/M32-performance-settings.md,
// 待確認問題 2).
class TestPerformancePreset : public QObject {
    Q_OBJECT

private slots:
    void valuesOf_presets_theTableOfThePlan();
    void valuesOf_standard_isTheDefaults();
    void valuesOf_custom_hasNone();
    void valuesOf_presets_stepsOfTheirSettings();
    void valuesOf_presets_moreMemoryUsedInTheirOrder();
    void setValues_values_eachSettingWritten();
    void presetOf_defaults_isStandard();
    void presetOf_valuesOfAPreset_isThatPreset();
    void presetOf_oneValueChanged_isCustom();
};

void TestPerformancePreset::valuesOf_presets_theTableOfThePlan()
{
    // 待確認問題 2 的 (2), the owner 2026-12-30: thumbnails, pages, solid
    // archives, decoding (MB); pages preloaded, reading threads, decoding
    // threads and frames at once (0: automatic).
    QCOMPARE(ValuesOf(PerformancePreset::SaveMemory),
             std::optional(PerformanceValues{64, 128, 128, 64, 1, 1, 0, 1}));
    QCOMPARE(ValuesOf(PerformancePreset::Standard),
             std::optional(PerformanceValues{128, 256, 256, 128, 3, 2, 0, 0}));
    QCOMPARE(ValuesOf(PerformancePreset::HighPerformance),
             std::optional(PerformanceValues{512, 1024, 512, 256, 6, 4, 0, 0}));
}

void TestPerformancePreset::valuesOf_standard_isTheDefaults()
{
    // Those who never changed these settings get the same values after
    // upgrading (待確認問題 2 的 (4)).
    const Settings defaults{QString()};  // never loaded: every value is the default
    QCOMPARE(ValuesOf(PerformancePreset::Standard), std::optional(ValuesOf(defaults)));
}

void TestPerformancePreset::valuesOf_custom_hasNone()
{
    QCOMPARE(ValuesOf(PerformancePreset::Custom), std::nullopt);
}

void TestPerformancePreset::valuesOf_presets_stepsOfTheirSettings()
{
    // The sliders show each exactly, not the nearest step.
    for (const PerformancePreset preset : kPresets) {
        // Checked first: an empty one would stop a Debug build at an assert.
        const std::optional<PerformanceValues> found = ValuesOf(preset);
        QVERIFY(found.has_value());
        const PerformanceValues& values = *found;
        QVERIFY(IsStep(kThumbnailMemoryLimitMbSteps, values.thumbnail_memory_mb));
        QVERIFY(IsStep(kPageMemoryLimitMbSteps, values.page_memory_mb));
        QVERIFY(IsStep(kArchiveMemoryLimitMbSteps, values.archive_memory_mb));
        QVERIFY(IsStep(kDecodeMemoryLimitMbSteps, values.decode_memory_mb));
        QVERIFY(IsStep(kPreloadPagesSteps, values.preload_pages));
        QVERIFY(IsStep(kReadThreadCountSteps, values.read_threads));
        QVERIFY(IsStep(kThreadCountSteps, values.decode_threads));
        QVERIFY(IsStep(kAnimationFramesAtOnceSteps, values.animation_frames_at_once));
    }
}

void TestPerformancePreset::valuesOf_presets_moreMemoryUsedInTheirOrder()
{
    // The usual use the memory page shows (MemoryEstimate), at the default
    // image size limit.
    qint64 before = 0;
    for (const PerformancePreset preset : kPresets) {
        const std::optional<PerformanceValues> found = ValuesOf(preset);
        QVERIFY(found.has_value());
        const PerformanceValues& values = *found;
        const qint64 usual =
            MemoryEstimate::Of(values.thumbnail_memory_mb, values.page_memory_mb,
                               values.archive_memory_mb, values.decode_memory_mb, 100)
                .usual;
        QVERIFY(usual > before);
        before = usual;
    }
}

void TestPerformancePreset::setValues_values_eachSettingWritten()
{
    Settings settings{QString()};
    const std::optional<PerformanceValues> values = ValuesOf(PerformancePreset::HighPerformance);
    QVERIFY(values.has_value());
    SetValues(settings, *values);
    QCOMPARE(settings.GetThumbnailMemoryLimitMb(), 512);
    QCOMPARE(settings.GetPageMemoryLimitMb(), 1024);
    QCOMPARE(settings.GetArchiveMemoryLimitMb(), 512);
    QCOMPARE(settings.GetDecodeMemoryLimitMb(), 256);
    QCOMPARE(settings.GetPreloadPages(), 6);
    QCOMPARE(settings.GetReadThreadCount(), 4);
    QCOMPARE(settings.GetThreadCount(), 0);
    QCOMPARE(settings.GetPreviewAnimationFramesAtOnce(), 0);
    QCOMPARE(ValuesOf(settings), *values);
}

void TestPerformancePreset::presetOf_defaults_isStandard()
{
    const Settings defaults{QString()};
    QCOMPARE(PresetOf(defaults), PerformancePreset::Standard);
}

void TestPerformancePreset::presetOf_valuesOfAPreset_isThatPreset()
{
    for (const PerformancePreset preset : kPresets) {
        const std::optional<PerformanceValues> values = ValuesOf(preset);
        QVERIFY(values.has_value());
        Settings settings{QString()};
        SetValues(settings, *values);
        QCOMPARE(PresetOf(settings), preset);
    }
}

void TestPerformancePreset::presetOf_oneValueChanged_isCustom()
{
    // Any one of them changed (the owner 2026-12-04: changed, it shows Custom);
    // to a value no preset has there with the others as they are.
    const auto changed = [](void (*change)(Settings&)) {
        Settings settings{QString()};
        change(settings);
        return PresetOf(settings);
    };
    QCOMPARE(changed([](Settings& s) { s.SetThumbnailMemoryLimitMb(256); }),
             PerformancePreset::Custom);
    QCOMPARE(changed([](Settings& s) { s.SetPageMemoryLimitMb(512); }), PerformancePreset::Custom);
    QCOMPARE(changed([](Settings& s) { s.SetArchiveMemoryLimitMb(128); }),
             PerformancePreset::Custom);
    QCOMPARE(changed([](Settings& s) { s.SetDecodeMemoryLimitMb(256); }),
             PerformancePreset::Custom);
    QCOMPARE(changed([](Settings& s) { s.SetPreloadPages(4); }), PerformancePreset::Custom);
    QCOMPARE(changed([](Settings& s) { s.SetReadThreadCount(3); }), PerformancePreset::Custom);
    QCOMPARE(changed([](Settings& s) { s.SetThreadCount(4); }), PerformancePreset::Custom);
    QCOMPARE(changed([](Settings& s) { s.SetPreviewAnimationFramesAtOnce(2); }),
             PerformancePreset::Custom);
    // The image size limit is no preset's: changed, the preset stays.
    QCOMPARE(changed([](Settings& s) { s.SetMaxImageMegapixels(200); }),
             PerformancePreset::Standard);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestPerformancePreset)
#include "test_PerformancePreset.moc"
