#include <QSignalSpy>
#include <QTest>

#include <atomic>
#include <functional>
#include <optional>
#include <thread>

#include "core/MemoryWatch.h"

namespace tsuzuku {

namespace {

constexpr qint64 kMiB = qint64(1) << 20;

// The system as the test has it.
struct FakeSystem {
    SystemMemory::State state;

    MemoryWatch::Query Query()
    {
        return [this] {
            return state;
        };
    }
    void SetRoom(std::optional<qint64> mib, bool low = false)
    {
        state.room = mib ? std::optional<qint64>(*mib * kMiB) : std::nullopt;
        state.low = low;
    }
};

}  // namespace

// When memory is low, so that the caches let go of what they need not keep
// (docs/milestones/M19-linux-cross-platform.md, 系統記憶體不足時).
class TestMemoryWatch : public QObject {
    Q_OBJECT

private slots:
    void check_roomBelowTheThreshold_low();
    void check_lowThenMoreRoom_lowUntilEnough();
    void check_systemSaysLow_low();
    void check_roomNotKnown_notLow();
    void check_sameState_notSignalledAgain();
    void reportOutOfMemory_lowAtOnce_untilACheckFindsEnoughRoom();
    void constructor_intervalGiven_checksEveryInterval();
    void programQuery_setForTesting_usedInsteadOfTheSystems();
    void relief_anotherThread_theCachesLetGoBeforeItReturns();
    void relief_theWatchsThread_atOnce();
};

void TestMemoryWatch::check_roomBelowTheThreshold_low()
{
    FakeSystem system;
    MemoryWatch watch(system.Query());
    QSignalSpy changed(&watch, &MemoryWatch::LowChanged);
    system.SetRoom(400);
    watch.Check();
    QVERIFY(watch.IsLow());
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).toBool(), true);
}

void TestMemoryWatch::check_lowThenMoreRoom_lowUntilEnough()
{
    // Not low again as soon as the caches let go: they would grow, and it
    // would be low again at once.
    FakeSystem system;
    MemoryWatch watch(system.Query());
    QSignalSpy changed(&watch, &MemoryWatch::LowChanged);
    system.SetRoom(400);
    watch.Check();
    system.SetRoom(600);  // above the threshold, not yet enough
    watch.Check();
    QVERIFY(watch.IsLow());
    QCOMPARE(changed.count(), 1);
    system.SetRoom(800);
    watch.Check();
    QVERIFY(!watch.IsLow());
    QCOMPARE(changed.count(), 2);
    QCOMPARE(changed.at(1).at(0).toBool(), false);
    system.SetRoom(600);  // not low before it is below the threshold
    watch.Check();
    QVERIFY(!watch.IsLow());
}

void TestMemoryWatch::check_systemSaysLow_low()
{
    // Windows' low-memory notification: physical memory, though the commit
    // left is large.
    FakeSystem system;
    MemoryWatch watch(system.Query());
    system.SetRoom(4096, true);
    watch.Check();
    QVERIFY(watch.IsLow());
}

void TestMemoryWatch::check_roomNotKnown_notLow()
{
    FakeSystem system;
    MemoryWatch watch(system.Query());
    QSignalSpy changed(&watch, &MemoryWatch::LowChanged);
    system.SetRoom(std::nullopt);
    watch.Check();
    QVERIFY(!watch.IsLow());
    QCOMPARE(changed.count(), 0);
}

void TestMemoryWatch::check_sameState_notSignalledAgain()
{
    FakeSystem system;
    MemoryWatch watch(system.Query());
    QSignalSpy changed(&watch, &MemoryWatch::LowChanged);
    system.SetRoom(4096);
    watch.Check();
    QCOMPARE(changed.count(), 0);
    system.SetRoom(400);
    watch.Check();
    watch.Check();
    QCOMPARE(changed.count(), 1);
}

void TestMemoryWatch::reportOutOfMemory_lowAtOnce_untilACheckFindsEnoughRoom()
{
    // An allocation failed: the caches let go before the load is tried
    // again, without waiting for the next check.
    FakeSystem system;
    MemoryWatch watch(system.Query());
    QSignalSpy changed(&watch, &MemoryWatch::LowChanged);
    system.SetRoom(600);
    watch.ReportOutOfMemory();
    QVERIFY(watch.IsLow());
    QCOMPARE(changed.count(), 1);
    watch.Check();  // not enough room yet
    QVERIFY(watch.IsLow());
    system.SetRoom(4096);
    watch.Check();
    QVERIFY(!watch.IsLow());
    QCOMPARE(changed.count(), 2);
}

void TestMemoryWatch::programQuery_setForTesting_usedInsteadOfTheSystems()
{
    // The program's own watch (MainWindow's) takes the query the tests give:
    // its tests do not see the machine's memory (M19 code review).
    MemoryWatch::SetProgramQueryForTesting([] { return SystemMemory::State{qint64(12345), true}; });
    const SystemMemory::State given = MemoryWatch::ProgramQuery()();
    QCOMPARE(given.room, std::optional<qint64>(12345));
    QVERIFY(given.low);
    MemoryWatch::SetProgramQueryForTesting(nullptr);  // the system's again
    QVERIFY(MemoryWatch::ProgramQuery()().room != std::optional<qint64>(12345));
}

void TestMemoryWatch::constructor_intervalGiven_checksEveryInterval()
{
    FakeSystem system;
    system.SetRoom(400);
    MemoryWatch watch(system.Query(), 10);
    QSignalSpy changed(&watch, &MemoryWatch::LowChanged);
    QVERIFY(changed.wait());
    QVERIFY(watch.IsLow());
}

void TestMemoryWatch::relief_anotherThread_theCachesLetGoBeforeItReturns()
{
    // A decoding thread whose memory ran out (ImageLoader): the caches let
    // go on the watch's thread, then the thread decodes once more.
    FakeSystem system;
    system.SetRoom(4096);
    MemoryWatch watch(system.Query());
    QSignalSpy changed(&watch, &MemoryWatch::LowChanged);
    const std::function<void()> relief = watch.Relief();
    std::atomic<bool> returned{false};
    std::thread thread([&relief, &returned] {
        relief();
        returned = true;
    });
    QTRY_VERIFY(returned.load());
    thread.join();
    QCOMPARE(changed.count(), 1);
    QVERIFY(watch.IsLow());
}

void TestMemoryWatch::relief_theWatchsThread_atOnce()
{
    FakeSystem system;
    system.SetRoom(4096);
    MemoryWatch watch(system.Query());
    watch.Relief()();
    QVERIFY(watch.IsLow());
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestMemoryWatch)
#include "test_MemoryWatch.moc"
