#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <optional>

#include "core/SystemMemory.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// windows.h first
#include <psapi.h>
#endif

namespace tsuzuku {

class TestSystemMemory : public QObject {
    Q_OBJECT

private slots:
    void parseMemAvailable_meminfo_bytes();
    void parseMemAvailable_noSuchLine_nothing();
    void parseCgroupBytes_number_bytes();
    void parseCgroupBytes_maxOrJunk_nothing();
    void parseCgroupPath_unifiedHierarchy_itsPath();
    void parseCgroupPath_noUnifiedHierarchy_nothing();
    void cgroupRoom_limitAbove_theLeastLeft();
    void cgroupRoom_noLimit_nothing();
    void cgroupRoom_pageCacheItCanDrop_notCountedAsUsed();
    void cgroupLimit_onItOrAbove_theLeast();
    void least_eitherUnknown_theOther();
    void query_thisComputer_roomKnownWhereItCanBe();
#ifdef Q_OS_WIN
    void query_inAJobWithAMemoryLimit_noMoreThanItLeaves();
#endif
};

void TestSystemMemory::parseMemAvailable_meminfo_bytes()
{
    const QByteArray meminfo =
        "MemTotal:       16303624 kB\n"
        "MemFree:         9310464 kB\n"
        "MemAvailable:   12345678 kB\n"
        "Buffers:           45644 kB\n";
    QCOMPARE(SystemMemory::ParseMemAvailable(meminfo), std::optional<qint64>(12345678LL * 1024));
}

void TestSystemMemory::parseMemAvailable_noSuchLine_nothing()
{
    // Linux before 3.14 had no MemAvailable.
    QCOMPARE(SystemMemory::ParseMemAvailable("MemTotal: 16303624 kB\nMemFree: 9310464 kB\n"),
             std::nullopt);
    QCOMPARE(SystemMemory::ParseMemAvailable(QByteArray()), std::nullopt);
}

void TestSystemMemory::parseCgroupBytes_number_bytes()
{
    QCOMPARE(SystemMemory::ParseCgroupBytes("314572800\n"), std::optional<qint64>(314572800));
    QCOMPARE(SystemMemory::ParseCgroupBytes("0"), std::optional<qint64>(0));
}

void TestSystemMemory::parseCgroupBytes_maxOrJunk_nothing()
{
    QCOMPARE(SystemMemory::ParseCgroupBytes("max\n"), std::nullopt);  // no limit
    QCOMPARE(SystemMemory::ParseCgroupBytes(""), std::nullopt);
    QCOMPARE(SystemMemory::ParseCgroupBytes("12ab"), std::nullopt);
    QCOMPARE(SystemMemory::ParseCgroupBytes("-5"), std::nullopt);
}

void TestSystemMemory::parseCgroupPath_unifiedHierarchy_itsPath()
{
    QCOMPARE(SystemMemory::ParseCgroupPath("0::/user.slice/user-1000.slice/run-r1.scope\n"),
             std::optional<QByteArray>("/user.slice/user-1000.slice/run-r1.scope"));
    // Hybrid: the version 1 controllers first.
    QCOMPARE(SystemMemory::ParseCgroupPath("12:memory:/user.slice\n1:name=systemd:/a\n0::/a/b\n"),
             std::optional<QByteArray>("/a/b"));
}

void TestSystemMemory::parseCgroupPath_noUnifiedHierarchy_nothing()
{
    QCOMPARE(SystemMemory::ParseCgroupPath("12:memory:/user.slice\n1:name=systemd:/a\n"),
             std::nullopt);
    QCOMPARE(SystemMemory::ParseCgroupPath(QByteArray()), std::nullopt);
}

void TestSystemMemory::cgroupRoom_limitAbove_theLeastLeft()
{
    // A limit may be on the cgroup or above it (a scope in a slice): the
    // least any of them leaves.
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto write = [&root](const QString& path, const QByteArray& content) {
        QDir().mkpath(QFileInfo(root.filePath(path)).absolutePath());
        QFile file(root.filePath(path));
        return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
    };
    QVERIFY(write(QStringLiteral("memory.max"), "max\n"));  // the root has none anyway
    QVERIFY(write(QStringLiteral("a/memory.max"), "1000\n"));
    QVERIFY(write(QStringLiteral("a/memory.current"), "400\n"));
    QVERIFY(write(QStringLiteral("a/b/memory.max"), "max\n"));
    QVERIFY(write(QStringLiteral("a/b/memory.current"), "300\n"));
    QVERIFY(write(QStringLiteral("a/b/c/memory.max"), "800\n"));
    QVERIFY(write(QStringLiteral("a/b/c/memory.current"), "100\n"));
    QCOMPARE(SystemMemory::CgroupRoom(root.path(), "/a/b/c"), std::optional<qint64>(600));
    QCOMPARE(SystemMemory::CgroupRoom(root.path(), "/a/b"), std::optional<qint64>(600));
    // Over the limit already (memory.current counts the page cache too).
    QVERIFY(write(QStringLiteral("a/memory.current"), "1200\n"));
    QCOMPARE(SystemMemory::CgroupRoom(root.path(), "/a/b"), std::optional<qint64>(0));
}

void TestSystemMemory::cgroupRoom_noLimit_nothing()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("a"))));
    QFile max(root.filePath(QStringLiteral("a/memory.max")));
    QVERIFY(max.open(QIODevice::WriteOnly));
    max.write("max\n");
    max.close();
    QCOMPARE(SystemMemory::CgroupRoom(root.path(), "/a"), std::nullopt);
    // No such cgroup (cgroup version 1, or no cgroup file system).
    QCOMPARE(SystemMemory::CgroupRoom(root.path(), "/x/y"), std::nullopt);
}

void TestSystemMemory::cgroupRoom_pageCacheItCanDrop_notCountedAsUsed()
{
    // memory.current counts the files read (the page cache), which the
    // system drops when memory is needed: after a while of reading, "low"
    // for good (M31.5, 現況 2.14). The inactive files are room, as
    // MemAvailable counts them.
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto write = [&root](const QString& path, const QByteArray& content) {
        QDir().mkpath(QFileInfo(root.filePath(path)).absolutePath());
        QFile file(root.filePath(path));
        return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
    };
    QVERIFY(write(QStringLiteral("a/memory.max"), "1000\n"));
    QVERIFY(write(QStringLiteral("a/memory.current"), "900\n"));
    QVERIFY(write(QStringLiteral("a/memory.stat"),
                  "anon 300\nfile 600\nactive_file 100\ninactive_file 500\n"));
    QCOMPARE(SystemMemory::CgroupRoom(root.path(), "/a"), std::optional<qint64>(600));
}

void TestSystemMemory::cgroupLimit_onItOrAbove_theLeast()
{
    // What a container's programs can have: its limit, or one above it.
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const auto write = [&root](const QString& path, const QByteArray& content) {
        QDir().mkpath(QFileInfo(root.filePath(path)).absolutePath());
        QFile file(root.filePath(path));
        return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
    };
    QVERIFY(write(QStringLiteral("a/memory.max"), "4000\n"));
    QVERIFY(write(QStringLiteral("a/b/memory.max"), "max\n"));
    QVERIFY(write(QStringLiteral("a/b/c/memory.max"), "6000\n"));
    QCOMPARE(SystemMemory::CgroupLimit(root.path(), "/a/b/c"), std::optional<qint64>(4000));
    QCOMPARE(SystemMemory::CgroupLimit(root.path(), "/a/b"), std::optional<qint64>(4000));
    QVERIFY(write(QStringLiteral("x/memory.max"), "max\n"));
    QCOMPARE(SystemMemory::CgroupLimit(root.path(), "/x"), std::nullopt);
}

void TestSystemMemory::least_eitherUnknown_theOther()
{
    using Bytes = std::optional<qint64>;
    QCOMPARE(SystemMemory::Least(Bytes(5), Bytes(7)), Bytes(5));
    QCOMPARE(SystemMemory::Least(Bytes(7), Bytes(5)), Bytes(5));
    QCOMPARE(SystemMemory::Least(std::nullopt, Bytes(7)), Bytes(7));
    QCOMPARE(SystemMemory::Least(Bytes(5), std::nullopt), Bytes(5));
    QCOMPARE(SystemMemory::Least(std::nullopt, std::nullopt), std::nullopt);
}

void TestSystemMemory::query_thisComputer_roomKnownWhereItCanBe()
{
    // Windows and Linux tell; macOS is not supported (only built).
    const SystemMemory::State state = SystemMemory::Query();
#ifdef Q_OS_MACOS
    QVERIFY(!state.room.has_value());
#else
    QVERIFY(state.room.has_value());
    QVERIFY2(*state.room > 0, qPrintable(QString::number(*state.room)));
#endif
}

#ifdef Q_OS_WIN
void TestSystemMemory::query_inAJobWithAMemoryLimit_noMoreThanItLeaves()
{
    // As the memory check's --limit-mb (M18.5): this process in a job that
    // lets it have 256 MiB more than now, the room no more than that, though
    // the system has more. The limit is lifted at the end: a process cannot
    // leave its job.
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof counters;
    QVERIFY(GetProcessMemoryInfo(GetCurrentProcess(),
                                 reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                                 sizeof counters));
    const qint64 more = qint64(256) << 20;
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    QVERIFY(job != nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    limits.ProcessMemoryLimit = SIZE_T(counters.PrivateUsage) + SIZE_T(more);
    QVERIFY(
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits));
    QVERIFY(AssignProcessToJobObject(job, GetCurrentProcess()));
    const SystemMemory::State state = SystemMemory::Query();
    limits.BasicLimitInformation.LimitFlags = 0;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
    CloseHandle(job);
    QVERIFY(state.room.has_value());
    QVERIFY2(*state.room <= more && *state.room > more / 2,
             qPrintable(QString::number(*state.room)));
}
#endif

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestSystemMemory)
#include "test_SystemMemory.moc"
