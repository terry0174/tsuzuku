#pragma once

#include <QString>

#include <functional>

#include "MemoryCheck.h"

namespace tsuzuku::memory_check {

// Runs the scenario of options with the program's window, drawn off screen,
// and the default settings in a temporary folder (portable, so that nothing
// of the user's is read or written). Writes the checkpoints, then the
// summary, through write. Returns the exit code (Usage()).
int Run(const Options& options, const std::function<void(const QString&)>& write);

}  // namespace tsuzuku::memory_check
