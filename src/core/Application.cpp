#include "core/Application.h"

#include <utility>

#include <QDir>

#include "diagnostics/EnvironmentInfo.h"
#include "diagnostics/LogCategories.h"
#include "diagnostics/Logger.h"

namespace tsuzuku {

Application::Application(QStringList arguments, const QString& app_dir)
    : arguments_(std::move(arguments)),
      command_line_(ParseCommandLine(arguments_)),
      paths_(AppPaths::Resolve(app_dir)),
      settings_(paths_.GetSettingsFile())
{
}

Application::~Application()
{
    if (!log_file_.isEmpty()) {
        // A log without this line ended in a crash.
        qCInfo(lcApp) << "Exiting";
    }
    Logger::Stop();
}

void Application::Start()
{
    // Settings come first: they set the log level and how many log files to
    // keep. Their problems are logged once the log file is open.
    const Settings::LoadResult loaded = settings_.Load();
    settings_backup_file_ = loaded.backup_file;
    QStringList warnings = loaded.warnings;
    if (!loaded.file_existed || !loaded.backup_file.isEmpty()) {
        // Write the defaults, so that the file exists and can be found and edited.
        QString error;
        if (!settings_.Save(&error)) {
            warnings << QStringLiteral("cannot write the settings file %1: %2")
                            .arg(QDir::toNativeSeparators(settings_.GetFilePath()), error);
        }
    }

    LoggerOptions options;
    options.log_dir = paths_.GetLogDir();
    options.max_files = settings_.GetMaxLogFiles();
    options.level = command_line_.options.verbose ? LogLevel::Debug : settings_.GetLogLevel();
    QString log_error;
    if (Logger::Start(options, &log_error)) {
        log_file_ = Logger::GetCurrentFile();
    } else {
        warnings << QStringLiteral("no log file: %1").arg(log_error);
    }

    qCInfo(lcApp) << "Starting";
    for (const QString& line : EnvironmentInfo::Collect().ToText().split(QLatin1Char('\n'))) {
        qCInfo(lcApp).noquote() << line;
    }
    for (const QString& line : paths_.Describe()) {
        qCInfo(lcApp).noquote() << line;
    }
    if (!log_file_.isEmpty()) {
        qCInfo(lcApp).noquote() << "Log file:" << QDir::toNativeSeparators(log_file_);
    }
    qCDebug(lcApp).noquote() << "Command line:" << arguments_.join(QLatin1Char(' '));

    if (!command_line_.error.isEmpty()) {
        qCWarning(lcApp).noquote() << "Command line error:" << command_line_.error;
    }
    if (!paths_.GetPortableFallbackReason().isEmpty()) {
        qCWarning(lcApp).noquote() << "Portable mode is off:" << paths_.GetPortableFallbackReason();
    }
    for (const QString& warning : warnings) {
        qCWarning(lcApp).noquote() << warning;
    }
}

}  // namespace tsuzuku
