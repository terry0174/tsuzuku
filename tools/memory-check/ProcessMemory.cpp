#include "ProcessMemory.h"

#include <QtGlobal>

#ifdef Q_OS_WIN
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
// After windows.h.
#include <psapi.h>
#endif

#ifdef Q_OS_LINUX
#include <QFile>

#include "MemoryCheck.h"
#endif

namespace tsuzuku::memory_check {

namespace {

[[maybe_unused]] constexpr double kBytesPerMib = 1024.0 * 1024.0;

}  // namespace

std::optional<ProcessMemory> ReadOwnMemory()
{
#if defined(Q_OS_WIN)
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    if (!GetProcessMemoryInfo(GetCurrentProcess(),
                              reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                              sizeof(counters))) {
        return std::nullopt;
    }
    return ProcessMemory{double(counters.PrivateUsage) / kBytesPerMib,
                         double(counters.WorkingSetSize) / kBytesPerMib};
#elif defined(Q_OS_LINUX)
    QFile file(QStringLiteral("/proc/self/status"));
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    const std::optional<ProcStatus> status = ParseProcStatus(file.readAll());
    if (!status) {
        return std::nullopt;
    }
    return ProcessMemory{status->private_mb, status->resident_mb};
#else
    return std::nullopt;
#endif
}

bool LimitCommit(int limit_mb, QString* error)
{
#ifdef Q_OS_WIN
    // The handle stays open: the job lasts as long as the process anyway.
    const HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job == nullptr) {
        *error =
            QStringLiteral("cannot create a job object (Windows error %1)").arg(GetLastError());
        return false;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    limits.ProcessMemoryLimit = static_cast<SIZE_T>(limit_mb) << 20;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
        !AssignProcessToJobObject(job, GetCurrentProcess())) {
        *error = QStringLiteral("cannot limit the memory (Windows error %1)").arg(GetLastError());
        CloseHandle(job);
        return false;
    }
    return true;
#else
    Q_UNUSED(limit_mb);
    *error = QStringLiteral("--limit-mb works on Windows only");
    return false;
#endif
}

}  // namespace tsuzuku::memory_check
