#include "core/Application.h"

#include <utility>

#include <QCoreApplication>
#include <QDir>
#include <QLibraryInfo>
#include <QTranslator>

#include "core/UiLanguage.h"
#include "diagnostics/EnvironmentInfo.h"
#include "diagnostics/LogCategories.h"
#include "diagnostics/Logger.h"

namespace tsuzuku {

namespace {

// Qt's names of the arrow keys, in Tsuzuku's translation (R3-U02, M31.5):
// Qt's Traditional Chinese has 右鍵 (the right mouse button's name too), 左鍵,
// 上鍵 and 下鍵 in the menus, the shortcuts and the settings. As arrows, as
// the hint of going to a page has them.
[[maybe_unused]] constexpr const char* kArrowKeys[] = {
    QT_TRANSLATE_NOOP("QShortcut", "Left"),
    QT_TRANSLATE_NOOP("QShortcut", "Right"),
    QT_TRANSLATE_NOOP("QShortcut", "Up"),
    QT_TRANSLATE_NOOP("QShortcut", "Down"),
};

// Qt's hint of the key boxes (QKeySequenceEdit), which Qt sets again each
// time a box is cleared or set, in Tsuzuku's translation: Qt's Traditional
// Chinese says 點擊快速鍵, a click, its Simplified Chinese 按快捷方式
// (docs/milestones/M33-interface-languages.md, R4-U61).
[[maybe_unused]] constexpr const char* kKeyBoxHint =
    QT_TRANSLATE_NOOP("QKeySequenceEdit", "Press shortcut");

}  // namespace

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
    // "system" resolved, a language without its translation English (docs/
    // milestones/M33-interface-languages.md, 設計重點 1).
    const QString setting = settings_.GetLanguage();
    const QString language = EffectiveUiLanguage(setting);
    ui_language_ = language;
    qCInfo(lcApp).noquote() << "Interface language:" << language
                            << QStringLiteral("(setting: %1)").arg(setting);
    if (language == QLatin1String("en")) {
        return;  // the texts are written in English
    }
    const QString locale = QString(language).replace(QLatin1Char('-'), QLatin1Char('_'));

    // Qt's first, Tsuzuku's after: the one installed last is searched first,
    // so that Tsuzuku's words for Qt's texts are used (R3-U02, M31.5: the
    // arrow keys, kArrowKeys). windeployqt copies Qt's translations next to
    // the executable; tests and development runs use the Qt installation.
    qt_translator_ = std::make_unique<QTranslator>();
    const QStringList folders{
        QCoreApplication::applicationDirPath() + QStringLiteral("/translations"),
        QLibraryInfo::path(QLibraryInfo::TranslationsPath),
    };
    bool qt_installed = false;
    for (const QString& folder : folders) {
        if (qt_translator_->load(QStringLiteral("qt_%1").arg(locale), folder)) {
            QCoreApplication::installTranslator(qt_translator_.get());
            qCDebug(lcApp).noquote() << "Qt translation:" << QDir::toNativeSeparators(folder);
            qt_installed = true;
            break;
        }
    }
    if (!qt_installed) {
        qCInfo(lcApp).noquote() << "Qt's own translation for" << language
                                << "was not found; Qt's built-in texts stay in English";
        qt_translator_.reset();
    }

    app_translator_ = std::make_unique<QTranslator>();
    if (app_translator_->load(QStringLiteral(":/i18n/tsuzuku_%1.qm").arg(locale))) {
        QCoreApplication::installTranslator(app_translator_.get());
    } else {
        qCWarning(lcApp).noquote() << "No translation for" << language;
        app_translator_.reset();
    }
}

}  // namespace tsuzuku
