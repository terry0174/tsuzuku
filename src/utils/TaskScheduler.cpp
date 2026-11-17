#include "utils/TaskScheduler.h"

#include <QDeadlineTimer>
#include <QThread>

#include <algorithm>
#include <exception>
#include <initializer_list>
#include <optional>
#include <utility>

#include "diagnostics/LogCategories.h"

namespace tsuzuku {

TaskScheduler::TaskScheduler(int decode_threads, int read_threads)
{
    read_.pool.setObjectName(QStringLiteral("tsuzuku.read"));
    decode_.pool.setObjectName(QStringLiteral("tsuzuku.decode"));
    SetThreadCount(Lane::Read, read_threads);
    SetThreadCount(Lane::Decode, decode_threads);
    for (LaneState* state : {&read_, &decode_}) {
        state->pool.setThreadPriority(QThread::LowPriority);
    }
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
        }
        for (const TaskTokenPtr& token : running_) {
            token->Cancel();
        }
    }
    // Submit() starts no more threads now, so the running tasks are the last.
    read_.pool.waitForDone();
    decode_.pool.waitForDone();
}

int TaskScheduler::GetThreadCount(Lane lane) const
{
    return StateOf(lane).pool.maxThreadCount();
}

TaskTokenPtr TaskScheduler::Submit(Lane lane, Priority priority, Work work, TaskTokenPtr token)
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
    state.queues[static_cast<size_t>(priority)].push_back(Task{token, std::move(work)});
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

void TaskScheduler::RunNext(Lane lane)
{
    std::optional<Task> task;
    {
        QMutexLocker lock(&mutex_);
        for (std::deque<Task>& queue : StateOf(lane).queues) {
            while (!task && !queue.empty()) {
                Task next = std::move(queue.front());
                queue.pop_front();
                if (next.token->IsCancelled()) {
                    TaskDone();  // dropped without running
                } else {
                    task = std::move(next);
                }
            }
            if (task) {
                break;
            }
        }
        if (!task) {
            return;  // its task was cancelled, or taken by an earlier thread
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
    task.reset();

    QMutexLocker lock(&mutex_);
    running_.removeOne(token);
    TaskDone();
}

void TaskScheduler::TaskDone()
{
    if (--outstanding_ == 0) {
        idle_.wakeAll();
    }
}

}  // namespace tsuzuku
