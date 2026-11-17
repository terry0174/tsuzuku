#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

#include <memory>
#include <utility>

#include "core/FileOperations.h"

namespace tsuzuku {

namespace {

// Records what the file operations ask of the system, and fails for the
// paths (or programs) in failing, without touching the system.
class FakeShell : public IFileSystemShell {
public:
    bool MoveToTrash(const QString& path, QString* error) override
    {
        if (failing.contains(path)) {
            *error = QStringLiteral("in use");
            return false;
        }
        trashed << path;
        return true;
    }
    bool DeletePermanently(const QString& path, QString* error) override
    {
        if (failing.contains(path)) {
            *error = QStringLiteral("in use");
            return false;
        }
        deleted << path;
        return true;
    }
    bool ShowInFileManager(const QString& folder, const QStringList& files) override
    {
        shown.append({folder, files});
        return true;
    }
    bool OpenWithAssociatedProgram(const QString& path) override
    {
        if (failing.contains(path)) {
            return false;
        }
        opened << path;
        return true;
    }
    bool StartProgram(const QString& program, const QStringList& arguments) override
    {
        if (failing.contains(program)) {
            return false;
        }
        started.append({program, arguments});
        return true;
    }

    QSet<QString> failing;
    QStringList trashed;
    QStringList deleted;
    QStringList opened;
    QList<std::pair<QString, QStringList>> shown;
    QList<std::pair<QString, QStringList>> started;
};

void CreateFile(const QString& path)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    file.write("x");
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

class TestFileOperations : public QObject {
    Q_OBJECT

private slots:
    void init();
    void delete_toTrash_movesEachItemToTheTrashAndLogsIt();
    void delete_forGood_deletesEachItemAndLogsIt();
    void delete_someFail_reportsThemAndDeletesTheRest();
    void openExternally_withoutProgram_usesTheAssociatedProgram();
    void openExternally_withProgram_startsItWithTheNativePath();
    void openExternally_folder_opensItWithTheFileManager();
    void openExternally_failure_isReported();
    void showInFileManager_givesTheFolderAndTheFiles();
    void systemShell_moveMissingFileToTrash_failsWithAReason();
    void systemShell_deleteFile_removesIt();
    void systemShell_deleteReadOnlyFile_removesIt();
    void systemShell_deleteFolder_removesItWithItsContent();
    void systemShell_deleteFolderWithLink_keepsWhatTheLinkPointsTo();
    void systemShell_deleteLink_keepsWhatItPointsTo();
    void systemShell_deleteMissing_failsWithAReason();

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

void TestFileOperations::systemShell_moveMissingFileToTrash_failsWithAReason()
{
    // A missing file: Qt's own trashing runs, and there is nothing to move.
    SystemShell shell;
    QString error;
    QVERIFY(!shell.MoveToTrash(Path(QStringLiteral("missing.jpg")), &error));
    QVERIFY(!error.isEmpty());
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

void TestFileOperations::systemShell_deleteMissing_failsWithAReason()
{
    SystemShell shell;
    QString error;
    QVERIFY(!shell.DeletePermanently(Path(QStringLiteral("missing.jpg")), &error));
    QVERIFY(!error.isEmpty());
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestFileOperations)
#include "test_FileOperations.moc"
