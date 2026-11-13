// Entry point: creates the QApplication, runs the startup sequence
// (tsuzuku::Application) and shows the main window.

#include <QApplication>
#include <QMessageBox>

#include "core/Application.h"
#include "core/CommandLine.h"
#include "ui/MainWindow.h"

namespace {

// Help text in a message box: GUI programs on Windows have no console.
void ShowHelp(const QString& prefix)
{
    const QString help =
        QStringLiteral("<pre>%1</pre>").arg(tsuzuku::CommandLineHelpText().toHtmlEscaped());
    QMessageBox box(QMessageBox::Information, QStringLiteral("Tsuzuku"), prefix + help);
    box.setTextFormat(Qt::RichText);
    box.exec();
}

}  // namespace

int main(int argc, char* argv[])
{
    // The application name decides the standard data locations.
    QApplication::setApplicationName(QStringLiteral("Tsuzuku"));
    QApplication::setApplicationVersion(QStringLiteral(TSUZUKU_VERSION));
    QApplication app(argc, argv);

    tsuzuku::Application application(QCoreApplication::arguments(),
                                     QCoreApplication::applicationDirPath());
    application.Start();

    const tsuzuku::CommandLineResult& command_line = application.GetCommandLine();
    if (!command_line.error.isEmpty()) {
        // Parse again now that the translations are loaded, for a translated message.
        const QString error = tsuzuku::ParseCommandLine(QCoreApplication::arguments()).error;
        ShowHelp(QStringLiteral("<p>%1</p>").arg(error.toHtmlEscaped()));
        return 2;
    }
    if (command_line.options.show_help) {
        ShowHelp(QString());
        return 0;
    }
    if (command_line.options.show_version) {
        QMessageBox::information(nullptr, QStringLiteral("Tsuzuku"),
                                 QStringLiteral("Tsuzuku " TSUZUKU_VERSION));
        return 0;
    }

    tsuzuku::MainWindow window(application.GetSettings(), application.GetPaths());
    if (!application.GetSettingsBackupFile().isEmpty()) {
        window.ShowSettingsResetNotice(application.GetSettingsBackupFile());
    }
    window.show();
    return app.exec();
}
