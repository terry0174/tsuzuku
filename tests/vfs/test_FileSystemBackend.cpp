#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include <algorithm>

#include "../core/RawNames.h"
#include "utils/Paths.h"
#include "vfs/FileSystemBackend.h"

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>

#include <aclapi.h>
#else
#include <unistd.h>  // access()
#endif

namespace tsuzuku {

class TestFileSystemBackend : public QObject {
    Q_OBJECT

private slots:
    void list_folder_returnsFilesAndFolders();
    void list_unicodeNames_keepsNames();
    void list_hiddenFiles_areSkipped();
    void list_showHidden_listsHiddenItemsMarked();
    void listNames_showHidden_listsHiddenItemsMarked();
    void list_appleFiles_areNeverListed();
    void hiddenItem_hiddenAndNotShown_isItsNode();
    void hiddenItem_shownOrNotHidden_isNothing();
#ifdef Q_OS_WIN
    void list_showHidden_systemItemsStayUnlisted();
#endif
    void list_emptyFolder_returnsNoItemsAndNoError();
    void list_missingFolder_returnsNotFound();
    void list_file_returnsNotAFolder();
    void list_folderWithoutPermission_returnsAccessDenied();
#ifdef Q_OS_WIN
    void list_emptyFolderEndingWithASpace_returnsNoItemsAndNoError();
#endif
    void listNames_folder_returnsNamesAndKindsOnly();
    void listNames_stopRequested_endsEarly();
    void listNames_missingFolder_returnsNotFound();
    void read_file_returnsTheBytes();
    void read_unicodeName_returnsTheBytes();
    void read_missingFile_returnsNotFound();
    void read_folder_returnsNotAFile();
    void read_largerThanTheLimit_returnsTooLarge();
    void read_fileWithoutPermission_returnsAccessDenied();
#ifdef Q_OS_WIN
    void read_fileEndingWithASpaceWithoutPermission_returnsAccessDenied();
#endif
    void readHead_longFile_returnsTheStart();
    void readHead_shortFile_returnsItAll();
    void readHead_missingFile_returnsNotFound();
    void readHead_folder_returnsNotAFile();
    // Only in the cloud (docs/milestones/M25-fixes-and-release.md).
    void isOnlyInTheCloud_file_isFalse();
    void isOnlyInTheCloud_missingFile_isFalse();
#ifdef Q_OS_WIN
    void isOnlyInTheCloud_offlineFile_isTrue();
    void list_folderNameEndingWithADot_saysWhy();
#endif
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
    void list_namesNotUtf8_leftOutAndCounted();
    void list_namesEndingInPartOfACharacter_leftOutAndCounted();
    void list_onlyNamesNotUtf8_noErrorAndCounted();
#endif
};

namespace {

const QDateTime kModified(QDate(2025, 6, 1), QTime(8, 30), QTimeZone::UTC);

// Creates a file with size bytes, modified at kModified.
void CreateFile(const QString& path, qint64 size)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    QCOMPARE(file.write(QByteArray(size, 'x')), size);
    // The data first: QFile buffers it, and on macOS and Linux writing it when
    // the file closes would set the time again (Windows keeps a time set).
    QVERIFY(file.flush());
    QVERIFY(file.setFileTime(kModified, QFileDevice::FileModificationTime));
}

const VfsNode* Find(const QList<VfsNode>& nodes, const QString& name)
{
    const auto it = std::find_if(nodes.begin(), nodes.end(),
                                 [&](const VfsNode& node) { return node.name == name; });
    return it == nodes.end() ? nullptr : &*it;
}

// Makes the item at path hidden: with the attribute on Windows; elsewhere,
// by its name starting with ".".
void MakeHidden(const QString& path)
{
#ifdef Q_OS_WIN
    QVERIFY(SetFileAttributesW(QDir::toNativeSeparators(path).toStdWString().c_str(),
                               FILE_ATTRIBUTE_HIDDEN));
#else
    QVERIFY(QFileInfo(path).fileName().startsWith(u'.'));
#endif
}

QStringList SortedNames(const QList<VfsNode>& nodes)
{
    QStringList names;
    for (const VfsNode& node : nodes) {
        names << node.name;
    }
    names.sort();
    return names;
}

// Takes away the permission to list a folder or read a file until destroyed:
// a deny entry in the ACL on Windows (FILE_LIST_DIRECTORY and FILE_READ_DATA
// are the same right), the permission bits elsewhere.
class ReadDenied {
public:
    explicit ReadDenied(const QString& folder) : folder_(folder)
    {
#ifdef Q_OS_WIN
        const std::wstring path = WindowsPath(folder);
        PACL old_acl = nullptr;
        if (GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr,
                                  nullptr, &old_acl, nullptr, &descriptor_) != ERROR_SUCCESS) {
            return;
        }
        EXPLICIT_ACCESS_W deny{};
        deny.grfAccessPermissions = FILE_LIST_DIRECTORY;
        deny.grfAccessMode = DENY_ACCESS;
        deny.grfInheritance = NO_INHERITANCE;
        BuildTrusteeWithNameW(&deny.Trustee, const_cast<LPWSTR>(L"CURRENT_USER"));
        PACL new_acl = nullptr;
        if (SetEntriesInAclW(1, &deny, old_acl, &new_acl) == ERROR_SUCCESS) {
            applied_ = SetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
                                             DACL_SECURITY_INFORMATION, nullptr, nullptr, new_acl,
                                             nullptr) == ERROR_SUCCESS;
            LocalFree(new_acl);
        }
        old_acl_ = old_acl;
#else
        // Root reads it all the same (M22's review: as in a container).
        applied_ = QFile::setPermissions(folder, QFileDevice::Permissions()) &&
                   access(QFile::encodeName(folder).constData(), R_OK) != 0;
#endif
    }

    ~ReadDenied()
    {
#ifdef Q_OS_WIN
        if (applied_) {
            const std::wstring path = WindowsPath(folder_);
            SetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT,
                                  DACL_SECURITY_INFORMATION, nullptr, nullptr, old_acl_, nullptr);
        }
        if (descriptor_ != nullptr) {
            LocalFree(descriptor_);
        }
#else
        QFile::setPermissions(
            folder_, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
#endif
    }

    ReadDenied(const ReadDenied&) = delete;
    ReadDenied& operator=(const ReadDenied&) = delete;

    bool IsApplied() const { return applied_; }

private:
    QString folder_;
    bool applied_ = false;
#ifdef Q_OS_WIN
    PSECURITY_DESCRIPTOR descriptor_ = nullptr;  // owns old_acl_
    PACL old_acl_ = nullptr;
#endif
};

}  // namespace

void TestFileSystemBackend::list_folder_returnsFilesAndFolders()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    CreateFile(dir.filePath(QStringLiteral("001.jpg")), 100);
    CreateFile(dir.filePath(QStringLiteral("第01卷.zip")), 50);
    CreateFile(dir.filePath(QStringLiteral("readme.txt")), 10);
    QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("第1話")));

    FileSystemBackend backend;
    const VfsListing listing = backend.List(VfsPath{dir.path(), QString()});

    QVERIFY(!listing.error.has_value());
    QCOMPARE(SortedNames(listing.nodes),
             (QStringList{QStringLiteral("001.jpg"), QStringLiteral("readme.txt"),
                          QStringLiteral("第01卷.zip"), QStringLiteral("第1話")}));
    const VfsNode* image = Find(listing.nodes, QStringLiteral("001.jpg"));
    QVERIFY(image != nullptr);
    QCOMPARE(image->kind, NodeKind::Image);
    QCOMPARE(image->size, qint64(100));
    QCOMPARE(image->modified, kModified);
    QCOMPARE(image->path, (VfsPath{dir.path() + QStringLiteral("/001.jpg"), QString()}));

    const VfsNode* archive = Find(listing.nodes, QStringLiteral("第01卷.zip"));
    QVERIFY(archive != nullptr);
    QCOMPARE(archive->kind, NodeKind::Archive);
    QCOMPARE(archive->size, qint64(50));

    const VfsNode* other = Find(listing.nodes, QStringLiteral("readme.txt"));
    QVERIFY(other != nullptr);
    QCOMPARE(other->kind, NodeKind::Other);

    const VfsNode* folder = Find(listing.nodes, QStringLiteral("第1話"));
    QVERIFY(folder != nullptr);
    QCOMPARE(folder->kind, NodeKind::Folder);
    QCOMPARE(folder->size, qint64(0));
    QCOMPARE(folder->path, (VfsPath{dir.path() + QStringLiteral("/第1話"), QString()}));
}

void TestFileSystemBackend::list_unicodeNames_keepsNames()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QStringList names{QStringLiteral("日本語のファイル.jpg"), QStringLiteral("中文檔名.png"),
                            QStringLiteral("한국어.gif"), QStringLiteral("😀 emoji.webp"),
                            QStringLiteral("Ünïcödé.bmp")};
    for (const QString& name : names) {
        CreateFile(dir.filePath(name), 1);
    }

    FileSystemBackend backend;
    const VfsListing listing = backend.List(VfsPath{dir.path(), QString()});

    QVERIFY(!listing.error.has_value());
    QStringList expected = names;
    expected.sort();
    QCOMPARE(SortedNames(listing.nodes), expected);
    for (const VfsNode& node : listing.nodes) {
        QCOMPARE(node.kind, NodeKind::Image);
    }
}

void TestFileSystemBackend::list_hiddenFiles_areSkipped()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    CreateFile(dir.filePath(QStringLiteral("visible.jpg")), 1);
#ifdef Q_OS_WIN
    const QString hidden = dir.filePath(QStringLiteral("Thumbs.db"));
    CreateFile(hidden, 1);
    QVERIFY(SetFileAttributesW(QDir::toNativeSeparators(hidden).toStdWString().c_str(),
                               FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM));
#else
    CreateFile(dir.filePath(QStringLiteral(".DS_Store")), 1);
#endif

    FileSystemBackend backend;
    const VfsListing listing = backend.List(VfsPath{dir.path(), QString()});

    QVERIFY(!listing.error.has_value());
    QCOMPARE(SortedNames(listing.nodes), QStringList{QStringLiteral("visible.jpg")});
}

// viewer.show_hidden_items (docs/milestones/M29-search-covers-sort.md, 設計
// 重點 6): the hidden items listed too when shown, marked as hidden.
void TestFileSystemBackend::list_showHidden_listsHiddenItemsMarked()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    CreateFile(dir.filePath(QStringLiteral("visible.jpg")), 1);
    const QString file = dir.filePath(QStringLiteral(".hidden.jpg"));
    CreateFile(file, 1);
    MakeHidden(file);
    const QString folder = dir.filePath(QStringLiteral(".隱藏的資料夾"));
    QVERIFY(QDir().mkpath(folder));
    MakeHidden(folder);

    FileSystemBackend backend;
    QVERIFY(!backend.GetShowHidden());
    QCOMPARE(SortedNames(backend.List(VfsPath{dir.path(), QString()}).nodes),
             QStringList{QStringLiteral("visible.jpg")});

    backend.SetShowHidden(true);
    const VfsListing listing = backend.List(VfsPath{dir.path(), QString()});
    QVERIFY(!listing.error.has_value());
    QCOMPARE(SortedNames(listing.nodes),
             (QStringList{QStringLiteral(".hidden.jpg"), QStringLiteral(".隱藏的資料夾"),
                          QStringLiteral("visible.jpg")}));
    for (const VfsNode& node : listing.nodes) {
        QCOMPARE(node.hidden, node.name.startsWith(u'.'));
    }
}

void TestFileSystemBackend::listNames_showHidden_listsHiddenItemsMarked()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.filePath(QStringLiteral(".隱藏的資料夾"));
    QVERIFY(QDir().mkpath(folder));
    MakeHidden(folder);
    QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("第1卷"))));

    FileSystemBackend backend;
    backend.SetShowHidden(true);
    const VfsListing listing = backend.ListNames(VfsPath{dir.path(), QString()}, {});
    QCOMPARE(SortedNames(listing.nodes),
             (QStringList{QStringLiteral(".隱藏的資料夾"), QStringLiteral("第1卷")}));
    for (const VfsNode& node : listing.nodes) {
        QCOMPARE(node.hidden, node.name.startsWith(u'.'));
    }
}

// Opened by its path while the hidden items are not shown (docs/milestones/
// M29-search-covers-sort.md, 設計重點 6): its node, to be listed all the same.
void TestFileSystemBackend::hiddenItem_hiddenAndNotShown_isItsNode()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = dir.filePath(QStringLiteral(".hidden.jpg"));
    CreateFile(file, 3);
    MakeHidden(file);
    FileSystemBackend backend;
    const std::optional<VfsNode> node = backend.HiddenItem(VfsPath{file, QString()});
    QVERIFY(node.has_value());
    QCOMPARE(node->path, (VfsPath{file, QString()}));
    QCOMPARE(node->name, QStringLiteral(".hidden.jpg"));
    QCOMPARE(node->kind, NodeKind::Image);
    QCOMPARE(node->size, qint64(3));
    QVERIFY(node->hidden);
}

void TestFileSystemBackend::hiddenItem_shownOrNotHidden_isNothing()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString hidden = dir.filePath(QStringLiteral(".hidden.jpg"));
    CreateFile(hidden, 1);
    MakeHidden(hidden);
    const QString visible = dir.filePath(QStringLiteral("visible.jpg"));
    CreateFile(visible, 1);
    FileSystemBackend backend;
    QVERIFY(!backend.HiddenItem(VfsPath{visible, QString()}).has_value());
    QVERIFY(!backend.HiddenItem(VfsPath{dir.filePath(QStringLiteral("missing.jpg")), QString()})
                 .has_value());
    backend.SetShowHidden(true);  // listed as the others then
    QVERIFY(!backend.HiddenItem(VfsPath{hidden, QString()}).has_value());
}

// What macOS leaves on other file systems, not hidden on Windows: never
// listed (docs/milestones/M29-search-covers-sort.md, 設計重點 6).
void TestFileSystemBackend::list_appleFiles_areNeverListed()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    CreateFile(dir.filePath(QStringLiteral("001.jpg")), 1);
    CreateFile(dir.filePath(QStringLiteral(".DS_Store")), 1);
    CreateFile(dir.filePath(QStringLiteral("._001.jpg")), 1);

    FileSystemBackend backend;
    for (const bool shown : {false, true}) {
        backend.SetShowHidden(shown);
        const VfsPath container{dir.path(), QString()};
        QCOMPARE(SortedNames(backend.List(container).nodes),
                 QStringList{QStringLiteral("001.jpg")});
        QCOMPARE(SortedNames(backend.ListNames(container, {}).nodes),
                 QStringList{QStringLiteral("001.jpg")});
    }
}

#ifdef Q_OS_WIN
// Hidden and the system's (desktop.ini, Thumbs.db, the folder.jpg Windows
// Media Player leaves): not listed when the hidden ones are. A folder with
// the system's attribute only, as a customized one has, is listed as ever.
void TestFileSystemBackend::list_showHidden_systemItemsStayUnlisted()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    CreateFile(dir.filePath(QStringLiteral("visible.jpg")), 1);
    for (const char* name : {"Thumbs.db", "folder.jpg"}) {
        const QString path = dir.filePath(QLatin1String(name));
        CreateFile(path, 1);
        QVERIFY(SetFileAttributesW(QDir::toNativeSeparators(path).toStdWString().c_str(),
                                   FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM));
    }
    const QString customized = dir.filePath(QStringLiteral("自訂"));
    QVERIFY(QDir().mkpath(customized));
    QVERIFY(SetFileAttributesW(QDir::toNativeSeparators(customized).toStdWString().c_str(),
                               FILE_ATTRIBUTE_SYSTEM));

    FileSystemBackend backend;
    backend.SetShowHidden(true);
    QCOMPARE(SortedNames(backend.List(VfsPath{dir.path(), QString()}).nodes),
             (QStringList{QStringLiteral("visible.jpg"), QStringLiteral("自訂")}));
}
#endif

void TestFileSystemBackend::list_emptyFolder_returnsNoItemsAndNoError()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    FileSystemBackend backend;
    const VfsListing listing = backend.List(VfsPath{dir.path(), QString()});

    QVERIFY(listing.nodes.isEmpty());
    QVERIFY(!listing.error.has_value());
}

#ifdef Q_OS_WIN
void TestFileSystemBackend::list_emptyFolderEndingWithASpace_returnsNoItemsAndNoError()
{
    // M22's review: an empty listing is asked again of the system, which
    // drops a space at the end of a name in a path without the \\?\ prefix
    // (Qt always gives it): the folder was "not found".
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.filePath(QStringLiteral("第1卷 "));
    QVERIFY(QDir().mkpath(folder));

    FileSystemBackend backend;
    const VfsListing listing = backend.List(VfsPath{folder, QString()});

    QVERIFY(listing.nodes.isEmpty());
    QVERIFY2(!listing.error.has_value(),
             qPrintable(listing.error ? listing.error->detail : QString()));
}
#endif

void TestFileSystemBackend::list_missingFolder_returnsNotFound()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const VfsPath missing{dir.path() + QStringLiteral("/不存在"), QString()};

    FileSystemBackend backend;
    const VfsListing listing = backend.List(missing);

    QVERIFY(listing.nodes.isEmpty());
    QVERIFY(listing.error.has_value());
    QCOMPARE(listing.error->kind, VfsError::Kind::NotFound);
    QCOMPARE(listing.error->path, missing);
}

void TestFileSystemBackend::list_file_returnsNotAFolder()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = dir.filePath(QStringLiteral("001.jpg"));
    CreateFile(file, 1);

    FileSystemBackend backend;
    const VfsListing listing = backend.List(VfsPath{file, QString()});

    QVERIFY(listing.nodes.isEmpty());
    QVERIFY(listing.error.has_value());
    QCOMPARE(listing.error->kind, VfsError::Kind::NotAFolder);
}

void TestFileSystemBackend::list_folderWithoutPermission_returnsAccessDenied()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.filePath(QStringLiteral("no-access"));
    QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("no-access")));
    CreateFile(folder + QStringLiteral("/001.jpg"), 1);

    const ReadDenied denied(folder);
    QVERIFY2(denied.IsApplied(), "cannot take the permission away (run as root?)");

    FileSystemBackend backend;
    const VfsListing listing = backend.List(VfsPath{folder, QString()});

    QVERIFY(listing.nodes.isEmpty());
    QVERIFY(listing.error.has_value());
    QCOMPARE(listing.error->kind, VfsError::Kind::AccessDenied);
    QVERIFY(!listing.error->detail.isEmpty());
}

void TestFileSystemBackend::listNames_folder_returnsNamesAndKindsOnly()
{
    // What finding a cover needs, without asking for each item's size and
    // date (M20-R3, docs/milestones/M21-post-1.0-fixes.md).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    CreateFile(dir.filePath(QStringLiteral("001.jpg")), 100);
    CreateFile(dir.filePath(QStringLiteral("第01卷.zip")), 50);
    CreateFile(dir.filePath(QStringLiteral("readme.txt")), 10);
    QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("第1話")));

    FileSystemBackend backend;
    const VfsListing listing = backend.ListNames(VfsPath{dir.path(), QString()}, {});

    QVERIFY(!listing.error.has_value());
    QCOMPARE(SortedNames(listing.nodes),
             (QStringList{QStringLiteral("001.jpg"), QStringLiteral("readme.txt"),
                          QStringLiteral("第01卷.zip"), QStringLiteral("第1話")}));
    const VfsNode* image = Find(listing.nodes, QStringLiteral("001.jpg"));
    QVERIFY(image != nullptr);
    QCOMPARE(image->kind, NodeKind::Image);
    QCOMPARE(image->path, (VfsPath{dir.path() + QStringLiteral("/001.jpg"), QString()}));
    QCOMPARE(image->size, qint64(0));  // not asked for
    QVERIFY(!image->modified.isValid());
    const VfsNode* archive = Find(listing.nodes, QStringLiteral("第01卷.zip"));
    QVERIFY(archive != nullptr);
    QCOMPARE(archive->kind, NodeKind::Archive);
    const VfsNode* other = Find(listing.nodes, QStringLiteral("readme.txt"));
    QVERIFY(other != nullptr);
    QCOMPARE(other->kind, NodeKind::Other);
    const VfsNode* folder = Find(listing.nodes, QStringLiteral("第1話"));
    QVERIFY(folder != nullptr);
    QCOMPARE(folder->kind, NodeKind::Folder);
    QCOMPARE(folder->path, (VfsPath{dir.path() + QStringLiteral("/第1話"), QString()}));
}

void TestFileSystemBackend::listNames_stopRequested_endsEarly()
{
    // Asked before each item: told to stop at the third, the listing ends
    // with the first two.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    for (int i = 1; i <= 5; ++i) {
        CreateFile(dir.filePath(QStringLiteral("%1.jpg").arg(i)), 1);
    }
    int asked = 0;

    FileSystemBackend backend;
    const VfsListing listing =
        backend.ListNames(VfsPath{dir.path(), QString()}, [&asked] { return ++asked > 2; });

    QCOMPARE(asked, 3);
    QCOMPARE(listing.nodes.size(), 2);
    QVERIFY(!listing.error.has_value());
}

void TestFileSystemBackend::listNames_missingFolder_returnsNotFound()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const VfsPath missing{dir.path() + QStringLiteral("/不存在"), QString()};

    FileSystemBackend backend;
    const VfsListing listing = backend.ListNames(missing, {});

    QVERIFY(listing.nodes.isEmpty());
    QVERIFY(listing.error.has_value());
    QCOMPARE(listing.error->kind, VfsError::Kind::NotFound);
}

void TestFileSystemBackend::read_file_returnsTheBytes()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("001.jpg"));
    CreateFile(path, 1000);

    FileSystemBackend backend;
    const VfsData data = backend.Read(VfsPath{path, QString()}, 1000);

    QVERIFY2(!data.error.has_value(),
             qPrintable(data.error ? data.error->ToLogString() : QString()));
    QCOMPARE(data.bytes, QByteArray(1000, 'x'));
}

void TestFileSystemBackend::read_unicodeName_returnsTheBytes()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("第１巻 ページ😀.png"));
    CreateFile(path, 3);

    FileSystemBackend backend;
    const VfsData data = backend.Read(VfsPath{path, QString()}, 100);

    QVERIFY(!data.error.has_value());
    QCOMPARE(data.bytes, QByteArray("xxx"));
}

void TestFileSystemBackend::read_missingFile_returnsNotFound()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const VfsPath path{dir.filePath(QStringLiteral("missing.jpg")), QString()};

    FileSystemBackend backend;
    const VfsData data = backend.Read(path, 100);

    QVERIFY(data.bytes.isEmpty());
    QVERIFY(data.error.has_value());
    QCOMPARE(data.error->kind, VfsError::Kind::NotFound);
    QCOMPARE(data.error->path, path);
}

void TestFileSystemBackend::read_folder_returnsNotAFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    FileSystemBackend backend;
    const VfsData data = backend.Read(VfsPath{dir.path(), QString()}, 100);

    QVERIFY(data.error.has_value());
    QCOMPARE(data.error->kind, VfsError::Kind::NotAFile);
}

void TestFileSystemBackend::read_largerThanTheLimit_returnsTooLarge()
{
    // A video named .jpg, for example, is not read into memory.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("big.jpg"));
    CreateFile(path, 1001);

    FileSystemBackend backend;
    const VfsData data = backend.Read(VfsPath{path, QString()}, 1000);

    QVERIFY(data.bytes.isEmpty());
    QVERIFY(data.error.has_value());
    QCOMPARE(data.error->kind, VfsError::Kind::TooLarge);
}

void TestFileSystemBackend::read_fileWithoutPermission_returnsAccessDenied()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("private.jpg"));
    CreateFile(path, 10);

    const ReadDenied denied(path);
    QVERIFY2(denied.IsApplied(), "cannot take the permission away (run as root?)");

    FileSystemBackend backend;
    const VfsData data = backend.Read(VfsPath{path, QString()}, 100);

    QVERIFY(data.bytes.isEmpty());
    QVERIFY(data.error.has_value());
    QCOMPARE(data.error->kind, VfsError::Kind::AccessDenied);
    QVERIFY(!data.error->detail.isEmpty());
}

namespace {

// 1000 bytes that differ along the file, written at path.
QByteArray WriteNumbered(const QString& path)
{
    QByteArray bytes;
    for (int i = 0; i < 1000; ++i) {
        bytes.append(static_cast<char>(i % 251));
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
        return {};
    }
    return bytes;
}

}  // namespace

#ifdef Q_OS_WIN
void TestFileSystemBackend::read_fileEndingWithASpaceWithoutPermission_returnsAccessDenied()
{
    // M22's review: why a file could not be opened is asked again of the
    // system, which drops a space at the end of a name in a path without
    // the \\?\ prefix: the file of the name without it was opened instead,
    // and the reason lost.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("private.jpg "));
    CreateFile(path, 10);
    CreateFile(dir.filePath(QStringLiteral("private.jpg")), 10);

    const ReadDenied denied(path);
    QVERIFY2(denied.IsApplied(), "cannot take the permission away (run as root?)");

    FileSystemBackend backend;
    const VfsData data = backend.Read(VfsPath{path, QString()}, 100);

    QVERIFY(data.bytes.isEmpty());
    QVERIFY(data.error.has_value());
    QCOMPARE(data.error->kind, VfsError::Kind::AccessDenied);
}
#endif

void TestFileSystemBackend::readHead_longFile_returnsTheStart()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("001.jpg"));
    const QByteArray bytes = WriteNumbered(path);
    QVERIFY(!bytes.isEmpty());

    FileSystemBackend backend;
    const VfsData data = backend.ReadHead(VfsPath{path, QString()}, 100);

    QVERIFY2(!data.error.has_value(),
             qPrintable(data.error ? data.error->ToLogString() : QString()));
    QCOMPARE(data.bytes, bytes.left(100));
}

void TestFileSystemBackend::readHead_shortFile_returnsItAll()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("001.jpg"));
    const QByteArray bytes = WriteNumbered(path);
    QVERIFY(!bytes.isEmpty());

    FileSystemBackend backend;
    const VfsData data = backend.ReadHead(VfsPath{path, QString()}, 65536);

    QVERIFY(!data.error.has_value());
    QCOMPARE(data.bytes, bytes);
}

void TestFileSystemBackend::readHead_missingFile_returnsNotFound()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const VfsPath path{dir.filePath(QStringLiteral("missing.jpg")), QString()};

    FileSystemBackend backend;
    const VfsData data = backend.ReadHead(path, 100);

    QVERIFY(data.bytes.isEmpty());
    QVERIFY(data.error.has_value());
    QCOMPARE(data.error->kind, VfsError::Kind::NotFound);
    QCOMPARE(data.error->path, path);
}

void TestFileSystemBackend::readHead_folder_returnsNotAFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    FileSystemBackend backend;
    const VfsData data = backend.ReadHead(VfsPath{dir.path(), QString()}, 100);

    QVERIFY(data.error.has_value());
    QCOMPARE(data.error->kind, VfsError::Kind::NotAFile);
}

void TestFileSystemBackend::isOnlyInTheCloud_file_isFalse()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("001.jpg"));
    CreateFile(path, 10);

    FileSystemBackend backend;
    QVERIFY(!backend.IsOnlyInTheCloud(VfsPath{path, QString()}));
    QVERIFY(!backend.IsOnlyInTheCloud(VfsPath{dir.path(), QString()}));
}

void TestFileSystemBackend::isOnlyInTheCloud_missingFile_isFalse()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    FileSystemBackend backend;
    QVERIFY(
        !backend.IsOnlyInTheCloud(VfsPath{dir.filePath(QStringLiteral("none.jpg")), QString()}));
}

#ifdef Q_OS_WIN
void TestFileSystemBackend::isOnlyInTheCloud_offlineFile_isTrue()
{
    // OneDrive marks its placeholders FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS,
    // which only a file system filter can set (M25, measured); a program can
    // set the older FILE_ATTRIBUTE_OFFLINE, which counts too.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("001.jpg"));
    CreateFile(path, 10);
    const std::wstring native = WindowsPath(path);
    QVERIFY(SetFileAttributesW(native.c_str(), FILE_ATTRIBUTE_OFFLINE));

    FileSystemBackend backend;
    const bool in_the_cloud = backend.IsOnlyInTheCloud(VfsPath{path, QString()});
    QVERIFY(SetFileAttributesW(native.c_str(), FILE_ATTRIBUTE_NORMAL));
    QVERIFY(in_the_cloud);
}
#endif

#ifdef Q_OS_WIN
void TestFileSystemBackend::list_folderNameEndingWithADot_saysWhy()
{
    // Windows drops the dot: the folder "abc" would be listed instead
    // (docs/milestones/M31-bug-fixes.md).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("abc")));
    CreateFile(dir.filePath(QStringLiteral("abc/001.jpg")), 10);
    const QString dotted = dir.filePath(QStringLiteral("abc."));
    QVERIFY(::CreateDirectoryW(WindowsPath(dotted).c_str(), nullptr));
    const auto remove = qScopeGuard([&dotted] { ::RemoveDirectoryW(WindowsPath(dotted).c_str()); });
    FileSystemBackend backend;
    const VfsListing listing = backend.List(VfsPath{dotted, QString()});
    QVERIFY(listing.error.has_value());
    QCOMPARE(listing.error->kind, VfsError::Kind::Unsupported);
    QCOMPARE(listing.error->detail, kNameChangedByWindowsDetail);
}
#endif

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
void TestFileSystemBackend::list_namesNotUtf8_leftOutAndCounted()
{
    // Qt lists no name that is not UTF-8 (Shift-JIS, as unzip leaves it):
    // counted, so that the user is told (docs/milestones/M31-bug-fixes.md); a
    // hidden one only when the hidden items are shown.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.path();
    CreateFile(dir.filePath(QStringLiteral("001.jpg")), 10);
    const QByteArray hidden(
        "."
        "\x83\x41");  // .ア
    QVERIFY(test::MakeRawFile(folder, test::kShiftJisName));
    QVERIFY(test::MakeRawFile(folder, hidden));
    const auto remove = qScopeGuard([&folder, &hidden] {
        test::RemoveRaw(folder, test::kShiftJisName);
        test::RemoveRaw(folder, hidden);
    });
    FileSystemBackend backend;
    VfsListing listing = backend.List(VfsPath{folder, QString()});
    QVERIFY(!listing.error);
    QCOMPARE(SortedNames(listing.nodes), QStringList{QStringLiteral("001.jpg")});
    QCOMPARE(listing.names_not_utf8, 1);
    backend.SetShowHidden(true);
    listing = backend.List(VfsPath{folder, QString()});
    QVERIFY(!listing.error);
    QCOMPARE(SortedNames(listing.nodes), QStringList{QStringLiteral("001.jpg")});
    QCOMPARE(listing.names_not_utf8, 2);
}

void TestFileSystemBackend::list_namesEndingInPartOfACharacter_leftOutAndCounted()
{
    // Qt lists a name that only ends in part of a character by the rest of it:
    // Latin-1's "Café" as "Caf", which no item has, or another one; a lone
    // part, by no name at all. Left out and counted as the others; the item
    // that has that name stays.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.path();
    CreateFile(dir.filePath(QStringLiteral("Caf")), 10);
    const QByteArray latin1(
        "Caf"
        "\xE9");
    const QByteArray lone("\xC3");
    QVERIFY(test::MakeRawFolder(folder, latin1));
    QVERIFY(test::MakeRawFile(folder, lone));
    const auto remove = qScopeGuard([&folder, &latin1, &lone] {
        test::RemoveRaw(folder, latin1);
        test::RemoveRaw(folder, lone);
    });
    FileSystemBackend backend;
    const VfsListing listing = backend.List(VfsPath{folder, QString()});
    QVERIFY(!listing.error);
    QCOMPARE(SortedNames(listing.nodes), QStringList{QStringLiteral("Caf")});
    QVERIFY(listing.nodes.first().kind != NodeKind::Folder);
    QCOMPARE(listing.nodes.first().size, qint64(10));
    QCOMPARE(listing.names_not_utf8, 2);
}

void TestFileSystemBackend::list_onlyNamesNotUtf8_noErrorAndCounted()
{
    // It looked empty, "This folder is empty", without a word (R2-P02).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.path();
    QVERIFY(test::MakeRawFile(folder, test::kShiftJisName));
    const auto remove = qScopeGuard([&folder] { test::RemoveRaw(folder, test::kShiftJisName); });
    FileSystemBackend backend;
    const VfsListing listing = backend.List(VfsPath{folder, QString()});
    QVERIFY(!listing.error);
    QVERIFY(listing.nodes.isEmpty());
    QCOMPARE(listing.names_not_utf8, 1);
}
#endif

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestFileSystemBackend)
#include "test_FileSystemBackend.moc"
