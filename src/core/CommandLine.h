#pragma once

#include <QString>
#include <QStringList>

#include <optional>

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

// What a start with --help, --version or a wrong command line says, and its
// exit code: it ends there, before anything else starts (docs/milestones/
// M31.5-ui-platform-fixes.md, 設計重點 8).
struct CommandLineReply {
    QString text;
    bool error = false;  // a wrong command line: standard error, or a warning
    int exit_code = 0;
};
// The reply to result, in the current UI language; nothing for a start that
// opens the window.
std::optional<CommandLineReply> ReplyTo(const CommandLineResult& result);
// The reply that can come before Qt starts (Linux, macOS: also without a
// display): to --help or --version with nothing wrong in the command line.
// Qt's own options (-platform, -style, the -session a session manager adds)
// are not known here, as QApplication takes them out of the arguments: with
// them, or with a wrong command line, none, and ReplyTo() of the arguments Qt
// leaves answers once it has started (M31.5's code review).
std::optional<CommandLineReply> EarlyReplyTo(const CommandLineResult& result);

// The arguments to start the program again (a restart for the settings):
// the options of this session, but not the paths, so that the new start
// opens where the window was.
QStringList RestartArguments(const CommandLineOptions& options);

}  // namespace tsuzuku
