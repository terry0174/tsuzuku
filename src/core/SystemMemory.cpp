#include "core/SystemMemory.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// windows.h first
#include <psapi.h>
#endif

namespace tsuzuku {

namespace {

// A file of the system (procfs, the cgroup file system): read to its end,
// its size is not known before.
QByteArray ReadSystemFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// The page cache of files not used lately in a cgroup's memory.stat
// ("inactive_file 12345"): room the system makes when memory is needed, as
// MemAvailable counts it (M31.5, 現況 2.14); 0 without it.
qint64 InactiveFile(const QByteArray& stat)
{
    for (const QByteArray& line : stat.split('\n')) {
        if (line.startsWith("inactive_file ")) {
            bool ok = false;
            const qint64 bytes = line.mid(14).trimmed().toLongLong(&ok);
            return ok && bytes > 0 ? bytes : 0;
        }
    }
    return 0;
}

}  // namespace

SystemMemory::State SystemMemory::Query()
{
    State state;
#ifdef Q_OS_WIN
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof status;
    if (GlobalMemoryStatusEx(&status)) {
        state.room = qint64(status.ullAvailPageFile);
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof counters;
    if (QueryInformationJobObject(nullptr, JobObjectExtendedLimitInformation, &limits,
                                  sizeof limits, nullptr) &&
        GetProcessMemoryInfo(GetCurrentProcess(),
                             reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                             sizeof counters)) {
        const DWORD flags = limits.BasicLimitInformation.LimitFlags;
        const auto left = [&counters](SIZE_T limit) {
            return std::max<qint64>(qint64(limit) - qint64(counters.PrivateUsage), 0);
        };
        if (flags & JOB_OBJECT_LIMIT_PROCESS_MEMORY) {
            state.room = Least(state.room, left(limits.ProcessMemoryLimit));
        }
        // What the job's other processes have is not counted: no public call
        // tells what a job has now, and the program starts few.
        if (flags & JOB_OBJECT_LIMIT_JOB_MEMORY) {
            state.room = Least(state.room, left(limits.JobMemoryLimit));
        }
    }
    // Made once and kept: the system signals through it while it is open.
    static const HANDLE low_memory =
        CreateMemoryResourceNotification(LowMemoryResourceNotification);
    BOOL low = FALSE;
    if (low_memory != nullptr && QueryMemoryResourceNotification(low_memory, &low)) {
        state.low = low != FALSE;
    }
#elif defined(Q_OS_MACOS)
    // Not known (not supported).
#else
    state.room = ParseMemAvailable(ReadSystemFile(QStringLiteral("/proc/meminfo")));
    if (const auto path = ParseCgroupPath(ReadSystemFile(QStringLiteral("/proc/self/cgroup")))) {
        state.room = Least(state.room, CgroupRoom(QStringLiteral("/sys/fs/cgroup"), *path));
    }
#endif
    return state;
}

std::optional<qint64> SystemMemory::ParseMemAvailable(const QByteArray& meminfo)
{
    // "MemAvailable:   12345678 kB"
    static constexpr char kName[] = "MemAvailable:";
    for (const QByteArray& line : meminfo.split('\n')) {
        if (!line.startsWith(kName)) {
            continue;
        }
        const QList<QByteArray> fields = line.mid(sizeof kName - 1).simplified().split(' ');
        bool ok = false;
        const qint64 kilobytes = fields.value(0).toLongLong(&ok);
        if (!ok || kilobytes < 0 || fields.value(1) != "kB") {
            return std::nullopt;
        }
        return kilobytes * 1024;
    }
    return std::nullopt;
}

std::optional<qint64> SystemMemory::ParseCgroupBytes(const QByteArray& value)
{
    bool ok = false;
    const qint64 bytes = value.trimmed().toLongLong(&ok);
    if (!ok || bytes < 0) {
        return std::nullopt;
    }
    return bytes;
}

std::optional<QByteArray> SystemMemory::ParseCgroupPath(const QByteArray& self_cgroup)
{
    for (const QByteArray& line : self_cgroup.split('\n')) {
        if (line.startsWith("0::")) {
            return line.mid(3);
        }
    }
    return std::nullopt;
}

std::optional<qint64> SystemMemory::CgroupRoom(const QString& root, const QByteArray& path)
{
    const QString top = QDir::cleanPath(root);
    QString dir = QDir::cleanPath(top + QLatin1Char('/') + QString::fromUtf8(path));
    std::optional<qint64> room;
    for (;;) {
        if (const auto max =
                ParseCgroupBytes(ReadSystemFile(dir + QStringLiteral("/memory.max")))) {
            // memory.current counts the page cache too, which the system
            // drops when memory is needed: not as used.
            const qint64 current =
                ParseCgroupBytes(ReadSystemFile(dir + QStringLiteral("/memory.current")))
                    .value_or(0);
            const qint64 used = std::max<qint64>(
                current - InactiveFile(ReadSystemFile(dir + QStringLiteral("/memory.stat"))), 0);
            room = Least(room, std::max<qint64>(*max - used, 0));
        }
        if (dir.length() <= top.length()) {
            return room;
        }
        dir = QFileInfo(dir).path();
    }
}

std::optional<qint64> SystemMemory::CgroupLimit(const QString& root, const QByteArray& path)
{
    const QString top = QDir::cleanPath(root);
    QString dir = QDir::cleanPath(top + QLatin1Char('/') + QString::fromUtf8(path));
    std::optional<qint64> limit;
    for (;;) {
        limit = Least(limit, ParseCgroupBytes(ReadSystemFile(dir + QStringLiteral("/memory.max"))));
        if (dir.length() <= top.length()) {
            return limit;
        }
        dir = QFileInfo(dir).path();
    }
}

std::optional<qint64> SystemMemory::QueryCgroupLimit()
{
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    return std::nullopt;
#else
    const auto path = ParseCgroupPath(ReadSystemFile(QStringLiteral("/proc/self/cgroup")));
    return path ? CgroupLimit(QStringLiteral("/sys/fs/cgroup"), *path) : std::nullopt;
#endif
}

std::optional<qint64> SystemMemory::Least(std::optional<qint64> a, std::optional<qint64> b)
{
    if (!a) {
        return b;
    }
    if (!b) {
        return a;
    }
    return std::min(*a, *b);
}

}  // namespace tsuzuku
