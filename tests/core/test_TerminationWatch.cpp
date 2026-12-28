#include <QSignalSpy>
#include <QTest>

#include <csignal>

#include "core/TerminationWatch.h"

namespace tsuzuku {

// The system asking the program to end, as closing its window (docs/
// milestones/M31.5-ui-platform-fixes.md, 現況 2.6): Linux and macOS.
class TestTerminationWatch : public QObject {
    Q_OBJECT

private slots:
    void requested_terminateInterruptOrHangUp_toldWithTheSignal_data();
    void requested_terminateInterruptOrHangUp_toldWithTheSignal();
    void destroyed_theSystemsWayBack();
};

void TestTerminationWatch::requested_terminateInterruptOrHangUp_toldWithTheSignal_data()
{
    QTest::addColumn<int>("signal_number");
    QTest::newRow("SIGTERM (logout, shutdown, kill)") << int(SIGTERM);
    QTest::newRow("SIGINT (Ctrl+C in a terminal)") << int(SIGINT);
    QTest::newRow("SIGHUP (the terminal closed)") << int(SIGHUP);
}

void TestTerminationWatch::requested_terminateInterruptOrHangUp_toldWithTheSignal()
{
    // Not the end of the process at once (it was, without saving): told,
    // from the event loop.
    QFETCH(int, signal_number);
    TerminationWatch watch;
    QSignalSpy requested(&watch, &TerminationWatch::Requested);
    QCOMPARE(std::raise(signal_number), 0);
    QVERIFY(requested.wait());
    QCOMPARE(requested.size(), 1);
    QCOMPARE(requested.first().first().toInt(), signal_number);
}

void TestTerminationWatch::destroyed_theSystemsWayBack()
{
    {
        TerminationWatch watch;
    }
    for (const int signal_number : {SIGTERM, SIGINT, SIGHUP}) {
        struct sigaction action{};
        QCOMPARE(::sigaction(signal_number, nullptr, &action), 0);
        QVERIFY(action.sa_handler == SIG_DFL);
    }
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestTerminationWatch)
#include "test_TerminationWatch.moc"
