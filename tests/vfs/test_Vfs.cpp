#include <QDir>
#include <QFile>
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
    void listContainers_foldersAndArchivesOnlyInOrder();
    void listContainers_sortOptions_areApplied();
    void listContainers_error_isPassedOn();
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
    void parseTyped_quoted_isWithoutTheQuotes();
    void parseTyped_relative_isFromTheFolderShown();
    void parseTyped_relativeWithoutAFolderShown_isAsParse();
    void parseTyped_blank_returnsNothing();
    void parse_nameEndingWithAnIdeographicSpace_isKept();
    void parseTyped_nameEndingWithAnIdeographicSpace_isThatFolder();
    void parseTyped_spacesAroundAMissingPath_areDropped();
#ifdef Q_OS_WIN
    void parseTyped_driveAlone_isItsRoot();
    void parseTyped_fromTheRoot_onTheDriveShown();
#endif
    void isSameLocation_caseDiffers_dependsOnPlatform();
    void read_file_returnsTheBackendsBytes();
    void read_error_isPassedOn();
    void read_insideArchive_isUnsupported();
    void readHead_file_returnsTheStartOfTheBackendsBytes();
    void readHead_insideArchiveWithoutArchiveBackend_isUnsupported();
    void findCover_folderWithImages_isTheFirstImageInNaturalOrder();
    void findCover_numbersNotByValue_isTheFirstCharacterByCharacter();
    void findCover_coverImage_isTakenFirst();
    void findCover_folderImage_isTakenFirst();
    void findCover_coverAndFolderImages_takesCover();
    void findCover_coverNames_inAnyCaseAndExtension();
    void findCover_severalCoverImages_takesTheFirstByName();
    void findCover_namesOnlyLikeCover_areNotCovers();
    void findCover_coverImageALevelDown_isTakenThere();
    void findCover_folderNamedCover_isNotACover();
    void findCover_hiddenItems_areNotCovers();
    void findCover_noImagesHere_searchesTheFirstSubfolderTwoLevelsDown();
    void findCover_imagesThreeLevelsDown_isNotFound();
    void findCover_firstSubfolderHasNone_doesNotTryTheNext();
    void findCover_noImages_isNotFound();
    void findCover_archivesOnly_isNotFound();
    void findCover_listingFails_isNotFound();
    void findCover_insideArchive_isNotFound();
    void findCover_folder_listsNamesOnly();
    void findCover_stopRequested_isNotFoundWithoutError();

    // With the archive backend (docs/milestones/M9-zip-cbz.md, 工作項目 4).
    void list_archive_goesToTheArchiveBackend();
    void list_insideArchive_goesToTheArchiveBackend();
    void list_folderNamedLikeAnArchive_isAFolder();
    void list_brokenArchive_givesTheReason();
    void read_insideArchive_goesToTheArchiveBackend();
    void readHead_insideArchive_goesToTheArchiveBackend();
    void parse_pathInsideArchive_findsTheArchive();
    void parse_withoutArchiveBackend_keepsThePath();
    void parseTyped_relativeInsideArchive_isFromTheFolderThere();
    void nextSibling_insideArchive_isTheNextFolderThere();
    void findCover_archive_isItsFirstImage();
    void findCover_coverImageInAnArchive_isTakenFirst();
    void findCover_archiveWithOneFolder_looksInside();
    void findCover_folderWithArchivesOnly_isTheFirstArchivesCover();
    void findCover_foldersAndArchives_takesTheFirstByName();
    void findCover_archiveCountsAsALevel();
    void findCover_containerCannotBeListed_givesTheReason();
    // Only in the cloud (docs/milestones/M25-fixes-and-release.md).
    void isOnlyInTheCloud_fileInTheCloud_isTrue();
    void isOnlyInTheCloud_insideAnArchiveInTheCloud_isTrue();
    void isOnlyInTheCloud_localFile_isFalse();
    void findCover_firstArchiveOnlyInTheCloud_isNotOpened();
    void findCover_archiveHeldOff_saysSo();
    // The search leaving out the folders without images (docs/milestones/
    // M29-search-covers-sort.md, M29-01).
    void holdsImages_imagesOfItsOwn_notTheCoversNorBelow();
    void holdsImages_cannotBeListed_false();
    void holdsImages_stopped_nothing();

private:
    // The example in docs/project_plan.md (虛擬檔案系統, 導覽範例).
    const QString work_ = QStringLiteral("D:/漫畫/作品A");
    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<FakeBackend> archives_;  // the archive backend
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
    archives_ = std::make_unique<FakeBackend>();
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

// docs/milestones/M29.5-tree-jump-redo.md, 設計重點 3: the folder tree's
// listing, the other files left out before sorting (they were sorted with
// the rest, then dropped).
void TestVfs::listContainers_foldersAndArchivesOnlyInOrder()
{
    Vfs vfs(*backend_);
    const VfsListing listing = vfs.ListContainers(Host(work_));
    QVERIFY(!listing.error.has_value());
    QCOMPARE(Names(listing.nodes),
             (QStringList{QStringLiteral("第01卷.zip"), QStringLiteral("第02卷.zip"),
                          QStringLiteral("第03卷")}));
    // With their sizes and dates: the tree sorts them again by those.
    QCOMPARE(listing.nodes.at(1).size, 300);
}

void TestVfs::listContainers_sortOptions_areApplied()
{
    Vfs vfs(*backend_);
    QCOMPARE(Names(vfs.ListContainers(Host(work_), SortOptions{SortKey::Size, true}).nodes),
             (QStringList{QStringLiteral("第02卷.zip"), QStringLiteral("第01卷.zip"),
                          QStringLiteral("第03卷")}));
    QCOMPARE(Names(vfs.ListContainers(Host(work_), SortOptions{SortKey::Modified}).nodes),
             (QStringList{QStringLiteral("第03卷"), QStringLiteral("第01卷.zip"),
                          QStringLiteral("第02卷.zip")}));
}

void TestVfs::listContainers_error_isPassedOn()
{
    backend_->SetError(work_, VfsError::Kind::AccessDenied);
    Vfs vfs(*backend_);
    const VfsListing listing = vfs.ListContainers(Host(work_));
    QVERIFY(listing.nodes.isEmpty());
    QVERIFY(listing.error.has_value());
    QCOMPARE(listing.error->kind, VfsError::Kind::AccessDenied);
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
    QCOMPARE(vfs.NextSibling(Host(work_ + QStringLiteral("/第01卷.zip"))).folder,
             std::optional(Host(work_ + QStringLiteral("/第02卷.zip"))));
    QCOMPARE(vfs.NextSibling(Host(work_ + QStringLiteral("/第02卷.zip"))).folder,
             std::optional(Host(work_ + QStringLiteral("/第03卷"))));
}

void TestVfs::nextSibling_last_returnsNothing()
{
    // Images and other files are not siblings: 第03卷 is the last volume.
    Vfs vfs(*backend_);
    const SiblingResult result = vfs.NextSibling(Host(work_ + QStringLiteral("/第03卷")));
    QCOMPARE(result.folder, std::nullopt);
    QCOMPARE(result.failure, SiblingFailure::AtEnd);
}

void TestVfs::previousSibling_first_returnsNothing()
{
    Vfs vfs(*backend_);
    const SiblingResult result = vfs.PreviousSibling(Host(work_ + QStringLiteral("/第01卷.zip")));
    QCOMPARE(result.folder, std::nullopt);
    QCOMPARE(result.failure, SiblingFailure::AtEnd);
}

void TestVfs::previousSibling_folder_returnsArchiveBefore()
{
    Vfs vfs(*backend_);
    QCOMPARE(vfs.PreviousSibling(Host(work_ + QStringLiteral("/第03卷"))).folder,
             std::optional(Host(work_ + QStringLiteral("/第02卷.zip"))));
}

void TestVfs::nextSibling_sortOptions_changeTheOrder()
{
    // Newest first: 第02卷.zip (day 3), 第01卷.zip (day 2), 第03卷 (day 1).
    Vfs vfs(*backend_);
    const SortOptions newest_first{SortKey::Modified, true};
    QCOMPARE(vfs.NextSibling(Host(work_ + QStringLiteral("/第02卷.zip")), newest_first).folder,
             std::optional(Host(work_ + QStringLiteral("/第01卷.zip"))));
    QCOMPARE(vfs.PreviousSibling(Host(work_ + QStringLiteral("/第02卷.zip")), newest_first).folder,
             std::nullopt);
}

void TestVfs::nextSibling_parentFails_returnsNothing()
{
    backend_->SetError(work_, VfsError::Kind::AccessDenied);
    Vfs vfs(*backend_);
    const SiblingResult result = vfs.NextSibling(Host(work_ + QStringLiteral("/第01卷.zip")));
    QCOMPARE(result.folder, std::nullopt);
    QCOMPARE(result.failure, SiblingFailure::ParentNotListed);  // M9.5-R2: and why
    QVERIFY(result.error.has_value());
    QCOMPARE(result.error->kind, VfsError::Kind::AccessDenied);
}

void TestVfs::nextSibling_root_returnsNothing()
{
    Vfs vfs(*backend_);
    const SiblingResult result = vfs.NextSibling(Host(QStringLiteral("D:/")));
    QCOMPARE(result.folder, std::nullopt);
    QCOMPARE(result.failure, SiblingFailure::AtRoot);
}

void TestVfs::nextSibling_locationGone_returnsNothing()
{
    Vfs vfs(*backend_);
    const SiblingResult result = vfs.NextSibling(Host(work_ + QStringLiteral("/第99卷")));
    QCOMPARE(result.folder, std::nullopt);
    QCOMPARE(result.failure, SiblingFailure::NotInParent);
}

void TestVfs::nextSibling_differentCaseOnWindows_isFound()
{
    // A path typed by the user may differ in case from the listing.
    backend_->AddFolder(QStringLiteral("D:/Manga"), {{QStringLiteral("Vol1"), NodeKind::Folder},
                                                     {QStringLiteral("Vol2"), NodeKind::Folder}});
    Vfs vfs(*backend_);
    const std::optional<VfsPath> next =
        vfs.NextSibling(Host(QStringLiteral("D:/Manga/vol1"))).folder;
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

void TestVfs::parseTyped_quoted_isWithoutTheQuotes()
{
    // Typed in the location field (M14-10): File Explorer's Copy as path puts
    // the path in quotes.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.path() + QStringLiteral("/漫畫 作品");
    const Vfs vfs(*backend_);
    QCOMPARE(vfs.ParseTyped(QStringLiteral(" \"%1\" ").arg(QDir::toNativeSeparators(folder)),
                            Host(dir.path())),
             std::optional(Host(folder)));
}

void TestVfs::parseTyped_relative_isFromTheFolderShown()
{
    // Not from the program's current folder (as from the command line): from
    // the one shown. An absolute path, or a file URL, is as it is.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const VfsPath shown = Host(dir.path() + QStringLiteral("/漫畫/作品A"));
    const Vfs vfs(*backend_);
    QCOMPARE(vfs.ParseTyped(QStringLiteral("第03卷"), shown),
             std::optional(Host(dir.path() + QStringLiteral("/漫畫/作品A/第03卷"))));
    QCOMPARE(vfs.ParseTyped(QDir::toNativeSeparators(QStringLiteral("../作品B/001.jpg")), shown),
             std::optional(Host(dir.path() + QStringLiteral("/漫畫/作品B/001.jpg"))));
    QCOMPARE(vfs.ParseTyped(QStringLiteral(".."), shown),
             std::optional(Host(dir.path() + QStringLiteral("/漫畫"))));
    const QString elsewhere = dir.path() + QStringLiteral("/其他");
    QCOMPARE(vfs.ParseTyped(QDir::toNativeSeparators(elsewhere), shown),
             std::optional(Host(elsewhere)));
    QCOMPARE(vfs.ParseTyped(QUrl::fromLocalFile(elsewhere).toString(), shown),
             std::optional(Host(elsewhere)));
}

void TestVfs::parseTyped_relativeWithoutAFolderShown_isAsParse()
{
    // Nothing shown yet (the prompt to open something): as from the command
    // line.
    const Vfs vfs(*backend_);
    QCOMPARE(vfs.ParseTyped(QStringLiteral("images/001.jpg"), VfsPath{}),
             vfs.Parse(QStringLiteral("images/001.jpg")));
}

void TestVfs::parseTyped_blank_returnsNothing()
{
    const Vfs vfs(*backend_);
    const VfsPath shown = Host(QDir::currentPath());
    for (const QString& text :
         {QString(), QStringLiteral("   "), QStringLiteral("\"\""), QStringLiteral(" \" \" ")}) {
        QCOMPARE(vfs.ParseTyped(text, shown), std::nullopt);
    }
}

#ifdef Q_OS_WIN
void TestVfs::parseTyped_driveAlone_isItsRoot()
{
    // D: is the root of the drive, as in File Explorer: not its current
    // folder, as in a command prompt (here the program's own folder, on the
    // drive it runs on). D:漫畫 is from the root too.
    const Vfs vfs(*backend_);
    const VfsPath shown = Host(QDir::currentPath());
    const QString drive = QDir::currentPath().left(2);
    QVERIFY2(drive.at(1) == u':', qPrintable(drive));
    QCOMPARE(vfs.ParseTyped(drive, shown), vfs.Parse(drive + u'/'));
    QCOMPARE(vfs.ParseTyped(QStringLiteral("Q:漫畫"), shown), vfs.Parse(QStringLiteral("Q:/漫畫")));
    QCOMPARE(vfs.ParseTyped(QStringLiteral("Q:\\漫畫"), shown),
             vfs.Parse(QStringLiteral("Q:/漫畫")));
}

void TestVfs::parseTyped_fromTheRoot_onTheDriveShown()
{
    // \漫畫 is from the root of the drive of the folder shown, not of the
    // drive the program runs on (code review); \\server\share is a network
    // path.
    const Vfs vfs(*backend_);
    const VfsPath shown = Host(QStringLiteral("Q:/漫畫/作品A"));
    QCOMPARE(vfs.ParseTyped(QStringLiteral("\\其他"), shown), vfs.Parse(QStringLiteral("Q:/其他")));
    QCOMPARE(vfs.ParseTyped(QStringLiteral("\\\\server\\share\\漫畫"), shown),
             vfs.Parse(QStringLiteral("//server/share/漫畫")));
}
#endif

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

void TestVfs::readHead_file_returnsTheStartOfTheBackendsBytes()
{
    backend_->AddFile(work_ + QStringLiteral("/cover.jpg"), QByteArray("\xFF\xD8\xFF\xE0", 4));
    Vfs vfs(*backend_);
    const VfsData data = vfs.ReadHead(Host(work_ + QStringLiteral("/cover.jpg")), 3);
    QVERIFY(!data.error.has_value());
    QCOMPARE(data.bytes, QByteArray("\xFF\xD8\xFF", 3));
    QCOMPARE(backend_->GetHeadReadCount(work_ + QStringLiteral("/cover.jpg")), 1);
    QCOMPARE(backend_->GetReadCount(work_ + QStringLiteral("/cover.jpg")), 0);
}

void TestVfs::readHead_insideArchiveWithoutArchiveBackend_isUnsupported()
{
    Vfs vfs(*backend_);
    const VfsPath path{work_ + QStringLiteral("/第01卷.zip"), QStringLiteral("001.jpg")};
    const VfsData data = vfs.ReadHead(path, 100);
    QVERIFY(data.error.has_value());
    QCOMPARE(data.error->kind, VfsError::Kind::Unsupported);
    QCOMPARE(data.error->path, path);
}

void TestVfs::findCover_folderWithImages_isTheFirstImageInNaturalOrder()
{
    // 2.jpg before 10.jpg; neither the dates nor the sizes matter.
    backend_->AddFolder(QStringLiteral("D:/c/images"),
                        {{QStringLiteral("10.jpg"), NodeKind::Image, 100, 1},
                         {QStringLiteral("2.jpg"), NodeKind::Image, 900, 9},
                         {QStringLiteral("1.txt"), NodeKind::Other},
                         {QStringLiteral("0 extras"), NodeKind::Folder}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/images"))),
             std::optional(Host(QStringLiteral("D:/c/images/2.jpg"))));
    QCOMPARE(backend_->GetListCount(), 1);  // the subfolder is not looked into
}

// An image named cover or folder (docs/milestones/M29-search-covers-sort.md,
// 設計重點 3): cover first, then folder, then the first image.
void TestVfs::findCover_coverImage_isTakenFirst()
{
    backend_->AddFolder(QStringLiteral("D:/c/vol"),
                        {{QStringLiteral("001.jpg"), NodeKind::Image},
                         {QStringLiteral("002.jpg"), NodeKind::Image},
                         {QStringLiteral("cover.jpg"), NodeKind::Image}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/vol"))),
             std::optional(Host(QStringLiteral("D:/c/vol/cover.jpg"))));
}

void TestVfs::findCover_folderImage_isTakenFirst()
{
    backend_->AddFolder(QStringLiteral("D:/c/vol"),
                        {{QStringLiteral("001.jpg"), NodeKind::Image},
                         {QStringLiteral("folder.jpg"), NodeKind::Image}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/vol"))),
             std::optional(Host(QStringLiteral("D:/c/vol/folder.jpg"))));
}

void TestVfs::findCover_coverAndFolderImages_takesCover()
{
    backend_->AddFolder(QStringLiteral("D:/c/vol"),
                        {{QStringLiteral("001.jpg"), NodeKind::Image},
                         {QStringLiteral("folder.jpg"), NodeKind::Image},
                         {QStringLiteral("cover.png"), NodeKind::Image}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/vol"))),
             std::optional(Host(QStringLiteral("D:/c/vol/cover.png"))));
}

void TestVfs::findCover_coverNames_inAnyCaseAndExtension()
{
    backend_->AddFolder(QStringLiteral("D:/c/a"),
                        {{QStringLiteral("001.jpg"), NodeKind::Image},
                         {QStringLiteral("Cover.WEBP"), NodeKind::Image}});
    backend_->AddFolder(QStringLiteral("D:/c/b"),
                        {{QStringLiteral("001.jpg"), NodeKind::Image},
                         {QStringLiteral("FOLDER.avif"), NodeKind::Image}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/a"))),
             std::optional(Host(QStringLiteral("D:/c/a/Cover.WEBP"))));
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/b"))),
             std::optional(Host(QStringLiteral("D:/c/b/FOLDER.avif"))));
}

void TestVfs::holdsImages_imagesOfItsOwn_notTheCoversNorBelow()
{
    backend_->AddFolder(QStringLiteral("D:/h/own"), {{QStringLiteral("cover.jpg")},
                                                     {QStringLiteral("notes.txt"), NodeKind::Other},
                                                     {QStringLiteral("001.png")}});
    backend_->AddFolder(QStringLiteral("D:/h/covers"),
                        {{QStringLiteral("Cover.WEBP")}, {QStringLiteral("FOLDER.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/h/below"),
                        {{QStringLiteral("v1"), NodeKind::Folder},
                         {QStringLiteral("v2.zip"), NodeKind::Archive},
                         {QStringLiteral("001.txt"), NodeKind::Other}});
    backend_->AddFolder(QStringLiteral("D:/h/below/v1"), {{QStringLiteral("001.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/h/hidden"),
                        {{QStringLiteral("001.jpg"), NodeKind::Image, 0, 1, true}});
    backend_->AddFolder(QStringLiteral("D:/h/named"),
                        {{QStringLiteral("covers.jpg")}, {QStringLiteral("folder 1.jpg")}});
    Vfs vfs(*backend_, *archives_);
    QCOMPARE(vfs.HoldsImages(Host(QStringLiteral("D:/h/own"))), std::optional(true));
    QCOMPARE(vfs.HoldsImages(Host(QStringLiteral("D:/h/covers"))), std::optional(false));
    QCOMPARE(vfs.HoldsImages(Host(QStringLiteral("D:/h/below"))), std::optional(false));
    // Listed, as viewer.show_hidden_items lists them: counted.
    QCOMPARE(vfs.HoldsImages(Host(QStringLiteral("D:/h/hidden"))), std::optional(true));
    // Only the names cover and folder are the covers'.
    QCOMPARE(vfs.HoldsImages(Host(QStringLiteral("D:/h/named"))), std::optional(true));
    QCOMPARE(backend_->GetNamesListCount(), 5);  // names only; v1 not listed
}

void TestVfs::holdsImages_cannotBeListed_false()
{
    backend_->SetError(QStringLiteral("D:/h/denied"), VfsError::Kind::AccessDenied);
    Vfs vfs(*backend_);
    QCOMPARE(vfs.HoldsImages(Host(QStringLiteral("D:/h/denied"))), std::optional(false));
}

void TestVfs::holdsImages_stopped_nothing()
{
    backend_->AddFolder(QStringLiteral("D:/h/slow"), {{QStringLiteral("001.jpg")}});
    backend_->Block(QStringLiteral("D:/h/slow"));
    Vfs vfs(*backend_);
    QCOMPARE(vfs.HoldsImages(Host(QStringLiteral("D:/h/slow")), [] { return true; }), std::nullopt);
    backend_->Unblock(QStringLiteral("D:/h/slow"));
}

void TestVfs::findCover_severalCoverImages_takesTheFirstByName()
{
    backend_->AddFolder(QStringLiteral("D:/c/vol"), {{QStringLiteral("cover.png"), NodeKind::Image},
                                                     {QStringLiteral("cover.jpg"), NodeKind::Image},
                                                     {QStringLiteral("001.jpg"), NodeKind::Image}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/vol"))),
             std::optional(Host(QStringLiteral("D:/c/vol/cover.jpg"))));
}

void TestVfs::findCover_namesOnlyLikeCover_areNotCovers()
{
    // Only the whole name before the extension counts.
    backend_->AddFolder(QStringLiteral("D:/c/vol"),
                        {{QStringLiteral("cover 2.jpg"), NodeKind::Image},
                         {QStringLiteral("covers.jpg"), NodeKind::Image},
                         {QStringLiteral("back cover.jpg"), NodeKind::Image},
                         {QStringLiteral("cover.final.jpg"), NodeKind::Image},
                         {QStringLiteral("folder2.jpg"), NodeKind::Image},
                         {QStringLiteral("001.jpg"), NodeKind::Image},
                         {QStringLiteral("cover.txt"), NodeKind::Other}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/vol"))),
             std::optional(Host(QStringLiteral("D:/c/vol/001.jpg"))));
}

void TestVfs::findCover_coverImageALevelDown_isTakenThere()
{
    backend_->AddFolder(
        QStringLiteral("D:/c/series"),
        {{QStringLiteral("Vol 1"), NodeKind::Folder}, {QStringLiteral("Vol 2"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/series/Vol 1"),
                        {{QStringLiteral("001.jpg"), NodeKind::Image},
                         {QStringLiteral("folder.jpg"), NodeKind::Image}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/series"))),
             std::optional(Host(QStringLiteral("D:/c/series/Vol 1/folder.jpg"))));
}

void TestVfs::findCover_folderNamedCover_isNotACover()
{
    // Images only: a folder named cover is a folder like the others.
    backend_->AddFolder(QStringLiteral("D:/c/vol"), {{QStringLiteral("cover"), NodeKind::Folder},
                                                     {QStringLiteral("001.jpg"), NodeKind::Image}});
    backend_->AddFolder(QStringLiteral("D:/c/vol/cover"),
                        {{QStringLiteral("a.jpg"), NodeKind::Image}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/vol"))),
             std::optional(Host(QStringLiteral("D:/c/vol/001.jpg"))));
}

// viewer.sort.natural off: the first image character by character (docs/
// milestones/M29-search-covers-sort.md, 設計重點 5.3).
void TestVfs::findCover_numbersNotByValue_isTheFirstCharacterByCharacter()
{
    backend_->AddFolder(
        QStringLiteral("D:/c/images"),
        {{QStringLiteral("2.jpg"), NodeKind::Image}, {QStringLiteral("10.jpg"), NodeKind::Image}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/images")), nullptr, {}, nullptr, false),
             std::optional(Host(QStringLiteral("D:/c/images/10.jpg"))));
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/images"))),
             std::optional(Host(QStringLiteral("D:/c/images/2.jpg"))));
}

// Hidden items listed (viewer.show_hidden_items) do not count (docs/
// milestones/M29-search-covers-sort.md, 設計重點 3.4): the covers are the
// same whether they are shown or not.
void TestVfs::findCover_hiddenItems_areNotCovers()
{
    backend_->AddFolder(QStringLiteral("D:/c/vol"),
                        {{QStringLiteral("cover.jpg"), NodeKind::Image, 0, 1, true},
                         {QStringLiteral("002.jpg"), NodeKind::Image},
                         {QStringLiteral("001.jpg"), NodeKind::Image, 0, 1, true}});
    backend_->AddFolder(QStringLiteral("D:/c/series"),
                        {{QStringLiteral(".extras"), NodeKind::Folder, 0, 1, true},
                         {QStringLiteral("Vol 1"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/series/.extras"),
                        {{QStringLiteral("a.jpg"), NodeKind::Image}});
    backend_->AddFolder(QStringLiteral("D:/c/series/Vol 1"),
                        {{QStringLiteral("001.jpg"), NodeKind::Image}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/vol"))),
             std::optional(Host(QStringLiteral("D:/c/vol/002.jpg"))));
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/series"))),
             std::optional(Host(QStringLiteral("D:/c/series/Vol 1/001.jpg"))));
}

void TestVfs::findCover_noImagesHere_searchesTheFirstSubfolderTwoLevelsDown()
{
    backend_->AddFolder(QStringLiteral("D:/c/series"),
                        {{QStringLiteral("Vol 10"), NodeKind::Folder},
                         {QStringLiteral("Vol 2"), NodeKind::Folder},
                         {QStringLiteral("notes.txt"), NodeKind::Other}});
    backend_->AddFolder(QStringLiteral("D:/c/series/Vol 2"),
                        {{QStringLiteral("Chapter 1"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/series/Vol 2/Chapter 1"),
                        {{QStringLiteral("002.png"), NodeKind::Image},
                         {QStringLiteral("001.png"), NodeKind::Image}});
    backend_->AddFolder(QStringLiteral("D:/c/series/Vol 10"),
                        {{QStringLiteral("001.jpg"), NodeKind::Image}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/series"))),
             std::optional(Host(QStringLiteral("D:/c/series/Vol 2/Chapter 1/001.png"))));
}

void TestVfs::findCover_imagesThreeLevelsDown_isNotFound()
{
    backend_->AddFolder(QStringLiteral("D:/c/far"), {{QStringLiteral("1"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/far/1"), {{QStringLiteral("2"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/far/1/2"), {{QStringLiteral("3"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/far/1/2/3"),
                        {{QStringLiteral("001.jpg"), NodeKind::Image}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/far"))), std::optional<VfsPath>());
    QCOMPARE(backend_->GetListCount(), 3);  // the folder and two levels below it
}

void TestVfs::findCover_firstSubfolderHasNone_doesNotTryTheNext()
{
    backend_->AddFolder(QStringLiteral("D:/c/first"), {{QStringLiteral("a"), NodeKind::Folder},
                                                       {QStringLiteral("b"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/first/a"), {});
    backend_->AddFolder(QStringLiteral("D:/c/first/b"),
                        {{QStringLiteral("001.jpg"), NodeKind::Image}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/first"))), std::optional<VfsPath>());
}

void TestVfs::findCover_noImages_isNotFound()
{
    backend_->AddFolder(QStringLiteral("D:/c/text"),
                        {{QStringLiteral("notes.txt"), NodeKind::Other}});
    backend_->AddFolder(QStringLiteral("D:/c/empty"), {});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/text"))), std::optional<VfsPath>());
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/empty"))), std::optional<VfsPath>());
}

void TestVfs::findCover_archivesOnly_isNotFound()
{
    // Covers from archives come with reading archives (M9).
    backend_->AddFolder(QStringLiteral("D:/c/volumes"),
                        {{QStringLiteral("v1.zip"), NodeKind::Archive},
                         {QStringLiteral("v2.cbz"), NodeKind::Archive}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/volumes"))), std::optional<VfsPath>());
    QCOMPARE(backend_->GetListCount(), 1);
}

void TestVfs::findCover_listingFails_isNotFound()
{
    backend_->AddFolder(QStringLiteral("D:/c/locked"),
                        {{QStringLiteral("inside"), NodeKind::Folder}});
    backend_->SetError(QStringLiteral("D:/c/locked/inside"), VfsError::Kind::AccessDenied);
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/locked"))), std::optional<VfsPath>());
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/missing"))), std::optional<VfsPath>());
}

void TestVfs::findCover_insideArchive_isNotFound()
{
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(VfsPath{QStringLiteral("D:/c/a.zip"), QStringLiteral("chapter 1")}),
             std::optional<VfsPath>());
    QCOMPARE(backend_->GetListCount(), 0);
}

void TestVfs::findCover_folder_listsNamesOnly()
{
    // Without each item's size and date (M20-R3, docs/milestones/
    // M21-post-1.0-fixes.md): 10,000 items on WSL's /mnt/c took 13.6 s with
    // them, 0.04 s without.
    backend_->AddFolder(QStringLiteral("D:/c/images"),
                        {{QStringLiteral("1.jpg"), NodeKind::Image, 100, 1}});
    Vfs vfs(*backend_);
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/images"))),
             std::optional(Host(QStringLiteral("D:/c/images/1.jpg"))));
    QCOMPARE(backend_->GetListCount(), 1);
    QCOMPARE(backend_->GetNamesListCount(), 1);
}

void TestVfs::findCover_stopRequested_isNotFoundWithoutError()
{
    // The job it is for was cancelled: no cover, and no reason either (the
    // folder is fine).
    backend_->AddFolder(QStringLiteral("D:/c/images"),
                        {{QStringLiteral("1.jpg"), NodeKind::Image, 100, 1}});
    Vfs vfs(*backend_);
    std::optional<VfsError> error;
    QCOMPARE(vfs.FindCover(Host(QStringLiteral("D:/c/images")), &error, [] { return true; }),
             std::optional<VfsPath>());
    QVERIFY(!error.has_value());
}

void TestVfs::list_archive_goesToTheArchiveBackend()
{
    const QString zip = work_ + QStringLiteral("/第01卷.zip");
    archives_->AddArchiveFolder(Host(zip), {{QStringLiteral("002.jpg")},
                                            {QStringLiteral("第1話"), NodeKind::Folder},
                                            {QStringLiteral("001.jpg")}});
    Vfs vfs(*backend_, *archives_);
    const VfsListing listing = vfs.List(Host(zip));
    QVERIFY(!listing.error);
    QCOMPARE(Names(listing.nodes), (QStringList{QStringLiteral("第1話"), QStringLiteral("001.jpg"),
                                                QStringLiteral("002.jpg")}));
    QCOMPARE(listing.nodes.first().path, (VfsPath{zip, QStringLiteral("第1話")}));
    QCOMPARE(backend_->GetListCount(), 0);
}

void TestVfs::list_insideArchive_goesToTheArchiveBackend()
{
    const VfsPath chapter{work_ + QStringLiteral("/第01卷.zip"), QStringLiteral("第1話")};
    archives_->AddArchiveFolder(chapter, {{QStringLiteral("001.jpg")}});
    Vfs vfs(*backend_, *archives_);
    const VfsListing listing = vfs.List(chapter);
    QVERIFY(!listing.error);
    QCOMPARE(listing.nodes.first().path, (VfsPath{chapter.host, QStringLiteral("第1話/001.jpg")}));
}

void TestVfs::list_folderNamedLikeAnArchive_isAFolder()
{
    const QString folder = QStringLiteral("D:/漫畫/not really.zip");
    archives_->SetError(Host(folder), VfsError::Kind::NotAFile);
    backend_->AddFolder(folder, {{QStringLiteral("001.jpg")}});
    Vfs vfs(*backend_, *archives_);
    const VfsListing listing = vfs.List(Host(folder));
    QVERIFY(!listing.error);
    QCOMPARE(Names(listing.nodes), QStringList{QStringLiteral("001.jpg")});
}

void TestVfs::list_brokenArchive_givesTheReason()
{
    const QString zip = work_ + QStringLiteral("/第02卷.zip");
    archives_->SetError(Host(zip), VfsError::Kind::Corrupt);
    Vfs vfs(*backend_, *archives_);
    const VfsListing listing = vfs.List(Host(zip));
    QVERIFY(listing.error);
    QCOMPARE(listing.error->kind, VfsError::Kind::Corrupt);
}

void TestVfs::read_insideArchive_goesToTheArchiveBackend()
{
    const VfsPath page{work_ + QStringLiteral("/第01卷.zip"), QStringLiteral("001.jpg")};
    archives_->AddFile(page, "page");
    Vfs vfs(*backend_, *archives_);
    const VfsData data = vfs.Read(page, 100);
    QVERIFY(!data.error);
    QCOMPARE(data.bytes, QByteArray("page"));
}

void TestVfs::readHead_insideArchive_goesToTheArchiveBackend()
{
    const VfsPath page{work_ + QStringLiteral("/第01卷.zip"), QStringLiteral("001.jpg")};
    archives_->AddFile(page, "page");
    Vfs vfs(*backend_, *archives_);
    const VfsData data = vfs.ReadHead(page, 2);
    QVERIFY(!data.error);
    QCOMPARE(data.bytes, QByteArray("pa"));
    QCOMPARE(archives_->GetHeadReadCount(page), 1);
}

void TestVfs::parse_pathInsideArchive_findsTheArchive()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString zip = dir.path() + QStringLiteral("/第01卷.zip");
    QFile file(zip);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    const Vfs vfs(*backend_, *archives_);
    QCOMPARE(vfs.Parse(QDir::toNativeSeparators(zip + QStringLiteral("/第1話/001.jpg"))),
             std::optional(VfsPath{zip, QStringLiteral("第1話/001.jpg")}));
    QCOMPARE(vfs.Parse(zip), std::optional(Host(zip)));
    // No archive along the way: kept as it is, to fail when listed.
    const QString missing = dir.path() + QStringLiteral("/missing.zip/001.jpg");
    QCOMPARE(vfs.Parse(missing), std::optional(Host(missing)));
}

void TestVfs::parse_withoutArchiveBackend_keepsThePath()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString zip = dir.path() + QStringLiteral("/a.zip");
    QFile file(zip);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    const Vfs vfs(*backend_);
    QCOMPARE(vfs.Parse(zip + QStringLiteral("/001.jpg")),
             std::optional(Host(zip + QStringLiteral("/001.jpg"))));
}

void TestVfs::parseTyped_relativeInsideArchive_isFromTheFolderThere()
{
    // Shown inside an archive (M14-10): from the folder there, and out of it.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString zip = dir.path() + QStringLiteral("/第01卷.zip");
    QFile file(zip);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    const Vfs vfs(*backend_, *archives_);
    const VfsPath shown{zip, QStringLiteral("第1話")};
    QCOMPARE(vfs.ParseTyped(QStringLiteral("002.jpg"), shown),
             std::optional(VfsPath{zip, QStringLiteral("第1話/002.jpg")}));
    QCOMPARE(vfs.ParseTyped(QStringLiteral("../第2話"), shown),
             std::optional(VfsPath{zip, QStringLiteral("第2話")}));
    QCOMPARE(vfs.ParseTyped(QStringLiteral(".."), shown), std::optional(Host(zip)));
    QCOMPARE(vfs.ParseTyped(QStringLiteral("../.."), shown), std::optional(Host(dir.path())));
    QCOMPARE(vfs.ParseTyped(QStringLiteral("第1話"), Host(zip)),
             std::optional(VfsPath{zip, QStringLiteral("第1話")}));
}

void TestVfs::nextSibling_insideArchive_isTheNextFolderThere()
{
    const QString zip = work_ + QStringLiteral("/第01卷.zip");
    archives_->AddArchiveFolder(Host(zip), {{QStringLiteral("第2話"), NodeKind::Folder},
                                            {QStringLiteral("第1話"), NodeKind::Folder}});
    Vfs vfs(*backend_, *archives_);
    QCOMPARE(vfs.NextSibling(VfsPath{zip, QStringLiteral("第1話")}).folder,
             std::optional(VfsPath{zip, QStringLiteral("第2話")}));
    QCOMPARE(vfs.NextSibling(VfsPath{zip, QStringLiteral("第2話")}).folder, std::nullopt);
}

void TestVfs::findCover_archive_isItsFirstImage()
{
    const QString zip = work_ + QStringLiteral("/第01卷.zip");
    archives_->AddArchiveFolder(Host(zip), {{QStringLiteral("10.jpg")},
                                            {QStringLiteral("2.jpg")},
                                            {QStringLiteral("notes.txt"), NodeKind::Other}});
    Vfs vfs(*backend_, *archives_);
    QCOMPARE(vfs.FindCover(Host(zip)), std::optional(VfsPath{zip, QStringLiteral("2.jpg")}));
}

void TestVfs::findCover_coverImageInAnArchive_isTakenFirst()
{
    const QString zip = work_ + QStringLiteral("/第01卷.zip");
    archives_->AddArchiveFolder(
        Host(zip),
        {{QStringLiteral("001.jpg")}, {QStringLiteral("002.jpg")}, {QStringLiteral("Cover.jpg")}});
    Vfs vfs(*backend_, *archives_);
    QCOMPARE(vfs.FindCover(Host(zip)), std::optional(VfsPath{zip, QStringLiteral("Cover.jpg")}));
}

void TestVfs::findCover_archiveWithOneFolder_looksInside()
{
    // An archive of a whole folder: its pages are one level down.
    const QString zip = work_ + QStringLiteral("/第01卷.zip");
    archives_->AddArchiveFolder(Host(zip), {{QStringLiteral("作品A 第01巻"), NodeKind::Folder}});
    archives_->AddArchiveFolder(VfsPath{zip, QStringLiteral("作品A 第01巻")},
                                {{QStringLiteral("001.jpg")}});
    Vfs vfs(*backend_, *archives_);
    QCOMPARE(vfs.FindCover(Host(zip)),
             std::optional(VfsPath{zip, QStringLiteral("作品A 第01巻/001.jpg")}));
}

void TestVfs::findCover_folderWithArchivesOnly_isTheFirstArchivesCover()
{
    const QString series = QStringLiteral("D:/c/作品F");
    backend_->AddFolder(series, {{QStringLiteral("第02卷.zip"), NodeKind::Archive},
                                 {QStringLiteral("第01卷.zip"), NodeKind::Archive}});
    archives_->AddArchiveFolder(Host(series + QStringLiteral("/第01卷.zip")),
                                {{QStringLiteral("001.jpg")}});
    archives_->AddArchiveFolder(Host(series + QStringLiteral("/第02卷.zip")),
                                {{QStringLiteral("001.jpg")}});
    Vfs vfs(*backend_, *archives_);
    QCOMPARE(
        vfs.FindCover(Host(series)),
        std::optional(VfsPath{series + QStringLiteral("/第01卷.zip"), QStringLiteral("001.jpg")}));
}

void TestVfs::findCover_foldersAndArchives_takesTheFirstByName()
{
    const QString series = QStringLiteral("D:/c/作品G");
    backend_->AddFolder(series, {{QStringLiteral("b"), NodeKind::Folder},
                                 {QStringLiteral("a.zip"), NodeKind::Archive}});
    backend_->AddFolder(series + QStringLiteral("/b"), {{QStringLiteral("001.jpg")}});
    archives_->AddArchiveFolder(Host(series + QStringLiteral("/a.zip")),
                                {{QStringLiteral("001.jpg")}});
    Vfs vfs(*backend_, *archives_);
    QCOMPARE(vfs.FindCover(Host(series)),
             std::optional(VfsPath{series + QStringLiteral("/a.zip"), QStringLiteral("001.jpg")}));
}

void TestVfs::findCover_containerCannotBeListed_givesTheReason()
{
    const QString zip = work_ + QStringLiteral("/第02卷.zip");
    archives_->SetError(Host(zip), VfsError::Kind::Corrupt);
    Vfs vfs(*backend_, *archives_);
    std::optional<VfsError> error;
    QCOMPARE(vfs.FindCover(Host(zip), &error), std::optional<VfsPath>());
    QVERIFY(error);
    QCOMPARE(error->kind, VfsError::Kind::Corrupt);
    QCOMPARE(error->path, Host(zip));

    // A folder lower down that cannot be listed: no cover, and no reason.
    const QString series = QStringLiteral("D:/c/作品I");
    backend_->AddFolder(series, {{QStringLiteral("第02卷.zip"), NodeKind::Archive}});
    error.reset();
    QCOMPARE(vfs.FindCover(Host(series), &error), std::optional<VfsPath>());
    QVERIFY(!error);
}

void TestVfs::findCover_archiveCountsAsALevel()
{
    // folder -> archive -> folder -> image: two levels down, found; one more
    // folder in the archive and it is too deep.
    const QString series = QStringLiteral("D:/c/作品H");
    const QString zip = series + QStringLiteral("/第01卷.zip");
    backend_->AddFolder(series, {{QStringLiteral("第01卷.zip"), NodeKind::Archive}});
    archives_->AddArchiveFolder(Host(zip), {{QStringLiteral("a"), NodeKind::Folder}});
    archives_->AddArchiveFolder(VfsPath{zip, QStringLiteral("a")}, {{QStringLiteral("001.jpg")}});
    Vfs vfs(*backend_, *archives_);
    QCOMPARE(vfs.FindCover(Host(series)), std::optional(VfsPath{zip, QStringLiteral("a/001.jpg")}));

    archives_->AddArchiveFolder(VfsPath{zip, QStringLiteral("a")},
                                {{QStringLiteral("b"), NodeKind::Folder}});
    archives_->AddArchiveFolder(VfsPath{zip, QStringLiteral("a/b")}, {{QStringLiteral("001.jpg")}});
    QCOMPARE(vfs.FindCover(Host(series)), std::optional<VfsPath>());
}

void TestVfs::isOnlyInTheCloud_fileInTheCloud_isTrue()
{
    const QString image = work_ + QStringLiteral("/cover.jpg");
    backend_->SetOnlyInTheCloud(image);
    Vfs vfs(*backend_, *archives_);
    QVERIFY(vfs.IsOnlyInTheCloud(Host(image)));
}

void TestVfs::isOnlyInTheCloud_insideAnArchiveInTheCloud_isTrue()
{
    // Reading an image inside it opens the archive: the file on the file
    // system that the cloud service has.
    const QString archive = work_ + QStringLiteral("/第01卷.zip");
    backend_->SetOnlyInTheCloud(archive);
    Vfs vfs(*backend_, *archives_);
    QVERIFY(vfs.IsOnlyInTheCloud(VfsPath{archive, QStringLiteral("001.jpg")}));
    QVERIFY(vfs.IsOnlyInTheCloud(Host(archive)));
}

void TestVfs::isOnlyInTheCloud_localFile_isFalse()
{
    backend_->SetOnlyInTheCloud(work_ + QStringLiteral("/第01卷.zip"));
    Vfs vfs(*backend_, *archives_);
    QVERIFY(!vfs.IsOnlyInTheCloud(Host(work_ + QStringLiteral("/cover.jpg"))));
    QVERIFY(!vfs.IsOnlyInTheCloud(
        VfsPath{work_ + QStringLiteral("/第02卷.zip"), QStringLiteral("001.jpg")}));
}

void TestVfs::findCover_firstArchiveOnlyInTheCloud_isNotOpened()
{
    // Opening it would download it all (docs/milestones/
    // M25-fixes-and-release.md): no cover, no error, and the caller told why.
    const QString series = QStringLiteral("D:/c/作品H");
    backend_->AddFolder(series, {{QStringLiteral("第02卷.zip"), NodeKind::Archive},
                                 {QStringLiteral("第01卷.zip"), NodeKind::Archive}});
    archives_->AddArchiveFolder(Host(series + QStringLiteral("/第01卷.zip")),
                                {{QStringLiteral("001.jpg")}});
    backend_->SetOnlyInTheCloud(series + QStringLiteral("/第01卷.zip"));
    Vfs vfs(*backend_, *archives_);
    std::optional<VfsError> error;
    bool in_the_cloud = false;
    QCOMPARE(vfs.FindCover(Host(series), &error, {}, &in_the_cloud), std::nullopt);
    QVERIFY(in_the_cloud);
    QVERIFY(!error);
    QCOMPARE(archives_->GetListCount(), 0);
}

void TestVfs::findCover_archiveHeldOff_saysSo()
{
    // A file operation holds the archive the cover is in (docs/milestones/
    // M25-fixes-and-release.md, M24-R5): Busy, a level down too, for the cover
    // to be looked for again once it is done, not "no cover".
    const QString series = QStringLiteral("D:/c/作品I");
    backend_->AddFolder(series, {{QStringLiteral("第01卷.zip"), NodeKind::Archive}});
    archives_->SetError(Host(series + QStringLiteral("/第01卷.zip")), VfsError::Kind::Busy);
    Vfs vfs(*backend_, *archives_);
    std::optional<VfsError> error;
    QCOMPARE(vfs.FindCover(Host(series), &error), std::nullopt);
    QVERIFY(error);
    QCOMPARE(error->kind, VfsError::Kind::Busy);
}

void TestVfs::parse_nameEndingWithAnIdeographicSpace_isKept()
{
    // From File Explorer, a drop, the open dialog, the last location (docs/
    // milestones/M31-bug-fixes.md): the path as given, its full-width space
    // at the end too.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.path() + QStringLiteral("/第1卷\u3000");
    QVERIFY(QDir().mkpath(folder));
    const Vfs vfs(*backend_);
    QCOMPARE(vfs.Parse(QDir::toNativeSeparators(folder)), std::optional(Host(folder)));
}

void TestVfs::parseTyped_nameEndingWithAnIdeographicSpace_isThatFolder()
{
    // Typed as it is: that folder, not the one without the space.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.path() + QStringLiteral("/第1卷\u3000");
    QVERIFY(QDir().mkpath(folder));
    QVERIFY(QDir().mkpath(dir.path() + QStringLiteral("/第1卷")));
    const Vfs vfs(*backend_);
    QCOMPARE(vfs.ParseTyped(QDir::toNativeSeparators(folder), Host(dir.path())),
             std::optional(Host(folder)));
}

void TestVfs::parseTyped_spacesAroundAMissingPath_areDropped()
{
    // Pasted with spaces around it: not there as typed, then without them,
    // as before (docs/milestones/M31-bug-fixes.md).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString folder = dir.path() + QStringLiteral("/漫畫");
    QVERIFY(QDir().mkpath(folder));
    const Vfs vfs(*backend_);
    QCOMPARE(vfs.ParseTyped(QStringLiteral("  %1 \t").arg(QDir::toNativeSeparators(folder)),
                            Host(dir.path())),
             std::optional(Host(folder)));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestVfs)
#include "test_Vfs.moc"
