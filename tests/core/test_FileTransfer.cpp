#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include "FakeJobControl.h"
#include "FakeShell.h"
#include "RawNames.h"
#include "core/FileJob.h"
#include "core/FileTransfer.h"
#include "utils/Paths.h"
#ifdef Q_OS_WIN
#include <windows.h>
// After windows.h.
#include <aclapi.h>
#else
#include <sys/resource.h>  // setrlimit()
#include <sys/stat.h>      // mkfifo()
#include <unistd.h>        // access()

#include <cerrno>
#include <csignal>
#endif

namespace tsuzuku {

namespace {

// Writes a file of size bytes of fill, so that a wrong copy shows.
void CreateFile(const QString& path, qint64 size = 3, char fill = 'x')
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    QCOMPARE(file.write(QByteArray(size, fill)), size);
}

QByteArray Content(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// What folder holds, at any depth: the paths inside it, a folder ending with
// "/" and a file with its size, so that two trees can be compared.
QStringList Tree(const QString& folder)
{
    QStringList entries;
    QDirIterator it(folder, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                    QDirIterator::Subdirectories);
    const QDir base(folder);
    while (it.hasNext()) {
        const QFileInfo info = it.nextFileInfo();
        const QString path = base.relativeFilePath(info.filePath());
        entries << (info.isDir() ? path + QLatin1Char('/')
                                 : QStringLiteral("%1 %2").arg(path).arg(info.size()));
    }
    entries.sort();
    return entries;
}

bool Exists(const QString& path)
{
    return QFileInfo::exists(path);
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

// A second name for the file at existing (a hard link): the same file.
bool MakeHardLink(const QString& existing, const QString& link)
{
#ifdef Q_OS_WIN
    return ::CreateHardLinkW(WindowsPath(link).c_str(), WindowsPath(existing).c_str(), nullptr) !=
           0;
#else
    return ::link(QFile::encodeName(existing).constData(), QFile::encodeName(link).constData()) ==
           0;
#endif
}

// Removes the link itself, never what it points to.
void RemoveFolderLink(const QString& link)
{
#ifdef Q_OS_WIN
    QDir().rmdir(link);
#else
    QFile::remove(link);
#endif
}

// Answers every conflict with choice.
FileTransfer::ConflictDecider Always(ConflictChoice choice)
{
    return [choice](const TransferItem&, int) {
        return std::optional<ConflictChoice>(choice);
    };
}

FileTransfer::SameVolumeCheck SameVolume(bool same)
{
    return [same](const QString&, const QString&) {
        return same;
    };
}

// Keeps a folder from being listed while it lasts (what it holds is there,
// but cannot be read): on Windows an entry that denies the user listing it,
// elsewhere no permissions at all.
class ListingDenied {
public:
    explicit ListingDenied(const QString& folder) : folder_(folder)
    {
#ifdef Q_OS_WIN
        const std::wstring path = QDir::toNativeSeparators(folder).toStdWString();
        if (GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr,
                                  nullptr, &original_acl_, nullptr, &original_) != ERROR_SUCCESS) {
            return;
        }
        EXPLICIT_ACCESSW deny{};
        BuildExplicitAccessWithNameW(&deny, const_cast<LPWSTR>(L"CURRENT_USER"),
                                     FILE_LIST_DIRECTORY, DENY_ACCESS, NO_INHERITANCE);
        PACL denying = nullptr;
        if (SetEntriesInAclW(1, &deny, original_acl_, &denying) != ERROR_SUCCESS) {
            return;
        }
        denied_ = SetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
                                        DACL_SECURITY_INFORMATION, nullptr, nullptr, denying,
                                        nullptr) == ERROR_SUCCESS;
        LocalFree(denying);
#else
        permissions_ = QFile::permissions(folder);
        denied_ = QFile::setPermissions(folder, {});
        // Root lists it all the same (M22's review: as in a container).
        listable_ = access(QFile::encodeName(folder).constData(), R_OK) == 0;
#endif
    }

    ~ListingDenied()
    {
#ifdef Q_OS_WIN
        if (denied_) {
            const std::wstring path = QDir::toNativeSeparators(folder_).toStdWString();
            SetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
                                  DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION,
                                  nullptr, nullptr, original_acl_, nullptr);
        }
        LocalFree(original_);
#else
        if (denied_) {
            QFile::setPermissions(folder_, permissions_);
        }
#endif
    }

    ListingDenied(const ListingDenied&) = delete;
    ListingDenied& operator=(const ListingDenied&) = delete;

    // Whether the folder cannot be listed now.
    bool IsDenied() const { return denied_ && !listable_; }

private:
    QString folder_;
    bool denied_ = false;
    bool listable_ = false;  // all the same, as root (not on Windows)
#ifdef Q_OS_WIN
    PACL original_acl_ = nullptr;  // inside original_
    PSECURITY_DESCRIPTOR original_ = nullptr;
#else
    QFile::Permissions permissions_;
#endif
};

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

class TestFileTransfer : public QObject {
    Q_OBJECT

private slots:
#ifdef Q_OS_WIN
    void plan_nameEndingWithADot_isAProblem_data();
    void plan_nameEndingWithADot_isAProblem();
    void run_copyFolderHoldingANameEndingWithADot_saysWhy();
    void run_copyHiddenAndSystemItems_keepsThose();
#else
    void run_copyFolderHoldingAPipe_leftOutAndSaysWhy();
    void run_copyFolderHoldingALinkLeadingNowhere_makesTheLinkAgain();
    void run_moveFolderHoldingALinkLeadingNowhereToAnotherVolume_moved();
    void run_writeCutShort_saysTheSystemsReason();
#endif
    void init();
    void plan_copyToAnotherFolder_keepsTheNames();
    void plan_copyNextToItself_addsCopyToTheName();
    void plan_ownFolderByALink_nextToItself();
    void plan_moveALinkIntoTheFolderItLeadsTo_notIntoItself();
    void plan_fileSystemWithoutNumbersOfItems_comparedByPath();
    void plan_moveIntoItsOwnFolder_leavesItOut();
    void plan_nameTaken_isAConflict();
    void plan_sameNameTwice_givesTheSecondAFreeName();
    void outermostPaths_itemsInOthersAndTwice_leftOut();
    void outermostPaths_linkToTheFolderOfAnother_bothKept();
    void plan_folderAndAnItemInIt_theItemLeftOut();
    void plan_folderIntoItself_isRefused_data();
    void plan_folderIntoItself_isRefused();
    void plan_sourceEndingWithASeparator_isNamedAsItsFolder();
    void plan_rootOfAVolume_isRefused();
    void resolveConflicts_eachChoice_isApplied();
    void resolveConflicts_keepBoth_takesAFreeName();
    void resolveConflicts_cancel_leavesThePlan();
    void run_copyFile_copiesItWithItsTime();
    void run_copyFolder_copiesAllItHolds();
    void run_copyFolderHoldingAnEmptyFolderOfALongPath_copiesIt();
    void run_copyNextToItself_makesACopy();
    void run_move_movesTheItems();
    void run_moveToAnotherVolume_copiesThenDeletesTheSources();
    void run_moveRefusedAsAcrossDevices_copiesThenDeletesTheSources();
    void run_moveRefusedForAnotherReason_failsWithoutCopying();
    void run_replace_movesTheItemThereToTheTrashFirst();
    void run_replaceFails_leavesBothItems();
    void run_replaceItemHoldingTheSource_isRefused();
    void run_replaceTheSourceByALink_isRefused();
    void run_replaceAHardLinkToTheSource_replaced();
    void run_nameTakenSincePlanned_isNotWrittenOver();
    void run_missingSource_failsWithAReason();
    void run_progress_countsItemsAndBytes();
    void run_cancelBetweenItems_keepsTheItemsDone();
    void run_cancelDuringAFile_deletesThePartCopied();
    void run_cancelDuringAFolder_keepsTheFilesCopied();
    void run_cancelDuringAMoveToAnotherVolume_leavesTheItem();
    void run_sourceRenamedOrDeletedWhileCopied_isCopiedWhole_data();
    void run_sourceRenamedOrDeletedWhileCopied_isCopiedWhole();
    void run_folderLink_isNotFollowed();
    void run_nameTakenWhileMoving_leavesTheOtherItem();
    void run_folderTakenWhileCopying_isNotCountedAsCopied();
    void run_moveWhoseOriginalStays_isNotCountedAsMoved();
    void run_moveToAnotherVolume_itemAddedMeanwhile_staysInItsFolder();
    void run_moveToAnotherVolume_filesChangedMeanwhile_stayAsTheyAre();
    void run_moveToAnotherVolume_fileBecameAFolderMeanwhile_keepsWhatItHolds();
    void run_moveFolderHoldingOneThatCannotBeListed_failsAndLeavesTheSource();
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
    void run_copyFolderHoldingANameNotUtf8_saysWhy();
    void run_moveFolderHoldingANameNotUtf8_failsAndLeavesTheSource();
#endif
    void run_moveManyFromOneFolder_asksForTheVolumeOnce();
    void onSameVolume_twoFoldersOfOneVolume_isTrue();

private:
    QString Path(const QString& name) const { return dir_->filePath(name); }

    std::unique_ptr<QTemporaryDir> dir_;
};

void TestFileTransfer::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a"))));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("b"))));
}

void TestFileTransfer::plan_copyToAnotherFolder_keepsTheNames()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))},
                           Path(QStringLiteral("b")), TransferMode::Copy);
    QCOMPARE(plan.problem, TransferProblem::None);
    QCOMPARE(plan.mode, TransferMode::Copy);
    QCOMPARE(plan.folder, Path(QStringLiteral("b")));
    QCOMPARE(plan.items.size(), 2);
    QCOMPARE(plan.items[0].source, Path(QStringLiteral("a/001.jpg")));
    QCOMPARE(plan.items[0].target, Path(QStringLiteral("b/001.jpg")));
    QCOMPARE(plan.items[1].source, Path(QStringLiteral("a/第1卷")));
    QCOMPARE(plan.items[1].target, Path(QStringLiteral("b/第1卷")));
    for (const TransferItem& item : plan.items) {
        QVERIFY(!item.conflict);
        QVERIFY(!item.replace);
    }
}

void TestFileTransfer::plan_copyNextToItself_addsCopyToTheName()
{
    // As Explorer names them; a folder's name has no extension.
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    CreateFile(Path(QStringLiteral("a/002.jpg")));
    CreateFile(Path(QStringLiteral("a/002 - Copy.jpg")));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷.v2"))));
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/002.jpg")),
                            Path(QStringLiteral("a/第1卷.v2"))},
                           Path(QStringLiteral("a")), TransferMode::Copy);
    QCOMPARE(plan.items.size(), 3);
    QCOMPARE(plan.items[0].target, Path(QStringLiteral("a/001 - Copy.jpg")));
    QCOMPARE(plan.items[1].target, Path(QStringLiteral("a/002 - Copy (2).jpg")));
    QCOMPARE(plan.items[2].target, Path(QStringLiteral("a/第1卷.v2 - Copy")));
    for (const TransferItem& item : plan.items) {
        QVERIFY(!item.conflict);
    }
}

void TestFileTransfer::plan_ownFolderByALink_nextToItself()
{
    // Its folder by another path (a link to it: a junction on Windows, which
    // Qt's canonical path does not follow): taken as another folder, the item
    // there was a conflict, and replacing it trashed the item itself (R2-B08).
    // The same item of the file system: a copy next to it; a move, nothing.
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    const QString link = Path(QStringLiteral("j"));
    QVERIFY(MakeFolderLink(Path(QStringLiteral("a")), link));
    const auto remove_link = qScopeGuard([&link] { RemoveFolderLink(link); });
    TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg"))}, link, TransferMode::Copy);
    QCOMPARE(plan.problem, TransferProblem::None);
    QCOMPARE(plan.items.size(), 1);
    QVERIFY(!plan.items[0].conflict);
    QCOMPARE(plan.items[0].target, link + QStringLiteral("/001 - Copy.jpg"));
    plan = FileTransfer::Plan({Path(QStringLiteral("a/001.jpg"))}, link, TransferMode::Move);
    QCOMPARE(plan.problem, TransferProblem::None);
    QVERIFY(plan.items.isEmpty());
}

void TestFileTransfer::plan_moveALinkIntoTheFolderItLeadsTo_notIntoItself()
{
    // A link to a folder moved into that folder: the link goes, not the
    // folder; taken by what it leads to, it was refused as into itself (code
    // review).
    QVERIFY(QDir().mkpath(Path(QStringLiteral("b/sub"))));
    const QString link = Path(QStringLiteral("a/連結"));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a"))));
    QVERIFY(MakeFolderLink(Path(QStringLiteral("b")), link));
    const auto remove_link = qScopeGuard([&link] { RemoveFolderLink(link); });
    const TransferPlan plan =
        FileTransfer::Plan({link}, Path(QStringLiteral("b/sub")), TransferMode::Move);
    QCOMPARE(plan.problem, TransferProblem::None);
    QCOMPARE(plan.items.size(), 1);
    QCOMPARE(plan.items[0].target, Path(QStringLiteral("b/sub/連結")));
}

void TestFileTransfer::plan_fileSystemWithoutNumbersOfItems_comparedByPath()
{
    // Some file systems number no item (SMB servers, WebDAV, FUSE): all are 0
    // there, which made every item the same one (code review): unknown, the
    // paths compared alone.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("b"))));
    FileTransfer::SetItemIdsForTesting([](const QString&, bool) {
        return std::optional<FileTransfer::ItemIds>(
            FileTransfer::ItemIds{QByteArray("volume"), QByteArray(16, '\0')});
    });
    const auto restore = qScopeGuard([] { FileTransfer::SetItemIdsForTesting({}); });
    TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/第1卷"))},
                                           Path(QStringLiteral("b")), TransferMode::Copy);
    QCOMPARE(plan.problem, TransferProblem::None);
    QCOMPARE(plan.items.size(), 1);
    plan = FileTransfer::Plan({Path(QStringLiteral("a/001.jpg"))}, Path(QStringLiteral("b")),
                              TransferMode::Move);
    QCOMPARE(plan.items.size(), 1);  // not "where it is already"
    QCOMPARE(plan.items[0].target, Path(QStringLiteral("b/001.jpg")));
}

void TestFileTransfer::plan_moveIntoItsOwnFolder_leavesItOut()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    CreateFile(Path(QStringLiteral("b/002.jpg")));
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("b/002.jpg"))},
                           Path(QStringLiteral("a")), TransferMode::Move);
    QCOMPARE(plan.problem, TransferProblem::None);
    QCOMPARE(plan.items.size(), 1);
    QCOMPARE(plan.items[0].source, Path(QStringLiteral("b/002.jpg")));
    QCOMPARE(plan.items[0].target, Path(QStringLiteral("a/002.jpg")));
}

void TestFileTransfer::plan_nameTaken_isAConflict()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    CreateFile(Path(QStringLiteral("a/002.jpg")));
    CreateFile(Path(QStringLiteral("b/001.jpg")));
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/002.jpg"))},
                           Path(QStringLiteral("b")), TransferMode::Copy);
    QCOMPARE(plan.items.size(), 2);
    QCOMPARE(plan.items[0].target, Path(QStringLiteral("b/001.jpg")));
    QVERIFY(plan.items[0].conflict);
    QVERIFY(!plan.items[0].replace);
    QVERIFY(!plan.items[1].conflict);
}

void TestFileTransfer::plan_sameNameTwice_givesTheSecondAFreeName()
{
    // Explorer can copy items of several folders at once (search results).
    QVERIFY(QDir().mkpath(Path(QStringLiteral("c"))));
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    CreateFile(Path(QStringLiteral("c/001.jpg")));
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("c/001.jpg"))},
                           Path(QStringLiteral("b")), TransferMode::Copy);
    QCOMPARE(plan.items.size(), 2);
    QCOMPARE(plan.items[0].target, Path(QStringLiteral("b/001.jpg")));
    QCOMPARE(plan.items[1].target, Path(QStringLiteral("b/001 (2).jpg")));
    QVERIFY(!plan.items[1].conflict);
}

void TestFileTransfer::plan_folderIntoItself_isRefused_data()
{
    QTest::addColumn<bool>("move");
    QTest::addColumn<QString>("folder");
    QTest::newRow("copy into itself") << false << QStringLiteral("a/第1卷");
    QTest::newRow("copy into a folder it holds") << false << QStringLiteral("a/第1卷/sub");
    QTest::newRow("move into a folder it holds") << true << QStringLiteral("a/第1卷/sub");
}

void TestFileTransfer::plan_folderIntoItself_isRefused()
{
    QFETCH(bool, move);
    QFETCH(QString, folder);
    const TransferMode mode = move ? TransferMode::Move : TransferMode::Copy;
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷/sub"))));
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    const TransferPlan plan = FileTransfer::Plan(
        {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))}, Path(folder), mode);
    QCOMPARE(plan.problem, TransferProblem::IntoItself);
    QCOMPARE(plan.problem_path, Path(QStringLiteral("a/第1卷")));
    QVERIFY(plan.items.isEmpty());
}

void TestFileTransfer::plan_sourceEndingWithASeparator_isNamedAsItsFolder()
{
    // M22: the name of "a/第1卷/" was empty, its target the folder itself.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    for (const QString& separator : {QStringLiteral("/"), QStringLiteral("\\")}) {
#ifndef Q_OS_WIN
        if (separator == u"\\") {
            continue;  // a character of the name there
        }
#endif
        const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/第1卷")) + separator},
                                                     Path(QStringLiteral("b")), TransferMode::Copy);
        QCOMPARE(plan.problem, TransferProblem::None);
        QCOMPARE(plan.items.size(), 1);
        QCOMPARE(plan.items[0].target, Path(QStringLiteral("b/第1卷")));
        QVERIFY(!plan.items[0].conflict);
    }
}

void TestFileTransfer::plan_rootOfAVolume_isRefused()
{
    // M22: a drive (Explorer's copy of D:) has no name to paste it as: its
    // target was the folder pasted into, and "replace" sent that to the trash.
    QStringList roots{QDir::rootPath()};
#ifdef Q_OS_WIN
    // A share as a whole is named, yet the root of one too (M22's review: all
    // it held was copied, then deleted). Never looked up.
    roots << QStringLiteral("//localhost/manga") << QStringLiteral("\\\\localhost\\manga\\");
#endif
    for (const QString& root : std::as_const(roots)) {
        for (const TransferMode mode : {TransferMode::Copy, TransferMode::Move}) {
            const TransferPlan plan = FileTransfer::Plan({root}, Path(QStringLiteral("b")), mode);
            QCOMPARE(plan.problem, TransferProblem::RootOfAVolume);
            QCOMPARE(plan.problem_path, root);
            QVERIFY(plan.items.isEmpty());
        }
    }
}

void TestFileTransfer::resolveConflicts_eachChoice_isApplied()
{
    for (const QString& name : {QStringLiteral("001.jpg"), QStringLiteral("002.jpg"),
                                QStringLiteral("003.jpg"), QStringLiteral("004.jpg")}) {
        CreateFile(Path(QStringLiteral("a/") + name));
    }
    for (const QString& name :
         {QStringLiteral("001.jpg"), QStringLiteral("002.jpg"), QStringLiteral("003.jpg")}) {
        CreateFile(Path(QStringLiteral("b/") + name));
    }
    TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/002.jpg")),
                            Path(QStringLiteral("a/003.jpg")), Path(QStringLiteral("a/004.jpg"))},
                           Path(QStringLiteral("b")), TransferMode::Copy);
    QList<ConflictChoice> answers{ConflictChoice::Replace, ConflictChoice::Skip,
                                  ConflictChoice::KeepBoth};
    QList<std::pair<QString, int>> asked;
    QVERIFY(FileTransfer::ResolveConflicts(
        plan, [&answers, &asked](const TransferItem& item, int others) {
            asked.append({item.source, others});
            return std::optional<ConflictChoice>(answers.takeFirst());
        }));
    const QList<std::pair<QString, int>> expected_asked{{Path(QStringLiteral("a/001.jpg")), 2},
                                                        {Path(QStringLiteral("a/002.jpg")), 1},
                                                        {Path(QStringLiteral("a/003.jpg")), 0}};
    QCOMPARE(asked, expected_asked);
    QCOMPARE(plan.items.size(), 3);
    QCOMPARE(plan.items[0].source, Path(QStringLiteral("a/001.jpg")));
    QCOMPARE(plan.items[0].target, Path(QStringLiteral("b/001.jpg")));
    QVERIFY(plan.items[0].replace);
    QCOMPARE(plan.items[1].source, Path(QStringLiteral("a/003.jpg")));
    QCOMPARE(plan.items[1].target, Path(QStringLiteral("b/003 (2).jpg")));
    QVERIFY(!plan.items[1].replace);
    QCOMPARE(plan.items[2].source, Path(QStringLiteral("a/004.jpg")));
    QCOMPARE(plan.items[2].target, Path(QStringLiteral("b/004.jpg")));
    for (const TransferItem& item : plan.items) {
        QVERIFY(!item.conflict);
    }
}

void TestFileTransfer::resolveConflicts_keepBoth_takesAFreeName()
{
    // Free in the folder, and of the names the other items take.
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    CreateFile(Path(QStringLiteral("a/001 (3).jpg")));
    CreateFile(Path(QStringLiteral("b/001.jpg")));
    CreateFile(Path(QStringLiteral("b/001 (2).jpg")));
    TransferPlan plan = FileTransfer::Plan(
        {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/001 (3).jpg"))},
        Path(QStringLiteral("b")), TransferMode::Copy);
    QVERIFY(FileTransfer::ResolveConflicts(plan, Always(ConflictChoice::KeepBoth)));
    QCOMPARE(plan.items.size(), 2);
    QCOMPARE(plan.items[0].target, Path(QStringLiteral("b/001 (4).jpg")));
    QCOMPARE(plan.items[1].target, Path(QStringLiteral("b/001 (3).jpg")));
}

void TestFileTransfer::resolveConflicts_cancel_leavesThePlan()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    CreateFile(Path(QStringLiteral("a/002.jpg")));
    CreateFile(Path(QStringLiteral("b/001.jpg")));
    CreateFile(Path(QStringLiteral("b/002.jpg")));
    TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/002.jpg"))},
                           Path(QStringLiteral("b")), TransferMode::Copy);
    int asked = 0;
    QVERIFY(!FileTransfer::ResolveConflicts(
        plan, [&asked](const TransferItem&, int) -> std::optional<ConflictChoice> {
            if (++asked == 1) {
                return ConflictChoice::Skip;
            }
            return std::nullopt;
        }));
    QCOMPARE(asked, 2);
    QCOMPARE(plan.items.size(), 2);
    QVERIFY(plan.items[0].conflict);
    QVERIFY(plan.items[1].conflict);
}

void TestFileTransfer::run_copyFile_copiesItWithItsTime()
{
    const QString source = Path(QStringLiteral("a/001.jpg"));
    CreateFile(source, 5000);
    const QDateTime modified(QDate(2020, 1, 2), QTime(3, 4, 5), QTimeZone::UTC);
    {
        QFile file(source);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.setFileTime(modified, QFileDevice::FileModificationTime));
    }
    const TransferPlan plan =
        FileTransfer::Plan({source}, Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    QTest::ignoreMessage(QtInfoMsg,
                         QRegularExpression(QStringLiteral("Copied.*001\\.jpg.*->.*001\\.jpg")));
    const TransferResult result = transfer.Run(plan, control);
    QCOMPARE(result.mode, TransferMode::Copy);
    QVERIFY(!result.canceled);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.done.size(), 1);
    QCOMPARE(result.done[0].source, source);
    QCOMPARE(result.done[0].target, Path(QStringLiteral("b/001.jpg")));
    QCOMPARE(Content(Path(QStringLiteral("b/001.jpg"))), Content(source));
    QCOMPARE(QFileInfo(Path(QStringLiteral("b/001.jpg"))).lastModified(), modified);
    QVERIFY(Exists(source));
}

void TestFileTransfer::run_copyFolder_copiesAllItHolds()
{
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/作品/第1卷"))));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/作品/空的"))));
    CreateFile(Path(QStringLiteral("a/作品/封面.jpg")), 10);
    CreateFile(Path(QStringLiteral("a/作品/第1卷/001.jpg")), 20);
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/作品"))},
                                                 Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.done.size(), 1);
    QCOMPARE(result.done[0].target, Path(QStringLiteral("b/作品")));
    QCOMPARE(Tree(Path(QStringLiteral("b/作品"))), Tree(Path(QStringLiteral("a/作品"))));
    QCOMPARE(Tree(Path(QStringLiteral("b/作品"))).size(), 4);
}

void TestFileTransfer::run_copyFolderHoldingAnEmptyFolderOfALongPath_copiesIt()
{
    // M22's review: an empty folder is asked again whether it can be listed,
    // by the system, which on Windows needs the \\?\ prefix past 260
    // characters: else it was taken as unlistable and the copy failed.
    QString deep = QStringLiteral("a/作品");
    while (Path(deep).size() < 300) {
        deep += QStringLiteral("/0123456789abcdef");
    }
    QVERIFY(QDir().mkpath(Path(deep)));
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/作品"))},
                                                 Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY2(result.failed.isEmpty(),
             qPrintable(result.failed.isEmpty() ? QString() : result.failed[0].reason));
    QCOMPARE(result.done.size(), 1);
    QVERIFY(QFileInfo(Path(QStringLiteral("b") + deep.mid(1))).isDir());
}

void TestFileTransfer::run_copyNextToItself_makesACopy()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")), 7);
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/001.jpg"))},
                                                 Path(QStringLiteral("a")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QCOMPARE(result.done.size(), 1);
    QCOMPARE(result.done[0].target, Path(QStringLiteral("a/001 - Copy.jpg")));
    QCOMPARE(Content(Path(QStringLiteral("a/001 - Copy.jpg"))), QByteArray(7, 'x'));
    QVERIFY(Exists(Path(QStringLiteral("a/001.jpg"))));
}

void TestFileTransfer::run_move_movesTheItems()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")), 7);
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")), 9);
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))},
                           Path(QStringLiteral("b")), TransferMode::Move);
    FakeShell shell;
    FileTransfer transfer(shell, SameVolume(true));
    FakeJobControl control;
    QTest::ignoreMessage(QtInfoMsg,
                         QRegularExpression(QStringLiteral("Moved.*001\\.jpg.*->.*001\\.jpg")));
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("Moved.*第1卷.*->.*第1卷")));
    const TransferResult result = transfer.Run(plan, control);
    QCOMPARE(result.mode, TransferMode::Move);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.done.size(), 2);
    QCOMPARE(result.done[1].source, Path(QStringLiteral("a/第1卷")));
    QCOMPARE(result.done[1].target, Path(QStringLiteral("b/第1卷")));
    QVERIFY(!Exists(Path(QStringLiteral("a/001.jpg"))));
    QVERIFY(!Exists(Path(QStringLiteral("a/第1卷"))));
    QCOMPARE(Content(Path(QStringLiteral("b/001.jpg"))), QByteArray(7, 'x'));
    QCOMPARE(Content(Path(QStringLiteral("b/第1卷/001.jpg"))), QByteArray(9, 'x'));
    // A change of path: nothing to copy.
    QVERIFY(!control.reports.isEmpty());
    QCOMPARE(control.reports.last().total_bytes, 0);
}

void TestFileTransfer::run_moveToAnotherVolume_copiesThenDeletesTheSources()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")), 7);
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    const QString read_only = Path(QStringLiteral("a/第1卷/001.jpg"));
    CreateFile(read_only, 9);
    QVERIFY(QFile::setPermissions(read_only, QFile::ReadOwner | QFile::ReadUser));
    const QStringList folder_tree = Tree(Path(QStringLiteral("a/第1卷")));
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))},
                           Path(QStringLiteral("b")), TransferMode::Move);
    FakeShell shell;
    FileTransfer transfer(shell, SameVolume(false));
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY2(result.failed.isEmpty(), qPrintable(result.failed.value(0).reason));
    QCOMPARE(result.done.size(), 2);
    QVERIFY(!Exists(Path(QStringLiteral("a/001.jpg"))));
    QVERIFY(!Exists(Path(QStringLiteral("a/第1卷"))));
    QCOMPARE(Content(Path(QStringLiteral("b/001.jpg"))), QByteArray(7, 'x'));
    QCOMPARE(Tree(Path(QStringLiteral("b/第1卷"))), folder_tree);
    // Copied: the bytes counted.
    QCOMPARE(control.reports.last().total_bytes, 16);
    QCOMPARE(control.reports.last().done_bytes, 16);
    QVERIFY(shell.deleted.isEmpty());  // not the user's deleting: nothing to the trash either
    QVERIFY(shell.trashed.isEmpty());
}

void TestFileTransfer::run_moveRefusedAsAcrossDevices_copiesThenDeletesTheSources()
{
    // M22's review: one volume by what is asked of the system, yet it can
    // change the path only within a device (a subvolume of btrfs, a folder of
    // overlayfs): such an item is copied, as to another volume, and does not
    // fail with the system's message.
    CreateFile(Path(QStringLiteral("a/001.jpg")), 7);
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")), 9);
    const QStringList folder_tree = Tree(Path(QStringLiteral("a/第1卷")));
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))},
                           Path(QStringLiteral("b")), TransferMode::Move);
    FakeShell shell;
    int renames = 0;
    FileTransfer transfer(
        shell, SameVolume(true),
        [&renames](const QString&, const QString&, QString* error, bool* cross_device) {
            ++renames;
            *error = QStringLiteral("Not the same device.");
            *cross_device = true;
            return false;
        });
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY2(result.failed.isEmpty(), qPrintable(result.failed.value(0).reason));
    QCOMPARE(renames, 2);
    QCOMPARE(result.done.size(), 2);
    QVERIFY(!Exists(Path(QStringLiteral("a/001.jpg"))));
    QVERIFY(!Exists(Path(QStringLiteral("a/第1卷"))));
    QCOMPARE(Content(Path(QStringLiteral("b/001.jpg"))), QByteArray(7, 'x'));
    QCOMPARE(Tree(Path(QStringLiteral("b/第1卷"))), folder_tree);
    // The progress counts what was copied, and ends with all of it done.
    const FileProgress last = control.reports.last();
    QCOMPARE(last.total_bytes, 16);
    QCOMPARE(last.done_bytes, 16);
    QCOMPARE(last.total_items, 3);
    QCOMPARE(last.done_items, 3);
}

void TestFileTransfer::run_moveRefusedForAnotherReason_failsWithoutCopying()
{
    // Refused for any other reason (held open by another program on
    // Windows): never copied instead (M22), the item stays.
    CreateFile(Path(QStringLiteral("a/001.jpg")), 7);
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/001.jpg"))},
                                                 Path(QStringLiteral("b")), TransferMode::Move);
    FakeShell shell;
    FileTransfer transfer(shell, SameVolume(true),
                          [](const QString&, const QString&, QString* error, bool* cross_device) {
                              *error = QStringLiteral("In use.");
                              *cross_device = false;
                              return false;
                          });
    FakeJobControl control;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Cannot move.*In use")));
    const TransferResult result = transfer.Run(plan, control);
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(result.failed[0].reason, QStringLiteral("In use."));
    QVERIFY(result.done.isEmpty());
    QCOMPARE(Content(Path(QStringLiteral("a/001.jpg"))), QByteArray(7, 'x'));
    QVERIFY(!Exists(Path(QStringLiteral("b/001.jpg"))));
}

void TestFileTransfer::run_replace_movesTheItemThereToTheTrashFirst()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")), 5, 'n');
    CreateFile(Path(QStringLiteral("b/001.jpg")), 3, 'o');
    TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/001.jpg"))},
                                           Path(QStringLiteral("b")), TransferMode::Copy);
    QVERIFY(FileTransfer::ResolveConflicts(plan, Always(ConflictChoice::Replace)));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    FileTransfer transfer(shell);
    FakeJobControl control;
    QTest::ignoreMessage(QtInfoMsg,
                         QRegularExpression(QStringLiteral("[Rr]eplaced.*trash.*001\\.jpg")));
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(shell.trashed, QStringList{Path(QStringLiteral("b/001.jpg"))});
    // Where it is in the trash, to restore it.
    QCOMPARE(result.replaced.size(), 1);
    QCOMPARE(result.replaced[0].path, Path(QStringLiteral("b/001.jpg")));
    QCOMPARE(result.replaced[0].trash_path, Path(QStringLiteral("trash/1-001.jpg")));
    QCOMPARE(Content(Path(QStringLiteral("trash/1-001.jpg"))), QByteArray(3, 'o'));
    QCOMPARE(result.done.size(), 1);
    QCOMPARE(Content(Path(QStringLiteral("b/001.jpg"))), QByteArray(5, 'n'));
}

void TestFileTransfer::run_replaceFails_leavesBothItems()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")), 5, 'n');
    CreateFile(Path(QStringLiteral("b/001.jpg")), 3, 'o');
    TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/001.jpg"))},
                                           Path(QStringLiteral("b")), TransferMode::Move);
    QVERIFY(FileTransfer::ResolveConflicts(plan, Always(ConflictChoice::Replace)));
    FakeShell shell;
    shell.remove_files = true;
    shell.failing.insert(Path(QStringLiteral("b/001.jpg")));
    FileTransfer transfer(shell, SameVolume(true));
    FakeJobControl control;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("001\\.jpg.*in use")));
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.done.isEmpty());
    QVERIFY(result.replaced.isEmpty());
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(result.failed[0].path, Path(QStringLiteral("a/001.jpg")));
    QVERIFY(result.failed[0].reason.contains(QStringLiteral("in use")));
    QCOMPARE(Content(Path(QStringLiteral("a/001.jpg"))), QByteArray(5, 'n'));
    QCOMPARE(Content(Path(QStringLiteral("b/001.jpg"))), QByteArray(3, 'o'));
}

void TestFileTransfer::run_replaceItemHoldingTheSource_isRefused()
{
    // b/作品 holds the item to paste: in the trash, it could not be pasted.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("b/作品/第1卷/作品"))));
    CreateFile(Path(QStringLiteral("b/作品/第1卷/作品/001.jpg")));
    TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("b/作品/第1卷/作品"))},
                                           Path(QStringLiteral("b")), TransferMode::Copy);
    QCOMPARE(plan.problem, TransferProblem::None);
    QVERIFY(FileTransfer::ResolveConflicts(plan, Always(ConflictChoice::Replace)));
    FakeShell shell;
    shell.remove_files = true;
    FileTransfer transfer(shell);
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.done.isEmpty());
    QCOMPARE(result.failed.size(), 1);
    QVERIFY(!result.failed[0].reason.isEmpty());
    QVERIFY(shell.trashed.isEmpty());
    QVERIFY(Exists(Path(QStringLiteral("b/作品/第1卷/作品/001.jpg"))));
}

void TestFileTransfer::run_replaceTheSourceByALink_isRefused()
{
    // To replace the item itself, by another path to it (a plan made before
    // the link, say): it would go to the trash (R2-B08). Refused, as an item
    // holding the source.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")));
    const QString link = Path(QStringLiteral("j"));
    QVERIFY(MakeFolderLink(Path(QStringLiteral("a")), link));
    const auto remove_link = qScopeGuard([&link] { RemoveFolderLink(link); });
    TransferPlan plan;
    plan.folder = link;
    plan.items << TransferItem{Path(QStringLiteral("a/第1卷/001.jpg")),
                               link + QStringLiteral("/第1卷/001.jpg"), true, true};
    plan.items << TransferItem{Path(QStringLiteral("a/第1卷")), link + QStringLiteral("/第1卷"),
                               true, true};
    FakeShell shell;
    shell.remove_files = true;
    FileTransfer transfer(shell);
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.done.isEmpty());
    QCOMPARE(result.failed.size(), 2);
    QVERIFY(shell.trashed.isEmpty());
    QVERIFY(Exists(Path(QStringLiteral("a/第1卷/001.jpg"))));
}

void TestFileTransfer::run_replaceAHardLinkToTheSource_replaced()
{
    // The item of the same name is a hard link to the source, in another
    // folder: another entry, which goes to the trash without the source. The
    // same file, it was refused as the source itself (code review).
    QVERIFY(QDir().mkpath(Path(QStringLiteral("snap1"))));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("snap2"))));
    CreateFile(Path(QStringLiteral("snap1/x.jpg")), 4);
    QVERIFY(MakeHardLink(Path(QStringLiteral("snap1/x.jpg")), Path(QStringLiteral("snap2/x.jpg"))));
    TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("snap1/x.jpg"))},
                                           Path(QStringLiteral("snap2")), TransferMode::Copy);
    QCOMPARE(plan.items.size(), 1);
    QVERIFY(plan.items[0].conflict);
    QVERIFY(FileTransfer::ResolveConflicts(plan, Always(ConflictChoice::Replace)));
    FakeShell shell;
    shell.remove_files = true;
    FileTransfer transfer(shell);
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY2(result.failed.isEmpty(), qPrintable(result.failed.value(0).reason));
    QCOMPARE(result.done.size(), 1);
    QCOMPARE(shell.trashed.size(), 1);
    QVERIFY(Exists(Path(QStringLiteral("snap1/x.jpg"))));
    QVERIFY(Exists(Path(QStringLiteral("snap2/x.jpg"))));
}

void TestFileTransfer::run_nameTakenSincePlanned_isNotWrittenOver()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")), 5, 'n');
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/002.jpg")));
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))},
                           Path(QStringLiteral("b")), TransferMode::Copy);
    QVERIFY(!plan.items[0].conflict && !plan.items[1].conflict);
    CreateFile(Path(QStringLiteral("b/001.jpg")), 3, 'o');
    QVERIFY(QDir().mkpath(Path(QStringLiteral("b/第1卷"))));
    CreateFile(Path(QStringLiteral("b/第1卷/keep.jpg")));
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.done.isEmpty());
    QCOMPARE(result.failed.size(), 2);
    QCOMPARE(Content(Path(QStringLiteral("b/001.jpg"))), QByteArray(3, 'o'));
    QCOMPARE(Tree(Path(QStringLiteral("b/第1卷"))), QStringList{QStringLiteral("keep.jpg 3")});
}

void TestFileTransfer::run_missingSource_failsWithAReason()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/002.jpg"))},
                           Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("002\\.jpg")));
    const TransferResult result = transfer.Run(plan, control);
    QCOMPARE(result.done.size(), 1);
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(result.failed[0].path, Path(QStringLiteral("a/002.jpg")));
    QVERIFY(!result.failed[0].reason.isEmpty());
    QVERIFY(!Exists(Path(QStringLiteral("b/002.jpg"))));
}

void TestFileTransfer::run_progress_countsItemsAndBytes()
{
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")), 10);
    CreateFile(Path(QStringLiteral("a/第1卷/002.jpg")), 20);
    CreateFile(Path(QStringLiteral("a/封面.jpg")), 5);
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/第1卷")), Path(QStringLiteral("a/封面.jpg"))},
                           Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    transfer.Run(plan, control);
    QVERIFY(!control.reports.isEmpty());
    // The folders count as items too.
    const FileProgress last = control.reports.last();
    QCOMPARE(last.total_items, 4);
    QCOMPARE(last.done_items, 4);
    QCOMPARE(last.total_bytes, 35);
    QCOMPARE(last.done_bytes, 35);
    // Counted first (no totals yet), then never past the totals.
    QCOMPARE(control.reports.first().total_items, 0);
    QVERIFY(std::all_of(control.reports.cbegin(), control.reports.cend(),
                        [](const FileProgress& progress) {
                            return progress.done_items <= progress.total_items &&
                                   progress.done_bytes <= progress.total_bytes;
                        }));
    QVERIFY(std::any_of(control.reports.cbegin(), control.reports.cend(),
                        [this](const FileProgress& progress) {
                            return progress.current == Path(QStringLiteral("a/第1卷/002.jpg"));
                        }));
}

void TestFileTransfer::run_cancelBetweenItems_keepsTheItemsDone()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    CreateFile(Path(QStringLiteral("a/002.jpg")));
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/002.jpg"))},
                           Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    control.cancel_when = [this](const FileProgress& progress) {
        return progress.total_items > 0 && progress.current == Path(QStringLiteral("a/002.jpg"));
    };
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.canceled);
    QCOMPARE(result.done.size(), 1);
    QCOMPARE(result.done[0].target, Path(QStringLiteral("b/001.jpg")));
    QVERIFY(Exists(Path(QStringLiteral("b/001.jpg"))));
    QVERIFY(!Exists(Path(QStringLiteral("b/002.jpg"))));
}

void TestFileTransfer::run_cancelDuringAFile_deletesThePartCopied()
{
    const QString source = Path(QStringLiteral("a/第1卷.zip"));
    constexpr qint64 kSize = 5 * 1024 * 1024;
    CreateFile(source, kSize);
    const TransferPlan plan =
        FileTransfer::Plan({source}, Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    control.cancel_when = [](const FileProgress& progress) {
        return progress.done_bytes > 0;
    };
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.canceled);
    QVERIFY(result.done.isEmpty());
    QVERIFY(result.failed.isEmpty());
    // The file was being copied: reported within it.
    QVERIFY(control.reports.last().done_bytes < kSize);
    QVERIFY(!Exists(Path(QStringLiteral("b/第1卷.zip"))));
    QCOMPARE(QFileInfo(source).size(), kSize);
}

void TestFileTransfer::run_cancelDuringAFolder_keepsTheFilesCopied()
{
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")), 5);
    CreateFile(Path(QStringLiteral("a/第1卷/002.jpg")), 5);
    CreateFile(Path(QStringLiteral("a/第1卷/003.jpg")), 5);
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/第1卷"))},
                                                 Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    control.cancel_when = [this](const FileProgress& progress) {
        return progress.current == Path(QStringLiteral("a/第1卷/002.jpg"));
    };
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.canceled);
    QCOMPARE(result.done.size(), 1);
    QCOMPARE(result.done[0].target, Path(QStringLiteral("b/第1卷")));
    QCOMPARE(Tree(Path(QStringLiteral("b/第1卷"))), QStringList{QStringLiteral("001.jpg 5")});
}

void TestFileTransfer::run_cancelDuringAMoveToAnotherVolume_leavesTheItem()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")), 5);
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")), 5);
    CreateFile(Path(QStringLiteral("a/第1卷/002.jpg")), 5);
    const QStringList folder_tree = Tree(Path(QStringLiteral("a/第1卷")));
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))},
                           Path(QStringLiteral("b")), TransferMode::Move);
    FakeShell shell;
    FileTransfer transfer(shell, SameVolume(false));
    FakeJobControl control;
    control.cancel_when = [this](const FileProgress& progress) {
        return progress.current == Path(QStringLiteral("a/第1卷/002.jpg"));
    };
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.canceled);
    QCOMPARE(result.done.size(), 1);
    QCOMPARE(result.done[0].source, Path(QStringLiteral("a/001.jpg")));
    QVERIFY(!Exists(Path(QStringLiteral("a/001.jpg"))));
    QVERIFY(Exists(Path(QStringLiteral("b/001.jpg"))));
    // All of it where it was, none of it at the target.
    QCOMPARE(Tree(Path(QStringLiteral("a/第1卷"))), folder_tree);
    QVERIFY(!Exists(Path(QStringLiteral("b/第1卷"))));
}

void TestFileTransfer::run_sourceRenamedOrDeletedWhileCopied_isCopiedWhole_data()
{
    QTest::addColumn<bool>("deleted");
    QTest::newRow("renamed") << false;
    QTest::newRow("deleted") << true;
}

// Others may rename, move and delete a file while it is copied (docs/
// milestones/M29-search-covers-sort.md, 設計重點 7): the copy goes on with
// the file opened, and is whole.
void TestFileTransfer::run_sourceRenamedOrDeletedWhileCopied_isCopiedWhole()
{
    QFETCH(bool, deleted);
    const QString source = Path(QStringLiteral("a/第1卷.zip"));
    constexpr qint64 kSize = 3 * 1024 * 1024;
    CreateFile(source, kSize);
    const TransferPlan plan =
        FileTransfer::Plan({source}, Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    bool changed = false;
    control.cancel_when = [&](const FileProgress& progress) {
        // Within the file: it is open.
        if (!changed && progress.done_bytes > 0 && progress.done_bytes < kSize) {
            changed = deleted ? QFile::remove(source)
                              : QFile::rename(source, Path(QStringLiteral("a/第2卷.zip")));
        }
        return false;
    };
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("Copied.*第1卷\\.zip")));
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(changed);
    QVERIFY(!result.canceled);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.done.size(), 1);
    QCOMPARE(QFileInfo(Path(QStringLiteral("b/第1卷.zip"))).size(), kSize);
}

void TestFileTransfer::run_folderLink_isNotFollowed()
{
    // A link could lead anywhere, even to a folder holding it: not copied.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/作品"))));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("c/外部"))));
    CreateFile(Path(QStringLiteral("a/作品/001.jpg")));
    CreateFile(Path(QStringLiteral("c/外部/外部.jpg")));
    const QString link = Path(QStringLiteral("a/作品/連結"));
    QVERIFY(MakeFolderLink(Path(QStringLiteral("c/外部")), link));
    const auto remove_link = qScopeGuard([&link] { RemoveFolderLink(link); });
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/作品"))},
                                                 Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("連結")));
    const TransferResult result = transfer.Run(plan, control);
    QCOMPARE(result.done.size(), 1);
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(result.failed[0].path, Path(QStringLiteral("a/作品")));
    QVERIFY(result.failed[0].reason.contains(QStringLiteral("連結")));
    QCOMPARE(Tree(Path(QStringLiteral("b/作品"))), QStringList{QStringLiteral("001.jpg 3")});
}

#ifdef Q_OS_WIN
void TestFileTransfer::run_copyHiddenAndSystemItems_keepsThose()
{
    // As Explorer copies them (M31.5, 現況 2.3): Folder.jpg, desktop.ini and a
    // hidden folder stay hidden, not pages where they are copied.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/作品/隱藏的資料夾"))));
    CreateFile(Path(QStringLiteral("a/作品/001.jpg")));
    CreateFile(Path(QStringLiteral("a/作品/Folder.jpg")));
    CreateFile(Path(QStringLiteral("a/作品/desktop.ini")));
    const auto set = [](const QString& path, DWORD attributes) {
        return SetFileAttributesW(QDir::toNativeSeparators(path).toStdWString().c_str(),
                                  attributes) != 0;
    };
    const auto attributes = [](const QString& path) {
        return GetFileAttributesW(QDir::toNativeSeparators(path).toStdWString().c_str());
    };
    QVERIFY(set(Path(QStringLiteral("a/作品/Folder.jpg")), FILE_ATTRIBUTE_HIDDEN));
    QVERIFY(set(Path(QStringLiteral("a/作品/desktop.ini")),
                FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM));
    QVERIFY(set(Path(QStringLiteral("a/作品/隱藏的資料夾")), FILE_ATTRIBUTE_HIDDEN));
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/作品"))},
                                                 Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.failed.isEmpty());
    const DWORD hidden_system = FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM;
    QCOMPARE(attributes(Path(QStringLiteral("b/作品/Folder.jpg"))) & hidden_system,
             DWORD(FILE_ATTRIBUTE_HIDDEN));
    QCOMPARE(attributes(Path(QStringLiteral("b/作品/desktop.ini"))) & hidden_system, hidden_system);
    QCOMPARE(attributes(Path(QStringLiteral("b/作品/隱藏的資料夾"))) & hidden_system,
             DWORD(FILE_ATTRIBUTE_HIDDEN));
    QCOMPARE(attributes(Path(QStringLiteral("b/作品/001.jpg"))) & hidden_system, DWORD(0));
}
#else
void TestFileTransfer::run_copyFolderHoldingAPipe_leftOutAndSaysWhy()
{
    // A pipe (a socket, a device) in a folder copied: left out, the job goes
    // on and says why (M31.5, 現況 2.15: reading it waited for ever, which
    // could not be canceled).
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/作品"))));
    CreateFile(Path(QStringLiteral("a/作品/001.jpg")));
    QCOMPARE(::mkfifo(QFile::encodeName(Path(QStringLiteral("a/作品/pipe"))).constData(), 0600), 0);
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/作品"))},
                                                 Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("pipe")));
    const TransferResult result = transfer.Run(plan, control);
    QCOMPARE(result.done.size(), 1);
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(result.failed[0].path, Path(QStringLiteral("a/作品")));
    QVERIFY2(result.failed[0].reason.contains(QStringLiteral("Pipes")),
             qPrintable(result.failed[0].reason));
    QCOMPARE(Tree(Path(QStringLiteral("b/作品"))), QStringList{QStringLiteral("001.jpg 3")});
}

void TestFileTransfer::run_copyFolderHoldingALinkLeadingNowhere_makesTheLinkAgain()
{
    // A link whose target is not there: made again as that link, not a
    // failure of it all (M31.5, 現況 2.4, 待確認問題 7 的 (2)). A link to a
    // file is copied as the file, as before.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/作品"))));
    CreateFile(Path(QStringLiteral("a/作品/001.jpg")));
    QVERIFY(QFile::link(QStringLiteral("沒有的.jpg"), Path(QStringLiteral("a/作品/斷掉的連結"))));
    QVERIFY(QFile::link(Path(QStringLiteral("a/作品/001.jpg")),
                        Path(QStringLiteral("a/作品/連結.jpg"))));
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/作品"))},
                                                 Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.done.size(), 1);
    const QFileInfo made(Path(QStringLiteral("b/作品/斷掉的連結")));
    QVERIFY(made.isSymLink());
    QCOMPARE(made.readSymLink(), QStringLiteral("沒有的.jpg"));
    const QFileInfo copied(Path(QStringLiteral("b/作品/連結.jpg")));
    QVERIFY(!copied.isSymLink());
    QCOMPARE(copied.size(), qint64(3));
}

void TestFileTransfer::run_moveFolderHoldingALinkLeadingNowhereToAnotherVolume_moved()
{
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/作品"))));
    CreateFile(Path(QStringLiteral("a/作品/001.jpg")));
    QVERIFY(QFile::link(QStringLiteral("沒有的.jpg"), Path(QStringLiteral("a/作品/斷掉的連結"))));
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/作品"))},
                                                 Path(QStringLiteral("b")), TransferMode::Move);
    FakeShell shell;
    FileTransfer transfer(shell, SameVolume(false));
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.done.size(), 1);
    QVERIFY(!QFileInfo::exists(Path(QStringLiteral("a/作品"))));
    QVERIFY(QFileInfo(Path(QStringLiteral("b/作品/斷掉的連結"))).isSymLink());
    QCOMPARE(QFileInfo(Path(QStringLiteral("b/作品/001.jpg"))).size(), qint64(3));
}

void TestFileTransfer::run_writeCutShort_saysTheSystemsReason()
{
    // A write cut short (a full disk, a file larger than FAT32 takes): the
    // system's reason, not "Unknown error" (M31.5, 現況 2.2). Here the limit
    // of the size of a process's files, its signal ignored.
    const QString source = Path(QStringLiteral("a/001.jpg"));
    CreateFile(source, 3 << 20);
    struct rlimit before{};
    QCOMPARE(::getrlimit(RLIMIT_FSIZE, &before), 0);
    const auto handler = std::signal(SIGXFSZ, SIG_IGN);
    auto restore = qScopeGuard([&before, handler] {
        ::setrlimit(RLIMIT_FSIZE, &before);
        std::signal(SIGXFSZ, handler);
    });
    struct rlimit limit = before;
    limit.rlim_cur = (1 << 20) + (1 << 19);  // the second block of the copy cut short
    QCOMPARE(::setrlimit(RLIMIT_FSIZE, &limit), 0);
    const TransferPlan plan =
        FileTransfer::Plan({source}, Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("001")));
    const TransferResult result = transfer.Run(plan, control);
    restore.dismiss();
    ::setrlimit(RLIMIT_FSIZE, &before);
    std::signal(SIGXFSZ, handler);
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(result.failed[0].reason, qt_error_string(EFBIG));
    QVERIFY(!QFileInfo::exists(Path(QStringLiteral("b/001.jpg"))));
}
#endif

void TestFileTransfer::run_nameTakenWhileMoving_leavesTheOtherItem()
{
    // Another program takes the name just before the item is copied there
    // (another volume): its file is not this move's, and stays.
    const QString source = Path(QStringLiteral("a/001.jpg"));
    const QString target = Path(QStringLiteral("b/001.jpg"));
    CreateFile(source, 5, 'n');
    const TransferPlan plan =
        FileTransfer::Plan({source}, Path(QStringLiteral("b")), TransferMode::Move);
    FakeShell shell;
    FileTransfer transfer(shell, SameVolume(false));
    FakeJobControl control;
    int reports_of_the_item = 0;
    control.cancel_when = [&](const FileProgress& progress) {
        // The second: the file itself, about to be made.
        if (progress.total_items > 0 && progress.current == source && ++reports_of_the_item == 2) {
            CreateFile(target, 3, 'o');
        }
        return false;
    };
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(reports_of_the_item >= 2);
    QVERIFY(result.done.isEmpty());
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(Content(target), QByteArray(3, 'o'));
    QCOMPARE(Content(source), QByteArray(5, 'n'));
}

void TestFileTransfer::run_folderTakenWhileCopying_isNotCountedAsCopied()
{
    // Not this copy's folder: undoing the copy must not take it.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")));
    const QString target = Path(QStringLiteral("b/第1卷"));
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/第1卷"))},
                                                 Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell);
    FakeJobControl control;
    int reports_of_the_item = 0;
    control.cancel_when = [&](const FileProgress& progress) {
        if (progress.total_items > 0 && progress.current == Path(QStringLiteral("a/第1卷")) &&
            ++reports_of_the_item == 2) {
            QDir().mkpath(target);
            CreateFile(target + QStringLiteral("/keep.jpg"));
        }
        return false;
    };
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(reports_of_the_item >= 2);
    QVERIFY(result.done.isEmpty());
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(Tree(target), QStringList{QStringLiteral("keep.jpg 3")});
}

void TestFileTransfer::run_moveWhoseOriginalStays_isNotCountedAsMoved()
{
    // Copied to the other volume, but the original cannot be deleted: not
    // moved, so that undoing the paste does not trip over it.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")));
    CreateFile(Path(QStringLiteral("a/002.jpg")));
#ifdef Q_OS_WIN
    // Another program has the file open.
    QFile held(Path(QStringLiteral("a/第1卷/001.jpg")));
    QVERIFY(held.open(QIODevice::ReadOnly));
#else
    // A folder whose files cannot be deleted.
    const QString folder = Path(QStringLiteral("a/第1卷"));
    const QFile::Permissions permissions = QFile::permissions(folder);
    QVERIFY(QFile::setPermissions(
        folder, QFile::ReadOwner | QFile::ExeOwner | QFile::ReadUser | QFile::ExeUser));
    const auto restore = qScopeGuard([&] { QFile::setPermissions(folder, permissions); });
#endif
    const TransferPlan plan =
        FileTransfer::Plan({Path(QStringLiteral("a/第1卷")), Path(QStringLiteral("a/002.jpg"))},
                           Path(QStringLiteral("b")), TransferMode::Move);
    FakeShell shell;
    FileTransfer transfer(shell, SameVolume(false));
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QCOMPARE(result.done.size(), 1);
    QCOMPARE(result.done[0].source, Path(QStringLiteral("a/002.jpg")));
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(result.failed[0].path, Path(QStringLiteral("a/第1卷")));
    QVERIFY(Exists(Path(QStringLiteral("b/第1卷/001.jpg"))));  // the copy is kept
}

void TestFileTransfer::run_moveToAnotherVolume_itemAddedMeanwhile_staysInItsFolder()
{
    // M22: moved to another volume, the folder's original was deleted as
    // listed at the end, with a file put in it while the rest was copied (a
    // download, a sync): that file was never copied.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")), 5);
    CreateFile(Path(QStringLiteral("a/第1卷/002.jpg")), 6);
    const QString late = Path(QStringLiteral("a/第1卷/003.jpg"));
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/第1卷"))},
                                                 Path(QStringLiteral("b")), TransferMode::Move);
    FakeShell shell;
    FileTransfer transfer(shell, SameVolume(false));
    FakeJobControl control;
    bool added = false;
    control.cancel_when = [&](const FileProgress& progress) {
        if (!added && progress.done_items > 0) {  // copying, after the folder was counted
            CreateFile(late, 7);
            added = true;
        }
        return false;
    };
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(added);
    QCOMPARE(Content(late), QByteArray(7, 'x'));  // neither copied nor deleted
    QVERIFY(!Exists(Path(QStringLiteral("a/第1卷/001.jpg"))));
    QVERIFY(!Exists(Path(QStringLiteral("a/第1卷/002.jpg"))));
    QCOMPARE(Tree(Path(QStringLiteral("b/第1卷"))),
             QStringList({QStringLiteral("001.jpg 5"), QStringLiteral("002.jpg 6")}));
    // Not counted as moved (the folder stays), and why.
    QVERIFY(result.done.isEmpty());
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(result.failed[0].path, Path(QStringLiteral("a/第1卷")));
}

void TestFileTransfer::run_moveToAnotherVolume_filesChangedMeanwhile_stayAsTheyAre()
{
    // M22's review: moved to another volume, a file was deleted at the end
    // also when it had changed since it was copied (a download still writing
    // it): the copy has it as it was. Another size, or only another time.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    const QString grown = Path(QStringLiteral("a/第1卷/001.jpg"));
    const QString touched = Path(QStringLiteral("a/第1卷/002.jpg"));
    CreateFile(grown, 5);
    CreateFile(touched, 6);
    CreateFile(Path(QStringLiteral("a/第1卷/003.jpg")), 7);
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/第1卷"))},
                                                 Path(QStringLiteral("b")), TransferMode::Move);
    FakeShell shell;
    FileTransfer transfer(shell, SameVolume(false));
    FakeJobControl control;
    bool changed = false;
    control.cancel_when = [&](const FileProgress& progress) {
        if (!changed && progress.done_items >= 3) {  // the folder, 001.jpg and 002.jpg copied
            QFile file(touched);
            changed = file.open(QIODevice::ReadWrite) &&
                      file.setFileTime(QDateTime(QDate(2001, 2, 3), QTime(4, 5, 6), QTimeZone::UTC),
                                       QFileDevice::FileModificationTime);
            file.close();
            QFile appended(grown);
            changed = changed && appended.open(QIODevice::Append) && appended.write("yy") == 2;
        }
        return false;
    };
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(changed);
    QCOMPARE(Content(grown), QByteArray(5, 'x') + "yy");
    QCOMPARE(Content(touched), QByteArray(6, 'x'));
    QVERIFY(!Exists(Path(QStringLiteral("a/第1卷/003.jpg"))));
    QCOMPARE(Tree(Path(QStringLiteral("b/第1卷"))),
             QStringList({QStringLiteral("001.jpg 5"), QStringLiteral("002.jpg 6"),
                          QStringLiteral("003.jpg 7")}));
    QVERIFY(result.done.isEmpty());
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(result.failed[0].path, Path(QStringLiteral("a/第1卷")));
}

void TestFileTransfer::run_moveToAnotherVolume_fileBecameAFolderMeanwhile_keepsWhatItHolds()
{
    // M22's review: a file copied, then replaced by a folder (a sync): that
    // folder was deleted at the end, with all it held, never copied.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    const QString replaced = Path(QStringLiteral("a/第1卷/001.jpg"));
    CreateFile(replaced, 5);
    CreateFile(Path(QStringLiteral("a/第1卷/002.jpg")), 6);
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/第1卷"))},
                                                 Path(QStringLiteral("b")), TransferMode::Move);
    FakeShell shell;
    FileTransfer transfer(shell, SameVolume(false));
    FakeJobControl control;
    bool done = false;
    control.cancel_when = [&](const FileProgress& progress) {
        if (!done && progress.done_items >= 2) {  // the folder and 001.jpg copied
            done = QFile::remove(replaced) && QDir().mkpath(replaced);
            CreateFile(replaced + QStringLiteral("/inside.jpg"), 4);
        }
        return false;
    };
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(done);
    QCOMPARE(Content(replaced + QStringLiteral("/inside.jpg")), QByteArray(4, 'x'));
    QVERIFY(!Exists(Path(QStringLiteral("a/第1卷/002.jpg"))));
    QCOMPARE(Tree(Path(QStringLiteral("b/第1卷"))),
             QStringList({QStringLiteral("001.jpg 5"), QStringLiteral("002.jpg 6")}));
    QVERIFY(result.done.isEmpty());
    QCOMPARE(result.failed.size(), 1);
}

void TestFileTransfer::run_moveFolderHoldingOneThatCannotBeListed_failsAndLeavesTheSource()
{
    // M22: a folder that could not be listed looked empty, and was "copied"
    // as one; then the original was deleted with what it holds, as far as it
    // could be.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷/sub"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")), 5);
    CreateFile(Path(QStringLiteral("a/第1卷/sub/002.jpg")), 6);
    const QString hidden = Path(QStringLiteral("a/第1卷/sub"));
    TransferResult result;
    {
        const ListingDenied denied(hidden);
        QVERIFY2(denied.IsDenied(), "cannot keep the folder from being listed (run as root?)");
        const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/第1卷"))},
                                                     Path(QStringLiteral("b")), TransferMode::Move);
        FakeShell shell;
        FileTransfer transfer(shell, SameVolume(false));
        FakeJobControl control;
        result = transfer.Run(plan, control);
    }
    QVERIFY(result.done.isEmpty());
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(Tree(Path(QStringLiteral("a/第1卷"))),
             QStringList({QStringLiteral("001.jpg 5"), QStringLiteral("sub/"),
                          QStringLiteral("sub/002.jpg 6")}));
    QVERIFY(!Exists(Path(QStringLiteral("b/第1卷"))));  // the part copied is gone
}

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
void TestFileTransfer::run_copyFolderHoldingANameNotUtf8_saysWhy()
{
    // Qt lists no name that is not UTF-8: copied as done, without it (R2-P23).
    // A failure that says why now; the rest is copied.
    const QString folder = Path(QStringLiteral("a/第1卷"));
    QVERIFY(QDir().mkpath(folder));
    CreateFile(folder + QStringLiteral("/001.jpg"));
    QVERIFY(test::MakeRawFile(folder, test::kShiftJisName));
    const auto remove = qScopeGuard([&folder] { test::RemoveRaw(folder, test::kShiftJisName); });
    const TransferPlan plan =
        FileTransfer::Plan({folder}, Path(QStringLiteral("b")), TransferMode::Copy);
    FakeShell shell;
    FileTransfer transfer(shell, SameVolume(false));
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QCOMPARE(result.failed.size(), 1);
    QVERIFY2(result.failed.first().reason.contains(QStringLiteral("UTF-8")),
             qPrintable(result.failed.first().reason));
    QVERIFY(Exists(Path(QStringLiteral("b/第1卷/001.jpg"))));
    QVERIFY(test::RawExists(folder, test::kShiftJisName));
}

void TestFileTransfer::run_moveFolderHoldingANameNotUtf8_failsAndLeavesTheSource()
{
    // To another volume: moved without it, its folder left behind with it,
    // "Directory not empty" (R2-P23). Not moved now, as a folder that cannot
    // be listed (M22).
    const QString folder = Path(QStringLiteral("a/第1卷"));
    QVERIFY(QDir().mkpath(folder));
    CreateFile(folder + QStringLiteral("/001.jpg"), 5);
    QVERIFY(test::MakeRawFile(folder, test::kShiftJisName));
    const auto remove = qScopeGuard([&folder] { test::RemoveRaw(folder, test::kShiftJisName); });
    const TransferPlan plan =
        FileTransfer::Plan({folder}, Path(QStringLiteral("b")), TransferMode::Move);
    FakeShell shell;
    FileTransfer transfer(shell, SameVolume(false));
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QVERIFY(result.done.isEmpty());
    QCOMPARE(result.failed.size(), 1);
    QVERIFY2(result.failed.first().reason.contains(QStringLiteral("UTF-8")),
             qPrintable(result.failed.first().reason));
    QCOMPARE(Tree(folder), QStringList{QStringLiteral("001.jpg 5")});
    QVERIFY(test::RawExists(folder, test::kShiftJisName));
    QVERIFY(!Exists(Path(QStringLiteral("b/第1卷"))));  // the part copied is gone
}
#endif

void TestFileTransfer::run_moveManyFromOneFolder_asksForTheVolumeOnce()
{
    // Asking the system for a volume takes a while; thousands of items from
    // one folder have the same answer.
    QStringList sources;
    for (const char* name : {"001.jpg", "002.jpg", "003.jpg"}) {
        CreateFile(Path(QStringLiteral("a/") + QLatin1String(name)));
        sources << Path(QStringLiteral("a/") + QLatin1String(name));
    }
    const TransferPlan plan =
        FileTransfer::Plan(sources, Path(QStringLiteral("b")), TransferMode::Move);
    FakeShell shell;
    int asked = 0;
    FileTransfer transfer(shell, [&asked](const QString&, const QString&) {
        ++asked;
        return true;
    });
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QCOMPARE(result.done.size(), 3);
    QCOMPARE(asked, 1);
}

void TestFileTransfer::onSameVolume_twoFoldersOfOneVolume_isTrue()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    QVERIFY(
        FileTransfer::OnSameVolume(Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("b"))));
}

#ifdef Q_OS_WIN
void TestFileTransfer::plan_nameEndingWithADot_isAProblem_data()
{
    // Windows drops the dot: "abc." would be read, written and deleted as
    // "abc" (docs/milestones/M31-bug-fixes.md).
    QTest::addColumn<QString>("source");
    QTest::addColumn<QString>("folder");
    QTest::newRow("an item") << QStringLiteral("a/abc.") << QStringLiteral("b");
    QTest::newRow("the folder") << QStringLiteral("a/001.jpg") << QStringLiteral("dst.");
}

void TestFileTransfer::plan_nameEndingWithADot_isAProblem()
{
    QFETCH(QString, source);
    QFETCH(QString, folder);
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("b"))));
    QVERIFY(MakeAsNamed(Path(QStringLiteral("a/abc.")), QByteArray("dot")));
    QVERIFY(MakeAsNamed(Path(QStringLiteral("dst."))));
    const auto remove = qScopeGuard([this] {
        RemoveAsNamed(Path(QStringLiteral("a/abc.")));
        RemoveAsNamed(Path(QStringLiteral("dst.")));
    });
    for (const TransferMode mode : {TransferMode::Copy, TransferMode::Move}) {
        const TransferPlan plan = FileTransfer::Plan({Path(source)}, Path(folder), mode);
        QCOMPARE(plan.problem, TransferProblem::NameChangedByWindows);
    }
}

void TestFileTransfer::run_copyFolderHoldingANameEndingWithADot_saysWhy()
{
    // Inside a folder copied: "abc." left out, with why, instead of written as
    // "abc" (docs/milestones/M31-bug-fixes.md); a move keeps its source.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")));
    const QString dotted = Path(QStringLiteral("a/第1卷/abc."));
    QVERIFY(MakeAsNamed(dotted, QByteArray("dot")));
    const auto remove = qScopeGuard([&dotted] { RemoveAsNamed(dotted); });
    const TransferPlan plan = FileTransfer::Plan({Path(QStringLiteral("a/第1卷"))},
                                                 Path(QStringLiteral("b")), TransferMode::Copy);
    QCOMPARE(plan.problem, TransferProblem::None);
    FakeShell shell;
    FileTransfer transfer(shell, SameVolume(false));
    FakeJobControl control;
    const TransferResult result = transfer.Run(plan, control);
    QCOMPARE(result.failed.size(), 1);
    QVERIFY2(result.failed.first().reason.contains(QStringLiteral("rename it first")),
             qPrintable(result.failed.first().reason));
    QVERIFY(Exists(Path(QStringLiteral("b/第1卷/001.jpg"))));
    QVERIFY(!Exists(Path(QStringLiteral("b/第1卷/abc"))));
}
#endif

void TestFileTransfer::outermostPaths_itemsInOthersAndTwice_leftOut()
{
    // docs/milestones/M31-bug-fixes.md: in another, at any depth, or given
    // again; a name that only starts as another's is not in it.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷/特典"))));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷 特典"))));
    CreateFile(Path(QStringLiteral("a/第1卷/特典/001.jpg")));
    CreateFile(Path(QStringLiteral("a/002.jpg")));
    const QStringList outermost = FileTransfer::OutermostPaths(
        {Path(QStringLiteral("a/第1卷/特典/001.jpg")), Path(QStringLiteral("a/002.jpg")),
         Path(QStringLiteral("a/第1卷")), Path(QStringLiteral("a/第1卷/特典")),
         Path(QStringLiteral("a/第1卷 特典")), Path(QStringLiteral("a/002.jpg"))});
    QCOMPARE(outermost,
             (QStringList{Path(QStringLiteral("a/002.jpg")), Path(QStringLiteral("a/第1卷")),
                          Path(QStringLiteral("a/第1卷 特典"))}));
}

void TestFileTransfer::outermostPaths_linkToTheFolderOfAnother_bothKept()
{
    // A link to a folder among the items, and an item in that folder: the
    // item is not in the link, which goes alone (deleted as a link, never
    // copied as a folder): kept. Compared through the link, it was left out,
    // and so never deleted or copied (code review).
    QVERIFY(QDir().mkpath(Path(QStringLiteral("R/real"))));
    CreateFile(Path(QStringLiteral("R/real/x.jpg")));
    const QString link = Path(QStringLiteral("R/alias"));
    QVERIFY(MakeFolderLink(Path(QStringLiteral("R/real")), link));
    const auto remove_link = qScopeGuard([&link] { RemoveFolderLink(link); });
    const QStringList items{link, Path(QStringLiteral("R/real/x.jpg"))};
    QCOMPARE(FileTransfer::OutermostPaths(items), items);
}

void TestFileTransfer::plan_folderAndAnItemInIt_theItemLeftOut()
{
    // Copied with its folder, not a second time beside it (docs/milestones/
    // M31-bug-fixes.md).
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")));
    const TransferPlan plan = FileTransfer::Plan(
        {Path(QStringLiteral("a/第1卷/001.jpg")), Path(QStringLiteral("a/第1卷"))},
        Path(QStringLiteral("b")), TransferMode::Copy);
    QCOMPARE(plan.problem, TransferProblem::None);
    QCOMPARE(plan.items.size(), 1);
    QCOMPARE(plan.items[0].source, Path(QStringLiteral("a/第1卷")));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestFileTransfer)
#include "test_FileTransfer.moc"
