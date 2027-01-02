#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <optional>

#include <cerrno>
#include <functional>
#include <memory>
#include <utility>

#ifndef Q_OS_WIN
#include <unistd.h>  // link()
#endif
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>  // ERROR_ACCESS_DENIED
#endif

#include "FakeJobControl.h"
#include "FakeShell.h"
#include "RawNames.h"
#include "core/FileOperations.h"
#include "utils/Paths.h"

namespace tsuzuku {

namespace {

void CreateFile(const QString& path)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    file.write("x");
}

// An item in a trash of the system's kind, made inside folder (a temporary
// folder, never the real trash): the item, and the record the trash keeps of
// it (none on macOS).
struct TrashEntry {
    QString path;
    QString record;
};

TrashEntry MakeTrashEntry(const QString& folder, const QString& name, bool is_folder)
{
#if defined(Q_OS_WIN)
    // A Recycle Bin of a drive: $R... is the item, $I... what Explorer lists.
    const QString bin = QDir(folder).filePath(QStringLiteral("$Recycle.Bin/S-1-5-21-1"));
    const QString suffix = is_folder ? QString() : QStringLiteral(".") + QFileInfo(name).suffix();
    const TrashEntry entry{bin + QStringLiteral("/$RABC123") + suffix,
                           bin + QStringLiteral("/$IABC123") + suffix};
#elif defined(Q_OS_MACOS)
    const TrashEntry entry{QDir(folder).filePath(QStringLiteral(".Trash/") + name), QString()};
#else
    // freedesktop.org: files/ holds the items, info/ a .trashinfo for each.
    const QString trash = QDir(folder).filePath(QStringLiteral("Trash"));
    const TrashEntry entry{trash + QStringLiteral("/files/") + name,
                           trash + QStringLiteral("/info/") + name + QStringLiteral(".trashinfo")};
#endif
    QDir().mkpath(QFileInfo(entry.path).absolutePath());
    if (is_folder) {
        QDir().mkpath(entry.path);
        CreateFile(entry.path + QStringLiteral("/001.jpg"));
    } else {
        CreateFile(entry.path);
    }
    if (!entry.record.isEmpty()) {
        QDir().mkpath(QFileInfo(entry.record).absolutePath());
        CreateFile(entry.record);
    }
    return entry;
}

// A link to the folder target: a junction on Windows (no rights needed), a
// symbolic link elsewhere.
bool MakeFolderLink(const QString& target, const QString& link)
{
#ifdef Q_OS_WIN
    return QProcess::execute(QStringLiteral("cmd.exe"),
                             {QStringLiteral("/c"), QStringLiteral("mklink"), QStringLiteral("/J"),
                              QDir::toNativeSeparators(link), QDir::toNativeSeparators(target)}) ==
           0;
#else
    return QFile::link(target, link);
#endif
}

}  // namespace

#ifdef Q_OS_WIN
// An item named as given, though Windows makes none whose name ends with a dot
// (docs/milestones/M31-bug-fixes.md): a file of content, or a folder without.
bool MakeAsNamed(const QString& path, const std::optional<QByteArray>& content = std::nullopt)
{
    if (!content) {
        return ::CreateDirectoryW(WindowsPath(path).c_str(), nullptr) != 0;
    }
    const HANDLE file = ::CreateFileW(WindowsPath(path).c_str(), GENERIC_WRITE, 0, nullptr,
                                      CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD written = 0;
    const bool done =
        ::WriteFile(file, content->constData(), DWORD(content->size()), &written, nullptr) != 0;
    ::CloseHandle(file);
    return done;
}

// Removes what MakeAsNamed() made: QTemporaryDir would remove the item of the
// name without the dot.
void RemoveAsNamed(const QString& path)
{
    if (!::DeleteFileW(WindowsPath(path).c_str())) {
        ::RemoveDirectoryW(WindowsPath(path).c_str());
    }
}
#endif

class TestFileOperations : public QObject {
    Q_OBJECT

private slots:
    void windowsChangesPath_names_whetherWindowsChangesThem_data();
    void windowsChangesPath_names_whetherWindowsChangesThem();
#ifdef Q_OS_WIN
    void delete_nameEndingWithADot_otherItemKept_data();
    void delete_nameEndingWithADot_otherItemKept();
    void delete_forGoodFolderHoldingANameEndingWithADot_saysWhy();
#endif
    void init();
    void delete_toTrash_movesEachItemToTheTrashAndLogsIt();
    void delete_forGood_deletesEachItemAndLogsIt();
    void delete_someFail_reportsThemAndDeletesTheRest();
    void delete_toTrash_tellsWhereEachItemIs();
    void delete_withControl_reportsEachItemAndStopsWhenCanceled();
    void restoreFromTrash_putsTheItemBackAndLogsIt();
    void restoreFromTrash_failure_isLoggedWithTheReason();
    void openExternally_withoutProgram_usesTheAssociatedProgram();
    void openExternally_withProgram_startsItWithTheNativePath();
    void openExternally_folder_opensItWithTheFileManager();
    void openExternally_failure_isReported();
    void parseExternalProgram_setting_programAndArguments_data();
    void parseExternalProgram_setting_programAndArguments();
#ifdef Q_OS_WIN
    void openExternally_programIsAShortcut_startsItsTarget();
    void canBeExternalProgram_batchFiles_areNot_data();
    void canBeExternalProgram_batchFiles_areNot();
    void openExternally_batchFile_startsNothing();
    void canBeExternalProgram_quotedPath_asWithout_data();
    void canBeExternalProgram_quotedPath_asWithout();
    void openExternally_quotedProgram_startedWithoutTheQuotes();
    void canBeExternalProgram_quotedPathWithArguments_checksTheProgram_data();
    void canBeExternalProgram_quotedPathWithArguments_checksTheProgram();
    void openExternally_quotedProgramWithArguments_startedWithThem();
#endif
    void showInFileManager_givesTheFolderAndTheFiles();
    void showInFileManager_noFiles_opensTheFolder();
    void showItemsInFileManager_slowFileManager_returnsAtOnce();
    void showItemsInFileManager_notShown_opensTheFolder();
    void showItemsInFileManager_shown_opensNothingElse();
    void showItemsInFileManager_cannotAsk_opensTheFolderAtOnce();
    void showItemsInFileManager_noFiles_opensTheFolder();
    void isSameItem_otherCaseOfTheName_asTheFileSystemSays();
#ifndef Q_OS_WIN
    void isSameItem_hardLink_isAnotherItem();
#endif
    void rename_file_renamesItAndLogsIt();
    void rename_folder_renamesIt();
    void rename_onlyTheCase_renamesIt();
    void rename_sameName_doesNothing();
    void rename_spacesAround_areDropped();
    void rename_nameTaken_isRefused();
    void rename_emptyName_isRefused();
    void rename_invalidName_isRefused_data();
    void rename_invalidName_isRefused();
    void rename_missingItem_failsWithAReason();
#ifdef Q_OS_WIN
    void rename_fileHeldOpen_failsWithoutCopyingIt();
    void rename_nameEndingWithASpace_renamesThatItem();
#endif
#ifndef Q_OS_WIN
    void renameWithoutReplacing_fileAndFolder_getTheirNewNames();
    void renameWithoutReplacing_nameTaken_refusesAndKeepsBoth();
    void renameWithoutReplacing_linkToAFile_movesTheLinkItself();
#endif
    void createFolder_inFolder_makesItAndLogsIt();
    void createFolder_nameTaken_takesTheNextNumber();
    void createFolder_folderMissing_failsWithAReason();
    void systemShell_moveMissingFileToTrash_failsWithAReason();
    void systemShell_restoreFromTrash_putsTheItemBack();
    void systemShell_restoreFromTrash_folder_putsItBackWithAllItHolds();
    void systemShell_restoreFromTrash_nameTaken_changesNothing();
    void systemShell_restoreFromTrash_notInTheTrash_fails();
    void systemShell_restoreFromTrash_folderGone_makesItAgain();
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
    void systemShell_restoreFromTrash_recordOfAnotherItem_refused();
    void systemShell_restoreFromTrash_deletedByALink_putsItBack();
#endif
    void systemShell_deleteFile_removesIt();
    void systemShell_deleteReadOnlyFile_removesIt();
    void systemShell_deleteReadOnlyFolder_removesIt();
    void systemShell_deleteFolder_removesItWithItsContent();
    void systemShell_deleteFolderWithLink_keepsWhatTheLinkPointsTo();
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
    void systemShell_deleteFolderHoldingANameNotUtf8_saysWhy();
#endif
    void systemShell_deleteLink_keepsWhatItPointsTo();
#ifdef Q_OS_WIN
    void systemShell_deleteFolderWithShortcut_deletesTheShortcutOnly();
    void systemShell_deleteReadOnlyFolderOfALongPath_removesIt();
#endif
    void systemShell_deleteMissing_failsWithAReason();
    void isAccessDenied_systemsMessage_onWindowsOnly();

private:
    QString Path(const QString& name) const { return dir_->filePath(name); }

    std::unique_ptr<QTemporaryDir> dir_;
};

void TestFileOperations::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
}

void TestFileOperations::delete_toTrash_movesEachItemToTheTrashAndLogsIt()
{
    FakeShell shell;
    FileOperations operations(shell);
    const QStringList paths{QStringLiteral("D:/a.jpg"), QStringLiteral("D:/Vol 1")};
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("trash.*a\\.jpg.*Vol 1")));
    const DeleteResult result = operations.Delete(paths, true);
    QCOMPARE(shell.trashed, paths);
    QVERIFY(shell.deleted.isEmpty());
    QCOMPARE(result.deleted, paths);
    QVERIFY(result.failed.isEmpty());
}

void TestFileOperations::delete_forGood_deletesEachItemAndLogsIt()
{
    FakeShell shell;
    FileOperations operations(shell);
    const QStringList paths{QStringLiteral("D:/a.jpg")};
    QTest::ignoreMessage(QtInfoMsg,
                         QRegularExpression(QStringLiteral("[Dd]eleted for good.*a\\.jpg")));
    const DeleteResult result = operations.Delete(paths, false);
    QCOMPARE(shell.deleted, paths);
    QVERIFY(shell.trashed.isEmpty());
    QCOMPARE(result.deleted, paths);
    QVERIFY(result.trashed.isEmpty());
}

void TestFileOperations::delete_someFail_reportsThemAndDeletesTheRest()
{
    FakeShell shell;
    shell.failing.insert(QStringLiteral("D:/b.jpg"));
    FileOperations operations(shell);
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("trash")));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("b\\.jpg.*in use")));
    const DeleteResult result = operations.Delete(
        {QStringLiteral("D:/a.jpg"), QStringLiteral("D:/b.jpg"), QStringLiteral("D:/c.jpg")}, true);
    QCOMPARE(result.deleted, (QStringList{QStringLiteral("D:/a.jpg"), QStringLiteral("D:/c.jpg")}));
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(result.failed[0].path, QStringLiteral("D:/b.jpg"));
    QCOMPARE(result.failed[0].reason, QStringLiteral("in use"));
}

void TestFileOperations::delete_toTrash_tellsWhereEachItemIs()
{
    CreateFile(Path(QStringLiteral("a.jpg")));
    CreateFile(Path(QStringLiteral("b.jpg")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    FileOperations operations(shell);
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("trash")));
    const DeleteResult result =
        operations.Delete({Path(QStringLiteral("a.jpg")), Path(QStringLiteral("b.jpg"))}, true);
    QCOMPARE(result.trashed.size(), 2);
    QCOMPARE(result.trashed[0].path, Path(QStringLiteral("a.jpg")));
    QCOMPARE(result.trashed[0].trash_path, Path(QStringLiteral("trash/1-a.jpg")));
    QCOMPARE(result.trashed[1].path, Path(QStringLiteral("b.jpg")));
    QCOMPARE(result.trashed[1].trash_path, Path(QStringLiteral("trash/2-b.jpg")));
}

void TestFileOperations::delete_withControl_reportsEachItemAndStopsWhenCanceled()
{
    // In the background (docs/milestones/M6.5-file-management.md, M6-R1).
    FakeShell shell;
    FileOperations operations(shell);
    const QStringList paths{QStringLiteral("D:/a.jpg"), QStringLiteral("D:/b.jpg"),
                            QStringLiteral("D:/c.jpg")};
    FakeJobControl control;
    control.cancel_when = [](const FileProgress& progress) {
        return progress.current == QStringLiteral("D:/b.jpg");
    };
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("trash.*a\\.jpg")));
    const DeleteResult result = operations.Delete(paths, true, &control);
    QVERIFY(result.canceled);
    QCOMPARE(result.deleted, QStringList{QStringLiteral("D:/a.jpg")});
    QCOMPARE(shell.trashed, QStringList{QStringLiteral("D:/a.jpg")});
    QVERIFY(!control.reports.isEmpty());
    QCOMPARE(control.reports.first().current, QStringLiteral("D:/a.jpg"));
    QCOMPARE(control.reports.first().total_items, 3);
    QCOMPARE(control.reports.first().done_items, 0);
    QCOMPARE(control.reports.last().done_items, 1);
}

void TestFileOperations::restoreFromTrash_putsTheItemBackAndLogsIt()
{
    CreateFile(Path(QStringLiteral("a.jpg")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    FileOperations operations(shell);
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("trash")));
    const DeleteResult deleted = operations.Delete({Path(QStringLiteral("a.jpg"))}, true);
    QCOMPARE(deleted.trashed.size(), 1);
    QTest::ignoreMessage(QtInfoMsg,
                         QRegularExpression(QStringLiteral("Restored from the trash.*a\\.jpg")));
    QString error;
    QVERIFY(operations.RestoreFromTrash(deleted.trashed[0], &error));
    QVERIFY(QFileInfo(Path(QStringLiteral("a.jpg"))).isFile());
    QCOMPARE(shell.restored.size(), 1);
    QCOMPARE(shell.restored[0].first, Path(QStringLiteral("trash/1-a.jpg")));
}

void TestFileOperations::restoreFromTrash_failure_isLoggedWithTheReason()
{
    CreateFile(Path(QStringLiteral("a.jpg")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    FileOperations operations(shell);
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("trash")));
    const DeleteResult deleted = operations.Delete({Path(QStringLiteral("a.jpg"))}, true);
    CreateFile(Path(QStringLiteral("a.jpg")));  // the name taken since
    QTest::ignoreMessage(QtWarningMsg,
                         QRegularExpression(QStringLiteral("[Cc]annot restore.*a\\.jpg.*taken")));
    QString error;
    QVERIFY(!operations.RestoreFromTrash(deleted.trashed[0], &error));
    QCOMPARE(error, QStringLiteral("taken"));
}

void TestFileOperations::openExternally_withoutProgram_usesTheAssociatedProgram()
{
    CreateFile(Path(QStringLiteral("a.jpg")));
    FakeShell shell;
    FileOperations operations(shell);
    QVERIFY(operations.OpenExternally({Path(QStringLiteral("a.jpg"))}, QString()).isEmpty());
    QCOMPARE(shell.opened, QStringList{Path(QStringLiteral("a.jpg"))});
    QVERIFY(shell.started.isEmpty());
}

void TestFileOperations::openExternally_withProgram_startsItWithTheNativePath()
{
    CreateFile(Path(QStringLiteral("a.jpg")));
    CreateFile(Path(QStringLiteral("b.jpg")));
    FakeShell shell;
    FileOperations operations(shell);
    const QString program = QStringLiteral("C:/Programs/viewer.exe");
    QVERIFY(
        operations
            .OpenExternally({Path(QStringLiteral("a.jpg")), Path(QStringLiteral("b.jpg"))}, program)
            .isEmpty());
    QCOMPARE(shell.started.size(), 2);  // one start for each file
    QCOMPARE(shell.started[0].first, program);
    QCOMPARE(shell.started[0].second,
             QStringList{QDir::toNativeSeparators(Path(QStringLiteral("a.jpg")))});
    QVERIFY(shell.opened.isEmpty());
}

void TestFileOperations::openExternally_folder_opensItWithTheFileManager()
{
    QVERIFY(QDir().mkpath(Path(QStringLiteral("Vol 1"))));
    FakeShell shell;
    FileOperations operations(shell);
    QVERIFY(
        operations.OpenExternally({Path(QStringLiteral("Vol 1"))}, QStringLiteral("C:/viewer.exe"))
            .isEmpty());
    QCOMPARE(shell.opened, QStringList{Path(QStringLiteral("Vol 1"))});
    QVERIFY(shell.started.isEmpty());
}

void TestFileOperations::openExternally_failure_isReported()
{
    CreateFile(Path(QStringLiteral("a.jpg")));
    FakeShell shell;
    shell.failing.insert(Path(QStringLiteral("a.jpg")));
    FileOperations operations(shell);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("a\\.jpg")));
    QCOMPARE(operations.OpenExternally({Path(QStringLiteral("a.jpg"))}, QString()),
             QStringList{Path(QStringLiteral("a.jpg"))});
}

void TestFileOperations::parseExternalProgram_setting_programAndArguments_data()
{
    // A path, or a path in quotes which arguments can follow (1.5.0's setting
    // could be typed so; docs/milestones/M33.5-bug-fixes.md).
    QTest::addColumn<QString>("setting");
    QTest::addColumn<bool>("read");
    QTest::addColumn<QString>("program");
    QTest::addColumn<QStringList>("arguments");
    const QString viewer = QStringLiteral("C:/Program Files/viewer.exe");
    QTest::newRow("a path") << viewer << true << viewer << QStringList();
    QTest::newRow("in quotes") << QStringLiteral("\"%1\"").arg(viewer) << true << viewer
                               << QStringList();
    QTest::newRow("spaces around")
        << QStringLiteral("  \"%1\"  ").arg(viewer) << true << viewer << QStringList();
    QTest::newRow("arguments") << QStringLiteral("\"%1\" --flag \"two words\"").arg(viewer) << true
                               << viewer
                               << QStringList{QStringLiteral("--flag"),
                                              QStringLiteral("two words")};
    QTest::newRow("a quote not closed")
        << QStringLiteral("\"%1").arg(viewer) << false << QString() << QStringList();
#ifdef Q_OS_WIN
    // No name on Windows has a quote.
    QTest::newRow("a quote in the program")
        << QStringLiteral("%1\"").arg(viewer) << false << QString() << QStringList();
#endif
}

void TestFileOperations::parseExternalProgram_setting_programAndArguments()
{
    QFETCH(QString, setting);
    QFETCH(bool, read);
    QFETCH(QString, program);
    QFETCH(QStringList, arguments);
    const std::optional<FileOperations::ExternalProgram> parsed =
        FileOperations::ParseExternalProgram(setting);
    QCOMPARE(parsed.has_value(), read);
    if (parsed) {
        QCOMPARE(parsed->program, program);
        QCOMPARE(parsed->arguments, arguments);
    }
}

#ifdef Q_OS_WIN
void TestFileOperations::openExternally_programIsAShortcut_startsItsTarget()
{
    // Windows starts programs, not shortcuts to them: the program a shortcut
    // points to (docs/milestones/M24-core-fixes.md).
    CreateFile(Path(QStringLiteral("a.jpg")));
    CreateFile(Path(QStringLiteral("viewer.exe")));
    QVERIFY(QFile::link(Path(QStringLiteral("viewer.exe")), Path(QStringLiteral("viewer.lnk"))));
    FakeShell shell;
    FileOperations operations(shell);
    QVERIFY(operations
                .OpenExternally({Path(QStringLiteral("a.jpg"))}, Path(QStringLiteral("viewer.lnk")))
                .isEmpty());
    QCOMPARE(shell.started.size(), 1);
    // By name: QFileInfo compares where a shortcut points to.
    QCOMPARE(QFileInfo(shell.started[0].first).fileName(), QStringLiteral("viewer.exe"));
}

void TestFileOperations::canBeExternalProgram_batchFiles_areNot_data()
{
    // docs/milestones/M24-core-fixes.md, 安全性的修正 2.
    QTest::addColumn<QString>("program");
    QTest::addColumn<bool>("can");
    QTest::newRow("none") << QString() << true;
    QTest::newRow("program") << QStringLiteral("viewer.exe") << true;
    QTest::newRow("shortcut to a program") << QStringLiteral("viewer.lnk") << true;
    QTest::newRow(".bat") << QStringLiteral("run.bat") << false;
    QTest::newRow(".CMD") << QStringLiteral("RUN.CMD") << false;
    QTest::newRow("dots and spaces after") << QStringLiteral("run.bat. .") << false;
    QTest::newRow("shortcut to a batch file") << QStringLiteral("run.lnk") << false;
}

void TestFileOperations::canBeExternalProgram_batchFiles_areNot()
{
    QFETCH(QString, program);
    QFETCH(bool, can);
    CreateFile(Path(QStringLiteral("viewer.exe")));
    CreateFile(Path(QStringLiteral("run.bat")));
    QVERIFY(QFile::link(Path(QStringLiteral("viewer.exe")), Path(QStringLiteral("viewer.lnk"))));
    QVERIFY(QFile::link(Path(QStringLiteral("run.bat")), Path(QStringLiteral("run.lnk"))));
    QCOMPARE(FileOperations::CanBeExternalProgram(program.isEmpty() ? program : Path(program)),
             can);
}

void TestFileOperations::openExternally_batchFile_startsNothing()
{
    CreateFile(Path(QStringLiteral("a.jpg")));
    CreateFile(Path(QStringLiteral("run.bat")));
    FakeShell shell;
    FileOperations operations(shell);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("run\\.bat")));
    QCOMPARE(
        operations.OpenExternally({Path(QStringLiteral("a.jpg"))}, Path(QStringLiteral("run.bat"))),
        QStringList{Path(QStringLiteral("a.jpg"))});
    QVERIFY(shell.started.isEmpty());
}

void TestFileOperations::canBeExternalProgram_quotedPath_asWithout_data()
{
    // docs/milestones/M30-startup-history.md, M30-07: the quotes around a
    // path (Explorer's "Copy as path") are not part of its name.
    QTest::addColumn<QString>("program");
    QTest::addColumn<bool>("can");
    QTest::newRow("program") << QStringLiteral("viewer.exe") << true;
    QTest::newRow(".bat") << QStringLiteral("run.bat") << false;
    QTest::newRow(".cmd") << QStringLiteral("run.cmd") << false;
    QTest::newRow("shortcut to a batch file") << QStringLiteral("run.lnk") << false;
}

void TestFileOperations::canBeExternalProgram_quotedPath_asWithout()
{
    QFETCH(QString, program);
    QFETCH(bool, can);
    CreateFile(Path(QStringLiteral("viewer.exe")));
    CreateFile(Path(QStringLiteral("run.bat")));
    CreateFile(Path(QStringLiteral("run.cmd")));
    QVERIFY(QFile::link(Path(QStringLiteral("run.bat")), Path(QStringLiteral("run.lnk"))));
    const QString path = QDir::toNativeSeparators(Path(program));
    QCOMPARE(FileOperations::CanBeExternalProgram(u'"' + path + u'"'), can);
    QCOMPARE(FileOperations::CanBeExternalProgram(QStringLiteral(" \"%1\" ").arg(path)), can);
}

void TestFileOperations::openExternally_quotedProgram_startedWithoutTheQuotes()
{
    // M30-07: a batch file in quotes starts nothing; a program in quotes is
    // started by its path.
    CreateFile(Path(QStringLiteral("a.jpg")));
    CreateFile(Path(QStringLiteral("run.bat")));
    CreateFile(Path(QStringLiteral("viewer.exe")));
    FakeShell shell;
    FileOperations operations(shell);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("run\\.bat")));
    QCOMPARE(operations.OpenExternally({Path(QStringLiteral("a.jpg"))},
                                       u'"' + Path(QStringLiteral("run.bat")) + u'"'),
             QStringList{Path(QStringLiteral("a.jpg"))});
    QVERIFY(shell.started.isEmpty());
    QVERIFY(operations
                .OpenExternally({Path(QStringLiteral("a.jpg"))},
                                u'"' + Path(QStringLiteral("viewer.exe")) + u'"')
                .isEmpty());
    QCOMPARE(shell.started.size(), 1);
    QCOMPARE(shell.started[0].first, Path(QStringLiteral("viewer.exe")));
}

void TestFileOperations::canBeExternalProgram_quotedPathWithArguments_checksTheProgram_data()
{
    // A path in quotes with arguments after it (1.5.0's setting could be
    // typed): the program in the quotes is the one checked (docs/milestones/
    // M33.5-bug-fixes.md). %1: the file's native path.
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("setting");
    QTest::addColumn<bool>("can");
    QTest::newRow("program") << QStringLiteral("viewer.exe") << QStringLiteral("\"%1\" --flag")
                             << true;
    QTest::newRow(".bat") << QStringLiteral("run.bat") << QStringLiteral("\"%1\" -x") << false;
    QTest::newRow(".cmd, a switch")
        << QStringLiteral("run.cmd") << QStringLiteral("\"%1\" /x") << false;
    QTest::newRow("shortcut to a batch file")
        << QStringLiteral("run.lnk") << QStringLiteral("\"%1\" -x") << false;
    QTest::newRow("a quote at the end only")
        << QStringLiteral("run.bat") << QStringLiteral("%1\"") << false;
    QTest::newRow("a quote not closed")
        << QStringLiteral("run.bat") << QStringLiteral("\"%1") << false;
}

void TestFileOperations::canBeExternalProgram_quotedPathWithArguments_checksTheProgram()
{
    QFETCH(QString, file);
    QFETCH(QString, setting);
    QFETCH(bool, can);
    CreateFile(Path(QStringLiteral("viewer.exe")));
    CreateFile(Path(QStringLiteral("run.bat")));
    CreateFile(Path(QStringLiteral("run.cmd")));
    QVERIFY(QFile::link(Path(QStringLiteral("run.bat")), Path(QStringLiteral("run.lnk"))));
    QCOMPARE(
        FileOperations::CanBeExternalProgram(setting.arg(QDir::toNativeSeparators(Path(file)))),
        can);
}

void TestFileOperations::openExternally_quotedProgramWithArguments_startedWithThem()
{
    // A batch file with arguments starts nothing; a program with arguments
    // is started with them, then the file (docs/milestones/M33.5-bug-fixes.md).
    CreateFile(Path(QStringLiteral("a.jpg")));
    CreateFile(Path(QStringLiteral("run.bat")));
    CreateFile(Path(QStringLiteral("viewer.exe")));
    FakeShell shell;
    FileOperations operations(shell);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("run\\.bat")));
    QCOMPARE(
        operations.OpenExternally({Path(QStringLiteral("a.jpg"))},
                                  QStringLiteral("\"%1\" -x").arg(Path(QStringLiteral("run.bat")))),
        QStringList{Path(QStringLiteral("a.jpg"))});
    QVERIFY(shell.started.isEmpty());
    QVERIFY(operations
                .OpenExternally({Path(QStringLiteral("a.jpg"))},
                                QStringLiteral("\"%1\" --flag \"two words\"")
                                    .arg(Path(QStringLiteral("viewer.exe"))))
                .isEmpty());
    QCOMPARE(shell.started.size(), 1);
    QCOMPARE(shell.started[0].first, Path(QStringLiteral("viewer.exe")));
    QCOMPARE(shell.started[0].second,
             (QStringList{QStringLiteral("--flag"), QStringLiteral("two words"),
                          QDir::toNativeSeparators(Path(QStringLiteral("a.jpg")))}));
}
#endif

void TestFileOperations::showInFileManager_noFiles_opensTheFolder()
{
    // Nothing chosen to show (nothing selected): the folder itself, opened,
    // on every system (M31.5, 現況 2.5: Windows opened the one above it, the
    // folder selected there).
    FakeShell shell;
    FileOperations operations(shell);
    QVERIFY(operations.ShowInFileManager(QStringLiteral("D:/作品A"), {}));
    QCOMPARE(shell.opened, QStringList{QStringLiteral("D:/作品A")});
    QVERIFY(shell.shown.isEmpty());
}

void TestFileOperations::showInFileManager_givesTheFolderAndTheFiles()
{
    FakeShell shell;
    FileOperations operations(shell);
    const QStringList files{QStringLiteral("D:/作品A/001.jpg"), QStringLiteral("D:/作品A/002.jpg")};
    QVERIFY(operations.ShowInFileManager(QStringLiteral("D:/作品A"), files));
    QCOMPARE(shell.shown.size(), 1);
    QCOMPARE(shell.shown[0].first, QStringLiteral("D:/作品A"));
    QCOMPARE(shell.shown[0].second, files);
}

namespace {

// The file manager as ShowItemsInFileManager() asks it, in the tests: what
// it was asked, its answer to come, and the folders opened instead (no
// D-Bus, no window).
struct FakeFileManager {
    bool can_ask = true;
    QStringList uris;
    std::function<void(bool)> done;
    QStringList opened;

    ShowItemsCall Call()
    {
        return [this](const QStringList& asked, std::function<void(bool)> answer) {
            if (!can_ask) {
                return false;
            }
            uris = asked;
            done = std::move(answer);
            return true;
        };
    }
    std::function<bool(const QString&)> Open()
    {
        return [this](const QString& folder) {
            opened << folder;
            return true;
        };
    }
};

const QString kShownFolder = QStringLiteral("/manga/作品A");
const QStringList kShownFiles{QStringLiteral("/manga/作品A/001.jpg"),
                              QStringLiteral("/manga/作品A/a,b #1.jpg")};

}  // namespace

void TestFileOperations::showItemsInFileManager_slowFileManager_returnsAtOnce()
{
    // Linux: not waiting for the file manager, which D-Bus may start first
    // (M24: the window stopped for 3 seconds, then opened the folder too).
    FakeFileManager manager;
    QVERIFY(ShowItemsInFileManager(kShownFolder, kShownFiles, manager.Call(), manager.Open()));
    QVERIFY(manager.done);  // to answer later
    QCOMPARE(manager.uris,
             (QStringList{QStringLiteral("file:///manga/%E4%BD%9C%E5%93%81A/001.jpg"),
                          QStringLiteral("file:///manga/%E4%BD%9C%E5%93%81A/a,b%20%231.jpg")}));
    QVERIFY(manager.opened.isEmpty());
}

void TestFileOperations::showItemsInFileManager_notShown_opensTheFolder()
{
    FakeFileManager manager;
    QVERIFY(ShowItemsInFileManager(kShownFolder, kShownFiles, manager.Call(), manager.Open()));
    manager.done(false);
    QCOMPARE(manager.opened, QStringList{kShownFolder});
}

void TestFileOperations::showItemsInFileManager_shown_opensNothingElse()
{
    FakeFileManager manager;
    QVERIFY(ShowItemsInFileManager(kShownFolder, kShownFiles, manager.Call(), manager.Open()));
    manager.done(true);
    QVERIFY(manager.opened.isEmpty());
}

void TestFileOperations::showItemsInFileManager_cannotAsk_opensTheFolderAtOnce()
{
    // No session bus.
    FakeFileManager manager;
    manager.can_ask = false;
    QVERIFY(ShowItemsInFileManager(kShownFolder, kShownFiles, manager.Call(), manager.Open()));
    QCOMPARE(manager.opened, QStringList{kShownFolder});
}

void TestFileOperations::showItemsInFileManager_noFiles_opensTheFolder()
{
    FakeFileManager manager;
    QVERIFY(ShowItemsInFileManager(kShownFolder, {}, manager.Call(), manager.Open()));
    QVERIFY(!manager.done);
    QCOMPARE(manager.opened, QStringList{kShownFolder});
}

void TestFileOperations::isSameItem_otherCaseOfTheName_asTheFileSystemSays()
{
    // Where the case does not count (Windows, macOS; on Linux FAT, exFAT and
    // WSL's /mnt/c, M22-R2), the name in another case is the item itself;
    // where it counts, another item: a file, or a link to it.
    const QString cover = Path(QStringLiteral("cover.jpg"));
    const QString upper = Path(QStringLiteral("COVER.JPG"));
    CreateFile(cover);
    QVERIFY(IsSameItem(cover, cover));
    if (QFileInfo::exists(upper)) {
        QVERIFY(IsSameItem(cover, upper));
        QVERIFY(IsSameItem(upper, cover));
        return;
    }
    QVERIFY(!IsSameItem(cover, upper));  // none
    CreateFile(upper);
    QVERIFY(!IsSameItem(cover, upper));
#ifndef Q_OS_WIN
    const QString link = Path(QStringLiteral("Cover.jpg"));
    QVERIFY(QFile::link(cover, link));
    QVERIFY(!IsSameItem(cover, link));
    QVERIFY(IsSameItem(link, link));
#endif
}

#ifndef Q_OS_WIN
void TestFileOperations::isSameItem_hardLink_isAnotherItem()
{
    // Two names of a file: renamed to the other, the name is taken (as
    // QFile::rename() decides), whatever the case.
    CreateFile(Path(QStringLiteral("001.jpg")));
    QCOMPARE(::link(QFile::encodeName(Path(QStringLiteral("001.jpg"))).constData(),
                    QFile::encodeName(Path(QStringLiteral("002.jpg"))).constData()),
             0);
    QVERIFY(!IsSameItem(Path(QStringLiteral("001.jpg")), Path(QStringLiteral("002.jpg"))));
    FakeShell shell;
    FileOperations operations(shell);
    QCOMPARE(operations.Rename(Path(QStringLiteral("001.jpg")), QStringLiteral("002.jpg")).problem,
             RenameProblem::NameTaken);
    QVERIFY(QFileInfo::exists(Path(QStringLiteral("001.jpg"))));
}
#endif

void TestFileOperations::rename_file_renamesItAndLogsIt()
{
    CreateFile(Path(QStringLiteral("001.jpg")));
    FakeShell shell;
    FileOperations operations(shell);
    QTest::ignoreMessage(QtInfoMsg,
                         QRegularExpression(QStringLiteral("Renamed.*001\\.jpg.*封面\\.jpg")));
    const RenameResult result =
        operations.Rename(Path(QStringLiteral("001.jpg")), QStringLiteral("封面.jpg"));
    QCOMPARE(result.problem, RenameProblem::None);
    QCOMPARE(result.new_path, Path(QStringLiteral("封面.jpg")));
    QVERIFY(QFileInfo::exists(Path(QStringLiteral("封面.jpg"))));
    QVERIFY(!QFileInfo::exists(Path(QStringLiteral("001.jpg"))));
}

void TestFileOperations::rename_folder_renamesIt()
{
    QVERIFY(QDir().mkpath(Path(QStringLiteral("作品A"))));
    CreateFile(Path(QStringLiteral("作品A/001.jpg")));
    FakeShell shell;
    FileOperations operations(shell);
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("Renamed")));
    const RenameResult result =
        operations.Rename(Path(QStringLiteral("作品A")), QStringLiteral("作品B"));
    QCOMPARE(result.problem, RenameProblem::None);
    QVERIFY(QFileInfo::exists(Path(QStringLiteral("作品B/001.jpg"))));
}

void TestFileOperations::rename_onlyTheCase_renamesIt()
{
    // On Windows the same name for the file system: still a new name.
    CreateFile(Path(QStringLiteral("cover.jpg")));
    FakeShell shell;
    FileOperations operations(shell);
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("Renamed")));
    const RenameResult result =
        operations.Rename(Path(QStringLiteral("cover.jpg")), QStringLiteral("Cover.jpg"));
    QCOMPARE(result.problem, RenameProblem::None);
    QCOMPARE(QDir(dir_->path()).entryList(QDir::Files), QStringList{QStringLiteral("Cover.jpg")});
}

void TestFileOperations::rename_sameName_doesNothing()
{
    CreateFile(Path(QStringLiteral("001.jpg")));
    FakeShell shell;
    FileOperations operations(shell);
    const RenameResult result =
        operations.Rename(Path(QStringLiteral("001.jpg")), QStringLiteral("001.jpg"));
    QCOMPARE(result.problem, RenameProblem::None);
    QCOMPARE(result.new_path, Path(QStringLiteral("001.jpg")));
}

void TestFileOperations::rename_spacesAround_areDropped()
{
    CreateFile(Path(QStringLiteral("001.jpg")));
    FakeShell shell;
    FileOperations operations(shell);
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("Renamed")));
    const RenameResult result =
        operations.Rename(Path(QStringLiteral("001.jpg")), QStringLiteral("  002.jpg  "));
    QCOMPARE(result.problem, RenameProblem::None);
    QCOMPARE(result.new_path, Path(QStringLiteral("002.jpg")));
}

void TestFileOperations::rename_nameTaken_isRefused()
{
    CreateFile(Path(QStringLiteral("001.jpg")));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("002.jpg"))));  // a folder: taken all the same
    FakeShell shell;
    FileOperations operations(shell);
    const RenameResult result =
        operations.Rename(Path(QStringLiteral("001.jpg")), QStringLiteral("002.jpg"));
    QCOMPARE(result.problem, RenameProblem::NameTaken);
    QVERIFY(QFileInfo(Path(QStringLiteral("001.jpg"))).isFile());
}

void TestFileOperations::rename_emptyName_isRefused()
{
    CreateFile(Path(QStringLiteral("001.jpg")));
    FakeShell shell;
    FileOperations operations(shell);
    QCOMPARE(operations.Rename(Path(QStringLiteral("001.jpg")), QStringLiteral("   ")).problem,
             RenameProblem::EmptyName);
    QVERIFY(QFileInfo::exists(Path(QStringLiteral("001.jpg"))));
}

void TestFileOperations::rename_invalidName_isRefused_data()
{
    QTest::addColumn<QString>("name");
    QTest::newRow("path") << QStringLiteral("a/b.jpg");
    QTest::newRow("this folder") << QStringLiteral(".");
    QTest::newRow("the parent") << QStringLiteral("..");
#ifdef Q_OS_WIN
    // What Windows does not take in a name.
    for (const char* name :
         {"a\\b.jpg", "a:b.jpg", "a*b.jpg", "a?b.jpg", "a\"b.jpg", "a<b.jpg", "a>b.jpg", "a|b.jpg",
          "CON", "nul.txt", "Com1.jpg", "LPT9", "name.", "tab\tname"}) {
        QTest::newRow(name) << QString::fromUtf8(name);
    }
#endif
}

void TestFileOperations::rename_invalidName_isRefused()
{
    QFETCH(QString, name);
    CreateFile(Path(QStringLiteral("001.jpg")));
    FakeShell shell;
    FileOperations operations(shell);
    QCOMPARE(operations.Rename(Path(QStringLiteral("001.jpg")), name).problem,
             RenameProblem::InvalidName);
    QCOMPARE(QDir(dir_->path()).entryList(QDir::Files), QStringList{QStringLiteral("001.jpg")});
}

void TestFileOperations::rename_missingItem_failsWithAReason()
{
    FakeShell shell;
    FileOperations operations(shell);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Cannot rename")));
    const RenameResult result =
        operations.Rename(Path(QStringLiteral("missing.jpg")), QStringLiteral("found.jpg"));
    QCOMPARE(result.problem, RenameProblem::Failed);
    QVERIFY(!result.reason.isEmpty());
}

#ifdef Q_OS_WIN
void TestFileOperations::rename_fileHeldOpen_failsWithoutCopyingIt()
{
    // M22: when the system cannot rename a file, QFile::rename() copies it to
    // the new name and deletes the original. Held open by another program, the
    // whole file was copied (on the thread that asked: seconds for a large
    // archive), then the copy deleted again, as the original could not be.
    const QString path = Path(QStringLiteral("第1卷.zip"));
    CreateFile(path);
    QFile held(path);
    QVERIFY(held.open(QIODevice::ReadOnly));  // others may read it, not delete it
    FakeShell shell;
    FileOperations operations(shell);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Cannot rename")));
    const RenameResult result = operations.Rename(path, QStringLiteral("第2卷.zip"));
    QCOMPARE(result.problem, RenameProblem::Failed);
    // The reason is the system's, not that of a copy whose original stayed.
    QVERIFY2(!result.reason.contains(QLatin1String("Cannot remove source file")),
             qPrintable(result.reason));
    QVERIFY(!QFileInfo::exists(Path(QStringLiteral("第2卷.zip"))));
    QVERIFY(QFileInfo::exists(path));
}

void TestFileOperations::rename_nameEndingWithASpace_renamesThatItem()
{
    // M22's review: the system drops a space at the end of a name in a path
    // without the \\?\ prefix (Qt always gives it): the item of the name
    // without the space was renamed instead (a name from a NAS or WSL).
    const QString spaced = Path(QStringLiteral("第1卷 "));
    QVERIFY(QDir().mkpath(spaced));
    CreateFile(spaced + QStringLiteral("/001.jpg"));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("第1卷"))));
    FakeShell shell;
    FileOperations operations(shell);
    const RenameResult result = operations.Rename(spaced, QStringLiteral("第2卷"));
    QCOMPARE(result.problem, RenameProblem::None);
    QVERIFY(QFileInfo::exists(Path(QStringLiteral("第2卷/001.jpg"))));
    QVERIFY(!QFileInfo::exists(spaced));
    QVERIFY(QFileInfo::exists(Path(QStringLiteral("第1卷"))));
}
#endif

#ifndef Q_OS_WIN
void TestFileOperations::renameWithoutReplacing_fileAndFolder_getTheirNewNames()
{
    // Where the file system cannot refuse to replace in a rename (NFS, 9p):
    // a file through a second link, a folder by itself (M22's review).
    CreateFile(Path(QStringLiteral("001.jpg")));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("第1卷"))));
    CreateFile(Path(QStringLiteral("第1卷/001.jpg")));
    QVERIFY(
        RenameWithoutReplacing(Path(QStringLiteral("001.jpg")), Path(QStringLiteral("002.jpg"))));
    QVERIFY(RenameWithoutReplacing(Path(QStringLiteral("第1卷")), Path(QStringLiteral("第2卷"))));
    QVERIFY(!QFileInfo::exists(Path(QStringLiteral("001.jpg"))));
    QVERIFY(QFileInfo(Path(QStringLiteral("002.jpg"))).isFile());
    QVERIFY(!QFileInfo::exists(Path(QStringLiteral("第1卷"))));
    QVERIFY(QFileInfo::exists(Path(QStringLiteral("第2卷/001.jpg"))));
}

void TestFileOperations::renameWithoutReplacing_nameTaken_refusesAndKeepsBoth()
{
    // rename() replaces a file there, or an empty folder.
    CreateFile(Path(QStringLiteral("001.jpg")));
    CreateFile(Path(QStringLiteral("002.jpg")));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("第1卷"))));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("第2卷"))));
    const bool file_renamed =
        RenameWithoutReplacing(Path(QStringLiteral("001.jpg")), Path(QStringLiteral("002.jpg")));
    const int file_error = errno;
    const bool folder_renamed =
        RenameWithoutReplacing(Path(QStringLiteral("第1卷")), Path(QStringLiteral("第2卷")));
    const int folder_error = errno;
    QVERIFY(!file_renamed);
    QCOMPARE(file_error, EEXIST);
    QVERIFY(!folder_renamed);
    QCOMPARE(folder_error, EEXIST);
    for (const char* name : {"001.jpg", "002.jpg", "第1卷", "第2卷"}) {
        QVERIFY2(QFileInfo::exists(Path(QString::fromUtf8(name))), name);
    }
}

void TestFileOperations::renameWithoutReplacing_linkToAFile_movesTheLinkItself()
{
    // Not a second link to the file it points to.
    CreateFile(Path(QStringLiteral("001.jpg")));
    QVERIFY(QFile::link(Path(QStringLiteral("001.jpg")), Path(QStringLiteral("link.jpg"))));
    QVERIFY(RenameWithoutReplacing(Path(QStringLiteral("link.jpg")),
                                   Path(QStringLiteral("moved.jpg"))));
    QVERIFY(QFileInfo(Path(QStringLiteral("moved.jpg"))).isSymLink());
    QVERIFY(!QFileInfo(Path(QStringLiteral("link.jpg"))).isSymLink());
    QVERIFY(QFileInfo(Path(QStringLiteral("001.jpg"))).isFile());
}
#endif

void TestFileOperations::createFolder_inFolder_makesItAndLogsIt()
{
    // M10-03.
    FakeShell shell;
    FileOperations operations(shell);
    QTest::ignoreMessage(QtInfoMsg,
                         QRegularExpression(QStringLiteral("Created the folder.*新增資料夾")));

    const CreateFolderResult result =
        operations.CreateFolder(dir_->path(), QStringLiteral("新增資料夾"));

    QCOMPARE(result.path, Path(QStringLiteral("新增資料夾")));
    QVERIFY(result.reason.isEmpty());
    QVERIFY(QFileInfo(result.path).isDir());
}

void TestFileOperations::createFolder_nameTaken_takesTheNextNumber()
{
    // As the file managers name it: a file's name is taken too.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("新增資料夾"))));
    CreateFile(Path(QStringLiteral("新增資料夾 (2)")));
    FakeShell shell;
    FileOperations operations(shell);

    const CreateFolderResult result =
        operations.CreateFolder(dir_->path(), QStringLiteral("新增資料夾"));

    QCOMPARE(result.path, Path(QStringLiteral("新增資料夾 (3)")));
    QVERIFY(QFileInfo(result.path).isDir());
}

void TestFileOperations::createFolder_folderMissing_failsWithAReason()
{
    FakeShell shell;
    FileOperations operations(shell);
    QTest::ignoreMessage(QtWarningMsg,
                         QRegularExpression(QStringLiteral("Cannot create a folder")));

    const CreateFolderResult result =
        operations.CreateFolder(Path(QStringLiteral("missing")), QStringLiteral("新增資料夾"));

    QVERIFY(result.path.isEmpty());
    QVERIFY(!result.reason.isEmpty());
}

void TestFileOperations::systemShell_moveMissingFileToTrash_failsWithAReason()
{
    // A missing file: Qt's own trashing runs, and there is nothing to move.
    SystemShell shell;
    QString trash_path;
    QString error;
    QVERIFY(!shell.MoveToTrash(Path(QStringLiteral("missing.jpg")), &trash_path, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(trash_path.isEmpty());
}

void TestFileOperations::systemShell_restoreFromTrash_putsTheItemBack()
{
    const TrashEntry entry =
        MakeTrashEntry(Path(QStringLiteral("drive")), QStringLiteral("001.jpg"), false);
    QVERIFY(QFileInfo(entry.path).isFile());
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a"))));
    SystemShell shell;
    QString error;
    QVERIFY2(shell.RestoreFromTrash(entry.path, Path(QStringLiteral("a/001.jpg")), &error),
             qPrintable(error));
    QVERIFY(QFileInfo(Path(QStringLiteral("a/001.jpg"))).isFile());
    QVERIFY(!QFileInfo::exists(entry.path));
    // Off the trash's list.
    QVERIFY(entry.record.isEmpty() || !QFileInfo::exists(entry.record));
}

void TestFileOperations::systemShell_restoreFromTrash_folder_putsItBackWithAllItHolds()
{
    const TrashEntry entry =
        MakeTrashEntry(Path(QStringLiteral("drive")), QStringLiteral("第1卷"), true);
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a"))));
    SystemShell shell;
    QString error;
    QVERIFY2(shell.RestoreFromTrash(entry.path, Path(QStringLiteral("a/第1卷")), &error),
             qPrintable(error));
    QVERIFY(QFileInfo(Path(QStringLiteral("a/第1卷/001.jpg"))).isFile());
    QVERIFY(!QFileInfo::exists(entry.path));
    QVERIFY(entry.record.isEmpty() || !QFileInfo::exists(entry.record));
}

void TestFileOperations::systemShell_restoreFromTrash_nameTaken_changesNothing()
{
    const TrashEntry entry =
        MakeTrashEntry(Path(QStringLiteral("drive")), QStringLiteral("001.jpg"), false);
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a"))));
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    SystemShell shell;
    QString error;
    QVERIFY(!shell.RestoreFromTrash(entry.path, Path(QStringLiteral("a/001.jpg")), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(QFileInfo::exists(entry.path));
    QVERIFY(entry.record.isEmpty() || QFileInfo::exists(entry.record));
}

void TestFileOperations::systemShell_restoreFromTrash_notInTheTrash_fails()
{
    // The trash was emptied, or the item restored from it already.
    const TrashEntry entry =
        MakeTrashEntry(Path(QStringLiteral("drive")), QStringLiteral("001.jpg"), false);
    QVERIFY(QFile::remove(entry.path));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a"))));
    SystemShell shell;
    QString error;
    QVERIFY(!shell.RestoreFromTrash(entry.path, Path(QStringLiteral("a/001.jpg")), &error));
    QVERIFY(!error.isEmpty());
    error.clear();
    QVERIFY(!shell.RestoreFromTrash(QString(), Path(QStringLiteral("a/001.jpg")), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!QFileInfo::exists(Path(QStringLiteral("a/001.jpg"))));
}

void TestFileOperations::systemShell_restoreFromTrash_folderGone_makesItAgain()
{
    // As the system's own restoring does.
    const TrashEntry entry =
        MakeTrashEntry(Path(QStringLiteral("drive")), QStringLiteral("001.jpg"), false);
    SystemShell shell;
    QString error;
    QVERIFY2(shell.RestoreFromTrash(entry.path, Path(QStringLiteral("a/第1卷/001.jpg")), &error),
             qPrintable(error));
    QVERIFY(QFileInfo(Path(QStringLiteral("a/第1卷/001.jpg"))).isFile());
}

void TestFileOperations::systemShell_deleteFile_removesIt()
{
    CreateFile(Path(QStringLiteral("a.jpg")));
    SystemShell shell;
    QString error;
    QVERIFY2(shell.DeletePermanently(Path(QStringLiteral("a.jpg")), &error), qPrintable(error));
    QVERIFY(!QFileInfo::exists(Path(QStringLiteral("a.jpg"))));
}

void TestFileOperations::systemShell_deleteReadOnlyFile_removesIt()
{
    const QString path = Path(QStringLiteral("read-only.jpg"));
    CreateFile(path);
    QVERIFY(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::ReadUser |
                                            QFileDevice::ReadGroup | QFileDevice::ReadOther));
    SystemShell shell;
    QString error;
    QVERIFY2(shell.DeletePermanently(path, &error), qPrintable(error));
    QVERIFY(!QFileInfo::exists(path));
}

void TestFileOperations::systemShell_deleteReadOnlyFolder_removesIt()
{
    // Folders copied from a disc are often read-only, which Windows refuses
    // to remove. Empty ones: elsewhere a folder without write permission
    // keeps what it holds, which is not what this is about.
    const QFileDevice::Permissions read_only = QFileDevice::ReadOwner | QFileDevice::ExeOwner |
                                               QFileDevice::ReadUser | QFileDevice::ExeUser;
    const QString folder = Path(QStringLiteral("read-only"));
    QVERIFY(QDir().mkpath(folder));
    QVERIFY(QFile::setPermissions(folder, read_only));
    const QString parent = Path(QStringLiteral("作品A"));
    QVERIFY(QDir().mkpath(parent + QStringLiteral("/第1話")));
    CreateFile(parent + QStringLiteral("/001.jpg"));
    QVERIFY(QFile::setPermissions(parent + QStringLiteral("/第1話"), read_only));
    SystemShell shell;
    QString error;
    QVERIFY2(shell.DeletePermanently(folder, &error), qPrintable(error));
    QVERIFY(!QFileInfo::exists(folder));
    QVERIFY2(shell.DeletePermanently(parent, &error), qPrintable(error));
    QVERIFY(!QFileInfo::exists(parent));
}

void TestFileOperations::systemShell_deleteFolder_removesItWithItsContent()
{
    const QString folder = Path(QStringLiteral("作品A"));
    QVERIFY(QDir().mkpath(folder + QStringLiteral("/第1話")));
    CreateFile(folder + QStringLiteral("/001.jpg"));
    CreateFile(folder + QStringLiteral("/第1話/001.jpg"));
    CreateFile(folder + QStringLiteral("/.hidden"));
    SystemShell shell;
    QString error;
    QVERIFY2(shell.DeletePermanently(folder, &error), qPrintable(error));
    QVERIFY(!QFileInfo::exists(folder));
}

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
void TestFileOperations::systemShell_deleteFolderHoldingANameNotUtf8_saysWhy()
{
    // Qt lists no name that is not UTF-8: the folder stayed with it, "Directory
    // not empty" (R2-P23). The rest goes as before; the reason says why.
    const QString folder = Path(QStringLiteral("作品A"));
    QVERIFY(QDir().mkpath(folder + QStringLiteral("/第1話")));
    CreateFile(folder + QStringLiteral("/001.jpg"));
    const QString chapter = folder + QStringLiteral("/第1話");
    CreateFile(chapter + QStringLiteral("/001.jpg"));
    QVERIFY(test::MakeRawFile(chapter, test::kShiftJisName));
    const auto remove = qScopeGuard([&chapter] { test::RemoveRaw(chapter, test::kShiftJisName); });
    SystemShell shell;
    QString error;
    QVERIFY(!shell.DeletePermanently(folder, &error));
    QVERIFY2(error.contains(QStringLiteral("UTF-8")), qPrintable(error));
    QVERIFY2(error.startsWith(QDir::toNativeSeparators(chapter)), qPrintable(error));
    QVERIFY(test::RawExists(chapter, test::kShiftJisName));
    QVERIFY(!QFileInfo::exists(folder + QStringLiteral("/001.jpg")));
    QVERIFY(!QFileInfo::exists(chapter + QStringLiteral("/001.jpg")));
}
#endif

void TestFileOperations::systemShell_deleteFolderWithLink_keepsWhatTheLinkPointsTo()
{
    const QString target = Path(QStringLiteral("elsewhere"));
    QVERIFY(QDir().mkpath(target));
    CreateFile(target + QStringLiteral("/keep.jpg"));
    const QString folder = Path(QStringLiteral("to delete"));
    QVERIFY(QDir().mkpath(folder));
    CreateFile(folder + QStringLiteral("/001.jpg"));
    QVERIFY(MakeFolderLink(target, folder + QStringLiteral("/link")));
    SystemShell shell;
    QString error;
    QVERIFY2(shell.DeletePermanently(folder, &error), qPrintable(error));
    QVERIFY(!QFileInfo::exists(folder));
    QVERIFY(QFileInfo::exists(target + QStringLiteral("/keep.jpg")));
}

#ifdef Q_OS_WIN
void TestFileOperations::systemShell_deleteFolderWithShortcut_deletesTheShortcutOnly()
{
    // M22: a shortcut (.lnk) to a folder was taken for that folder, as
    // QFileInfo follows it: not listed, not removed, the folder not deleted.
    const QString target = Path(QStringLiteral("elsewhere"));
    QVERIFY(QDir().mkpath(target));
    CreateFile(target + QStringLiteral("/keep.jpg"));
    const QString folder = Path(QStringLiteral("to delete"));
    QVERIFY(QDir().mkpath(folder));
    QVERIFY(QFile::link(target, folder + QStringLiteral("/下一卷.lnk")));
    SystemShell shell;
    QString error;
    QVERIFY2(shell.DeletePermanently(folder, &error), qPrintable(error));
    QVERIFY(!QFileInfo::exists(folder));
    QVERIFY(QFileInfo::exists(target + QStringLiteral("/keep.jpg")));
}
#endif

void TestFileOperations::systemShell_deleteLink_keepsWhatItPointsTo()
{
    const QString target = Path(QStringLiteral("elsewhere"));
    QVERIFY(QDir().mkpath(target));
    CreateFile(target + QStringLiteral("/keep.jpg"));
    const QString link = Path(QStringLiteral("link"));
    QVERIFY(MakeFolderLink(target, link));
    SystemShell shell;
    QString error;
    QVERIFY2(shell.DeletePermanently(link, &error), qPrintable(error));
    QVERIFY(!QFileInfo::exists(link) && !QFileInfo(link).isSymLink());
    QVERIFY(QFileInfo::exists(target + QStringLiteral("/keep.jpg")));
}

#ifdef Q_OS_WIN
void TestFileOperations::systemShell_deleteReadOnlyFolderOfALongPath_removesIt()
{
    // M22's review: making a read-only folder writable, the system's calls
    // were given the path without the \\?\ prefix, which they refuse past
    // 260 characters: the folder stayed.
    QString folder = Path(QStringLiteral("長的路徑"));
    while (folder.size() < 300) {
        folder += QStringLiteral("/0123456789abcdef");
    }
    QVERIFY(QDir().mkpath(folder));
    QVERIFY(QFile::setPermissions(folder, QFileDevice::ReadOwner | QFileDevice::ExeOwner |
                                              QFileDevice::ReadUser | QFileDevice::ExeUser));
    SystemShell shell;
    QString error;
    QVERIFY2(shell.DeletePermanently(Path(QStringLiteral("長的路徑")), &error), qPrintable(error));
    QVERIFY(!QFileInfo::exists(Path(QStringLiteral("長的路徑"))));
}
#endif

void TestFileOperations::systemShell_deleteMissing_failsWithAReason()
{
    SystemShell shell;
    QString error;
    QVERIFY(!shell.DeletePermanently(Path(QStringLiteral("missing.jpg")), &error));
    QVERIFY(!error.isEmpty());
}

void TestFileOperations::isAccessDenied_systemsMessage_onWindowsOnly()
{
    // Why access may be denied is said on Windows (docs/milestones/
    // M25-fixes-and-release.md): its message, after a path too.
#ifdef Q_OS_WIN
    const QString denied = qt_error_string(ERROR_ACCESS_DENIED);
    QVERIFY(IsAccessDenied(denied));
    QVERIFY(IsAccessDenied(QStringLiteral("C:\\漫畫\\001.jpg: ") + denied));
    QVERIFY(!IsAccessDenied(qt_error_string(ERROR_FILE_NOT_FOUND)));
#else
    QVERIFY(!IsAccessDenied(qt_error_string(EACCES)));
#endif
    QVERIFY(!IsAccessDenied(QString()));
}

void TestFileOperations::windowsChangesPath_names_whetherWindowsChangesThem_data()
{
    // docs/milestones/M31-bug-fixes.md
    // Qt gives one space at the end of the path back (M22).
    QTest::addColumn<QString>("name");
    QTest::addColumn<bool>("by_windows");
    QTest::addColumn<bool>("by_qt");
    QTest::newRow("a name") << QStringLiteral("abc") << false << false;
    QTest::newRow("a dot inside") << QStringLiteral("a.b") << false << false;
    QTest::newRow("a dot at the end") << QStringLiteral("abc.") << true << true;
    QTest::newRow("dots at the end") << QStringLiteral("abc..") << true << true;
    QTest::newRow("a space at the end") << QStringLiteral("abc ") << true << false;
    QTest::newRow("spaces at the end") << QStringLiteral("abc  ") << true << true;
    QTest::newRow("in a folder ending with a dot")
        << QStringLiteral("abc./001.jpg") << true << true;
}

void TestFileOperations::windowsChangesPath_names_whetherWindowsChangesThem()
{
    QFETCH(QString, name);
    QFETCH(bool, by_windows);
    QFETCH(bool, by_qt);
#ifdef Q_OS_WIN
    QCOMPARE(WindowsChangesPath(Path(name)), by_windows);
    QCOMPARE(QtChangesPath(Path(name)), by_qt);
#else
    Q_UNUSED(by_windows);
    Q_UNUSED(by_qt);
    QVERIFY(!WindowsChangesPath(Path(name)));  // only Windows changes names
    QVERIFY(!QtChangesPath(Path(name)));
#endif
}

#ifdef Q_OS_WIN
void TestFileOperations::delete_nameEndingWithADot_otherItemKept_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<bool>("use_trash");
    QTest::newRow("for good") << QStringLiteral("abc.") << false;
    QTest::newRow("to the trash") << QStringLiteral("abc.") << true;
    // The shell drops a space at the end too.
    QTest::newRow("a space, to the trash") << QStringLiteral("abc ") << true;
}

void TestFileOperations::delete_nameEndingWithADot_otherItemKept()
{
    // Windows drops the dot: deleting "abc." deleted "abc" (docs/milestones/
    // M31-bug-fixes.md). Refused, with why.
    QFETCH(QString, name);
    QFETCH(bool, use_trash);
    const QString other = Path(QStringLiteral("abc"));
    const QString dotted = Path(name);
    CreateFile(other);
    QVERIFY(MakeAsNamed(dotted, QByteArray("dot")));
    const auto remove = qScopeGuard([&dotted] { RemoveAsNamed(dotted); });
    SystemShell system;
    FakeShell fake;
    FileOperations operations(use_trash ? static_cast<IFileSystemShell&>(fake) : system);
    const DeleteResult result = operations.Delete({dotted}, use_trash, nullptr);
    QVERIFY(result.deleted.isEmpty());
    QCOMPARE(result.failed.size(), 1);
    QVERIFY2(result.failed.first().reason.contains(QStringLiteral("rename it first")),
             qPrintable(result.failed.first().reason));
    QVERIFY(QFileInfo::exists(other));
    QVERIFY(fake.trashed.isEmpty());
}

void TestFileOperations::delete_forGoodFolderHoldingANameEndingWithADot_saysWhy()
{
    // What it holds is deleted one by one: "abc." refused, with why, instead
    // of the folder said to be not empty (docs/milestones/M31-bug-fixes.md).
    QVERIFY(QDir().mkpath(Path(QStringLiteral("folder"))));
    const QString dotted = Path(QStringLiteral("folder/abc."));
    QVERIFY(MakeAsNamed(dotted, QByteArray("dot")));
    const auto remove = qScopeGuard([&dotted] { RemoveAsNamed(dotted); });
    SystemShell system;
    FileOperations operations(system);
    const DeleteResult result = operations.Delete({Path(QStringLiteral("folder"))}, false, nullptr);
    QCOMPARE(result.failed.size(), 1);
    QVERIFY2(result.failed.first().reason.contains(QStringLiteral("rename it first")),
             qPrintable(result.failed.first().reason));
}
#endif

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
void TestFileOperations::systemShell_restoreFromTrash_recordOfAnotherItem_refused()
{
    // The trash emptied, another item of the same name went in: its record
    // says it came from elsewhere, and it is not put back here (docs/
    // milestones/M31-bug-fixes.md). Its own record: put back. The record's
    // path is URL-encoded (freedesktop.org).
    const QString name = QStringLiteral("特典 01.jpg");
    const TrashEntry entry = MakeTrashEntry(Path(QStringLiteral("drive")), name, false);
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a"))));
    const QString target = Path(QStringLiteral("a/") + name);
    const auto write_record = [&entry](const QString& from) {
        QFile record(entry.record);
        QVERIFY(record.open(QIODevice::WriteOnly | QIODevice::Truncate));
        record.write("[Trash Info]\nPath=" + QUrl::toPercentEncoding(from, "/") +
                     "\nDeletionDate=2026-12-27T12:00:00\n");
    };
    write_record(Path(QStringLiteral("elsewhere/")) + name);
    SystemShell shell;
    QString error;
    QVERIFY(!shell.RestoreFromTrash(entry.path, target, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!QFileInfo::exists(target));
    QVERIFY(QFileInfo::exists(entry.path));
    write_record(target);
    QVERIFY2(shell.RestoreFromTrash(entry.path, target, &error), qPrintable(error));
    QVERIFY(QFileInfo(target).isFile());
}

void TestFileOperations::systemShell_restoreFromTrash_deletedByALink_putsItBack()
{
    // Deleted by a path through a link to its folder (code review): Qt
    // writes the path given, in a volume's trash cut by the length of the
    // volume's top folder, also when it leads there through a link from
    // elsewhere (QFileSystemEngine::moveFileToTrash()), which made the record
    // read as another place. Put back; also by a record of the folder the
    // link leads to (another program's).
    const QString name = QStringLiteral("特典 01.jpg");
    QVERIFY(QDir().mkpath(Path(QStringLiteral("real"))));
    const QString link = Path(QStringLiteral("alias"));
    QVERIFY(QFile::link(Path(QStringLiteral("real")), link));
    const QString target = link + u'/' + name;
    const QString top = Path(QStringLiteral("drive"));
    const auto restore_with = [&](const QByteArray& recorded) {
        const TrashEntry entry = MakeTrashEntry(top, name, false);
        QFile record(entry.record);
        QVERIFY(record.open(QIODevice::WriteOnly | QIODevice::Truncate));
        record.write("[Trash Info]\nPath=" + recorded + "\nDeletionDate=2026-12-28T12:00:00\n");
        record.close();
        SystemShell shell;
        QString error;
        QVERIFY2(shell.RestoreFromTrash(entry.path, target, &error), qPrintable(error));
        QVERIFY(QFileInfo(target).isFile());
        QVERIFY(QFile::remove(target));
    };
    restore_with(QUrl::toPercentEncoding(target.mid(top.size() + 1), "/"));
    restore_with(QUrl::toPercentEncoding(Path(QStringLiteral("real/")) + name, "/"));
}
#endif

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestFileOperations)
#include "test_FileOperations.moc"
