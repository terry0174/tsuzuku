#include <QDeadlineTimer>
#include <QMutex>
#include <QRegularExpression>
#include <QSemaphore>
#include <QStringList>
#include <QTest>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <memory>
#include <stdexcept>

#include "utils/TaskScheduler.h"

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(Q_OS_LINUX)
#include <sys/resource.h>
#include <unistd.h>
#else
#include <pthread.h>
#endif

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
        return [state = state_](const TaskToken&) {
            const int now = ++state->running;
            int seen = state->most.load();
            while (now > seen && !state->most.compare_exchange_weak(seen, now)) {
            }
            state->started.release();
            state->gate.tryAcquire(1, kTimeoutMs);
            --state->running;
        };
    }

    // Waits until count held tasks are running.
    bool WaitForStarted(int count) { return state_->started.tryAcquire(count, kTimeoutMs); }

    void Release(int count) { state_->gate.release(count); }

    int GetMostAtOnce() const { return state_->most.load(); }

private:
    // Shared with the tasks held: released, they may still be leaving the
    // semaphore, or counting themselves out, when the gate is gone (M12-R6,
    // as M12 did for test_AnimationPlayer).
    struct State {
        QSemaphore started;
        QSemaphore gate;
        std::atomic<int> running{0};
        std::atomic<int> most{0};
    };
    std::shared_ptr<State> state_ = std::make_shared<State>();
};

// A task that records its name in order, then waits for gate.
TaskScheduler::Work NamedHold(RunOrder& order, Gate& gate, const QString& name)
{
    TaskScheduler::Work record = order.Record(name);
    TaskScheduler::Work hold = gate.Hold();
    return [record, hold](const TaskToken& token) {
        record(token);
        hold(token);
    };
}

// The priority the system schedules the calling thread by, higher first:
// Windows' thread priority, Linux's nice value (per thread, lower first),
// the POSIX thread priority elsewhere.
int SystemPriorityOfThisThread()
{
#if defined(Q_OS_WIN)
    return GetThreadPriority(GetCurrentThread());
#elif defined(Q_OS_LINUX)
    return -getpriority(PRIO_PROCESS, id_t(gettid()));
#else
    int policy = 0;
    sched_param param{};
    pthread_getschedparam(pthread_self(), &policy, &param);
    return param.sched_priority;
#endif
}

// What a decoding task needs while it runs, and holds while it waits.
TaskScheduler::Memory Needs(qint64 needs, qint64 holds = 0)
{
    return TaskScheduler::Memory{needs, holds};
}

}  // namespace

class TestTaskScheduler : public QObject {
    Q_OBJECT

private slots:
    void submit_task_runsOnBackgroundThread();
    void submit_task_runsWithLowPriority();
    void submit_eachLane_runsBelowThePriorityOfTheInterfaceThread();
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
    // The decoding memory budget (docs/milestones/M18.5-memory.md).
    void constructor_memoryBudget_noneByDefault();
    void submit_memoryWithinBudget_runsTogether();
    void submit_memoryOverBudget_waitsForTheRunning();
    void submit_memoryLargerThanBudget_runsAlone();
    void submit_memoryHigherPriority_getsTheRoomFirst();
    void submit_noMemory_isNotLimited();
    void submit_heldWhileWaiting_countsAgainstTheRoom();
    void setMemoryBudget_raised_startsTheWaiting();
    void submit_cancelledHoldersDropped_everyWaitingThatFitsStarts();
    void submit_readAhead_thumbnailReadsWaitForDecoding();
    void cancel_queuedHolding_freesTheReadAhead();
    void submit_tinyBudgetNothingWaiting_thumbnailReadsRun();
    void getPeakMemoryInUse_mostTheRunningNeeded();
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

void TestTaskScheduler::submit_eachLane_runsBelowThePriorityOfTheInterfaceThread()
{
    // What the system schedules by (M32 work item 5, R2-P26): Qt ignores
    // QThread::LowPriority on Linux, where the background threads ran at
    // the interface thread's priority, a busy decoding slowing its painting.
    TaskScheduler scheduler;
    const int interface_thread = SystemPriorityOfThisThread();
    std::atomic<int> read_priority{interface_thread};
    std::atomic<int> decode_priority{interface_thread};
    scheduler.Submit(Lane::Read, Priority::Thumbnail, [&read_priority](const TaskToken&) {
        read_priority = SystemPriorityOfThisThread();
    });
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, [&decode_priority](const TaskToken&) {
        decode_priority = SystemPriorityOfThisThread();
    });
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QVERIFY2(read_priority.load() < interface_thread,
             qPrintable(QStringLiteral("%1, %2").arg(read_priority.load()).arg(interface_thread)));
    QVERIFY2(
        decode_priority.load() < interface_thread,
        qPrintable(QStringLiteral("%1, %2").arg(decode_priority.load()).arg(interface_thread)));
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

void TestTaskScheduler::constructor_memoryBudget_noneByDefault()
{
    TaskScheduler scheduler(2);
    QCOMPARE(scheduler.GetMemoryBudget(), qint64(0));
    Gate gate;
    for (int i = 0; i < 2; ++i) {
        scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold(), nullptr, Needs(1000));
    }
    QVERIFY(gate.WaitForStarted(2));  // no budget: both at once
    gate.Release(2);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
}

void TestTaskScheduler::submit_memoryWithinBudget_runsTogether()
{
    TaskScheduler scheduler(4);
    scheduler.SetMemoryBudget(100);
    QCOMPARE(scheduler.GetMemoryBudget(), qint64(100));
    Gate gate;
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold(), nullptr, Needs(40));
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold(), nullptr, Needs(60));
    QVERIFY(gate.WaitForStarted(2));
    gate.Release(2);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(gate.GetMostAtOnce(), 2);
}

void TestTaskScheduler::submit_memoryOverBudget_waitsForTheRunning()
{
    // Two large pictures do not decode at once: the second waits, its thread free.
    TaskScheduler scheduler(4);
    scheduler.SetMemoryBudget(100);
    Gate gate;
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold(), nullptr, Needs(60));
    QVERIFY(gate.WaitForStarted(1));
    for (int i = 0; i < 2; ++i) {
        scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold(), nullptr, Needs(60));
    }
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.GetWaitingForMemory(Lane::Decode), 2, kTimeoutMs);
    for (int i = 0; i < 2; ++i) {
        gate.Release(1);
        QVERIFY(gate.WaitForStarted(1));
        QTRY_COMPARE_WITH_TIMEOUT(scheduler.GetWaitingForMemory(Lane::Decode), 1 - i, kTimeoutMs);
    }
    gate.Release(1);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(gate.GetMostAtOnce(), 1);
}

void TestTaskScheduler::submit_memoryLargerThanBudget_runsAlone()
{
    // A picture larger than the whole budget waits for the others to end,
    // then decodes alone; those after it wait for it, even small ones.
    TaskScheduler scheduler(4);
    scheduler.SetMemoryBudget(100);
    Gate gate;
    RunOrder order;
    scheduler.Submit(Lane::Decode, Priority::Thumbnail,
                     NamedHold(order, gate, QStringLiteral("small 1")), nullptr, Needs(40));
    QVERIFY(gate.WaitForStarted(1));
    scheduler.Submit(Lane::Decode, Priority::Thumbnail,
                     NamedHold(order, gate, QStringLiteral("large")), nullptr, Needs(150));
    scheduler.Submit(Lane::Decode, Priority::Thumbnail,
                     NamedHold(order, gate, QStringLiteral("small 2")), nullptr, Needs(40));
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.GetWaitingForMemory(Lane::Decode), 2, kTimeoutMs);
    gate.Release(1);
    QVERIFY(gate.WaitForStarted(1));  // the large one, alone
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.GetWaitingForMemory(Lane::Decode), 1, kTimeoutMs);
    gate.Release(1);
    QVERIFY(gate.WaitForStarted(1));
    gate.Release(1);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(gate.GetMostAtOnce(), 1);
    QCOMPARE(order.GetNames(), (QStringList{QStringLiteral("small 1"), QStringLiteral("large"),
                                            QStringLiteral("small 2")}));
}

void TestTaskScheduler::submit_memoryHigherPriority_getsTheRoomFirst()
{
    // The page on screen before the thumbnails that waited longer.
    TaskScheduler scheduler(4);
    scheduler.SetMemoryBudget(100);
    Gate gate;
    RunOrder order;
    scheduler.Submit(Lane::Decode, Priority::Thumbnail,
                     NamedHold(order, gate, QStringLiteral("running")), nullptr, Needs(60));
    QVERIFY(gate.WaitForStarted(1));
    scheduler.Submit(Lane::Decode, Priority::Thumbnail,
                     NamedHold(order, gate, QStringLiteral("thumbnail")), nullptr, Needs(60));
    scheduler.Submit(Lane::Decode, Priority::Current,
                     NamedHold(order, gate, QStringLiteral("current")), nullptr, Needs(60));
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.GetWaitingForMemory(Lane::Decode), 2, kTimeoutMs);
    for (int i = 0; i < 2; ++i) {
        gate.Release(1);
        QVERIFY(gate.WaitForStarted(1));
    }
    gate.Release(1);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(gate.GetMostAtOnce(), 1);
    QCOMPARE(order.GetNames(), (QStringList{QStringLiteral("running"), QStringLiteral("current"),
                                            QStringLiteral("thumbnail")}));
}

void TestTaskScheduler::submit_noMemory_isNotLimited()
{
    // Tasks that do not say what they need (scaling to the size shown) run
    // as the threads allow.
    TaskScheduler scheduler(3);
    scheduler.SetMemoryBudget(1);
    Gate gate;
    for (int i = 0; i < 6; ++i) {
        scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold());
    }
    QVERIFY(gate.WaitForStarted(3));
    gate.Release(6);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(gate.GetMostAtOnce(), 3);
    QCOMPARE(scheduler.GetWaitingForMemory(Lane::Decode), 0);
}

void TestTaskScheduler::submit_heldWhileWaiting_countsAgainstTheRoom()
{
    // A file read and waiting to be decoded holds its content: less room is
    // left for the others.
    TaskScheduler scheduler(4);
    scheduler.SetMemoryBudget(100);
    Gate gate;
    RunOrder order;
    scheduler.Submit(Lane::Decode, Priority::Current,
                     NamedHold(order, gate, QStringLiteral("running")), nullptr, Needs(40));
    QVERIFY(gate.WaitForStarted(1));
    // Waits (40 + 70 > 100), holding 30.
    scheduler.Submit(Lane::Decode, Priority::Thumbnail,
                     NamedHold(order, gate, QStringLiteral("thumbnail")), nullptr, Needs(70, 30));
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.GetWaitingForMemory(Lane::Decode), 1, kTimeoutMs);
    // 40 + 40 would fit, but not with the 30 held.
    scheduler.Submit(Lane::Decode, Priority::Current,
                     NamedHold(order, gate, QStringLiteral("page")), nullptr, Needs(40));
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.GetWaitingForMemory(Lane::Decode), 2, kTimeoutMs);
    for (int i = 0; i < 2; ++i) {
        gate.Release(1);
        QVERIFY(gate.WaitForStarted(1));
    }
    gate.Release(1);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(gate.GetMostAtOnce(), 1);
    QCOMPARE(order.GetNames(), (QStringList{QStringLiteral("running"), QStringLiteral("page"),
                                            QStringLiteral("thumbnail")}));
}

void TestTaskScheduler::submit_cancelledHoldersDropped_everyWaitingThatFitsStarts()
{
    // Files held by tasks cancelled before they ran (the preloads of pages
    // turned away) are dropped when a decoding thread looks next: every task
    // waiting that fits then starts, not only the one that thread takes
    // (M18.5's review).
    TaskScheduler scheduler(4);
    scheduler.SetMemoryBudget(100);
    Gate gate;
    scheduler.Submit(Lane::Decode, Priority::Current, gate.Hold(), nullptr, Needs(30));
    QVERIFY(gate.WaitForStarted(1));
    // Holding 50 while it waits; needing 80, it cannot start yet.
    const TaskTokenPtr cancelled =
        scheduler.Submit(Lane::Decode, Priority::Background, gate.Hold(), nullptr, Needs(80, 50));
    // Two waiting for the room it holds: 30 + 50 + 30 is more than 100.
    for (int i = 0; i < 2; ++i) {
        scheduler.Submit(Lane::Decode, Priority::Preload, gate.Hold(), nullptr, Needs(30));
    }
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.GetWaitingForMemory(Lane::Decode), 3, kTimeoutMs);
    cancelled->Cancel();
    // The next task looks: the two, and it, fit now (30 + 30 + 30 + 10),
    // while the first still runs.
    scheduler.Submit(Lane::Decode, Priority::Background, gate.Hold(), nullptr, Needs(10));
    QTRY_COMPARE_WITH_TIMEOUT(gate.GetMostAtOnce(), 4, kTimeoutMs / 2);
    gate.Release(4);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
}

void TestTaskScheduler::setMemoryBudget_raised_startsTheWaiting()
{
    TaskScheduler scheduler(4);
    scheduler.SetMemoryBudget(100);
    Gate gate;
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold(), nullptr, Needs(60));
    QVERIFY(gate.WaitForStarted(1));
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold(), nullptr, Needs(60));
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.GetWaitingForMemory(Lane::Decode), 1, kTimeoutMs);
    scheduler.SetMemoryBudget(200);   // the settings changed
    QVERIFY(gate.WaitForStarted(1));  // while the first still runs
    gate.Release(2);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(gate.GetMostAtOnce(), 2);
}

void TestTaskScheduler::submit_readAhead_thumbnailReadsWaitForDecoding()
{
    // Files read and waiting to be decoded count in the budget: past a
    // quarter of it, no more thumbnails are read until decoding takes them;
    // the page on screen still is.
    TaskScheduler scheduler(1);
    scheduler.SetMemoryBudget(100);
    Gate decode;
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, decode.Hold(), nullptr, Needs(10));
    QVERIFY(decode.WaitForStarted(1));  // the only decoding thread is busy
    std::atomic<bool> decoded{false};
    scheduler.Submit(
        Lane::Decode, Priority::Thumbnail, [&decoded](const TaskToken&) { decoded = true; },
        nullptr, Needs(40, 30));
    std::atomic<bool> thumbnail_read{false};
    scheduler.Submit(Lane::Read, Priority::Thumbnail,
                     [&thumbnail_read](const TaskToken&) { thumbnail_read = true; });
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.GetWaitingForMemory(Lane::Read), 1, kTimeoutMs);
    std::atomic<bool> page_read{false};
    scheduler.Submit(Lane::Read, Priority::Current,
                     [&page_read](const TaskToken&) { page_read = true; });
    QTRY_VERIFY_WITH_TIMEOUT(page_read.load(), kTimeoutMs);
    QVERIFY(!thumbnail_read.load());
    decode.Release(1);  // the waiting file is decoded: its content no longer waits
    QTRY_VERIFY_WITH_TIMEOUT(thumbnail_read.load(), kTimeoutMs);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QVERIFY(decoded.load());
    QCOMPARE(scheduler.GetWaitingForMemory(Lane::Read), 0);
}

void TestTaskScheduler::cancel_queuedHolding_freesTheReadAhead()
{
    // A waiting file whose job is cancelled (scrolled away) is dropped
    // without decoding: reading goes on.
    TaskScheduler scheduler(1);
    scheduler.SetMemoryBudget(100);
    Gate decode;
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, decode.Hold(), nullptr, Needs(10));
    QVERIFY(decode.WaitForStarted(1));
    std::atomic<bool> dropped_ran{false};
    const TaskTokenPtr dropped = scheduler.Submit(
        Lane::Decode, Priority::Thumbnail, [&dropped_ran](const TaskToken&) { dropped_ran = true; },
        nullptr, Needs(40, 30));
    std::atomic<bool> thumbnail_read{false};
    scheduler.Submit(Lane::Read, Priority::Thumbnail,
                     [&thumbnail_read](const TaskToken&) { thumbnail_read = true; });
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.GetWaitingForMemory(Lane::Read), 1, kTimeoutMs);
    dropped->Cancel();
    decode.Release(1);
    QTRY_VERIFY_WITH_TIMEOUT(thumbnail_read.load(), kTimeoutMs);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QVERIFY(!dropped_ran.load());
}

void TestTaskScheduler::submit_tinyBudgetNothingWaiting_thumbnailReadsRun()
{
    // A budget too small for any file (a quarter of it is nothing): with no
    // file waiting to be decoded, thumbnails are still read, one after the
    // other being decoded.
    TaskScheduler scheduler(2);
    scheduler.SetMemoryBudget(1);
    std::atomic<int> read{0};
    for (int i = 0; i < 3; ++i) {
        scheduler.Submit(Lane::Read, Priority::Thumbnail, [&](const TaskToken&) {
            ++read;
            scheduler.Submit(
                Lane::Decode, Priority::Thumbnail, [](const TaskToken&) {}, nullptr,
                Needs(100, 10));
        });
    }
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(read.load(), 3);
}

void TestTaskScheduler::getPeakMemoryInUse_mostTheRunningNeeded()
{
    TaskScheduler scheduler(4);
    scheduler.SetMemoryBudget(100);
    QCOMPARE(scheduler.GetPeakMemoryInUse(), qint64(0));
    Gate gate;
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold(), nullptr, Needs(60));
    scheduler.Submit(Lane::Decode, Priority::Thumbnail, gate.Hold(), nullptr, Needs(30));
    QVERIFY(gate.WaitForStarted(2));
    gate.Release(2);
    QVERIFY(scheduler.WaitForIdle(kTimeoutMs));
    QCOMPARE(scheduler.GetPeakMemoryInUse(), qint64(90));
    scheduler.ResetPeakMemoryInUse();
    QCOMPARE(scheduler.GetPeakMemoryInUse(), qint64(0));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestTaskScheduler)
#include "test_TaskScheduler.moc"
