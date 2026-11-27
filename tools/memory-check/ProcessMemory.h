#pragma once

#include <QString>

#include <optional>

namespace tsuzuku::memory_check {

// The process's own memory, in MiB: what it committed (Windows: its private
// bytes; Linux: its private memory in use, as Linux commits nothing ahead)
// and what of it is in RAM.
struct ProcessMemory {
    double commit = 0;
    double working_set = 0;
};

// Nothing where it cannot be read (macOS, which is not supported).
// Thread-safe.
std::optional<ProcessMemory> ReadOwnMemory();

// Lets the process commit at most limit_mb MiB from now on, as if the system
// had no more (Windows: a job object). False, with the reason in error, where
// it cannot.
bool LimitCommit(int limit_mb, QString* error);

}  // namespace tsuzuku::memory_check
