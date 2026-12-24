#include <algorithm>
#include <memory>
#include <span>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "core/SettingSteps.h"
#include "core/Settings.h"

namespace tsuzuku {

namespace {

// A numeric setting with steps: where it is in settings.json and how to read it.
struct SteppedSetting {
    const char* name;
    std::span<const int> steps;
    QString path;  // dotted, as in settings.json
    int (Settings::*get)() const;
};

const SteppedSetting& SettingAt(int index)
{
    static const SteppedSetting settings[] = {
        {"thumbnail size", kThumbnailSizeSteps,
         QStringLiteral("viewer.thumbnail_mode.thumbnail_size"), &Settings::GetThumbnailSize},
        {"read threads", kReadThreadCountSteps, QStringLiteral("performance.read_thread_count"),
         &Settings::GetReadThreadCount},
        {"decode threads", kThreadCountSteps, QStringLiteral("performance.thread_count"),
         &Settings::GetThreadCount},
        {"thumbnail memory", kThumbnailMemoryLimitMbSteps,
         QStringLiteral("cache.thumbnail_memory_limit_mb"), &Settings::GetThumbnailMemoryLimitMb},
        {"page memory", kPageMemoryLimitMbSteps, QStringLiteral("cache.memory_limit_mb"),
         &Settings::GetPageMemoryLimitMb},
        {"archive memory", kArchiveMemoryLimitMbSteps,
         QStringLiteral("cache.archive_memory_limit_mb"), &Settings::GetArchiveMemoryLimitMb},
        {"decode memory", kDecodeMemoryLimitMbSteps,
         QStringLiteral("performance.decode_memory_limit_mb"), &Settings::GetDecodeMemoryLimitMb},
        {"preload pages", kPreloadPagesSteps, QStringLiteral("cache.preload_pages"),
         &Settings::GetPreloadPages},
        {"pixel limit", kMaxImageMegapixelsSteps,
         QStringLiteral("performance.max_image_megapixels"), &Settings::GetMaxImageMegapixels},
        {"log files", kMaxLogFilesSteps, QStringLiteral("diagnostics.max_log_files"),
         &Settings::GetMaxLogFiles},
        {"frames at once", kAnimationFramesAtOnceSteps,
         QStringLiteral("viewer.preview_mode.animation_frames_at_once"),
         &Settings::GetPreviewAnimationFramesAtOnce},
        {"search levels", kSearchLevelsSteps, QStringLiteral("viewer.search.levels"),
         &Settings::GetSearchLevels},
        {"reading history", kReadingHistoryLimitSteps,
         QStringLiteral("viewer.reading_history.max_entries"), &Settings::GetReadingHistoryLimit},
    };
    return settings[index];
}

constexpr int kSteppedSettingCount = 13;

// A settings.json with value at a dotted path.
QByteArray JsonWith(const QString& path, int value)
{
    const QStringList keys = path.split(QLatin1Char('.'));
    QJsonValue node = value;
    for (qsizetype i = keys.size() - 1; i >= 0; --i) {
        node = QJsonObject{{keys[i], node}};
    }
    return QJsonDocument(node.toObject()).toJson();
}

}  // namespace

class TestSettingSteps : public QObject {
    Q_OBJECT

private slots:
    void init();
    void nextStep_values_giveTheNextLargerStep_data();
    void nextStep_values_giveTheNextLargerStep();
    void previousStep_values_giveTheNextSmallerStep_data();
    void previousStep_values_giveTheNextSmallerStep();
    void nearestStepIndex_values_giveTheNearestStep_data();
    void nearestStepIndex_values_giveTheNearestStep();
    void steps_eachSetting_areAscendingValidAndHoldTheDefault_data();
    void steps_eachSetting_areAscendingValidAndHoldTheDefault();

private:
    QString SettingsPath() const { return dir_->filePath(QStringLiteral("settings.json")); }

    std::unique_ptr<QTemporaryDir> dir_;
};

void TestSettingSteps::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
}

void TestSettingSteps::nextStep_values_giveTheNextLargerStep_data()
{
    QTest::addColumn<int>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("on a step") << 200 << 256;
    QTest::newRow("between steps") << 150 << 160;
    QTest::newRow("below the smallest") << 10 << 64;
    QTest::newRow("at the largest") << 512 << 512;
    QTest::newRow("above the largest") << 600 << 512;
}

void TestSettingSteps::nextStep_values_giveTheNextLargerStep()
{
    QFETCH(int, value);
    QFETCH(int, expected);
    QCOMPARE(NextStep(kThumbnailSizeSteps, value), expected);
}

void TestSettingSteps::previousStep_values_giveTheNextSmallerStep_data()
{
    QTest::addColumn<int>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("on a step") << 200 << 160;
    QTest::newRow("between steps") << 150 << 128;
    QTest::newRow("above the largest") << 600 << 512;
    QTest::newRow("at the smallest") << 64 << 64;
    QTest::newRow("below the smallest") << 10 << 64;
}

void TestSettingSteps::previousStep_values_giveTheNextSmallerStep()
{
    QFETCH(int, value);
    QFETCH(int, expected);
    QCOMPARE(PreviousStep(kThumbnailSizeSteps, value), expected);
}

void TestSettingSteps::nearestStepIndex_values_giveTheNearestStep_data()
{
    QTest::addColumn<int>("value");
    QTest::addColumn<int>("expected");
    QTest::newRow("on a step") << 200 << 5;
    QTest::newRow("nearer the lower step") << 140 << 3;
    QTest::newRow("nearer the upper step") << 150 << 4;
    QTest::newRow("halfway") << 144 << 3;
    QTest::newRow("below the smallest") << 10 << 0;
    QTest::newRow("above the largest") << 1000 << 9;
}

void TestSettingSteps::nearestStepIndex_values_giveTheNearestStep()
{
    QFETCH(int, value);
    QFETCH(int, expected);
    QCOMPARE(NearestStepIndex(kThumbnailSizeSteps, value), expected);
}

void TestSettingSteps::steps_eachSetting_areAscendingValidAndHoldTheDefault_data()
{
    QTest::addColumn<int>("index");
    for (int i = 0; i < kSteppedSettingCount; ++i) {
        QTest::newRow(SettingAt(i).name) << i;
    }
}

void TestSettingSteps::steps_eachSetting_areAscendingValidAndHoldTheDefault()
{
    QFETCH(int, index);
    const SteppedSetting& setting = SettingAt(index);
    QVERIFY(!setting.steps.empty());
    QVERIFY(std::adjacent_find(setting.steps.begin(), setting.steps.end(),
                               [](int a, int b) { return a >= b; }) == setting.steps.end());

    Settings defaults(SettingsPath());  // no file yet: every setting at its default
    defaults.Load();
    const int default_value = (defaults.*setting.get)();
    QVERIFY2(
        std::find(setting.steps.begin(), setting.steps.end(), default_value) != setting.steps.end(),
        qPrintable(QStringLiteral("the default %1 is not a step").arg(default_value)));

    // Every step is a value the settings file accepts.
    for (const int step : setting.steps) {
        QFile file(SettingsPath());
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(JsonWith(setting.path, step));
        file.close();
        Settings settings(SettingsPath());
        const Settings::LoadResult result = settings.Load();
        QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
        QCOMPARE((settings.*setting.get)(), step);
    }
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestSettingSteps)
#include "test_SettingSteps.moc"
