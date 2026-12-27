// The Windows installer's script (resources/windows/installer.iss,
// docs/milestones/M20-packaging-release.md) against the types the program
// reads: each is registered with Tsuzuku, in the group the installer ticks
// for it. Read as text, so it runs on every platform.

#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QTest>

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
    void script_pluginsNotDeployed_deletedOnUpgrade();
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

void TestWindowsInstaller::script_pluginsNotDeployed_deletedOnUpgrade()
{
    // The image format plugins cmake/Install.cmake leaves out: an earlier
    // version installed them, and Qt loads those it finds (docs/milestones/
    // M31-bug-fixes.md).
    QFile install(QStringLiteral(TSUZUKU_SOURCE_DIR "/cmake/Install.cmake"));
    QVERIFY(install.open(QIODevice::ReadOnly));
    const QRegularExpressionMatch match =
        QRegularExpression(QStringLiteral("--exclude-plugins\\s+(\\S+)"))
            .match(QString::fromUtf8(install.readAll()));
    QVERIFY(match.hasMatch());
    const QStringList plugins = match.captured(1).split(u',');
    QVERIFY(plugins.contains(QStringLiteral("qjpeg")));
    const QStringList lines = ScriptLines();
    for (const QString& plugin : plugins) {
        const QString line =
            QStringLiteral("Type: files; Name: \"{app}\\imageformats\\%1.dll\"").arg(plugin);
        QVERIFY2(lines.contains(line), qPrintable(line));
    }
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestWindowsInstaller)
#include "test_WindowsInstaller.moc"
