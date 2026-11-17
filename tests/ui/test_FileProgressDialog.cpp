#include <QApplication>
#include <QDir>
#include <QEvent>
#include <QLabel>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>
#include <QThread>
#include <QWidget>

#include <atomic>
#include <memory>

#include "core/FileJob.h"
#include "ui/FileProgressDialog.h"

namespace tsuzuku {

namespace {

// How long a test waits at most for the work's thread.
constexpr int kWaitMs = 10000;

// Counts the times a widget is shown.
class ShowCounter : public QObject {
public:
    bool eventFilter(QObject* /*watched*/, QEvent* event) override
    {
        if (event->type() == QEvent::Show) {
            ++shown;
        }
        return false;
    }

    int shown = 0;
};

template <typename T>
T* Find(const QWidget* dialog, const char* name)
{
    return dialog->findChild<T*>(QLatin1String(name));
}

}  // namespace

class TestFileProgressDialog : public QObject {
    Q_OBJECT

private slots:
    void quickJob_isNeverShown();
    void longJob_isShownAfterTheDelay();
    void progress_showsTheItemTheBarAndTheCounts();
    void cancel_cancelsTheJobAndCloses();
    void escape_cancelsTheJob();
};

void TestFileProgressDialog::quickJob_isNeverShown()
{
    // Done within the delay: no dialog flashes.
    QWidget window;
    FileJob job([](IJobControl&) {});
    QSignalSpy finished(&job, &FileJob::Finished);
    job.Start();
    QPointer<FileProgressDialog> dialog = new FileProgressDialog(
        job, QStringLiteral("Copying"), QStringLiteral("Copying %1"), &window);
    ShowCounter counter;
    dialog->installEventFilter(&counter);
    QVERIFY(finished.wait(kWaitMs));
    QTRY_VERIFY(dialog.isNull());  // gone once the job is
    QCOMPARE(counter.shown, 0);
}

void TestFileProgressDialog::longJob_isShownAfterTheDelay()
{
    QWidget window;
    QSemaphore go;
    FileJob job([&go](IJobControl&) { go.tryAcquire(1, kWaitMs); });
    QSignalSpy finished(&job, &FileJob::Finished);
    job.Start();
    QPointer<FileProgressDialog> dialog = new FileProgressDialog(
        job, QStringLiteral("Copying"), QStringLiteral("Copying %1"), &window);
    QVERIFY(!dialog->isVisible());  // not at once
    QTRY_VERIFY_WITH_TIMEOUT(dialog->isVisible(), kWaitMs);
    QCOMPARE(dialog->windowTitle(), QStringLiteral("Copying"));
    QVERIFY(dialog->isModal());
    go.release();
    QVERIFY(finished.wait(kWaitMs));
    QTRY_VERIFY(dialog.isNull());
}

void TestFileProgressDialog::progress_showsTheItemTheBarAndTheCounts()
{
    QWidget window;
    QSemaphore go;
    const QString item = QDir::rootPath() + QStringLiteral("漫畫/第1卷/001.jpg");
    FileJob job([&go, item](IJobControl& control) {
        FileProgress progress;
        progress.current = item;
        progress.done_items = 120;
        progress.total_items = 480;
        progress.done_bytes = 1024 * 1024;
        progress.total_bytes = 4 * 1024 * 1024;
        control.Report(progress);
        go.tryAcquire(1, kWaitMs);
    });
    QSignalSpy finished(&job, &FileJob::Finished);
    QSignalSpy changed(&job, &FileJob::ProgressChanged);
    job.Start();
    QPointer<FileProgressDialog> dialog = new FileProgressDialog(
        job, QStringLiteral("Copying"), QStringLiteral("Copying %1"), &window);
    QVERIFY(changed.wait(kWaitMs));
    // The item with its folder: "第1卷\001.jpg" on Windows.
    const QString current = Find<QLabel>(dialog, "progressCurrent")->text();
    QVERIFY2(current.startsWith(QStringLiteral("Copying ")), qPrintable(current));
    QVERIFY2(current.endsWith(QDir::toNativeSeparators(QStringLiteral("第1卷/001.jpg"))),
             qPrintable(current));
    // The bytes: a quarter.
    const QProgressBar* bar = Find<QProgressBar>(dialog, "progressBar");
    QCOMPARE(double(bar->value() - bar->minimum()) / (bar->maximum() - bar->minimum()), 0.25);
    const QString counts = Find<QLabel>(dialog, "progressCounts")->text();
    QVERIFY2(counts.contains(QLatin1String("120")) && counts.contains(QLatin1String("480")),
             qPrintable(counts));
    go.release();
    QVERIFY(finished.wait(kWaitMs));
}

void TestFileProgressDialog::cancel_cancelsTheJobAndCloses()
{
    QWidget window;
    std::atomic<bool> saw_cancel{false};
    FileJob job([&saw_cancel](IJobControl& control) {
        while (!control.IsCanceled()) {
            QThread::yieldCurrentThread();
        }
        saw_cancel = true;
    });
    job.Start();
    QPointer<FileProgressDialog> dialog =
        new FileProgressDialog(job, QStringLiteral("Moving"), QStringLiteral("Moving %1"), &window);
    QTRY_VERIFY_WITH_TIMEOUT(dialog->isVisible(), kWaitMs);
    QPushButton* cancel = Find<QPushButton>(dialog, "progressCancel");
    QVERIFY(cancel != nullptr);
    QTest::mouseClick(cancel, Qt::LeftButton);
    QVERIFY(job.IsCanceled());
    QTRY_VERIFY_WITH_TIMEOUT(dialog.isNull(), kWaitMs);
    QVERIFY(saw_cancel);
}

void TestFileProgressDialog::escape_cancelsTheJob()
{
    // As the close button does: the dialog waits for the work to stop.
    QWidget window;
    FileJob job([](IJobControl& control) {
        while (!control.IsCanceled()) {
            QThread::yieldCurrentThread();
        }
    });
    QSignalSpy finished(&job, &FileJob::Finished);
    job.Start();
    QPointer<FileProgressDialog> dialog =
        new FileProgressDialog(job, QStringLiteral("Moving"), QStringLiteral("Moving %1"), &window);
    QTRY_VERIFY_WITH_TIMEOUT(dialog->isVisible(), kWaitMs);
    dialog->reject();
    QVERIFY(job.IsCanceled());
    QVERIFY(finished.wait(kWaitMs));
    QTRY_VERIFY(dialog.isNull());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestFileProgressDialog)
#include "test_FileProgressDialog.moc"
