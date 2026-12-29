#include "core/CommandLine.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>

namespace tsuzuku {

namespace {

// The parser and its options. Built on each call so that the descriptions use
// the translations installed at that time.
struct Parser {
    QCommandLineParser parser;
    QCommandLineOption help;
    QCommandLineOption version;
    QCommandLineOption verbose;
    QCommandLineOption screenshot;
    QCommandLineOption crash;

    Parser()
        : help(parser.addHelpOption()),
          version(parser.addVersionOption()),
          verbose(QStringLiteral("verbose"),
                  QCoreApplication::translate("CommandLine",
                                              "Also write debug messages to the log file.")),
          // Hidden: lets AI tools check the layout without a person looking at the screen.
          screenshot(QStringLiteral("screenshot"),
                     QStringLiteral("Save the main window as a PNG file and exit."),
                     QStringLiteral("file")),
          // Hidden: crashes on purpose, to check the crash dumps (M10).
          crash(QStringLiteral("crash"),
                QStringLiteral("Crash once the window is shown: access, stack, abort or "
                               "exception."),
                QStringLiteral("kind"))
    {
        screenshot.setFlags(QCommandLineOption::HiddenFromHelp);
        crash.setFlags(QCommandLineOption::HiddenFromHelp);
        parser.setApplicationDescription(
            QCoreApplication::translate("CommandLine", "Tsuzuku manga viewer"));
        parser.addOption(verbose);
        parser.addOption(screenshot);
        parser.addOption(crash);
        parser.addPositionalArgument(
            QStringLiteral("path"),
            QCoreApplication::translate("CommandLine", "Image, folder or archive to open."),
            QStringLiteral("[path...]"));
    }
};

}  // namespace

CommandLineResult ParseCommandLine(const QStringList& arguments)
{
    Parser p;
    CommandLineResult result;
    if (!p.parser.parse(arguments)) {
        result.error = p.parser.errorText();
        return result;
    }
    result.options.show_help = p.parser.isSet(p.help);
    result.options.show_version = p.parser.isSet(p.version);
    result.options.verbose = p.parser.isSet(p.verbose);
    result.options.screenshot_path = p.parser.value(p.screenshot);
    result.options.crash = p.parser.value(p.crash);
    result.options.paths = p.parser.positionalArguments();
    return result;
}

std::optional<CommandLineReply> ReplyTo(const CommandLineResult& result)
{
    if (!result.error.isEmpty()) {
        return CommandLineReply{result.error + QStringLiteral("\n\n") + CommandLineHelpText(), true,
                                2};
    }
    if (result.options.show_help) {
        return CommandLineReply{CommandLineHelpText(), false, 0};
    }
    if (result.options.show_version) {
        return CommandLineReply{QStringLiteral("Tsuzuku " TSUZUKU_VERSION), false, 0};
    }
    return std::nullopt;
}

std::optional<CommandLineReply> EarlyReplyTo(const CommandLineResult& result)
{
    std::optional<CommandLineReply> reply = ReplyTo(result);
    if (reply && reply->error) {
        return std::nullopt;
    }
    return reply;
}

QStringList RestartArguments(const CommandLineOptions& options)
{
    QStringList arguments;
    if (options.verbose) {
        arguments << QStringLiteral("--verbose");
    }
    return arguments;
}

QString CommandLineHelpText()
{
    return Parser().parser.helpText();
}

}  // namespace tsuzuku
