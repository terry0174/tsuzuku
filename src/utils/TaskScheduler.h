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

// The memory a decoding task needs (docs/milestones/M18.5-memory.md,
// 解碼的記憶體預算), in bytes; zero for a task that does not say.
// TaskScheduler::Memory; out of the class, as Clang and GCC want a default
// argument of it complete.
struct TaskMemory {
    qint64 needs = 0;  // while it runs: what it allocates, what it holds included
    qint64 holds = 0;  // while it waits to run: what it was given (a file's content)
};

// Runs background work in priority order, and lets it be cancelled
// (docs/project_plan.md, 多執行緒載入; docs/milestones/M5-thumbnails.md,
// TaskScheduler). Tasks run on two groups of threads: a few that read files,
// one or two at a time and in order, so that a hard disk does not seek back
// and forth between many files; and the threads that decode, one per
// processor by default. The threads run at low priority, so that scrolling
// and painting stay smooth: below the thread that made the scheduler (the
// interface thread), on Linux by their nice value (docs/milestones/
// M32-performance-settings.md, 實作時的決定 6). Tasks hand their results to
// the UI themselves, by queuing a call to an object of the main thread.
//
// Decoding tasks may say what memory they need (docs/milestones/
// M18.5-memory.md, 解碼的記憶體預算). With a budget, the first task waits
// in its queue, its thread free, until the running ones leave room for it
// and the files read and waiting to be decoded; one larger than the whole
// budget runs alone. The tasks after it wait too, so that a large page is
// not kept waiting by small thumbnails.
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
    using Memory = TaskMemory;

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
    // memory: for a decoding task, what it needs (SetMemoryBudget()); ignored
    // for reading tasks.
    TaskTokenPtr Submit(Lane lane, Priority priority, Work work, TaskTokenPtr token = nullptr,
                        Memory memory = {});

    // Waits until no task is queued or running, at most timeout_ms
    // milliseconds (-1 for no limit): false on timeout. Not from a task.
    bool WaitForIdle(int timeout_ms = -1);

    // What the decoding tasks may need at once, in bytes
    // (performance.decode_memory_limit_mb); 0, the default, for no limit.
    void SetMemoryBudget(qint64 bytes);
    qint64 GetMemoryBudget() const;

    // The most the running decoding tasks needed at once, since the last
    // reset (tests, tsuzuku-memory-check).
    qint64 GetPeakMemoryInUse() const;
    void ResetPeakMemoryInUse();

    // The tasks of lane whose turn came but that wait for memory: decoding
    // tasks the budget has no room for, reading tasks of thumbnails while
    // too many files wait to be decoded (tests).
    int GetWaitingForMemory(Lane lane) const;

    // Reading tasks of thumbnails wait while the files read and waiting to
    // be decoded hold this part of the budget or more (1 / kReadAheadShare).
    static constexpr int kReadAheadShare = 4;

private:
    struct Task {
        TaskTokenPtr token;
        Work work;
        Priority priority = Priority::Current;
        Memory memory;  // decoding tasks only
    };

    struct LaneState {
        std::array<std::deque<Task>, 4> queues;  // by priority
        QThreadPool pool;
        // RunNext() calls that found no memory for the first task and
        // returned: started again when memory is freed.
        int waiting = 0;
    };

    LaneState& StateOf(Lane lane);
    const LaneState& StateOf(Lane lane) const;

    // Runs on a thread of lane: takes the first task of the highest priority
    // that is not cancelled, if any, and runs it when there is memory for it
    // (HasRoom()); otherwise returns, and runs again when memory is freed.
    // Each submitted task starts one of these, so there are always enough to
    // run every task.
    void RunNext(Lane lane);
    // On the thread of a task, once each: below the interface thread on
    // Linux, where Qt ignores QThread::LowPriority (nothing elsewhere: Qt's
    // priority is the system's).
    void LowerThisThread() const;

    // With mutex_ held: whether task, the first of lane, may start now.
    bool HasRoom(Lane lane, const Task& task) const;
    // With mutex_ held: starts again the RunNext() calls of lane that waited
    // for memory.
    void RetryWaiting(Lane lane);
    // With mutex_ held: drops the cancelled tasks of lane, wherever they are
    // in the queues, with what they hold.
    void DropCancelled(Lane lane);

    // With mutex_ held: one task fewer to wait for.
    void TaskDone();

    mutable QMutex mutex_;
    QWaitCondition idle_;
    qint64 memory_budget_ = 0;
    qint64 memory_in_use_ = 0;  // what the running decoding tasks need
    qint64 memory_held_ = 0;    // what the queued decoding tasks hold
    qint64 peak_memory_in_use_ = 0;
    int outstanding_ = 0;  // tasks queued or running
    bool stopping_ = false;
    QList<TaskTokenPtr> running_;  // the jobs of the running tasks
#ifdef Q_OS_LINUX
    // The nice value of the threads (LowerThisThread()), below the thread
    // that made the scheduler. Linux only: Clang tells of a private field not
    // used (-Wunused-private-field) on the other systems.
    int background_nice_ = 0;
#endif
    LaneState read_;
    LaneState decode_;
};

}  // namespace tsuzuku
