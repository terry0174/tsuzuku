#include "diagnostics/StartupTimeline.h"

#include <QElapsedTimer>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(Q_OS_LINUX)
#include <unistd.h>
#include <QFile>
#elif defined(Q_OS_MACOS)
#include <sys/sysctl.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include "diagnostics/LogCategories.h"

namespace tsuzuku::StartupTimeline {

namespace {

struct State {
    QMutex mutex;
    QElapsedTimer clock;   // from the first step
    double offset_ms = 0;  // the process's age at the first step
    bool started = false;  // the log
    QStringList steps;
    QStringList once;  // the steps of MarkOnce() noted
};

State& GetState()
{
    static State state;
    return state;
}

void Log(const QString& line)
{
    qCDebug(lcApp).noquote() << "Start:" << line;
}

}  // namespace

std::optional<double> ProcessAgeMs()
{
#ifdef Q_OS_WIN
    FILETIME creation{};
    FILETIME exit{};
    FILETIME kernel{};
    FILETIME user{};
    if (!GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user)) {
        return std::nullopt;
    }
    FILETIME now{};
    GetSystemTimePreciseAsFileTime(&now);
    const auto ticks = [](const FILETIME& time) {  // of 100 ns
        return (static_cast<quint64>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
    };
    return static_cast<double>(ticks(now) - ticks(creation)) / 10000.0;
#elif defined(Q_OS_LINUX)
    // The start in clock ticks since the boot (the 22nd field of
    // /proc/self/stat, after the name in parentheses, which may hold
    // spaces), against the time since the boot: to 10 ms.
    QFile stat(QStringLiteral("/proc/self/stat"));
    QFile uptime(QStringLiteral("/proc/uptime"));
    if (!stat.open(QIODevice::ReadOnly) || !uptime.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    const QByteArray text = stat.readAll();
    const qsizetype name_end = text.lastIndexOf(')');
    if (name_end < 0) {
        return std::nullopt;
    }
    const QList<QByteArray> fields = text.mid(name_end + 2).split(' ');  // from the 3rd
    const long ticks_per_second = sysconf(_SC_CLK_TCK);
    bool start_ok = false;
    bool uptime_ok = false;
    const double start = fields.value(19).toDouble(&start_ok);
    const double up = uptime.readAll().split(' ').value(0).toDouble(&uptime_ok);
    if (!start_ok || !uptime_ok || ticks_per_second <= 0) {
        return std::nullopt;
    }
    return std::max(0.0, (up - start / static_cast<double>(ticks_per_second)) * 1000.0);
#elif defined(Q_OS_MACOS)
    int name[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, getpid()};
    struct kinfo_proc info{};
    size_t size = sizeof(info);
    if (sysctl(name, 4, &info, &size, nullptr, 0) != 0 || size == 0) {
        return std::nullopt;
    }
    const timeval start = info.kp_proc.p_starttime;
    timeval now{};
    gettimeofday(&now, nullptr);
    return static_cast<double>(now.tv_sec - start.tv_sec) * 1000.0 +
           static_cast<double>(now.tv_usec - start.tv_usec) / 1000.0;
#else
    return std::nullopt;
#endif
}

void Mark(const QString& step)
{
    State& state = GetState();
    QMutexLocker lock(&state.mutex);
    if (!state.clock.isValid()) {
        state.clock.start();
        state.offset_ms = ProcessAgeMs().value_or(0);
    }
    const double ms = state.offset_ms + static_cast<double>(state.clock.nsecsElapsed()) / 1e6;
    const QString line = QStringLiteral("%1 at %2 ms").arg(step).arg(ms, 0, 'f', 1);
    state.steps << line;
    if (state.started) {
        lock.unlock();
        Log(line);
    }
}

void MarkOnce(const QString& step)
{
    State& state = GetState();
    {
        QMutexLocker lock(&state.mutex);
        if (state.once.contains(step)) {
            return;
        }
        state.once << step;
    }
    Mark(step);
}

void LogStarted()
{
    State& state = GetState();
    QStringList kept;
    {
        QMutexLocker lock(&state.mutex);
        state.started = true;
        kept = state.steps;
    }
    for (const QString& line : kept) {
        Log(line);
    }
}

QStringList GetSteps()
{
    State& state = GetState();
    QMutexLocker lock(&state.mutex);
    return state.steps;
}

void Reset()
{
    State& state = GetState();
    QMutexLocker lock(&state.mutex);
    state.clock.invalidate();
    state.offset_ms = 0;
    state.started = false;
    state.steps.clear();
    state.once.clear();
}

}  // namespace tsuzuku::StartupTimeline
