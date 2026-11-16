#include <QDir>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

#include <memory>

#include "FakeBackend.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

char* toString(const VfsPath& path)
{
    return QTest::toString(QStringLiteral("{%1 | %2}").arg(path.host, path.inner));
}

char* toString(const std::optional<VfsPath>& path)
{
    return path ? toString(*path) : qstrdup("nullopt");
}

class TestVfs : public QObject {
    Q_OBJECT

private slots:
    void init();

    void list_folder_isSortedWithContainersFirst();
    void list_sortOptions_areApplied();
    void list_error_isPassedOn();
    void list_archiveFile_isUnsupported();
    void list_insideArchive_isUnsupported();
    void parent_folder_returnsParent();
    void nextSibling_archivesAndFolders_followListOrder();
    void nextSibling_last_returnsNothing();
    void previousSibling_first_returnsNothing();
    void previousSibling_folder_returnsArchiveBefore();
    void nextSibling_sortOptions_changeTheOrder();
    void nextSibling_parentFails_returnsNothing();
    void nextSibling_root_returnsNothing();
    void nextSibling_locationGone_returnsNothing();
    void nextSibling_differentCaseOnWindows_isFound();
    void parse_absolutePath_isCleaned();
    void parse_relativePath_isMadeAbsolute();
    void parse_fileUrl_isLocalPath();
    void parse_blank_returnsNothing();
    void isSameLocation_caseDiffers_dependsOnPlatform();
    void read_file_returnsTheBackendsBytes();
    void read_error_isPassedOn();
    void read_insideArchive_isUnsupported();

private:
    // The example in docs/project_plan.md (虛擬檔案系統, 導覽範例).
    const QString work_ = QStringLiteral("D:/漫畫/作品A");
    std::unique_ptr<FakeBackend> backend_;
};

namespace {

VfsPath Host(const QString& host)
{
    return VfsPath{host, QString()};
}

QStringList Names(const QList<VfsNode>& nodes)
{
    QStringList names;
    for (const VfsNode& node : nodes) {
        names << node.name;
    }
    return names;
}

}  // namespace

void TestVfs::init()
{
    backend_ = std::make_unique<FakeBackend>();
    backend_->AddFolder(QStringLiteral("D:/漫畫"), {{QStringLiteral("作品A"), NodeKind::Folder}});
    backend_->AddFolder(work_, {
                                   {QStringLiteral("cover.jpg"), NodeKind::Image, 10, 5},
                                   {QStringLiteral("第03卷"), NodeKind::Folder, 0, 1},
                                   {QStringLiteral("第02卷.zip"), NodeKind::Archive, 300, 3},
                                   {QStringLiteral("第01卷.zip"), NodeKind::Archive, 200, 2},
                                   {QStringLiteral("notes.txt"), NodeKind::Other, 5, 4},
                               });
}

void TestVfs::list_folder_isSortedWithContainersFirst()
{
    Vfs vfs(*backend_);
    const VfsListing listing = vfs.List(Host(work_));
    QVERIFY(!listing.error.has_value());
    QCOMPARE(Names(listing.nodes),
             (QStringList{QStringLiteral("第01卷.zip"), QStringLiteral("第02卷.zip"),
                          QStringLiteral("第03卷"), QStringLiteral("cover.jpg"),
                          QStringLiteral("notes.txt")}));
}

void TestVfs::list_sortOptions_areApplied()
{
    Vfs vfs(*backend_);
    const VfsListing listing = vfs.List(Host(work_), SortOptions{SortKey::Size, true});
    QCOMPARE(Names(listing.nodes),
             (QStringList{QStringLiteral("第02卷.zip"), QStringLiteral("第01卷.zip"),
                          QStringLiteral("第03卷"), QStringLiteral("cover.jpg"),
                          QStringLiteral("notes.txt")}));
}

void TestVfs::list_error_isPassedOn()
{
    backend_->SetError(work_, VfsError::Kind::AccessDenied);
    Vfs vfs(*backend_);
    const VfsListing listing = vfs.List(Host(work_));
    QVERIFY(listing.nodes.isEmpty());
    QVERIFY(listing.error.has_value());
    QCOMPARE(listing.error->kind, VfsError::Kind::AccessDenied);
}

void TestVfs::list_archiveFile_isUnsupported()
{
    // Archives are listed from M9: until then the file system backend reports
    // the archive as "not a folder", which Vfs turns into "not supported".
    const QString archive = work_ + QStringLiteral("/第01卷.zip");
    backend_->SetError(archive, VfsError::Kind::NotAFolder);
    Vfs vfs(*backend_);
    const VfsListing listing = vfs.List(Host(archive));
    QVERIFY(listing.error.has_value());
    QCOMPARE(listing.error->kind, VfsError::Kind::Unsupported);
}

void TestVfs::list_insideArchive_isUnsupported()
{
    // Paths inside archives come in M9; the file system backend would list
    // the archive itself and report the wrong path.
    const VfsPath inside{work_ + QStringLiteral("/第01卷.zip"), QStringLiteral("第1話")};
    Vfs vfs(*backend_);
    const int listed = backend_->GetListCount();
    const VfsListing listing = vfs.List(inside);
    QVERIFY(listing.error.has_value());
    QCOMPARE(listing.error->kind, VfsError::Kind::Unsupported);
    QCOMPARE(listing.error->path, inside);
    QCOMPARE(backend_->GetListCount(), listed);
}

void TestVfs::parent_folder_returnsParent()
{
    const Vfs vfs(*backend_);
    QCOMPARE(vfs.Parent(Host(work_)), std::optional(Host(QStringLiteral("D:/漫畫"))));
    QCOMPARE(vfs.Parent(Host(QStringLiteral("D:/"))), std::nullopt);
}

void TestVfs::nextSibling_archivesAndFolders_followListOrder()
{
    Vfs vfs(*backend_);
    QCOMPARE(vfs.NextSibling(Host(work_ + QStringLiteral("/第01卷.zip"))),
             std::optional(Host(work_ + QStringLiteral("/第02卷.zip"))));
    QCOMPARE(vfs.NextSibling(Host(work_ + QStringLiteral("/第02卷.zip"))),
             std::optional(Host(work_ + QStringLiteral("/第03卷"))));
}

void TestVfs::nextSibling_last_returnsNothing()
{
    // Images and other files are not siblings: 第03卷 is the last volume.
    Vfs vfs(*backend_);
    QCOMPARE(vfs.NextSibling(Host(work_ + QStringLiteral("/第03卷"))), std::nullopt);
}

void TestVfs::previousSibling_first_returnsNothing()
{
    Vfs vfs(*backend_);
    QCOMPARE(vfs.PreviousSibling(Host(work_ + QStringLiteral("/第01卷.zip"))), std::nullopt);
}

void TestVfs::previousSibling_folder_returnsArchiveBefore()
{
    Vfs vfs(*backend_);
    QCOMPARE(vfs.PreviousSibling(Host(work_ + QStringLiteral("/第03卷"))),
             std::optional(Host(work_ + QStringLiteral("/第02卷.zip"))));
}

void TestVfs::nextSibling_sortOptions_changeTheOrder()
{
    // Newest first: 第02卷.zip (day 3), 第01卷.zip (day 2), 第03卷 (day 1).
    Vfs vfs(*backend_);
    const SortOptions newest_first{SortKey::Modified, true};
    QCOMPARE(vfs.NextSibling(Host(work_ + QStringLiteral("/第02卷.zip")), newest_first),
             std::optional(Host(work_ + QStringLiteral("/第01卷.zip"))));
    QCOMPARE(vfs.PreviousSibling(Host(work_ + QStringLiteral("/第02卷.zip")), newest_first),
             std::nullopt);
}

void TestVfs::nextSibling_parentFails_returnsNothing()
{
    backend_->SetError(work_, VfsError::Kind::AccessDenied);
    Vfs vfs(*backend_);
    QCOMPARE(vfs.NextSibling(Host(work_ + QStringLiteral("/第01卷.zip"))), std::nullopt);
}

void TestVfs::nextSibling_root_returnsNothing()
{
    Vfs vfs(*backend_);
    QCOMPARE(vfs.NextSibling(Host(QStringLiteral("D:/"))), std::nullopt);
}

void TestVfs::nextSibling_locationGone_returnsNothing()
{
    Vfs vfs(*backend_);
    QCOMPARE(vfs.NextSibling(Host(work_ + QStringLiteral("/第99卷"))), std::nullopt);
}

void TestVfs::nextSibling_differentCaseOnWindows_isFound()
{
    // A path typed by the user may differ in case from the listing.
    backend_->AddFolder(QStringLiteral("D:/Manga"), {{QStringLiteral("Vol1"), NodeKind::Folder},
                                                     {QStringLiteral("Vol2"), NodeKind::Folder}});
    Vfs vfs(*backend_);
    const std::optional<VfsPath> next = vfs.NextSibling(Host(QStringLiteral("D:/Manga/vol1")));
#ifdef Q_OS_WIN
    QCOMPARE(next, std::optional(Host(QStringLiteral("D:/Manga/Vol2"))));
#else
    QCOMPARE(next, std::nullopt);
#endif
}

void TestVfs::parse_absolutePath_isCleaned()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString text =
        QDir::toNativeSeparators(dir.path() + QStringLiteral("/漫畫/./作品A/../作品B/"));
    const Vfs vfs(*backend_);
    QCOMPARE(vfs.Parse(text), std::optional(Host(dir.path() + QStringLiteral("/漫畫/作品B"))));
}

void TestVfs::parse_relativePath_isMadeAbsolute()
{
    const Vfs vfs(*backend_);
    QCOMPARE(vfs.Parse(QStringLiteral("images/001.jpg")),
             std::optional(Host(QDir::currentPath() + QStringLiteral("/images/001.jpg"))));
}

void TestVfs::parse_fileUrl_isLocalPath()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.path() + QStringLiteral("/漫畫 作品");
    const Vfs vfs(*backend_);
    QCOMPARE(vfs.Parse(QUrl::fromLocalFile(folder).toString()), std::optional(Host(folder)));
}

void TestVfs::parse_blank_returnsNothing()
{
    const Vfs vfs(*backend_);
    QCOMPARE(vfs.Parse(QString()), std::nullopt);
    QCOMPARE(vfs.Parse(QStringLiteral("   ")), std::nullopt);
}

void TestVfs::isSameLocation_caseDiffers_dependsOnPlatform()
{
    const VfsPath listed = Host(QStringLiteral("D:/Manga/Vol1"));
    QVERIFY(IsSameLocation(listed, Host(QStringLiteral("D:/Manga/Vol1"))));
    QVERIFY(!IsSameLocation(listed, Host(QStringLiteral("D:/Manga/Vol2"))));
#ifdef Q_OS_WIN
    QVERIFY(IsSameLocation(listed, Host(QStringLiteral("d:/manga/vol1"))));
#else
    QVERIFY(!IsSameLocation(listed, Host(QStringLiteral("d:/manga/vol1"))));
#endif
}

void TestVfs::read_file_returnsTheBackendsBytes()
{
    backend_->AddFile(work_ + QStringLiteral("/cover.jpg"), QByteArray("\xFF\xD8\xFF", 3));
    Vfs vfs(*backend_);
    const VfsData data = vfs.Read(Host(work_ + QStringLiteral("/cover.jpg")), 100);
    QVERIFY(!data.error.has_value());
    QCOMPARE(data.bytes, QByteArray("\xFF\xD8\xFF", 3));
}

void TestVfs::read_error_isPassedOn()
{
    Vfs vfs(*backend_);
    const VfsData data = vfs.Read(Host(work_ + QStringLiteral("/missing.jpg")), 100);
    QVERIFY(data.error.has_value());
    QCOMPARE(data.error->kind, VfsError::Kind::NotFound);
}

void TestVfs::read_insideArchive_isUnsupported()
{
    // Reading inside archives comes in M9.
    Vfs vfs(*backend_);
    const VfsPath path{work_ + QStringLiteral("/第01卷.zip"), QStringLiteral("001.jpg")};
    const VfsData data = vfs.Read(path, 100);
    QVERIFY(data.error.has_value());
    QCOMPARE(data.error->kind, VfsError::Kind::Unsupported);
    QCOMPARE(data.error->path, path);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestVfs)
#include "test_Vfs.moc"
