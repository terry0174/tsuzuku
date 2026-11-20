#pragma once

#include <QList>
#include <QMutex>
#include <QThreadPool>
#include <QWaitCondition>

#include <array>
#include <atomic>
#include <deque>
#include <functional>
#include <memory>

namespace tsuzuku {

// Tells the tasks of one job (for example reading a file, then decoding it)
// that the job is no longer wanted. Thread-safe.
class TaskToken {
public:
    void Cancel() { cancelled_.store(true, std::memory_order_relaxed); }
    bool IsCancelled() const { return cancelled_.load(std::memory_order_relaxed); }

private:
    std::atomic<bool> cancelled_{false};
};

using TaskTokenPtr = std::shared_ptr<TaskToken>;

// Runs background work in priority order, and lets it be cancelled
// (docs/project_plan.md, 多執行緒載入; docs/milestones/M5-thumbnails.md,
// TaskScheduler). Tasks run on two groups of threads: a few that read files,
// one or two at a time and in order, so that a hard disk does not seek back
// and forth between many files; and the threads that decode, one per
// processor by default. The threads run at low priority, so that scrolling
// and painting stay smooth. Tasks hand their results to the UI themselves, by
// queuing a call to an object of the main thread.
class TaskScheduler {
public:
    enum class Lane {
        Read,    // reading files and listing folders
        Decode,  // decoding and scaling images
    };

    // Tasks of a higher priority start first; tasks of the same priority in
    // the order they were submitted.
    enum class Priority {
        Current,     // the page on screen (M7)
        Preload,     // the pages around it (M8)
        Thumbnail,   // thumbnails
        Background,  // what no one looks at yet: the error list's check (M10)
    };

    using Work = std::function<void(const TaskToken& token)>;

    // The threads that read files unless told otherwise
    // (performance.read_thread_count): a hard disk reads a few files at a
    // time instead of seeking between many.
    static constexpr int kDefaultReadThreads = 2;

    // decode_threads: the threads that decode (performance.thread_count);
    // 0 for one per processor. read_threads: the threads that read files.
    explicit TaskScheduler(int decode_threads = 0, int read_threads = kDefaultReadThreads);

    // Drops the tasks not started yet, cancels the running ones and waits for
    // them to return.
    ~TaskScheduler();

    TaskScheduler(const TaskScheduler&) = delete;
    TaskScheduler& operator=(const TaskScheduler&) = delete;

    int GetThreadCount(Lane lane) const;
    // Changes how many tasks of lane run at once, also while tasks wait or
    // run (the settings changed): more start at once, or none starts until
    // fewer run. 0 is one per processor.
    void SetThreadCount(Lane lane, int count);

    // Queues work to run on a thread of lane. It runs unless its job is
    // cancelled before it starts; while it runs, it checks the token between
    // its steps and returns early once cancelled. token: the job the task
    // belongs to, for example the job of the reading task that hands its file
    // over for decoding; a new job when null. Returns the job's token. Can be
    // called from any thread, including from a task; refused (with the token
    // cancelled) while the scheduler is being destroyed.
    TaskTokenPtr Submit(Lane lane, Priority priority, Work work, TaskTokenPtr token = nullptr);

    // Waits until no task is queued or running, at most timeout_ms
    // milliseconds (-1 for no limit): false on timeout. Not from a task.
    bool WaitForIdle(int timeout_ms = -1);

private:
    struct Task {
        TaskTokenPtr token;
        Work work;
    };

    struct LaneState {
        std::array<std::deque<Task>, 4> queues;  // by priority
        QThreadPool pool;
    };

    LaneState& StateOf(Lane lane);
    const LaneState& StateOf(Lane lane) const;

    // Runs on a thread of lane: takes the first task of the highest priority
    // that is not cancelled, if any, and runs it. Each submitted task starts
    // one of these, so there are always enough to run every task.
    void RunNext(Lane lane);

    // With mutex_ held: one task fewer to wait for.
    void TaskDone();

    mutable QMutex mutex_;
    QWaitCondition idle_;
    int outstanding_ = 0;  // tasks queued or running
    bool stopping_ = false;
    QList<TaskTokenPtr> running_;  // the jobs of the running tasks
    LaneState read_;
    LaneState decode_;
};

}  // namespace tsuzuku
