#include <QDeadlineTimer>
#include <QMutex>
#include <QRegularExpression>
#include <QSemaphore>
#include <QStringList>
#include <QTest>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <stdexcept>

#include "utils/TaskScheduler.h"

namespace tsuzuku {

namespace {

using Lane = TaskScheduler::Lane;
using Priority = TaskScheduler::Priority;

// A guard against hanging when something is broken; passing tests never wait
// this long.
constexpr int kTimeoutMs = 10000;

// Waits in a task until its job is cancelled (or the guard expires); tells
// whether it was cancelled.
bool WaitForCancel(const TaskToken& token)
{
    const QDeadlineTimer deadline(kTimeoutMs);
    while (!token.IsCancelled() && !deadline.hasExpired()) {
        QThread::msleep(1);
    }
    return token.IsCancelled();
}

// The names of the tasks in the order they ran.
class RunOrder {
public:
    TaskScheduler::Work Record(const QString& name)
    {
        return [this, name](const TaskToken&) {
            QMutexLocker lock(&mutex_);
            names_ << name;
        };
    }

    QStringList GetNames() const
    {
        QMutexLocker lock(&mutex_);
        return names_;
    }

private:
    mutable QMutex mutex_;
    QStringList names_;
};

// Tasks that wait for the test to let them go, counting how many ran at once.
class Gate {
public:
    TaskScheduler::Work Hold()
    {
        return [this](const TaskToken&) {
            const int now = ++running_;
            int seen = most_.load();
            while (now > seen && !most_.compare_exchange_weak(seen, now)) {
            }
            started_.release();
            gate_.tryAcquire(1, kTimeoutMs);
            --running_;
        };
    }

    // Waits until count held tasks are running.
    bool WaitForStarted(int count) { return started_.tryAcquire(count, kTimeoutMs); }

    void Release(int count) { gate_.release(count); }

    int GetMostAtOnce() const { return most_.load(); }

private:
    QSemaphore started_;
    QSemaphore gate_;
    std::atomic<int> running_{0};
    std::atomic<int> most_{0};
};

}  // namespace

class TestTaskScheduler : public QObject {
    Q_OBJECT

private slots:
    void submit_task_runsOnBackgroundThread();
    void submit_task_runsWithLowPriority();
    void submit_postedResult_arrivesOnMainThread();
    void submit_samePriority_runsInSubmissionOrder();
    void submit_higherPriority_runsFirst();
    void constructor_threadCount_limitsDecodeTasksAtOnce();
    void constructor_zeroThreads_usesOnePerProcessor();
    void submit_readLane_runsTwoAtOnce();
    void constructor_readThreads_limitsReadTasksAtOnce();
    void setThreadCount_more_runsMoreAtOnce();
    void setThreadCount_fewer_runsFewerAtOnce();
    void setThreadCount_zero_usesOnePerProcessor();
    void submit_readLaneBusy_decodeTasksStillRun();
    void cancel_beforeStart_taskNeverRuns();
    void cancel_whileRunning_taskSeesIt();
    void submit_sameToken_continuationIsCancelledWithJob();
    void submit_workThrows_laterTasksStillRun();
    void destructor_runningAndQueued_cancelsAndWaits();
    void destructor_submitWhileStopping_isRefused();
};

void TestTaskScheduler::submit_task_runsOnBackgroundThread()
{
    TaskScheduler scheduler;
    std::atomic<QThread*> thread{nullptr};
    const TaskTokenPtr token =
        scheduler.Submit(Lane::Decode, Priority::Thumbnail,
                         [&thread](const TaskToken&) { thread = QThread::currentThread(); });
    QVERIFY(token);
    QVERIFY(!token->IsCancelled());
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QVERIFY(thread.load() != nullptr);
    QVERIFY(thread.load() != QThread::currentThread());
}

void TestTaskScheduler::submit_task_runsWithLowPriority()
{
    // Decoding must not slow down scrolling and painting on the main thread.
    TaskScheduler scheduler;
    std::atomic<int> read_priority{-1};
    std::atomic<int> decode_priority{-1};
    scheduler.Submit(Lane::Read, Priority::Thumbnail, [&read_priority](const TaskToken&) {
        read_priority = QThread::currentThread()->priority();
    });
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, [&decode_priority](const TaskToken&) {
        decode_priority = QThread::currentThread()->priority();
    });
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(read_priority.load(), int(QThread::LowPriority));
    QCOMPARE(decode_priority.load(), int(QThread::LowPriority));
}

void TestTaskScheduler::submit_postedResult_arrivesOnMainThread()
{
    // How tasks hand their results to the UI: queued to an object of the main thread.
    TaskScheduler scheduler;
    QObject receiver;
    QThread* arrived_on = nullptr;
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, [&receiver, &arrived_on](const TaskToken&) {
        QMetaObject::invokeMethod(
            &receiver, [&arrived_on] { arrived_on = QThread::currentThread(); },
            Qt::QueuedConnection);
    });
    QTRY_VERIFY_WITH_TIMEOUT(arrived_on != nullptr, kTimeoutMs);
    QCOMPARE(arrived_on, QThread::currentThread());
}

void TestTaskScheduler::submit_samePriority_runsInSubmissionOrder()
{
    TaskScheduler scheduler(1);
    Gate gate;
    RunOrder order;
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold());
    QVERIFY(gate.WaitForStarted(1));  // the only thread is busy: the rest queue up
    const QStringList names{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"),
                            QStringLiteral("d")};
    for (const QString& name : names) {
        scheduler.Submit(Lane::Decode, Priority::Thumbnail, order.Record(name));
    }
    gate.Release(1);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(order.GetNames(), names);
}

void TestTaskScheduler::submit_higherPriority_runsFirst()
{
    TaskScheduler scheduler(1);
    Gate gate;
    RunOrder order;
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold());
    QVERIFY(gate.WaitForStarted(1));
    scheduler.Submit(Lane::Decode, Priority::Background,
                     order.Record(QStringLiteral("background")));
    scheduler.Submit(Lane::Decode, Priority::Thumbnail,
                     order.Record(QStringLiteral("thumbnail 1")));
    scheduler.Submit(Lane::Decode, Priority::Preload, order.Record(QStringLiteral("preload")));
    scheduler.Submit(Lane::Decode, Priority::Thumbnail,
                     order.Record(QStringLiteral("thumbnail 2")));
    scheduler.Submit(Lane::Decode, Priority::Current, order.Record(QStringLiteral("current")));
    gate.Release(1);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(order.GetNames(),
             (QStringList{QStringLiteral("current"), QStringLiteral("preload"),
                          QStringLiteral("thumbnail 1"), QStringLiteral("thumbnail 2"),
                          QStringLiteral("background")}));
}

void TestTaskScheduler::constructor_threadCount_limitsDecodeTasksAtOnce()
{
    TaskScheduler scheduler(3);
    QCOMPARE(scheduler.GetThreadCount(Lane::Decode), 3);
    Gate gate;
    for (int i = 0; i < 6; ++i) {
        scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold());
    }
    QVERIFY(gate.WaitForStarted(3));
    gate.Release(6);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(gate.GetMostAtOnce(), 3);
}

void TestTaskScheduler::constructor_readThreads_limitsReadTasksAtOnce()
{
    // performance.read_thread_count
    TaskScheduler scheduler(8, 3);
    QCOMPARE(scheduler.GetThreadCount(Lane::Read), 3);
    Gate gate;
    for (int i = 0; i < 6; ++i) {
        scheduler.Submit(Lane::Read, Priority::Thumbnail, gate.Hold());
    }
    QVERIFY(gate.WaitForStarted(3));
    gate.Release(6);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(gate.GetMostAtOnce(), 3);
}

void TestTaskScheduler::setThreadCount_more_runsMoreAtOnce()
{
    // The settings changed while tasks wait: they start on the new threads.
    TaskScheduler scheduler(1);
    Gate gate;
    for (int i = 0; i < 4; ++i) {
        scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold());
    }
    QVERIFY(gate.WaitForStarted(1));
    scheduler.SetThreadCount(Lane::Decode, 3);
    QCOMPARE(scheduler.GetThreadCount(Lane::Decode), 3);
    QVERIFY(gate.WaitForStarted(2));
    gate.Release(4);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(gate.GetMostAtOnce(), 3);
}

void TestTaskScheduler::setThreadCount_fewer_runsFewerAtOnce()
{
    TaskScheduler scheduler(4, 3);
    scheduler.SetThreadCount(Lane::Decode, 1);
    scheduler.SetThreadCount(Lane::Read, 1);
    QCOMPARE(scheduler.GetThreadCount(Lane::Read), 1);
    Gate decode;
    Gate read;
    for (int i = 0; i < 3; ++i) {
        scheduler.Submit(Lane::Decode, Priority::Thumbnail, decode.Hold());
        scheduler.Submit(Lane::Read, Priority::Thumbnail, read.Hold());
    }
    for (int i = 0; i < 3; ++i) {
        QVERIFY(decode.WaitForStarted(1));
        QVERIFY(read.WaitForStarted(1));
        decode.Release(1);
        read.Release(1);
    }
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(decode.GetMostAtOnce(), 1);
    QCOMPARE(read.GetMostAtOnce(), 1);
}

void TestTaskScheduler::setThreadCount_zero_usesOnePerProcessor()
{
    TaskScheduler scheduler(2);
    scheduler.SetThreadCount(Lane::Decode, 0);
    QCOMPARE(scheduler.GetThreadCount(Lane::Decode), std::max(QThread::idealThreadCount(), 1));
}

void TestTaskScheduler::constructor_zeroThreads_usesOnePerProcessor()
{
    TaskScheduler scheduler(0);
    QCOMPARE(scheduler.GetThreadCount(Lane::Decode), std::max(QThread::idealThreadCount(), 1));
}

void TestTaskScheduler::submit_readLane_runsTwoAtOnce()
{
    // A hard disk reads a few files at a time instead of seeking between many.
    TaskScheduler scheduler(8);
    QCOMPARE(TaskScheduler::kDefaultReadThreads, 2);
    QCOMPARE(scheduler.GetThreadCount(Lane::Read), TaskScheduler::kDefaultReadThreads);
    Gate gate;
    for (int i = 0; i < 5; ++i) {
        scheduler.Submit(Lane::Read, Priority::Thumbnail, gate.Hold());
    }
    QVERIFY(gate.WaitForStarted(2));
    gate.Release(5);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(gate.GetMostAtOnce(), 2);
}

void TestTaskScheduler::submit_readLaneBusy_decodeTasksStillRun()
{
    // A slow disk keeps the reading threads busy; decoding goes on.
    TaskScheduler scheduler(2);
    Gate gate;
    scheduler.Submit(Lane::Read, Priority::Thumbnail, gate.Hold());
    scheduler.Submit(Lane::Read, Priority::Thumbnail, gate.Hold());
    QVERIFY(gate.WaitForStarted(2));
    std::atomic<bool> decoded{false};
    scheduler.Submit(Lane::Decode, Priority::Thumbnail,
                     [&decoded](const TaskToken&) { decoded = true; });
    QTRY_VERIFY_WITH_TIMEOUT(decoded.load(), kTimeoutMs);
    gate.Release(2);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
}

void TestTaskScheduler::cancel_beforeStart_taskNeverRuns()
{
    TaskScheduler scheduler(1);
    Gate gate;
    RunOrder order;
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold());
    QVERIFY(gate.WaitForStarted(1));
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, order.Record(QStringLiteral("kept 1")));
    const TaskTokenPtr dropped = scheduler.Submit(Lane::Decode, Priority::Thumbnail,
                                                  order.Record(QStringLiteral("dropped")));
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, order.Record(QStringLiteral("kept 2")));
    dropped->Cancel();
    gate.Release(1);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(order.GetNames(), (QStringList{QStringLiteral("kept 1"), QStringLiteral("kept 2")}));
}

void TestTaskScheduler::cancel_whileRunning_taskSeesIt()
{
    TaskScheduler scheduler;
    QSemaphore started;
    std::atomic<bool> saw_cancel{false};
    const TaskTokenPtr token =
        scheduler.Submit(Lane::Decode, Priority::Thumbnail, [&](const TaskToken& job) {
            started.release();
            saw_cancel = WaitForCancel(job);
        });
    QVERIFY(started.tryAcquire(1, kTimeoutMs));
    token->Cancel();
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QVERIFY(saw_cancel.load());
}

void TestTaskScheduler::submit_sameToken_continuationIsCancelledWithJob()
{
    // Reading a file, then decoding it: one job, cancelled as a whole.
    TaskScheduler scheduler(1);
    Gate gate;
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold());
    QVERIFY(gate.WaitForStarted(1));
    std::atomic<bool> decoded{false};
    const TaskTokenPtr job =
        scheduler.Submit(Lane::Read, Priority::Thumbnail, [](const TaskToken&) {});
    const TaskTokenPtr next = scheduler.Submit(
        Lane::Decode, Priority::Thumbnail, [&decoded](const TaskToken&) { decoded = true; }, job);
    QVERIFY(next == job);
    job->Cancel();
    gate.Release(1);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QVERIFY(!decoded.load());
}

void TestTaskScheduler::submit_workThrows_laterTasksStillRun()
{
    TaskScheduler scheduler(1);
    RunOrder order;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("task failed.*boom")));
    scheduler.Submit(Lane::Decode, Priority::Thumbnail,
                     [](const TaskToken&) { throw std::runtime_error("boom"); });
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, order.Record(QStringLiteral("after")));
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(order.GetNames(), QStringList{QStringLiteral("after")});
}

void TestTaskScheduler::destructor_runningAndQueued_cancelsAndWaits()
{
    std::atomic<bool> saw_cancel{false};
    std::atomic<bool> finished{false};
    std::atomic<bool> queued_ran{false};
    {
        TaskScheduler scheduler(1);
        QSemaphore started;
        scheduler.Submit(Lane::Decode, Priority::Thumbnail, [&](const TaskToken& token) {
            started.release();
            saw_cancel = WaitForCancel(token);
            finished = true;
        });
        scheduler.Submit(Lane::Decode, Priority::Thumbnail,
                         [&queued_ran](const TaskToken&) { queued_ran = true; });
        QVERIFY(started.tryAcquire(1, kTimeoutMs));
    }  // closing the program: the running task is told to stop and waited for
    QVERIFY(saw_cancel.load());
    QVERIFY(finished.load());
    QVERIFY(!queued_ran.load());
}

void TestTaskScheduler::destructor_submitWhileStopping_isRefused()
{
    std::atomic<bool> refused_cancelled{false};
    std::atomic<bool> continuation_ran{false};
    {
        TaskScheduler scheduler(1);
        QSemaphore started;
        scheduler.Submit(Lane::Read, Priority::Thumbnail, [&](const TaskToken& token) {
            started.release();
            WaitForCancel(token);
            // A read that finishes while the program closes hands over its decoding.
            const TaskTokenPtr next = scheduler.Submit(
                Lane::Decode, Priority::Thumbnail,
                [&continuation_ran](const TaskToken&) { continuation_ran = true; });
            refused_cancelled = next->IsCancelled();
        });
        QVERIFY(started.tryAcquire(1, kTimeoutMs));
    }
    QVERIFY(refused_cancelled.load());
    QVERIFY(!continuation_ran.load());
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestTaskScheduler)
#include "test_TaskScheduler.moc"
