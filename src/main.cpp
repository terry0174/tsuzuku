// Entry point: creates the QApplication, runs the startup sequence
// (tsuzuku::Application) and shows the main window.

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QMessageBox>
#include <QProcess>
#include <QTextStream>
#include <QTimer>

#include <cstdio>
#include <memory>
#include <optional>

#include "core/Allocator.h"
#include "core/AppIdentity.h"
#include "core/Application.h"
#include "core/CommandLine.h"
#include "core/QtPlatform.h"
#include "core/RunningMark.h"
#include "core/SingleInstance.h"
#include "core/TerminationWatch.h"
#include "diagnostics/CrashHandler.h"
#include "diagnostics/LogCategories.h"
#include "diagnostics/StartupTimeline.h"
#include "ui/Appearance.h"
#include "ui/Icons.h"
#include "ui/MainWindow.h"
#include "ui/Screenshot.h"
#include "ui/ShowAnimation.h"

namespace {

// How long --screenshot waits for the window to lay out and paint.
constexpr int kScreenshotDelayMs = 500;
// How long --screenshot waits at most for the folder to be listed and the
// thumbnails in view to be made.
constexpr int kScreenshotLoadingTimeoutMs = 10000;

// Saves the window as a PNG file and ends the program.
void SaveScreenshotAndExit(tsuzuku::MainWindow& window, const QString& path)
{
    static bool done = false;  // the listing and its timeout may both get here
    if (done) {
        return;
    }
    done = true;
    QString error;
    const bool saved = tsuzuku::SaveScreenshot(window, path, &error);
    if (saved) {
        qCInfo(tsuzuku::lcUi).noquote() << "Screenshot saved:" << QDir::toNativeSeparators(path);
    } else {
        qCWarning(tsuzuku::lcUi).noquote() << "Screenshot failed:" << error;
    }
    QCoreApplication::exit(saved ? 0 : 1);
}

#ifdef Q_OS_WIN
// Help text in a message box: GUI programs on Windows have no console.
void ShowHelp(const QString& prefix)
{
    const QString help =
        QStringLiteral("<pre>%1</pre>").arg(tsuzuku::CommandLineHelpText().toHtmlEscaped());
    QMessageBox box(QMessageBox::Information, QStringLiteral("Tsuzuku"), prefix + help);
    box.setTextFormat(Qt::RichText);
    box.exec();
}
#else
// The reply to --help or --version, in the terminal, before Qt starts: also
// without a display (over SSH). Only the translations: no window, no log
// file, the settings as they are (docs/milestones/
// M31.5-ui-platform-fixes.md, 設計重點 8). Not with Qt's own options or a
// wrong command line: QApplication takes its options out first, and the
// reply comes then (EarlyReplyTo()). Nothing for another start.
std::optional<int> PrintEarlyReply(int argc, char* argv[])
{
    QStringList arguments;
    for (int i = 0; i < argc; ++i) {
        arguments << QString::fromLocal8Bit(argv[i]);
    }
    const std::optional<tsuzuku::CommandLineReply> reply =
        tsuzuku::EarlyReplyTo(tsuzuku::ParseCommandLine(arguments));
    if (!reply) {
        return std::nullopt;
    }
    QCoreApplication app(argc, argv);
    QLoggingCategory::setFilterRules(QStringLiteral("tsuzuku.*=false"));  // only the reply
    tsuzuku::Application application(QCoreApplication::arguments(),
                                     QCoreApplication::applicationDirPath());
    application.InstallTranslationsOnly();
    // Parsed again with the translations, for the translated help; the
    // first reply if QCoreApplication took something out that changes it.
    const std::optional<tsuzuku::CommandLineReply> translated =
        tsuzuku::EarlyReplyTo(tsuzuku::ParseCommandLine(QCoreApplication::arguments()));
    const tsuzuku::CommandLineReply& shown = translated ? *translated : *reply;
    QTextStream(stdout) << shown.text << Qt::endl;
    return shown.exit_code;
}
#endif

// The running program does not answer (SingleInstance::Role::Busy).
void ShowBusy()
{
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Tsuzuku"),
                    tsuzuku::SingleInstance::BusyText());
    box.setInformativeText(tsuzuku::SingleInstance::BusyAdvice());
    box.exec();
}

}  // namespace

int main(int argc, char* argv[])
{
    // The steps of the start, in the debug log (M19.5): from here, with the
    // time the libraries took to load before.
    tsuzuku::StartupTimeline::Mark(QStringLiteral("main()"));
    tsuzuku::TuneAllocator();  // before anything allocates much
    // The application name decides the standard data locations; on Wayland
    // the desktop file name is the windows' app_id.
    tsuzuku::SetAppIdentity();
#ifndef Q_OS_WIN
    if (const std::optional<int> code = PrintEarlyReply(argc, argv)) {
        return *code;
    }
#endif
    tsuzuku::ChooseQtPlatform();  // before the application: on Linux GNOME's frame (M19)
    QApplication app(argc, argv);
    tsuzuku::StartupTimeline::Mark(QStringLiteral("Qt"));
    // On WSLg a list that closed stayed on the desktop (M22-03).
    std::unique_ptr<tsuzuku::HiddenPopupDestroyer> hidden_popups;
    if (tsuzuku::IsWslg()) {
        hidden_popups = std::make_unique<tsuzuku::HiddenPopupDestroyer>();
    }
    // Every window's, the message boxes of --help and the like included (M20).
    QApplication::setWindowIcon(tsuzuku::AppIcon());

    tsuzuku::Application application(QCoreApplication::arguments(),
                                     QCoreApplication::applicationDirPath());
    const tsuzuku::CommandLineResult& command_line = application.GetCommandLine();
    // --help, --version and a wrong command line, of the arguments Qt left:
    // said, and nothing else started (no log file, the settings as they are,
    // the last crash told at the next start; M31.5, 設計重點 8). Windows in
    // message boxes; elsewhere in the terminal, as PrintEarlyReply() (here
    // when the command line also had Qt's options, or was wrong).
    if (const std::optional<tsuzuku::CommandLineReply> reply = tsuzuku::ReplyTo(command_line)) {
#ifndef Q_OS_WIN
        QLoggingCategory::setFilterRules(QStringLiteral("tsuzuku.*=false"));  // only the reply
#endif
        application.InstallTranslationsOnly();
#ifdef Q_OS_WIN
        tsuzuku::ApplyLanguageFont(application.GetUiLanguage());  // for the message boxes
#endif
        // Parsed again now that the translations are loaded, for a
        // translated message.
        const tsuzuku::CommandLineResult translated =
            tsuzuku::ParseCommandLine(QCoreApplication::arguments());
#ifdef Q_OS_WIN
        if (!translated.error.isEmpty()) {
            ShowHelp(QStringLiteral("<p>%1</p>").arg(translated.error.toHtmlEscaped()));
        } else if (translated.options.show_help) {
            ShowHelp(QString());
        } else {
            QMessageBox::information(nullptr, QStringLiteral("Tsuzuku"),
                                     QStringLiteral("Tsuzuku " TSUZUKU_VERSION));
        }
#else
        const std::optional<tsuzuku::CommandLineReply> shown = tsuzuku::ReplyTo(translated);
        const tsuzuku::CommandLineReply& said = shown ? *shown : *reply;
        QTextStream(said.error ? stderr : stdout) << said.text << Qt::endl;
#endif
        return reply->exit_code;
    }

    // One program per data location (docs/milestones/M6-thumbnail-mode.md,
    // 只開一個視窗): a later start hands its paths to the running program and
    // ends, before it has a log file of its own. Not for a screenshot. The
    // portable copy's folder by its identity: started by a path written
    // otherwise, it is the same (M31.5, 現況 2.21).
    std::unique_ptr<tsuzuku::SingleInstance> instance;
    QString instance_warning;  // logged once the log file is open
    if (command_line.options.screenshot_path.isEmpty() && command_line.options.crash.isEmpty()) {
        const tsuzuku::AppPaths& paths = application.GetPaths();
        instance = std::make_unique<tsuzuku::SingleInstance>(tsuzuku::SingleInstance::NameFor(
            paths.GetConfigDir(), paths.GetMode() == tsuzuku::AppPaths::Mode::Portable));
        switch (instance->Start(command_line.options.paths)) {
            case tsuzuku::SingleInstance::Role::Forwarded:
                return 0;
            case tsuzuku::SingleInstance::Role::Primary:
                break;
            case tsuzuku::SingleInstance::Role::Busy:
                // A second window would save over what the running one saves
                // (M24): said, and this start ends, with no log file either.
                application.InstallTranslationsOnly();
                tsuzuku::ApplyLanguageFont(application.GetUiLanguage());
                ShowBusy();
                return 1;
            case tsuzuku::SingleInstance::Role::Alone:
                instance_warning = QStringLiteral(
                    "The name that keeps to one Tsuzuku per data folder cannot be taken, and no "
                    "other Tsuzuku holds it; this one opens its own window and does not take the "
                    "requests of later starts");
                instance.reset();
                break;
        }
    }

    // The installed program, while it runs: the uninstaller asks that it be
    // closed first (Windows; M31.5, 現況 2.8). Not the portable copy, which
    // the uninstaller does not remove.
    std::optional<tsuzuku::RunningMark> running_mark;
    if (application.GetPaths().GetMode() == tsuzuku::AppPaths::Mode::Standard) {
        running_mark.emplace();
    }

    application.Start();
    tsuzuku::StartupTimeline::Mark(QStringLiteral("settings and log"));
    tsuzuku::StartupTimeline::LogStarted();
    if (!instance_warning.isEmpty()) {
        qCWarning(tsuzuku::lcApp).noquote() << instance_warning;
    }
    if (hidden_popups) {
        qCInfo(tsuzuku::lcApp) << "WSLg: the windows of closed popups are destroyed";
    }
    // Crash dumps (docs/milestones/M10-progress-diagnostics.md, 當機傾印): in the
    // log folder, with the log; the dump of the last crash is told below.
    const QString log_dir = application.GetPaths().GetLogDir();
    QString last_crash;  // a screenshot leaves it to the next start
    if (command_line.options.screenshot_path.isEmpty()) {
        last_crash = tsuzuku::CrashHandler::TakeLastCrash(log_dir);
    }
    if (!last_crash.isEmpty()) {
        qCInfo(tsuzuku::lcApp).noquote() << "The last run crashed: see" << last_crash;
    }
    if (application.GetSettings().GetWriteCrashDump()) {
        QString error;
        if (!tsuzuku::CrashHandler::Install(log_dir, application.GetLogFile(),
                                            tsuzuku::CrashHandler::kDumpsKept, &error)) {
            qCInfo(tsuzuku::lcApp).noquote() << "Crash dumps are not written:" << error;
        }
    }
    // Before any window, the message boxes for --help and the like included.
    // The theme first: setting the style resets the fonts of some classes.
    tsuzuku::ApplyTheme(application.GetSettings().GetTheme());
    // The language's font (docs/milestones/M33-interface-languages.md,
    // 設計重點 4): after the theme, whose style gives the classes the system's
    // fonts.
    tsuzuku::ApplyLanguageFont(application.GetUiLanguage());
    tsuzuku::ApplyFontSize(application.GetSettings().GetFontSize());
    tsuzuku::ApplyFontFallbacks();
    tsuzuku::StartupTimeline::Mark(QStringLiteral("theme and fonts"));

    tsuzuku::MainWindow window(application.GetSettings(), application.GetPaths());
#ifndef Q_OS_WIN
    // Asked to end by the system (logout, shutdown, kill; Ctrl+C or the
    // terminal closed): as closing the window, which saves where it was
    // (M31.5, 現況 2.6). Windows' asking comes as closing already. Before
    // the window is shown: a signal while it opens is told once the event
    // loop runs (M31.5's code review: until here, it ended the program).
    tsuzuku::TerminationWatch termination;
    QObject::connect(
        &termination, &tsuzuku::TerminationWatch::Requested, &window, [](int signal_number) {
            qCInfo(tsuzuku::lcApp).noquote()
                << QStringLiteral("Asked to end by the system (signal %1)").arg(signal_number);
            QApplication::closeAllWindows();
            QCoreApplication::quit();
        });
#endif
    tsuzuku::StartupTimeline::Mark(QStringLiteral("window made"));
    if (!command_line.options.screenshot_path.isEmpty()) {
        // The pages shown for a screenshot are not the user's reading, nor
        // are the bookmarks changed.
        window.GetReadingHistory().SetSaveEnabled(false);
        window.GetBookmarks().SetSaveEnabled(false);
        window.GetSearchHistory().SetSaveEnabled(false);
        window.GetTreeFindHistory().SetSaveEnabled(false);
    }
    if (!application.GetSettingsBackupFile().isEmpty()) {
        window.ShowSettingsResetNotice(application.GetSettingsBackupFile());
    }
    if (!last_crash.isEmpty()) {
        window.ShowCrashNotice(last_crash);
    }
    if (!command_line.options.screenshot_path.isEmpty()) {
        // Lay out and paint the window with the real style and fonts, but do
        // not show it on the desktop.
        window.setAttribute(Qt::WA_DontShowOnScreen);
    }
    if (!command_line.options.paths.isEmpty()) {
        window.OpenPaths(command_line.options.paths);
    } else {
        window.OpenLastLocation();
    }
    tsuzuku::StartupTimeline::Mark(QStringLiteral("opening started"));
    // At once, without the system's animation of a window appearing: the
    // first page is ready before it would end (M19.5, the owner).
    tsuzuku::ShowWithoutAnimation(&window);
    tsuzuku::StartupTimeline::Mark(QStringLiteral("window shown"));
    QObject::connect(&window, &tsuzuku::MainWindow::LoadingFinished, &window, [] {
        tsuzuku::StartupTimeline::MarkOnce(QStringLiteral("loading finished"));
    });
    if (!command_line.options.crash.isEmpty()) {
        // Checking the crash dumps: a crash once the window is shown.
        if (const std::optional<tsuzuku::CrashHandler::CrashKind> kind =
                tsuzuku::CrashHandler::ParseKind(command_line.options.crash)) {
            qCWarning(tsuzuku::lcApp).noquote()
                << "Crashing on purpose (--crash" << command_line.options.crash << ")";
            QTimer::singleShot(1000, &window, [kind] { tsuzuku::CrashHandler::Crash(*kind); });
        } else {
            qCWarning(tsuzuku::lcApp).noquote()
                << "Unknown --crash" << command_line.options.crash
                << "(access, stack, abort or exception): not crashing";
        }
    }
    // Restarting for the settings (M6.5-01): the window closes as the user
    // would close it (saving where it was), and the new start comes once
    // this one has given up its name, below.
    bool restart = false;
    QObject::connect(&window, &tsuzuku::MainWindow::RestartRequested, &window, [&window, &restart] {
        restart = true;
        QTimer::singleShot(0, &window, [&window] { window.close(); });
    });
    if (instance) {
        // The requests that came while the window was being made wait in
        // the event loop until now.
        QObject::connect(instance.get(), &tsuzuku::SingleInstance::OpenRequested, &window,
                         [&window](const QStringList& paths, const QString& activation_token) {
                             qCInfo(tsuzuku::lcApp).noquote()
                                 << "Opened from another start:"
                                 << (paths.isEmpty() ? QStringLiteral("(no path)")
                                                     : paths.join(QStringLiteral("; ")));
                             window.OpenPaths(paths);
                             const bool passed = tsuzuku::PassActivationToken(
                                 activation_token, QGuiApplication::platformName());
                             window.BringToFront();
                             if (passed) {
                                 // Used, or not of use now: not for the programs
                                 // started later (M19 code review).
                                 qunsetenv("XDG_ACTIVATION_TOKEN");
                             }
                         });
    }

    if (!command_line.options.screenshot_path.isEmpty()) {
        const QString path = QFileInfo(command_line.options.screenshot_path).absoluteFilePath();
        // Wait until the window has painted and, when a folder is being
        // opened, until its items and the thumbnails in view are shown.
        QTimer::singleShot(kScreenshotDelayMs, &window, [&window, path] {
            if (!window.IsLoading()) {
                SaveScreenshotAndExit(window, path);
                return;
            }
            QObject::connect(
                &window, &tsuzuku::MainWindow::LoadingFinished, &window,
                [&window, path] {
                    QTimer::singleShot(kScreenshotDelayMs, &window,
                                       [&window, path] { SaveScreenshotAndExit(window, path); });
                },
                Qt::SingleShotConnection);
            QTimer::singleShot(kScreenshotLoadingTimeoutMs, &window,
                               [&window, path] { SaveScreenshotAndExit(window, path); });
        });
    }
    const int exit_code = app.exec();
    // Closing: later starts no longer wait for this program, which cannot
    // answer any more, but take its place (the settings are saved already).
    instance.reset();
    if (restart && !QProcess::startDetached(QCoreApplication::applicationFilePath(),
                                            tsuzuku::RestartArguments(command_line.options))) {
        qCWarning(tsuzuku::lcApp) << "Cannot start Tsuzuku again";
    }
    return exit_code;
}
