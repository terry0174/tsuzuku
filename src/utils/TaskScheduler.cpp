#include "utils/TaskScheduler.h"

#include <QDeadlineTimer>
#include <QThread>

#include <algorithm>
#include <exception>
#include <initializer_list>
#include <optional>
#include <utility>

#include "diagnostics/LogCategories.h"

#ifdef Q_OS_LINUX
#include <sys/resource.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#endif

namespace tsuzuku {

namespace {

#ifdef Q_OS_LINUX
// How far below the interface thread the background threads run on Linux,
// where the nice value, per thread, is the priority (M32 work item 5,
// measured in WSL with thumbnails made on every processor: the slowest 5% of
// the interface thread's paintings took 12-17 ms at its priority and 7-12 ms
// at 10, against 6 ms without them; the thumbnails as fast). 19 is the
// lowest there is.
constexpr int kBackgroundNice = 10;
constexpr int kLowestNice = 19;

// The nice value of the calling thread; 0 when it cannot be told.
int NiceOfThisThread()
{
    errno = 0;
    const int nice = getpriority(PRIO_PROCESS, id_t(gettid()));
    return nice == -1 && errno != 0 ? 0 : nice;
}
#endif

}  // namespace

TaskScheduler::TaskScheduler(int decode_threads, int read_threads)
{
    read_.pool.setObjectName(QStringLiteral("tsuzuku.read"));
    decode_.pool.setObjectName(QStringLiteral("tsuzuku.decode"));
    SetThreadCount(Lane::Read, read_threads);
    SetThreadCount(Lane::Decode, decode_threads);
    for (LaneState* state : {&read_, &decode_}) {
        state->pool.setThreadPriority(QThread::LowPriority);
    }
#ifdef Q_OS_LINUX
    background_nice_ = std::min(NiceOfThisThread() + kBackgroundNice, kLowestNice);
#endif
}

void TaskScheduler::SetThreadCount(Lane lane, int count)
{
    // QThreadPool starts threads for the waiting tasks when there may be more,
    // and lets the extra ones end when there may be fewer.
    StateOf(lane).pool.setMaxThreadCount(count > 0 ? count
                                                   : std::max(QThread::idealThreadCount(), 1));
}

TaskScheduler::~TaskScheduler()
{
    {
        QMutexLocker lock(&mutex_);
        stopping_ = true;
        for (LaneState* state : {&read_, &decode_}) {
            for (std::deque<Task>& queue : state->queues) {
                for (Task& task : queue) {
                    task.token->Cancel();
                    TaskDone();
                }
                queue.clear();
            }
            state->waiting = 0;
        }
        memory_held_ = 0;
        for (const TaskTokenPtr& token : running_) {
            token->Cancel();
        }
    }
    // Submit() and RetryWaiting() start no more threads now, so the running
    // tasks are the last.
    read_.pool.waitForDone();
    decode_.pool.waitForDone();
}

int TaskScheduler::GetThreadCount(Lane lane) const
{
    return StateOf(lane).pool.maxThreadCount();
}

void TaskScheduler::SetMemoryBudget(qint64 bytes)
{
    QMutexLocker lock(&mutex_);
    memory_budget_ = std::max<qint64>(bytes, 0);
    RetryWaiting(Lane::Decode);
    RetryWaiting(Lane::Read);
}

qint64 TaskScheduler::GetMemoryBudget() const
{
    QMutexLocker lock(&mutex_);
    return memory_budget_;
}

qint64 TaskScheduler::GetPeakMemoryInUse() const
{
    QMutexLocker lock(&mutex_);
    return peak_memory_in_use_;
}

void TaskScheduler::ResetPeakMemoryInUse()
{
    QMutexLocker lock(&mutex_);
    peak_memory_in_use_ = 0;
}

int TaskScheduler::GetWaitingForMemory(Lane lane) const
{
    QMutexLocker lock(&mutex_);
    const LaneState& state = StateOf(lane);
    qsizetype queued = 0;
    for (const std::deque<Task>& queue : state.queues) {
        queued += static_cast<qsizetype>(queue.size());
    }
    // Calls whose tasks were dropped since do not count.
    return static_cast<int>(std::min<qsizetype>(state.waiting, queued));
}

TaskTokenPtr TaskScheduler::Submit(Lane lane, Priority priority, Work work, TaskTokenPtr token,
                                   Memory memory)
{
    if (!token) {
        token = std::make_shared<TaskToken>();
    }
    if (!work) {
        return token;  // nothing to run
    }
    QMutexLocker lock(&mutex_);
    if (stopping_) {
        token->Cancel();
        return token;
    }
    LaneState& state = StateOf(lane);
    if (lane == Lane::Decode) {
        memory.needs = std::max<qint64>(memory.needs, 0);
        memory.holds = std::max<qint64>(memory.holds, 0);
        memory_held_ += memory.holds;
    } else {
        memory = Memory{};  // a reading task does not know its file yet
    }
    state.queues[static_cast<size_t>(priority)].push_back(
        Task{token, std::move(work), priority, memory});
    ++outstanding_;
    // Started with the lock held, so that the destructor never misses one.
    state.pool.start([this, lane] { RunNext(lane); });
    return token;
}

bool TaskScheduler::WaitForIdle(int timeout_ms)
{
    const QDeadlineTimer deadline =
        timeout_ms < 0 ? QDeadlineTimer(QDeadlineTimer::Forever) : QDeadlineTimer(timeout_ms);
    QMutexLocker lock(&mutex_);
    while (outstanding_ > 0) {
        if (!idle_.wait(&mutex_, deadline)) {
            return outstanding_ == 0;
        }
    }
    return true;
}

TaskScheduler::LaneState& TaskScheduler::StateOf(Lane lane)
{
    return lane == Lane::Read ? read_ : decode_;
}

const TaskScheduler::LaneState& TaskScheduler::StateOf(Lane lane) const
{
    return lane == Lane::Read ? read_ : decode_;
}

bool TaskScheduler::HasRoom(Lane lane, const Task& task) const
{
    if (memory_budget_ <= 0) {
        return true;
    }
    if (lane == Lane::Read) {
        // The page on screen and those around it are read whatever waits;
        // with no file waiting, any (a quarter of a tiny budget is nothing).
        if (task.priority == Priority::Current || task.priority == Priority::Preload ||
            memory_held_ == 0) {
            return true;
        }
        return memory_held_ < memory_budget_ / kReadAheadShare;
    }
    if (task.memory.needs == 0 || memory_in_use_ == 0) {
        return true;  // not limited, or alone: larger than the budget, or after a wait
    }
    const qint64 held_by_others = memory_held_ - task.memory.holds;
    return memory_in_use_ + held_by_others + task.memory.needs <= memory_budget_;
}

void TaskScheduler::RetryWaiting(Lane lane)
{
    LaneState& state = StateOf(lane);
    for (; state.waiting > 0; --state.waiting) {
        if (!stopping_) {
            state.pool.start([this, lane] { RunNext(lane); });
        }
    }
}

void TaskScheduler::DropCancelled(Lane lane)
{
    qint64 freed = 0;
    for (std::deque<Task>& queue : StateOf(lane).queues) {
        for (auto it = queue.begin(); it != queue.end();) {
            if (it->token->IsCancelled()) {
                freed += it->memory.holds;
                it = queue.erase(it);
                TaskDone();  // dropped without running
            } else {
                ++it;
            }
        }
    }
    if (freed > 0) {
        memory_held_ -= freed;
        RetryWaiting(Lane::Read);
        // And every decoding task waiting for the room they held, not only
        // the one this thread takes (M18.5's review).
        RetryWaiting(Lane::Decode);
    }
}

void TaskScheduler::LowerThisThread() const
{
#ifdef Q_OS_LINUX
    // A thread of the pool started by another one (a reading task submits
    // the decoding) is as low already.
    thread_local bool lowered = false;
    if (lowered) {
        return;
    }
    lowered = true;
    if (NiceOfThisThread() < background_nice_ &&
        setpriority(PRIO_PROCESS, id_t(gettid()), background_nice_) != 0) {
        qCDebug(lcApp) << "Cannot lower the priority of a background thread:"
                       << std::strerror(errno);
    }
#endif
}

void TaskScheduler::RunNext(Lane lane)
{
    LowerThisThread();
    std::optional<Task> task;
    {
        QMutexLocker lock(&mutex_);
        DropCancelled(lane);
        LaneState& state = StateOf(lane);
        const auto first =
            std::find_if(state.queues.begin(), state.queues.end(),
                         [](const std::deque<Task>& queue) { return !queue.empty(); });
        if (first == state.queues.end()) {
            return;  // its task was cancelled, or taken by an earlier thread
        }
        if (!HasRoom(lane, first->front())) {
            ++state.waiting;  // RetryWaiting() calls again when memory is freed
            return;
        }
        task = std::move(first->front());
        first->pop_front();
        if (lane == Lane::Decode) {
            memory_held_ -= task->memory.holds;
            memory_in_use_ += task->memory.needs;
            peak_memory_in_use_ = std::max(peak_memory_in_use_, memory_in_use_);
            if (task->memory.holds > 0) {
                RetryWaiting(Lane::Read);  // fewer files wait
            }
        }
        running_.append(task->token);
    }

    try {
        task->work(*task->token);
    } catch (const std::exception& exception) {
        qCWarning(lcApp).noquote() << "A background task failed:" << exception.what();
    } catch (...) {
        qCWarning(lcApp) << "A background task failed with an unknown exception";
    }
    // What the work holds (for example the content of a file) is released
    // here, on the background thread.
    const TaskTokenPtr token = std::move(task->token);
    const qint64 needed = task->memory.needs;
    task.reset();

    QMutexLocker lock(&mutex_);
    running_.removeOne(token);
    if (needed > 0) {
        memory_in_use_ -= needed;
        RetryWaiting(Lane::Decode);
    }
    TaskDone();
}

void TaskScheduler::TaskDone()
{
    if (--outstanding_ == 0) {
        idle_.wakeAll();
    }
}

}  // namespace tsuzuku
