// The Windows installer's script (resources/windows/installer.iss,
// docs/milestones/M20-packaging-release.md) against the types the program
// reads: each is registered with Tsuzuku, in the group the installer ticks
// for it. Read as text, so it runs on every platform.

#include <QFile>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QTest>

#include <algorithm>

#include "core/RunningMark.h"
#include "vfs/VfsNode.h"

namespace tsuzuku {

namespace {

QStringList ScriptLines()
{
    QFile file(QStringLiteral(TSUZUKU_SOURCE_DIR "/resources/windows/installer.iss"));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.readAll()).split(QRegularExpression(QStringLiteral("\\r?\\n")));
}

// The line that registers extension (".cbz") for the kind of file (a ProgID),
// with the task that installs it; empty when there is none.
QString OpenWithLine(const QStringList& lines, const QString& extension)
{
    const QString key =
        QStringLiteral("\"Software\\Classes\\.%1\\OpenWithProgids\"").arg(extension);
    for (const QString& line : lines) {
        if (line.contains(key)) {
            return line;
        }
    }
    return {};
}

// The flags of a task in [Tasks]; empty when the task has none.
QString TaskLine(const QStringList& lines, const QString& task)
{
    for (const QString& line : lines) {
        if (line.startsWith(QStringLiteral("Name: \"%1\";").arg(task))) {
            return line;
        }
    }
    return {};
}

// The lines of a section, such as "[Languages]", to the next one.
QStringList Section(const QStringList& lines, const QString& name)
{
    const qsizetype start = lines.indexOf(name);
    if (start < 0) {
        return {};
    }
    QStringList found;
    for (qsizetype i = start + 1; i < lines.size() && !lines[i].startsWith(u'['); ++i) {
        found << lines[i];
    }
    return found;
}

// The [Code] section, to the end of the script; empty when there is none.
QString CodeSection(const QStringList& lines)
{
    const qsizetype start = lines.indexOf(QStringLiteral("[Code]"));
    return start < 0 ? QString() : lines.mid(start + 1).join(QLatin1Char('\n'));
}

}  // namespace

class TestWindowsInstaller : public QObject {
    Q_OBJECT

private slots:
    void script_eachType_isRegisteredInItsGroup();
    void script_onlyTheTypesTheProgramReads();
    void script_tasks_tickTheGroupsOfTheProject();
    void script_untickedTasks_removeWhatTheyRegistered();
    void script_pluginFolders_clearedOnUpgrade();
    void script_uninstallWhileRunning_asksToCloseItFirst();
    void script_languages_theProgramsEachWithEveryMessage();
};

void TestWindowsInstaller::script_eachType_isRegisteredInItsGroup()
{
    const QStringList lines = ScriptLines();
    QVERIFY(!lines.isEmpty());
    const auto check = [&](const QString& extension, const QString& progid, const QString& task) {
        const QString line = OpenWithLine(lines, extension);
        QVERIFY2(line.contains(QStringLiteral("ValueName: \"%1\"").arg(progid)),
                 qPrintable(extension + QStringLiteral(": ") + line));
        QVERIFY2(line.contains(QStringLiteral("Tasks: %1").arg(task)), qPrintable(line));
        // Listed for "Open with", and for Default apps.
        QVERIFY2(
            lines.filter(QStringLiteral("SupportedTypes\"; ValueType: string; ValueName: \".%1\"")
                             .arg(extension))
                    .size() == 1,
            qPrintable(extension));
        QVERIFY2(lines.filter(QStringLiteral("FileAssociations\"; ValueType: string; ValueName: "
                                             "\".%1\"; ValueData: \"%2\"")
                                  .arg(extension, progid))
                         .size() == 1,
                 qPrintable(extension));
    };
    for (const QString& extension : ImageExtensions()) {
        check(extension, QStringLiteral("Tsuzuku.Image"), QStringLiteral("images"));
    }
    for (const QString& extension : ArchiveExtensions()) {
        // The comic archives (.cbz...), and the general ones (.zip...).
        if (extension.startsWith(QStringLiteral("cb"))) {
            check(extension, QStringLiteral("Tsuzuku.Comic"), QStringLiteral("comics"));
        } else {
            check(extension, QStringLiteral("Tsuzuku.Archive"), QStringLiteral("archives"));
        }
    }
}

void TestWindowsInstaller::script_onlyTheTypesTheProgramReads()
{
    const QStringList read = ImageExtensions() + ArchiveExtensions();
    static const QRegularExpression kRegistered(
        QStringLiteral("Classes\\\\\\.([0-9a-z]+)\\\\OpenWithProgids"));
    int registered = 0;
    for (const QString& line : ScriptLines()) {
        const QRegularExpressionMatch match = kRegistered.match(line);
        if (match.hasMatch()) {
            QVERIFY2(read.contains(match.captured(1)), qPrintable(line));
            ++registered;
        }
    }
    QCOMPARE(registered, read.size());
}

void TestWindowsInstaller::script_tasks_tickTheGroupsOfTheProject()
{
    // docs/project_plan.md, 開啟方式: pictures, comic archives and the
    // folders' menu ticked; the general archives (.zip...) not, to leave them
    // to the archive programs; no desktop shortcut.
    const QStringList lines = ScriptLines();
    for (const char* ticked : {"images", "comics", "folders"}) {
        const QString line = TaskLine(lines, QString::fromLatin1(ticked));
        QVERIFY2(!line.isEmpty() && !line.contains(QStringLiteral("unchecked")), ticked);
    }
    for (const char* unticked : {"archives", "desktopicon"}) {
        QVERIFY2(TaskLine(lines, QString::fromLatin1(unticked))
                     .contains(QStringLiteral("Flags: unchecked")),
                 unticked);
    }
}

void TestWindowsInstaller::script_untickedTasks_removeWhatTheyRegistered()
{
    // [Registry] writes only the ticked tasks' entries: installing again or
    // upgrading with a task not ticked any more, what an earlier install
    // registered for it is removed in [Code] once installed (M20-R2,
    // docs/milestones/M21-post-1.0-fixes.md). Every task with registry
    // entries is handled there: the types by the class they are registered
    // under, the folders' menu by its key.
    const QStringList lines = ScriptLines();
    const QString code = CodeSection(lines);
    QVERIFY(code.contains(QStringLiteral("procedure CurStepChanged(CurStep: TSetupStep);")));
    QVERIFY(code.contains(QStringLiteral("if CurStep = ssPostInstall then")));

    static const QRegularExpression kTask(QStringLiteral("; Tasks: (\\w+)$"));
    static const QRegularExpression kOpenWith(
        QStringLiteral("\\\\OpenWithProgids\"; ValueType: string; ValueName: \"([\\w.]+)\".*; "
                       "Tasks: (\\w+)$"));
    static const QRegularExpression kSubkey(QStringLiteral("Subkey: \"([^\"]+)\""));
    QSet<QString> tasks;
    QSet<QString> handled;
    for (const QString& line : lines) {
        if (!line.startsWith(QStringLiteral("Root: HKA;"))) {
            continue;
        }
        const QRegularExpressionMatch task = kTask.match(line);
        if (!task.hasMatch()) {
            continue;
        }
        tasks.insert(task.captured(1));
        const QRegularExpressionMatch type = kOpenWith.match(line);
        if (type.hasMatch()) {
            // The class's task, as [Code] finds it for a registered type.
            const QString mapping = QStringLiteral("if ProgId = '%1' then Result := '%2';")
                                        .arg(type.captured(1), type.captured(2));
            QVERIFY2(code.contains(mapping), qPrintable(mapping));
            handled.insert(type.captured(2));
        } else if (task.captured(1) == QStringLiteral("folders")) {
            // The menu's key, removed with what is under it.
            const QString key = kSubkey.match(line).captured(1).section(QLatin1Char('\\'), 0, 4);
            QVERIFY2(code.contains(QStringLiteral("'%1'").arg(key)), qPrintable(key));
            QVERIFY(code.contains(QStringLiteral("not WizardIsTaskSelected('folders')")));
            handled.insert(task.captured(1));
        }
    }
    QCOMPARE(tasks, (QSet<QString>{QStringLiteral("images"), QStringLiteral("comics"),
                                   QStringLiteral("archives"), QStringLiteral("folders")}));
    QCOMPARE(handled, tasks);
}

void TestWindowsInstaller::script_pluginFolders_clearedOnUpgrade()
{
    // Qt loads every plugin it finds in its folders: also one an earlier
    // version installed, such as the image format plugins cmake/
    // Install.cmake leaves out since M31. The folders go whole before an
    // upgrade (docs/milestones/M31.5-ui-platform-fixes.md, 現況 2.9);
    // scripts/package-windows.ps1 checks each folder the package has.
    QFile install(QStringLiteral(TSUZUKU_SOURCE_DIR "/cmake/Install.cmake"));
    QVERIFY(install.open(QIODevice::ReadOnly));
    const QRegularExpressionMatch match =
        QRegularExpression(QStringLiteral("--exclude-plugins\\s+(\\S+)"))
            .match(QString::fromUtf8(install.readAll()));
    QVERIFY(match.hasMatch());
    QVERIFY(match.captured(1).split(u',').contains(QStringLiteral("qjpeg")));
    const QStringList lines = ScriptLines();
    for (const QString& folder : {QStringLiteral("imageformats"), QStringLiteral("platforms"),
                                  QStringLiteral("styles"), QStringLiteral("iconengines")}) {
        // On an upgrade: a Tsuzuku already in the folder (M31.5's code
        // review: a first install into a folder of other programs).
        const QString line =
            QStringLiteral("Type: filesandordirs; Name: \"{app}\\%1\"; Check: TsuzukuInstalledHere")
                .arg(folder);
        QVERIFY2(lines.contains(line), qPrintable(line));
    }
    QVERIFY(
        CodeSection(lines).contains(QStringLiteral("function TsuzukuInstalledHere(): Boolean;")));
    // Not the program's own folder: it may be shared with other programs.
    for (const QString& line : lines) {
        QVERIFY2(!line.contains(QStringLiteral("Name: \"{app}\\*")), qPrintable(line));
    }
}

void TestWindowsInstaller::script_uninstallWhileRunning_asksToCloseItFirst()
{
    // Removed while it runs, its files in use stayed behind without an
    // uninstaller (docs/milestones/M31.5-ui-platform-fixes.md, 現況 2.8):
    // the uninstaller looks for the mark of the running program, in this
    // session and every session, and asks that it be closed.
    const QStringList lines = ScriptLines();
    const QString code = CodeSection(lines);
    QVERIFY(code.contains(QStringLiteral("function InitializeUninstall(): Boolean;")));
    const QString mutexes = QStringLiteral("'%1,Global\\%1'").arg(RunningMark::Name());
    QVERIFY2(code.contains(QStringLiteral("RunningMutexes = %1;").arg(mutexes)),
             qPrintable(mutexes));
    QVERIFY(code.contains(QStringLiteral("CheckForMutexes(RunningMutexes)")));
    // Asked in both languages; suppressed (silent), it ends there.
    QVERIFY(code.contains(QStringLiteral("MB_RETRYCANCEL, IDCANCEL")));
    QVERIFY(std::any_of(lines.begin(), lines.end(), [](const QString& line) {
        return line.startsWith(QStringLiteral("english.CloseFirst="));
    }));
    QVERIFY(std::any_of(lines.begin(), lines.end(), [](const QString& line) {
        return line.startsWith(QStringLiteral("chinesetraditional.CloseFirst="));
    }));
}

void TestWindowsInstaller::script_languages_theProgramsEachWithEveryMessage()
{
    // The installer in the program's languages (docs/milestones/
    // M33-interface-languages.md): English, Traditional and Simplified
    // Chinese, each with every message of the script's own.
    const QStringList lines = ScriptLines();
    QStringList languages;
    static const QRegularExpression language(
        QStringLiteral(R"re(^Name: "(\w+)"; MessagesFile: )re"));
    for (const QString& line : Section(lines, QStringLiteral("[Languages]"))) {
        if (const QRegularExpressionMatch match = language.match(line); match.hasMatch()) {
            languages << match.captured(1);
        }
    }
    QCOMPARE(languages,
             (QStringList{QStringLiteral("english"), QStringLiteral("chinesetraditional"),
                          QStringLiteral("chinesesimplified")}));
    QMap<QString, QSet<QString>> messages;
    static const QRegularExpression message(QStringLiteral(R"re(^(\w+)\.(\w+)=.+)re"));
    for (const QString& line : Section(lines, QStringLiteral("[CustomMessages]"))) {
        if (const QRegularExpressionMatch match = message.match(line); match.hasMatch()) {
            messages[match.captured(1)].insert(match.captured(2));
        }
    }
    QVERIFY(messages.value(QStringLiteral("english")).contains(QStringLiteral("CloseFirst")));
    for (const QString& name : languages) {
        QCOMPARE(messages.value(name), messages.value(QStringLiteral("english")));
    }
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestWindowsInstaller)
#include "test_WindowsInstaller.moc"
