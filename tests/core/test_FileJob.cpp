#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>
#include <QThread>

#include <atomic>
#include <memory>

#include "core/FileJob.h"

namespace tsuzuku {

namespace {

// How long a test waits at most for the work's thread.
constexpr int kWaitMs = 10000;

// Lets the work wait for the test, without a fixed sleep: QSemaphore::tryAcquire
// returns as soon as the test releases.
bool WaitFor(QSemaphore& semaphore)
{
    return semaphore.tryAcquire(1, kWaitMs);
}

}  // namespace

class TestFileJob : public QObject {
    Q_OBJECT

private slots:
    void start_runsTheWorkOnAnotherThread();
    void isRunning_fromStartUntilFinished();
    void report_reachesTheStartingThread();
    void report_theLastOneComesBeforeFinished();
    void cancel_stopsTheWork();
    void destroy_whileRunning_cancelsAndWaits();
};

void TestFileJob::start_runsTheWorkOnAnotherThread()
{
    QThread* work_thread = nullptr;
    FileJob job([&work_thread](IJobControl&) { work_thread = QThread::currentThread(); });
    QSignalSpy finished(&job, &FileJob::Finished);
    job.Start();
    QVERIFY(finished.wait(kWaitMs));
    QVERIFY(work_thread != nullptr);
    QVERIFY(work_thread != QThread::currentThread());
}

void TestFileJob::isRunning_fromStartUntilFinished()
{
    QSemaphore go;
    FileJob job([&go](IJobControl&) { WaitFor(go); });
    QVERIFY(!job.IsRunning());
    QSignalSpy finished(&job, &FileJob::Finished);
    job.Start();
    QVERIFY(job.IsRunning());
    go.release();
    QVERIFY(finished.wait(kWaitMs));
    QVERIFY(!job.IsRunning());
}

void TestFileJob::report_reachesTheStartingThread()
{
    QSemaphore seen;
    FileJob job([&seen](IJobControl& control) {
        FileProgress progress;
        progress.current = QStringLiteral("D:/作品A/001.jpg");
        progress.done_items = 1;
        progress.total_items = 4;
        progress.done_bytes = 100;
        progress.total_bytes = 400;
        control.Report(progress);
        WaitFor(seen);  // until the test has it, so that it does not come with Finished()
    });
    QThread* signal_thread = nullptr;
    connect(&job, &FileJob::ProgressChanged, this,
            [&signal_thread] { signal_thread = QThread::currentThread(); });
    QSignalSpy changed(&job, &FileJob::ProgressChanged);
    QSignalSpy finished(&job, &FileJob::Finished);
    job.Start();
    QVERIFY(changed.wait(kWaitMs));
    QVERIFY(finished.isEmpty());
    QCOMPARE(signal_thread, QThread::currentThread());
    const auto progress = changed.first().first().value<FileProgress>();
    QCOMPARE(progress.current, QStringLiteral("D:/作品A/001.jpg"));
    QCOMPARE(progress.done_items, 1);
    QCOMPARE(progress.total_items, 4);
    QCOMPARE(progress.done_bytes, 100);
    QCOMPARE(progress.total_bytes, 400);
    QCOMPARE(job.GetProgress().done_items, 1);
    seen.release();
    QVERIFY(finished.wait(kWaitMs));
}

void TestFileJob::report_theLastOneComesBeforeFinished()
{
    FileJob job([](IJobControl& control) {
        for (int done = 1; done <= 1000; ++done) {
            FileProgress progress;
            progress.done_items = done;
            progress.total_items = 1000;
            control.Report(progress);
        }
    });
    QList<qint64> events;  // done_items of each report; -1 for Finished()
    connect(&job, &FileJob::ProgressChanged, this,
            [&events](const FileProgress& progress) { events << progress.done_items; });
    connect(&job, &FileJob::Finished, this, [&events] { events << -1; });
    QSignalSpy finished(&job, &FileJob::Finished);
    job.Start();
    QVERIFY(finished.wait(kWaitMs));
    QVERIFY(events.size() >= 2);
    QCOMPARE(events.last(), -1);
    QCOMPARE(events[events.size() - 2], 1000);
    // Not each report: they are passed on at most every kProgressIntervalMs.
    QVERIFY(events.size() < 100);
}

void TestFileJob::cancel_stopsTheWork()
{
    std::atomic<bool> saw_cancel{false};
    QSemaphore started;
    FileJob job([&saw_cancel, &started](IJobControl& control) {
        started.release();
        while (!control.IsCanceled()) {
            QThread::yieldCurrentThread();
        }
        saw_cancel = true;
    });
    QSignalSpy finished(&job, &FileJob::Finished);
    job.Start();
    QVERIFY(WaitFor(started));
    QVERIFY(!job.IsCanceled());
    job.Cancel();
    QVERIFY(job.IsCanceled());
    QVERIFY(finished.wait(kWaitMs));
    QVERIFY(saw_cancel);
    QVERIFY(!job.IsRunning());
}

void TestFileJob::destroy_whileRunning_cancelsAndWaits()
{
    // Destroying a running job cancels it (or the work would never stop
    // here), and the work's last step, let through by another thread once
    // the work saw the cancel, is done when the destructor returns.
    std::atomic<bool> returned{false};
    std::atomic<bool> may_return{false};
    QSemaphore started;
    QSemaphore saw_cancel;
    auto job = std::make_unique<FileJob>([&](IJobControl& control) {
        started.release();
        while (!control.IsCanceled()) {
            QThread::yieldCurrentThread();
        }
        saw_cancel.release();
        while (!may_return) {
            QThread::yieldCurrentThread();
        }
        returned = true;
    });
    job->Start();
    QVERIFY(WaitFor(started));
    const std::unique_ptr<QThread> releaser(QThread::create([&] {
        WaitFor(saw_cancel);
        may_return = true;
    }));
    releaser->start();
    job.reset();
    QVERIFY(returned);
    releaser->wait();
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestFileJob)
#include "test_FileJob.moc"
