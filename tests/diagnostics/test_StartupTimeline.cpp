#include <QLoggingCategory>
#include <QTest>

#include "diagnostics/StartupTimeline.h"

namespace tsuzuku {

namespace {

QStringList g_messages;  // tsuzuku.app's, while captured

void Capture(QtMsgType /*type*/, const QMessageLogContext& context, const QString& message)
{
    if (QByteArray(context.category) == "tsuzuku.app") {
        g_messages << message;
    }
}

// The time of a step: "main() at 85.2 ms" is 85.2.
double MsOf(const QString& step)
{
    return step.section(QStringLiteral(" at "), -1).section(QLatin1Char(' '), 0, 0).toDouble();
}

}  // namespace

class TestStartupTimeline : public QObject {
    Q_OBJECT

private slots:
    void init()
    {
        StartupTimeline::Reset();
        g_messages.clear();
    }

    void processAgeMs_running_isTheTimeSinceTheProcessStarted()
    {
        const std::optional<double> age = StartupTimeline::ProcessAgeMs();
        QVERIFY(age.has_value());  // Windows, Linux and macOS all tell
        QVERIFY(*age >= 0);
        QVERIFY(*age < 60 * 60 * 1000.0);  // this test did not start an hour ago
        QTRY_VERIFY(StartupTimeline::ProcessAgeMs().value_or(0) > *age);
    }

    void mark_steps_areInOrderFromTheProcessStart()
    {
        StartupTimeline::Mark(QStringLiteral("main()"));
        StartupTimeline::Mark(QStringLiteral("Qt"));
        const QStringList steps = StartupTimeline::GetSteps();
        QCOMPARE(steps.size(), 2);
        QVERIFY2(steps.at(0).startsWith(QStringLiteral("main() at ")), qPrintable(steps.at(0)));
        QVERIFY2(steps.at(0).endsWith(QStringLiteral(" ms")), qPrintable(steps.at(0)));
        QVERIFY2(steps.at(1).startsWith(QStringLiteral("Qt at ")), qPrintable(steps.at(1)));
        // From the process's start, not from the first step.
        QVERIFY2(MsOf(steps.at(0)) > 0, qPrintable(steps.at(0)));
        QVERIFY(MsOf(steps.at(0)) <= MsOf(steps.at(1)));
    }

    void markOnce_twice_isNotedOnce()
    {
        StartupTimeline::MarkOnce(QStringLiteral("first page shown"));
        StartupTimeline::MarkOnce(QStringLiteral("first page shown"));
        StartupTimeline::Mark(QStringLiteral("window shown"));
        StartupTimeline::Mark(QStringLiteral("window shown"));
        QCOMPARE(StartupTimeline::GetSteps().size(), 3);
    }

    void logStarted_keptSteps_areLoggedAndLaterOnesAtOnce()
    {
        QLoggingCategory::setFilterRules(QStringLiteral("tsuzuku.app.debug=true"));
        const QtMessageHandler previous = qInstallMessageHandler(Capture);
        StartupTimeline::Mark(QStringLiteral("main()"));
        const bool logged_before = !g_messages.isEmpty();
        StartupTimeline::LogStarted();
        StartupTimeline::Mark(QStringLiteral("window shown"));
        qInstallMessageHandler(previous);
        QVERIFY(!logged_before);  // kept until the log has started
        QCOMPARE(g_messages.size(), 2);
        QVERIFY2(g_messages.at(0).startsWith(QStringLiteral("Start: main() at ")),
                 qPrintable(g_messages.at(0)));
        QVERIFY2(g_messages.at(1).startsWith(QStringLiteral("Start: window shown at ")),
                 qPrintable(g_messages.at(1)));
    }

    void reset_steps_areForgotten()
    {
        StartupTimeline::MarkOnce(QStringLiteral("first page shown"));
        StartupTimeline::Reset();
        QVERIFY(StartupTimeline::GetSteps().isEmpty());
        StartupTimeline::MarkOnce(QStringLiteral("first page shown"));  // once again
        QCOMPARE(StartupTimeline::GetSteps().size(), 1);
    }
};

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestStartupTimeline)
#include "test_StartupTimeline.moc"
