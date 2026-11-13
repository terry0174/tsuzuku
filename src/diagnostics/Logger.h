#pragma once

#include <QString>

#include "diagnostics/LogLevel.h"

namespace tsuzuku {

struct LoggerOptions {
    QString log_dir;
    int max_files = 10;  // log files kept, including the new one
    LogLevel level = LogLevel::Info;
    bool echo = true;  // also pass messages on to the previous handler (debugger, stderr)
};

// Writes every Qt log message to a new log file for each run, and keeps the
// newest max_files files. Each line holds the time, level, category, thread and
// message, and is flushed at once so that the last messages survive a crash.
// Qt's message handler is global, so there is one logger per process.
class Logger {
public:
    // Opens a new log file and installs the message handler. On failure, returns
    // false with the reason; messages then only reach the previous handler.
    static bool Start(const LoggerOptions& options, QString* error = nullptr);

    // Restores the previous message handler and closes the file.
    static void Stop();

    // Changes which levels are written. The logger owns the QLoggingCategory
    // filter rules (setFilterRules replaces all of them), so other code should
    // not set rules; the QT_LOGGING_RULES environment variable still takes
    // precedence.
    static void SetLevel(LogLevel level);

    // The log file of this run; empty when none is open.
    static QString GetCurrentFile();
};

}  // namespace tsuzuku
