#include "core/FileJob.h"

#include <QMutex>
#include <QMutexLocker>
#include <QThread>

#include <atomic>
#include <optional>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <objbase.h>
#endif

namespace tsuzuku {

// What the work and the window share: whether to stop, and the progress.
class FileJob::Control : public IJobControl {
public:
    bool IsCanceled() const override { return canceled_.load(std::memory_order_relaxed); }

    void Report(const FileProgress& progress) override
    {
        const QMutexLocker lock(&mutex_);
        progress_ = progress;
        changed_ = true;
    }

    void Cancel() { canceled_.store(true, std::memory_order_relaxed); }

    FileProgress GetProgress() const
    {
        const QMutexLocker lock(&mutex_);
        return progress_;
    }

    // The progress, when the work reported since the last call.
    std::optional<FileProgress> TakeChange()
    {
        const QMutexLocker lock(&mutex_);
        if (!changed_) {
            return std::nullopt;
        }
        changed_ = false;
        return progress_;
    }

private:
    std::atomic<bool> canceled_{false};
    mutable QMutex mutex_;
    FileProgress progress_;  // guarded by mutex_
    bool changed_ = false;   // guarded by mutex_
};

FileJob::FileJob(Work work, QObject* parent)
    : QObject(parent), work_(std::move(work)), control_(std::make_unique<Control>())
{
    timer_.setInterval(kProgressIntervalMs);
    connect(&timer_, &QTimer::timeout, this, &FileJob::PassProgress);
}

FileJob::~FileJob()
{
    if (thread_) {
        control_->Cancel();
        thread_->wait();
    }
}

void FileJob::Start()
{
    Q_ASSERT(!thread_);
    thread_.reset(QThread::create([this] {
#ifdef Q_OS_WIN
        // The trash of Windows (IFileOperation) works in a single-threaded
        // apartment.
        const HRESULT com =
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
#endif
        work_(*control_);
#ifdef Q_OS_WIN
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
#endif
    }));
    // Emitted on the work's thread: queued to this one.
    connect(thread_.get(), &QThread::finished, this, &FileJob::OnThreadFinished);
    running_ = true;
    timer_.start();
    thread_->start();
}

void FileJob::Cancel()
{
    control_->Cancel();
}

bool FileJob::IsCanceled() const
{
    return control_->IsCanceled();
}

FileProgress FileJob::GetProgress() const
{
    return control_->GetProgress();
}

void FileJob::PassProgress()
{
    if (const std::optional<FileProgress> progress = control_->TakeChange()) {
        emit ProgressChanged(*progress);
    }
}

void FileJob::OnThreadFinished()
{
    timer_.stop();
    running_ = false;
    PassProgress();
    emit Finished();
}

}  // namespace tsuzuku
