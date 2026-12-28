#include "diagnostics/Logger.h"

#include <atomic>
#include <cstdlib>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>

#include "diagnostics/CrashHandler.h"

namespace tsuzuku {

namespace {

struct LoggerState {
    QMutex mutex;
    QFile file;  // guarded by mutex
    // Read by the message handler on any thread while Stop() may change them.
    std::atomic<QtMessageHandler> previous{nullptr};
    std::atomic<bool> echo{true};
    bool running = false;  // only used by Start() and Stop()
};

LoggerState& State()
{
    static LoggerState state;
    return state;
}

const char* LevelName(QtMsgType type)
{
    switch (type) {
        case QtDebugMsg:
            return "debug";
        case QtInfoMsg:
            return "info";
        case QtWarningMsg:
            return "warning";
        case QtCriticalMsg:
            return "critical";
        case QtFatalMsg:
            return "fatal";
    }
    return "unknown";
}

// message on one line: a line break in it (a name with one, made so) would
// begin what looks like another record of the log (M31.5, CF-09). The breaks
// as \n and \r, other control characters as \xHH; tabs stay.
QString OneLine(const QString& message)
{
    QString line;
    line.reserve(message.size());
    for (const QChar c : message) {
        if (c == u'\n') {
            line += QStringLiteral("\\n");
        } else if (c == u'\r') {
            line += QStringLiteral("\\r");
        } else if (c.unicode() < 0x20 && c != u'\t') {
            line += QStringLiteral("\\x%1").arg(uint(c.unicode()), 2, 16, QLatin1Char('0'));
        } else {
            line += c;
        }
    }
    return line;
}

void HandleMessage(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    // A message raised while writing a message (on this thread) is not logged again.
    thread_local bool handling = false;
    LoggerState& state = State();
    if (!handling) {
        handling = true;
        const QString line =
            QStringLiteral("%1 [%2] %3 (thread %4): %5\n")
                .arg(
                    QDateTime::currentDateTime().toString(
                        QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")),
                    QString::fromLatin1(LevelName(type)),
                    QString::fromLatin1(context.category != nullptr ? context.category : "default"),
                    QString::number(reinterpret_cast<quintptr>(QThread::currentThreadId())),
                    OneLine(message));
        {
            QMutexLocker lock(&state.mutex);
            if (state.file.isOpen()) {
                state.file.write(line.toUtf8());
                state.file.flush();
            }
        }
        handling = false;
    }
    // Load once: Stop() may clear it at any moment.
    const QtMessageHandler previous = state.previous.load();
    if (state.echo.load() && previous != nullptr) {
        previous(type, context, message);
    }
#ifdef Q_OS_WIN
    // Qt ends a fatal message with a fast fail on Windows, which no handler
    // sees: no dump, nothing told at the next start. Logged, it ends as
    // abort() does, which the crash handler takes (M31.5, CF-08).
    if (type == QtFatalMsg && CrashHandler::IsInstalled()) {
        std::abort();
    }
#endif
}

// Creates a new log file in log_dir, tsuzuku-<date>-<time>.log, with a number
// added when a file of the same second exists. NewOnly never opens an existing
// file, so two programs started in the same second do not share a file.
bool OpenNewLogFile(QFile& file, const QString& log_dir, QString* error)
{
    const QString base = QStringLiteral("tsuzuku-") +
                         QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QDir dir(log_dir);
    for (int n = 1; n <= 100; ++n) {
        const QString name =
            n == 1 ? base + QStringLiteral(".log") : base + QStringLiteral("-%1.log").arg(n);
        file.setFileName(dir.filePath(name));
        if (file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
            return true;
        }
        if (!QFileInfo::exists(file.fileName())) {
            *error = QStringLiteral("cannot create the log file %1: %2")
                         .arg(QDir::toNativeSeparators(file.fileName()), file.errorString());
            return false;
        }
    }
    *error = QStringLiteral("too many log files named %1-*.log").arg(base);
    return false;
}

// Deletes the oldest log files so that max_files remain, keeping current_file.
// The age comes from the modification time: the names use the local time,
// which repeats when daylight saving time ends, and "-2" names sort before
// the file of the same second without a number.
void RemoveOldFiles(const QString& log_dir, int max_files, const QString& current_file)
{
    const QDir dir(log_dir);
    // QDir::Time puts the newest first.
    QFileInfoList files =
        dir.entryInfoList({QStringLiteral("tsuzuku-*.log")}, QDir::Files, QDir::Time);
    files.removeIf([&](const QFileInfo& file) {
        return file.absoluteFilePath() == QFileInfo(current_file).absoluteFilePath();
    });
    for (qsizetype i = qMax(max_files - 1, 0); i < files.size(); ++i) {
        QFile::remove(files[i].absoluteFilePath());
    }
}

}  // namespace

bool Logger::Start(const LoggerOptions& options, QString* error)
{
    Stop();
    const auto fail = [error](const QString& message) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    };

    if (!QDir().mkpath(options.log_dir)) {
        return fail(QStringLiteral("cannot create the log folder %1")
                        .arg(QDir::toNativeSeparators(options.log_dir)));
    }

    LoggerState& state = State();
    QString path;
    {
        QMutexLocker lock(&state.mutex);
        QString open_error;
        if (!OpenNewLogFile(state.file, options.log_dir, &open_error)) {
            return fail(open_error);
        }
        path = state.file.fileName();
    }
    RemoveOldFiles(options.log_dir, options.max_files, path);

    state.echo = options.echo;
    SetLevel(options.level);
    state.previous = qInstallMessageHandler(HandleMessage);
    state.running = true;
    return true;
}

void Logger::Stop()
{
    LoggerState& state = State();
    if (!state.running) {
        return;
    }
    // Restore the previous handler first, so that no new message reaches ours.
    qInstallMessageHandler(state.previous.load());
    state.previous = nullptr;
    state.running = false;
    QLoggingCategory::setFilterRules(QString());

    QMutexLocker lock(&state.mutex);
    state.file.close();
}

void Logger::SetLevel(LogLevel level)
{
    switch (level) {
        case LogLevel::Debug:
            QLoggingCategory::setFilterRules(QStringLiteral("tsuzuku.*.debug=true"));
            break;
        case LogLevel::Info:
            // The categories are defined with info as their lowest enabled level.
            QLoggingCategory::setFilterRules(QString());
            break;
        case LogLevel::Warning:
            QLoggingCategory::setFilterRules(QStringLiteral("tsuzuku.*.info=false"));
            break;
    }
}

QString Logger::GetCurrentFile()
{
    LoggerState& state = State();
    QMutexLocker lock(&state.mutex);
    return state.file.isOpen() ? state.file.fileName() : QString();
}

}  // namespace tsuzuku
