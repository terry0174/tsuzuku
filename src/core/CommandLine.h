#pragma once

#include <QString>
#include <QStringList>

namespace tsuzuku {

// Options given on the command line.
struct CommandLineOptions {
    bool verbose = false;       // --verbose: also write debug messages to the log
    bool show_help = false;     // -h, --help
    bool show_version = false;  // -v, --version
    QString screenshot_path;    // --screenshot <file> (hidden): save the main window and exit
    QString crash;  // --crash <kind> (hidden): crash once the window is shown (M10, crash dumps)
    QStringList paths;  // images, folders or archives to open (used from M3)
};

struct CommandLineResult {
    CommandLineOptions options;
    QString error;  // why parsing failed, for example an unknown option; empty on success
};

// Parses the arguments; arguments[0] is the program. Prints nothing and does
// not exit: the caller shows the help, version or error after the translations
// are loaded, so that they appear in the user's language.
CommandLineResult ParseCommandLine(const QStringList& arguments);

// Help text with the visible options, in the current UI language.
QString CommandLineHelpText();

// The arguments to start the program again (a restart for the settings):
// the options of this session, but not the paths, so that the new start
// opens where the window was.
QStringList RestartArguments(const CommandLineOptions& options);

}  // namespace tsuzuku
