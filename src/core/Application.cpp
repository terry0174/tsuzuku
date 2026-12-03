#include "core/Application.h"

#include <utility>

#include <QCoreApplication>
#include <QDir>
#include <QLibraryInfo>
#include <QTranslator>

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

    InstallTranslators();
}

void Application::InstallTranslationsOnly()
{
    // Its problems are the running program's to tell, and an invalid file
    // its to move aside (code review).
    settings_.Load(Settings::Invalid::Keep);
    InstallTranslators();
}

void Application::InstallTranslators()
{
    const QString language = settings_.GetLanguage();
    qCInfo(lcApp).noquote() << "Interface language:" << language;
    if (language == QLatin1String("en")) {
        return;  // the texts are written in English
    }
    const QString locale = QString(language).replace(QLatin1Char('-'), QLatin1Char('_'));

    app_translator_ = std::make_unique<QTranslator>();
    if (app_translator_->load(QStringLiteral(":/i18n/tsuzuku_%1.qm").arg(locale))) {
        QCoreApplication::installTranslator(app_translator_.get());
    } else {
        qCWarning(lcApp).noquote() << "No translation for" << language;
        app_translator_.reset();
    }

    // windeployqt copies Qt's translations next to the executable; tests and
    // development runs use the Qt installation.
    qt_translator_ = std::make_unique<QTranslator>();
    const QStringList folders{
        QCoreApplication::applicationDirPath() + QStringLiteral("/translations"),
        QLibraryInfo::path(QLibraryInfo::TranslationsPath),
    };
    for (const QString& folder : folders) {
        if (qt_translator_->load(QStringLiteral("qt_%1").arg(locale), folder)) {
            QCoreApplication::installTranslator(qt_translator_.get());
            qCDebug(lcApp).noquote() << "Qt translation:" << QDir::toNativeSeparators(folder);
            return;
        }
    }
    qCInfo(lcApp).noquote() << "Qt's own translation for" << language
                            << "was not found; Qt's built-in texts stay in English";
    qt_translator_.reset();
}

}  // namespace tsuzuku
