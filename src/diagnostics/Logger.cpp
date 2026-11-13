#include "diagnostics/Logger.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QMutex>
#include <QMutexLocker>
#include <QStringList>
#include <QThread>

namespace tsuzuku {

namespace {

struct LoggerState {
    QMutex mutex;
    QFile file;  // guarded by mutex
    QtMessageHandler previous = nullptr;
    bool echo = true;
    bool running = false;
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
                    message);
        {
            QMutexLocker lock(&state.mutex);
            if (state.file.isOpen()) {
                state.file.write(line.toUtf8());
                state.file.flush();
            }
        }
        handling = false;
    }
    if (state.echo && state.previous != nullptr) {
        state.previous(type, context, message);
    }
}

// A new file name in log_dir: tsuzuku-<date>-<time>.log, with a number added
// when a file of the same second already exists.
QString NewLogFile(const QString& log_dir)
{
    const QString base = QStringLiteral("tsuzuku-") +
                         QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QDir dir(log_dir);
    QString path = dir.filePath(base + QStringLiteral(".log"));
    for (int n = 2; QFileInfo::exists(path); ++n) {
        path = dir.filePath(base + QStringLiteral("-%1.log").arg(n));
    }
    return path;
}

// Deletes the oldest log files so that max_files remain, keeping current_file.
// The names start with the date and time, so the name order is the age order.
void RemoveOldFiles(const QString& log_dir, int max_files, const QString& current_file)
{
    const QDir dir(log_dir);
    QStringList files =
        dir.entryList({QStringLiteral("tsuzuku-*.log")}, QDir::Files, QDir::Name | QDir::Reversed);
    files.removeAll(QFileInfo(current_file).fileName());
    for (qsizetype i = qMax(max_files - 1, 0); i < files.size(); ++i) {
        QFile::remove(dir.filePath(files[i]));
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
    const QString path = NewLogFile(options.log_dir);

    LoggerState& state = State();
    {
        QMutexLocker lock(&state.mutex);
        state.file.setFileName(path);
        if (!state.file.open(QIODevice::WriteOnly)) {
            return fail(QStringLiteral("cannot create the log file %1: %2")
                            .arg(QDir::toNativeSeparators(path), state.file.errorString()));
        }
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
    qInstallMessageHandler(state.previous);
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
