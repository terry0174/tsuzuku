#pragma once

#include <memory>

#include <QString>
#include <QStringList>

#include "core/AppPaths.h"
#include "core/CommandLine.h"
#include "core/Settings.h"

class QTranslator;

namespace tsuzuku {

// The startup sequence, shared by the program and the tests:
// command line -> data locations -> settings -> logging -> translations.
// It does not use QtWidgets; main.cpp creates the QApplication and the window.
class Application {
public:
    // arguments: the command line, arguments[0] being the program.
    // app_dir: the folder that contains the executable.
    Application(QStringList arguments, const QString& app_dir);
    ~Application();  // stops logging

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    // Runs the startup steps. Problems are logged and kept for the UI; the
    // program always goes on with what works (for example without a log file).
    void Start();
    // In place of Start(), for a start that only says something and ends
    // (the running program does not answer, SingleInstance::Role::Busy,
    // M24): the interface's language from the settings, without a log file
    // and without writing the settings.
    void InstallTranslationsOnly();

    const CommandLineResult& GetCommandLine() const { return command_line_; }
    const AppPaths& GetPaths() const { return paths_; }
    Settings& GetSettings() { return settings_; }

    // Where an unreadable settings file was moved; empty if none.
    QString GetSettingsBackupFile() const { return settings_backup_file_; }

    // The log file of this run; empty when it could not be created.
    QString GetLogFile() const { return log_file_; }

    // The interface's language since Start() or InstallTranslationsOnly():
    // ui.language with "system" resolved (EffectiveUiLanguage()).
    QString GetUiLanguage() const { return ui_language_; }

private:
    // Loads the translation for ui.language: ours, embedded under :/i18n, and
    // Qt's own (standard buttons, command line help) when it can be found.
    void InstallTranslators();

    QStringList arguments_;
    CommandLineResult command_line_;
    AppPaths paths_;
    Settings settings_;
    QString settings_backup_file_;
    QString log_file_;
    QString ui_language_ = QStringLiteral("en");
    std::unique_ptr<QTranslator> app_translator_;
    std::unique_ptr<QTranslator> qt_translator_;
};

}  // namespace tsuzuku
