#include <QTest>

#include "core/CommandLine.h"

namespace tsuzuku {

class TestCommandLine : public QObject {
    Q_OBJECT

private slots:
    void parse_noArguments_usesDefaults();
    void parse_verbose_setsVerbose();
    void restartArguments_keepTheOptionsButNotThePaths();
    void parse_paths_keepsOrderAndUnicode();
    void parse_screenshot_readsFile();
    void parse_screenshotWithoutFile_fails();
    void parse_crash_readsTheKindAndIsHidden();
    void parse_helpAndVersion_areReported_data();
    void parse_helpAndVersion_areReported();
    void parse_unknownOption_fails();
    void helpText_listsVisibleOptionsOnly();
    void replyTo_helpVersionOrAWrongLine_whatItSaysAndItsExitCode();
    void replyTo_otherStarts_nothing();
    void earlyReplyTo_helpOrVersionAlone_theirReply();
    void earlyReplyTo_qtsOwnOptionsOrAWrongLine_leftForWhenQtHasStarted();
};

namespace {

QStringList Arguments(const QStringList& rest)
{
    return QStringList{QStringLiteral("tsuzuku")} + rest;
}

}  // namespace

void TestCommandLine::parse_noArguments_usesDefaults()
{
    const CommandLineResult result = ParseCommandLine(Arguments({}));
    QVERIFY(result.error.isEmpty());
    QVERIFY(!result.options.verbose);
    QVERIFY(!result.options.show_help);
    QVERIFY(!result.options.show_version);
    QVERIFY(result.options.screenshot_path.isEmpty());
    QVERIFY(result.options.paths.isEmpty());
}

void TestCommandLine::parse_verbose_setsVerbose()
{
    const CommandLineResult result = ParseCommandLine(Arguments({QStringLiteral("--verbose")}));
    QVERIFY(result.error.isEmpty());
    QVERIFY(result.options.verbose);
}

void TestCommandLine::parse_paths_keepsOrderAndUnicode()
{
    const QStringList paths{QStringLiteral("D:/漫畫/第01卷.zip"), QStringLiteral("C:/images"),
                            QStringLiteral("001.jpg")};
    const CommandLineResult result =
        ParseCommandLine(Arguments(QStringList{QStringLiteral("--verbose")} + paths));
    QVERIFY(result.error.isEmpty());
    QCOMPARE(result.options.paths, paths);
}

void TestCommandLine::parse_screenshot_readsFile()
{
    const CommandLineResult result = ParseCommandLine(
        Arguments({QStringLiteral("--screenshot"), QStringLiteral("C:/temp/shot.png")}));
    QVERIFY(result.error.isEmpty());
    QCOMPARE(result.options.screenshot_path, QStringLiteral("C:/temp/shot.png"));
    QVERIFY(result.options.paths.isEmpty());
}

void TestCommandLine::parse_crash_readsTheKindAndIsHidden()
{
    // Crashing on purpose, to check the crash dumps (M10).
    const CommandLineResult result =
        ParseCommandLine(Arguments({QStringLiteral("--crash"), QStringLiteral("access")}));
    QVERIFY(result.error.isEmpty());
    QCOMPARE(result.options.crash, QStringLiteral("access"));
    QVERIFY(ParseCommandLine(Arguments({})).options.crash.isEmpty());
    QVERIFY(!CommandLineHelpText().contains(QStringLiteral("--crash")));
    QVERIFY(!RestartArguments(result.options).contains(QStringLiteral("--crash")));
}

void TestCommandLine::parse_screenshotWithoutFile_fails()
{
    const CommandLineResult result = ParseCommandLine(Arguments({QStringLiteral("--screenshot")}));
    QVERIFY(!result.error.isEmpty());
}

void TestCommandLine::parse_helpAndVersion_areReported_data()
{
    QTest::addColumn<QString>("argument");
    QTest::addColumn<bool>("help");
    QTest::addColumn<bool>("version");

    QTest::newRow("-h") << QStringLiteral("-h") << true << false;
    QTest::newRow("--help") << QStringLiteral("--help") << true << false;
    QTest::newRow("-v") << QStringLiteral("-v") << false << true;
    QTest::newRow("--version") << QStringLiteral("--version") << false << true;
}

void TestCommandLine::parse_helpAndVersion_areReported()
{
    QFETCH(QString, argument);
    QFETCH(bool, help);
    QFETCH(bool, version);

    const CommandLineResult result = ParseCommandLine(Arguments({argument}));
    QVERIFY(result.error.isEmpty());
    QCOMPARE(result.options.show_help, help);
    QCOMPARE(result.options.show_version, version);
}

void TestCommandLine::parse_unknownOption_fails()
{
    const CommandLineResult result = ParseCommandLine(Arguments({QStringLiteral("--no-such")}));
    QVERIFY(!result.error.isEmpty());
    QVERIFY2(result.error.contains(QStringLiteral("no-such")), qPrintable(result.error));
}

void TestCommandLine::helpText_listsVisibleOptionsOnly()
{
    const QString help = CommandLineHelpText();
    QVERIFY2(help.contains(QStringLiteral("--verbose")), qPrintable(help));
    QVERIFY2(help.contains(QStringLiteral("--help")), qPrintable(help));
    QVERIFY2(!help.contains(QStringLiteral("--screenshot")), qPrintable(help));
}

void TestCommandLine::replyTo_helpVersionOrAWrongLine_whatItSaysAndItsExitCode()
{
    // Said before anything starts (M31.5, 設計重點 8): in the terminal on
    // Linux and macOS, in a message box on Windows.
    const auto reply = [](const QStringList& arguments) {
        QStringList all{QStringLiteral("tsuzuku")};
        all << arguments;
        return ReplyTo(ParseCommandLine(all));
    };
    const std::optional<CommandLineReply> help = reply({QStringLiteral("--help")});
    QVERIFY(help.has_value());
    QCOMPARE(help->text, CommandLineHelpText());
    QVERIFY(!help->error);
    QCOMPARE(help->exit_code, 0);
    const std::optional<CommandLineReply> version = reply({QStringLiteral("-v")});
    QVERIFY(version.has_value());
    QCOMPARE(version->text, QStringLiteral("Tsuzuku " TSUZUKU_VERSION));
    QVERIFY(!version->error);
    QCOMPARE(version->exit_code, 0);
    const CommandLineResult wrong =
        ParseCommandLine({QStringLiteral("tsuzuku"), QStringLiteral("--bogus")});
    const std::optional<CommandLineReply> error = ReplyTo(wrong);
    QVERIFY(error.has_value());
    QVERIFY(error->text.startsWith(wrong.error));
    QVERIFY(error->text.endsWith(CommandLineHelpText()));
    QVERIFY(error->error);
    QCOMPARE(error->exit_code, 2);
}

void TestCommandLine::replyTo_otherStarts_nothing()
{
    QVERIFY(!ReplyTo(ParseCommandLine({QStringLiteral("tsuzuku")})));
    QVERIFY(!ReplyTo(ParseCommandLine({QStringLiteral("tsuzuku"), QStringLiteral("D:/漫畫")})));
    QVERIFY(!ReplyTo(ParseCommandLine(
        {QStringLiteral("tsuzuku"), QStringLiteral("--screenshot"), QStringLiteral("a.png")})));
}

void TestCommandLine::earlyReplyTo_helpOrVersionAlone_theirReply()
{
    // Before Qt starts (Linux, macOS): in the terminal, also without a
    // display.
    const auto help = EarlyReplyTo(ParseCommandLine(Arguments({QStringLiteral("--help")})));
    QVERIFY(help);
    QVERIFY(!help->error);
    QCOMPARE(help->exit_code, 0);
    const auto version = EarlyReplyTo(ParseCommandLine(Arguments({QStringLiteral("--version")})));
    QVERIFY(version);
    QCOMPARE(version->text, QStringLiteral("Tsuzuku " TSUZUKU_VERSION));
    QVERIFY(!EarlyReplyTo(ParseCommandLine(Arguments({QStringLiteral("D:/漫畫")}))));
}

void TestCommandLine::earlyReplyTo_qtsOwnOptionsOrAWrongLine_leftForWhenQtHasStarted()
{
    // Qt's own options are taken out by QApplication: before it, they are
    // not known, and a start with them is not wrong (M31.5's code review:
    // "-platform xcb" ended the start with "Unknown option"). A wrong
    // command line too is answered once Qt has started, without them.
    for (const QStringList& rest : {QStringList{QStringLiteral("-platform"), QStringLiteral("xcb"),
                                                QStringLiteral("D:/漫畫")},
                                    QStringList{QStringLiteral("-session"), QStringLiteral("1234")},
                                    QStringList{QStringLiteral("-style"), QStringLiteral("fusion"),
                                                QStringLiteral("--version")},
                                    QStringList{QStringLiteral("--bogus")}}) {
        QVERIFY2(!EarlyReplyTo(ParseCommandLine(Arguments(rest))), qPrintable(rest.join(u' ')));
    }
}

void TestCommandLine::restartArguments_keepTheOptionsButNotThePaths()
{
    // Starting again for the settings (M6.5-01): as before, but opening
    // where the window was, not what the first start opened.
    CommandLineOptions options;
    options.verbose = true;
    options.paths = {QStringLiteral("D:/漫畫/作品A")};
    const QStringList arguments = RestartArguments(options);
    QCOMPARE(arguments, QStringList{QStringLiteral("--verbose")});
    const CommandLineResult again = ParseCommandLine(Arguments(arguments));
    QVERIFY(again.options.verbose);
    QVERIFY(again.options.paths.isEmpty());
    QVERIFY(RestartArguments(CommandLineOptions()).isEmpty());
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestCommandLine)
#include "test_CommandLine.moc"
