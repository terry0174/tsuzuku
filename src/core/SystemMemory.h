#pragma once

#include <QByteArray>
#include <QString>
#include <QtGlobal>

#include <optional>

namespace tsuzuku {

// How much more memory the program can have, and whether the system says it
// is low on memory (docs/milestones/M19-linux-cross-platform.md, 系統記憶體
// 不足時; 待處理清單 M18.5-R1):
// - Windows: the least of the commit the system has left (what allocations
//   fail on; GlobalMemoryStatusEx) and what the job the program may run in
//   still allows it (its limit less what the program has committed:
//   GlobalMemoryStatusEx does not count jobs, M18.5). Low: the system's
//   low-memory notification (physical memory).
// - Linux: the least of MemAvailable (/proc/meminfo) and what the limits of
//   the program's cgroup (version 2) and those above it still allow. Linux
//   seldom refuses memory: when it runs out, it ends programs (the OOM
//   killer). No notification.
// - Elsewhere (macOS, not supported): not known.
class SystemMemory {
public:
    struct State {
        std::optional<qint64> room;  // bytes; not known when none
        bool low = false;
    };

    // Now: a few system calls, or a few small files read.
    static State Query();

    // MemAvailable of /proc/meminfo, in bytes.
    static std::optional<qint64> ParseMemAvailable(const QByteArray& meminfo);
    // A cgroup's memory.max or memory.current, in bytes; none for "max" (no
    // limit) or what is not a number.
    static std::optional<qint64> ParseCgroupBytes(const QByteArray& value);
    // The program's cgroup in the version 2 hierarchy, from /proc/self/cgroup
    // ("0::/path"); none without it.
    static std::optional<QByteArray> ParseCgroupPath(const QByteArray& self_cgroup);
    // The least that the memory limits of the cgroup at path and of those
    // above it leave, under root (the cgroup file system, /sys/fs/cgroup);
    // none without a limit.
    static std::optional<qint64> CgroupRoom(const QString& root, const QByteArray& path);
    // The least memory limit of the cgroup at path and of those above it,
    // under root: what the programs in it can have (a container); none
    // without a limit.
    static std::optional<qint64> CgroupLimit(const QString& root, const QByteArray& path);
    // CgroupLimit() of this program's cgroup (Linux); none elsewhere.
    static std::optional<qint64> QueryCgroupLimit();
    static std::optional<qint64> Least(std::optional<qint64> a, std::optional<qint64> b);
};

}  // namespace tsuzuku
