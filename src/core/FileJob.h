#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>

class QThread;

namespace tsuzuku {

// How far a long file operation is (docs/milestones/M6.5-file-management.md,
// 圖 4).
struct FileProgress {
    QString current;         // the path of the item being handled
    qint64 done_items = 0;   // files and folders
    qint64 total_items = 0;  // 0 while they are being counted
    qint64 done_bytes = 0;
    qint64 total_bytes = 0;
};

// What a long file operation reports its progress to, and asks whether it
// should stop.
class IJobControl {
public:
    virtual ~IJobControl() = default;

    // The user canceled: the operation stops at its next step.
    virtual bool IsCanceled() const = 0;
    virtual void Report(const FileProgress& progress) = 0;
};

// Runs a long file operation (copying, moving, deleting) on a thread of its
// own, so that the window goes on painting, and passes its progress to the
// thread that started it. One job runs once.
class FileJob : public QObject {
    Q_OBJECT

public:
    // How often the progress reaches the window: smooth enough to watch,
    // and not so often that showing it slows the work.
    static constexpr int kProgressIntervalMs = 100;

    using Work = std::function<void(IJobControl& control)>;

    explicit FileJob(Work work, QObject* parent = nullptr);
    // Cancels the work, if it runs, and waits for it to stop.
    ~FileJob() override;

    FileJob(const FileJob&) = delete;
    FileJob& operator=(const FileJob&) = delete;

    // Starts the work on a thread of its own.
    void Start();
    // Asks the work to stop at its next step; Finished() follows once it has.
    void Cancel();
    bool IsCanceled() const;
    // From Start() until Finished().
    bool IsRunning() const { return running_; }
    // What the work reported last.
    FileProgress GetProgress() const;

signals:
    // The work reported progress: at most every kProgressIntervalMs, and
    // once more before Finished() with what it reported last.
    void ProgressChanged(const FileProgress& progress);
    // The work returned, done or canceled.
    void Finished();

private:
    class Control;

    // Passes the progress on when the work reported since the last time.
    void PassProgress();
    void OnThreadFinished();

    Work work_;
    std::unique_ptr<Control> control_;  // shared with the work's thread
    std::unique_ptr<QThread> thread_;
    QTimer timer_;
    bool running_ = false;
};

}  // namespace tsuzuku
