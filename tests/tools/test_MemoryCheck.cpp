#include <QTest>

#include "MemoryCheck.h"

namespace tsuzuku::memory_check {

namespace {

Sample At(qint64 ms, const QString& step, double program, double caches = 0)
{
    Sample sample;
    sample.ms = ms;
    sample.step = step;
    sample.page = caches;
    sample.commit = program + caches;
    sample.working_set = sample.commit / 2;
    return sample;
}

std::optional<Options> Parse(const QStringList& arguments)
{
    QString error;
    std::optional<Options> options = ParseArguments(arguments, &error);
    if (!options) {
        qInfo("%s", qPrintable(error));
    }
    return options;
}

}  // namespace

class TestMemoryCheck : public QObject {
    Q_OBJECT

private slots:
    void parseArguments_scenarioAndPath_areRead()
    {
        const auto options = Parse({QStringLiteral("thumbs"), QStringLiteral("C:/pages")});
        QVERIFY(options.has_value());
        QCOMPARE(options->scenario, Scenario::Thumbnails);
        QCOMPARE(options->path, QStringLiteral("C:/pages"));
        QCOMPARE(options->count, 0);
        QVERIFY(!options->help);
    }

    void parseArguments_count_isRead()
    {
        const auto options =
            Parse({QStringLiteral("preview"), QStringLiteral("pages.zip"), QStringLiteral("40")});
        QVERIFY(options.has_value());
        QCOMPARE(options->scenario, Scenario::Preview);
        QCOMPARE(options->count, 40);
    }

    void parseArguments_idle_needsNoPath()
    {
        const auto options = Parse({QStringLiteral("idle")});
        QVERIFY(options.has_value());
        QCOMPARE(options->scenario, Scenario::Idle);
        QVERIFY(options->path.isEmpty());
    }

    void parseArguments_everyScenarioByItsName_isRead()
    {
        const Scenario scenarios[] = {Scenario::Idle,     Scenario::Thumbnails, Scenario::Preview,
                                      Scenario::Jump,     Scenario::Double,     Scenario::Reading,
                                      Scenario::Original, Scenario::Animation,  Scenario::Browse,
                                      Scenario::Session};
        for (const Scenario scenario : scenarios) {
            QStringList arguments{ScenarioName(scenario)};
            if (scenario != Scenario::Idle) {
                arguments << QStringLiteral("path");
            }
            const auto options = Parse(arguments);
            QVERIFY2(options.has_value(), qPrintable(ScenarioName(scenario)));
            QCOMPARE(options->scenario, scenario);
        }
    }

    void parseArguments_options_areRead()
    {
        const auto options = Parse(
            {QStringLiteral("browse"), QStringLiteral("pages"), QStringLiteral("400"),
             QStringLiteral("--page-mb"), QStringLiteral("4096"), QStringLiteral("--thumbnail-mb"),
             QStringLiteral("512"), QStringLiteral("--decode-mb"), QStringLiteral("256"),
             QStringLiteral("--threads"), QStringLiteral("4"), QStringLiteral("--limit-mb"),
             QStringLiteral("600"), QStringLiteral("--timeline"), QStringLiteral("t.csv"),
             QStringLiteral("--window"), QStringLiteral("1280x720"), QStringLiteral("--keep")});
        QVERIFY(options.has_value());
        QCOMPARE(options->scenario, Scenario::Browse);
        QCOMPARE(options->count, 400);
        QCOMPARE(options->page_mb, 4096);
        QCOMPARE(options->thumbnail_mb, 512);
        QCOMPARE(options->decode_mb, 256);
        QCOMPARE(options->threads, 4);
        QCOMPARE(options->limit_mb, 600);
        QCOMPARE(options->timeline, QStringLiteral("t.csv"));
        QCOMPARE(options->window, QSize(1280, 720));
        QVERIFY(options->keep);
    }

    void parseArguments_defaults_areKept()
    {
        const auto options = Parse({QStringLiteral("idle")});
        QVERIFY(options.has_value());
        QCOMPARE(options->limit_mb, 0);
        QCOMPARE(options->page_mb, 0);
        QCOMPARE(options->thumbnail_mb, 0);
        QCOMPARE(options->decode_mb, 0);
        QCOMPARE(options->threads, -1);
        QCOMPARE(options->window, QSize(1920, 1040));
        QVERIFY(options->timeline.isEmpty());
        QVERIFY(!options->keep);
    }

    void parseArguments_optionsBeforeTheScenario_areRead()
    {
        const auto options = Parse({QStringLiteral("--threads"), QStringLiteral("0"),
                                    QStringLiteral("thumbs"), QStringLiteral("pages")});
        QVERIFY(options.has_value());
        QCOMPARE(options->threads, 0);
        QCOMPARE(options->scenario, Scenario::Thumbnails);
    }

    void parseArguments_help_needsNothingElse()
    {
        const auto options = Parse({QStringLiteral("--help")});
        QVERIFY(options.has_value());
        QVERIFY(options->help);
    }

    void parseArguments_wrong_failsWithAReason_data()
    {
        QTest::addColumn<QStringList>("arguments");
        QTest::newRow("nothing") << QStringList{};
        QTest::newRow("unknown scenario") << QStringList{QStringLiteral("bogus")};
        QTest::newRow("no path") << QStringList{QStringLiteral("preview")};
        QTest::newRow("count not a number")
            << QStringList{QStringLiteral("preview"), QStringLiteral("p"), QStringLiteral("x")};
        QTest::newRow("negative count")
            << QStringList{QStringLiteral("preview"), QStringLiteral("p"), QStringLiteral("-1")};
        QTest::newRow("one too many") << QStringList{QStringLiteral("thumbs"), QStringLiteral("p"),
                                                     QStringLiteral("10"), QStringLiteral("x")};
        QTest::newRow("idle with a path")
            << QStringList{QStringLiteral("idle"), QStringLiteral("p")};
        QTest::newRow("unknown option")
            << QStringList{QStringLiteral("idle"), QStringLiteral("--bogus")};
        QTest::newRow("option without its value")
            << QStringList{QStringLiteral("idle"), QStringLiteral("--limit-mb")};
        QTest::newRow("negative limit") << QStringList{
            QStringLiteral("idle"), QStringLiteral("--limit-mb"), QStringLiteral("-5")};
        QTest::newRow("cache of 0 MB") << QStringList{
            QStringLiteral("idle"), QStringLiteral("--page-mb"), QStringLiteral("0")};
        QTest::newRow("threads not a number") << QStringList{
            QStringLiteral("idle"), QStringLiteral("--threads"), QStringLiteral("many")};
        QTest::newRow("window without a size") << QStringList{
            QStringLiteral("idle"), QStringLiteral("--window"), QStringLiteral("big")};
        QTest::newRow("window of no width") << QStringList{
            QStringLiteral("idle"), QStringLiteral("--window"), QStringLiteral("0x720")};
    }

    void parseArguments_wrong_failsWithAReason()
    {
        QFETCH(QStringList, arguments);
        QString error;
        QVERIFY(!ParseArguments(arguments, &error).has_value());
        QVERIFY(!error.isEmpty());
    }

    void defaultCount_ofEachScenario_isItsUsualAmount()
    {
        QCOMPARE(DefaultCount(Scenario::Thumbnails), 12);  // seconds
        QCOMPARE(DefaultCount(Scenario::Preview), 40);     // pages
        QCOMPARE(DefaultCount(Scenario::Reading), 40);
        QCOMPARE(DefaultCount(Scenario::Browse), 400);
        QCOMPARE(DefaultCount(Scenario::Animation), 8000);  // milliseconds
        QCOMPARE(DefaultCount(Scenario::Idle), 0);
        QCOMPARE(DefaultCount(Scenario::Session), 0);
    }

    void usage_namesEveryScenario()
    {
        const QString usage = Usage();
        const Scenario scenarios[] = {Scenario::Idle,     Scenario::Thumbnails, Scenario::Preview,
                                      Scenario::Jump,     Scenario::Double,     Scenario::Reading,
                                      Scenario::Original, Scenario::Animation,  Scenario::Browse,
                                      Scenario::Session};
        for (const Scenario scenario : scenarios) {
            QVERIFY2(usage.contains(ScenarioName(scenario)), qPrintable(ScenarioName(scenario)));
        }
    }

    void summarize_noSamples_isEmpty() { QVERIFY(Summarize({}).isEmpty()); }

    void summarize_samples_groupedByStepInOrder()
    {
        const QList<StepSummary> steps =
            Summarize({At(0, QStringLiteral("a"), 10), At(20, QStringLiteral("a"), 10),
                       At(40, QStringLiteral("b"), 10), At(60, QStringLiteral("a"), 10)});
        QCOMPARE(steps.size(), 3);
        QCOMPARE(steps.at(0).step, QStringLiteral("a"));
        QCOMPARE(steps.at(1).step, QStringLiteral("b"));
        QCOMPARE(steps.at(2).step, QStringLiteral("a"));
    }

    void summarize_program_isTheCommitApartFromTheCaches()
    {
        const QList<StepSummary> steps = Summarize({At(0, QStringLiteral("a"), 30, 200)});
        QCOMPARE(steps.size(), 1);
        QCOMPARE(steps.at(0).peak, 30.0);
        QCOMPARE(steps.at(0).peak_commit, 230.0);
        QCOMPARE(steps.at(0).last.page, 200.0);
    }

    void summarize_medianP90AndPeak_ofTheProgram()
    {
        QList<Sample> samples;
        // 10 samples: 10, 20, ..., 100, in another order.
        const int values[] = {50, 10, 100, 30, 70, 20, 90, 40, 80, 60};
        qint64 ms = 0;
        for (const int value : values) {
            samples << At(ms, QStringLiteral("a"), value);
            ms += kSampleMs;
        }
        const QList<StepSummary> steps = Summarize(samples);
        QCOMPARE(steps.size(), 1);
        QCOMPARE(steps.at(0).median, 60.0);  // the upper one of the two in the middle
        QCOMPARE(steps.at(0).p90, 100.0);
        QCOMPARE(steps.at(0).peak, 100.0);
    }

    void summarize_seconds_lastUntilTheNextStep()
    {
        const QList<StepSummary> steps =
            Summarize({At(0, QStringLiteral("a"), 10), At(500, QStringLiteral("a"), 10),
                       At(1500, QStringLiteral("b"), 10)});
        QCOMPARE(steps.size(), 2);
        QCOMPARE(steps.at(0).seconds, 1.5);
        QCOMPARE(steps.at(1).seconds, kSampleMs / 1000.0);
    }

    void summarize_overTheBudget_countsTheTimeOfThoseSamples()
    {
        const QList<StepSummary> steps =
            Summarize({At(0, QStringLiteral("a"), 100), At(20, QStringLiteral("a"), 130),
                       At(40, QStringLiteral("a"), 300), At(100, QStringLiteral("a"), 100)});
        QCOMPARE(steps.size(), 1);
        QCOMPARE(steps.at(0).over_usual_seconds, 0.08);  // 130 for 20 ms, 300 for 60 ms
        QCOMPARE(steps.at(0).over_peak_seconds, 0.06);
    }

    void summarize_last_isTheStepsLastSample()
    {
        Sample end = At(40, QStringLiteral("a"), 10, 0);
        end.thumbnails = 64;
        end.archive = 32;
        end.commit += 96;
        const QList<StepSummary> steps =
            Summarize({At(0, QStringLiteral("a"), 10, 128), end, At(60, QStringLiteral("b"), 10)});
        QCOMPARE(steps.at(0).last.thumbnails, 64.0);
        QCOMPARE(steps.at(0).last.archive, 32.0);
        QCOMPARE(steps.at(0).last.page, 0.0);
    }

    void summarizeRun_samples_isOneSummaryOfTheWholeRun()
    {
        // A short burst is not what the program usually uses: the median of
        // the whole run is, not the median of its burst's step.
        QList<Sample> samples;
        qint64 ms = 0;
        for (int i = 0; i < 10; ++i) {
            samples << At(ms, QStringLiteral("idle"), 20);
            ms += kSampleMs;
        }
        samples << At(ms, QStringLiteral("burst"), 300)
                << At(ms + kSampleMs, QStringLiteral("burst"), 280);
        const StepSummary run = SummarizeRun(samples);
        QCOMPARE(run.step, kRunStep);
        QCOMPARE(run.median, 20.0);
        QCOMPARE(run.peak, 300.0);
        QCOMPARE(run.seconds, 12 * kSampleMs / 1000.0);
        QCOMPARE(Summarize(samples).at(1).median, 300.0);
    }

    void summarizeRun_noSamples_isEmpty()
    {
        const StepSummary run = SummarizeRun({});
        QCOMPARE(run.seconds, 0.0);
        QCOMPARE(run.peak, 0.0);
    }

    void withinBudget_medianAndPeakWithin_isTrue()
    {
        StepSummary run;
        run.median = kUsualBudgetMb;
        run.peak = kPeakBudgetMb;
        QVERIFY(WithinBudget(run));
    }

    void withinBudget_medianOver_isFalse()
    {
        StepSummary run;
        run.median = kUsualBudgetMb + 1;
        run.peak = kUsualBudgetMb + 1;
        QVERIFY(!WithinBudget(run));
    }

    void withinBudget_peakOver_isFalse()
    {
        StepSummary run;
        run.median = 20;
        run.peak = kPeakBudgetMb + 1;
        QVERIFY(!WithinBudget(run));
    }

    void formatSummary_linesForTheStepsTheRunAndTheVerdict()
    {
        StepSummary thumbnails;
        thumbnails.step = QStringLiteral("thumbnails");
        thumbnails.median = 28;
        thumbnails.peak = 104;
        StepSummary large = thumbnails;
        large.step = QStringLiteral("large images");
        large.peak = 2545;
        StepSummary run = thumbnails;
        run.step = kRunStep;
        const QStringList within = FormatSummary({thumbnails}, run);
        run.peak = 2545;
        const QStringList over = FormatSummary({thumbnails, large}, run);
        const QString all = over.join(QLatin1Char('\n'));
        QVERIFY(all.contains(QStringLiteral("thumbnails")));
        QVERIFY(all.contains(QStringLiteral("large images")));
        QVERIFY(all.contains(kRunStep));
        QVERIFY(within.last().contains(QStringLiteral("within the budget")));
        QVERIFY(over.last().contains(QStringLiteral("over the budget")));
        QVERIFY(over.last().contains(QStringLiteral("2545")));
        QVERIFY(!over.last().contains(QStringLiteral("the median")));  // it was within
    }

    void timeline_header_namesTheColumns()
    {
        QCOMPARE(TimelineHeader(),
                 QStringLiteral("ms,step,commit,working_set,page,thumbnails,archive,program"));
    }

    void timeline_line_hasTheSampleInMiB()
    {
        Sample sample;
        sample.ms = 1240;
        sample.step = QStringLiteral("zip");
        sample.commit = 300.5;
        sample.working_set = 250;
        sample.page = 75;
        sample.thumbnails = 100;
        sample.archive = 0;
        QCOMPARE(TimelineLine(sample), QStringLiteral("1240,zip,300.5,250.0,75.0,100.0,0.0,125.5"));
    }

    void parseProcStatus_linux_privateAndResident()
    {
        const QByteArray text =
            "Name:\ttsuzuku\n"
            "VmPeak:\t 3000000 kB\n"
            "VmRSS:\t   20480 kB\n"
            "RssAnon:\t   10240 kB\n"
            "RssFile:\t   10240 kB\n"
            "VmSwap:\t    1024 kB\n"
            "Threads:\t12\n";
        const auto status = ParseProcStatus(text);
        QVERIFY(status.has_value());
        QCOMPARE(status->private_mb, 11.0);
        QCOMPARE(status->resident_mb, 20.0);
    }

    void parseProcStatus_noSwapLine_countsNone()
    {
        const auto status = ParseProcStatus("VmRSS:\t2048 kB\nRssAnon:\t1024 kB\n");
        QVERIFY(status.has_value());
        QCOMPARE(status->private_mb, 1.0);
        QCOMPARE(status->resident_mb, 2.0);
    }

    void parseProcStatus_withoutTheLines_isNothing()
    {
        QVERIFY(!ParseProcStatus("Name:\ttsuzuku\nVmRSS:\t2048 kB\n").has_value());
        QVERIFY(!ParseProcStatus(QByteArray()).has_value());
    }
};

}  // namespace tsuzuku::memory_check

QTEST_GUILESS_MAIN(tsuzuku::memory_check::TestMemoryCheck)
#include "test_MemoryCheck.moc"
