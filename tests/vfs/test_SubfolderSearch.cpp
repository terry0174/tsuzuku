#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "FakeBackend.h"
#include "core/NameFilter.h"
#include "vfs/FileSystemBackend.h"
#include "vfs/SubfolderSearch.h"

namespace tsuzuku {

namespace {

// The names of the items found, in the order found.
QStringList Names(const SubfolderSearch& search)
{
    QStringList names;
    for (const SubfolderSearch::Item& item : search.GetItems()) {
        names << item.name;
    }
    return names;
}

// The items in the order of the results: "name" for those in the root,
// "name in folder" for the others.
QStringList Ordered(const SubfolderSearch& search)
{
    QStringList names;
    for (const int index : search.GetOrder()) {
        const SubfolderSearch::Item& item = search.GetItems().at(index);
        const QString& folder = search.GetFolders().at(item.folder).relative;
        names << (folder.isEmpty() ? item.name : QStringLiteral("%1 in %2").arg(item.name, folder));
    }
    return names;
}

QStringList Relatives(const SubfolderSearch& search)
{
    QStringList relatives;
    for (const SubfolderSearch::Folder& folder : search.GetFolders()) {
        relatives << folder.relative;
    }
    return relatives;
}

// The folders in the order of their tree.
QStringList FolderOrder(const SubfolderSearch& search)
{
    QStringList relatives;
    for (const int index : search.GetFolderOrder()) {
        relatives << search.GetFolders().at(index).relative;
    }
    return relatives;
}

// The path of the item called name (the first found, not removed since).
VfsPath PathOf(const SubfolderSearch& search, const QString& name)
{
    for (const SubfolderSearch::Item& item : search.GetItems()) {
        if (item.name == name && !item.removed) {
            return SubfolderSearch::PathOf(search.GetFolders().at(item.folder), name);
        }
    }
    return {};
}

VfsPath Host(const QString& path)
{
    return VfsPath{path, QString()};
}

// Whether the folder walked at relative holds images of its own
// (GetHoldsImages()); nothing, also when not walked.
std::optional<bool> HoldsImages(const SubfolderSearch& search, const QString& relative)
{
    for (int folder = 0; folder < int(search.GetFolders().size()); ++folder) {
        if (search.GetFolders().at(folder).relative == relative &&
            !search.GetFolders().at(folder).removed) {
            return search.GetHoldsImages().at(folder);
        }
    }
    return std::nullopt;
}

// The item called name, the first found.
const SubfolderSearch::Item* ItemOf(const SubfolderSearch& search, const QString& name)
{
    for (const SubfolderSearch::Item& item : search.GetItems()) {
        if (item.name == name && !item.removed) {
            return &item;
        }
    }
    return nullptr;
}

}  // namespace

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.3.
class TestSubfolderSearch : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void start_levels_shallowLevelsFirstDownToThem();
    void start_levelsZero_theRootsItemsOnly();
    void start_folders_relativeToTheRootWithTheirPaths();
    void start_archive_isAnItemNotEntered();
    void start_rootIsAnArchive_walksInsideIt();
    void start_maxItems_stopsWithThatManyPartial();
    void start_subfolderCannotBeListed_isSkipped();
    void start_items_haveTheirNamesNormalized();
    void stop_whileWalking_nothingMoreArrives();
    void start_again_dropsTheWalkBefore();
    void start_folderLinkOnTheDisk_isNotFollowed();
    void start_folders_knowTheirParentsAndItems();
    void order_byName_foldersFirstThenNamesThenTheTreesOrder();
    void order_descending_reversesTheNamesFoldersStayInTheTree();
    void order_bySize_thenByNameThenFolder();
    void order_numbersByValueOff_digitsAsText();
    void setSort_afterTheWalk_ordersAgainInTheBackground();
    void setSort_whileWalking_ordersOnceWalked();
    void setSort_theSortThereIs_nothingToDo();
    void setSort_backWhileOrdering_keepsTheOrder();
    void clear_forgetsWhatWasFound();
    void found_inBatches_orderedWithThoseBefore();
    void relist_itemGone_droppedWithWhatWasFoundInIt();
    void relist_itemNew_foundAndItsFolderWalked();
    void relist_folderRenamed_theOldGoneTheNewWalked();
    void relist_sizeChanged_orderedAgain();
    void relist_whileWalking_onceWalked();
    void relist_folderNotWalked_nothingChanges();
    void relist_atTheLimit_theItemsStillThereKept();
    void relist_renamedAtTheLimit_theNewNameKept();
    void start_folders_knowWhetherTheyHoldImagesOfTheirOwn();
    void start_folderItems_knowTheFolderWalked();
    void start_stoppedAtTheLimit_theFoldersNotListedUnknown();
    void relist_imagesAddedOrRemoved_followsThem();
    void start_foldersAndArchivesOnly_keepsAndCountsThemOnly();
    void relist_foldersAndArchivesOnly_theNewOtherItemsNotKept();

private:
    // Adds D:/h: folders with images of their own, without (subfolders only,
    // the covers only, other files), and empty.
    void AddImageFolders();
    // Adds D:/s: the same name in several folders, in the tree's order root,
    // A, A/A2, B (B listed before A, as found).
    void AddSameNames();
    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<FakeBackend> archives_;
    std::unique_ptr<Vfs> vfs_;
};

void TestSubfolderSearch::init()
{
    backend_ = std::make_unique<FakeBackend>();
    archives_ = std::make_unique<FakeBackend>();
    vfs_ = std::make_unique<Vfs>(*backend_, *archives_);
    backend_->AddFolder(QStringLiteral("D:/lib"), {{QStringLiteral("top.jpg"), NodeKind::Image},
                                                   {QStringLiteral("B"), NodeKind::Folder},
                                                   {QStringLiteral("x.zip"), NodeKind::Archive},
                                                   {QStringLiteral("A"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/lib/A"), {{QStringLiteral("a.jpg"), NodeKind::Image},
                                                     {QStringLiteral("A1"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/lib/A/A1"),
                        {{QStringLiteral("deep.jpg"), NodeKind::Image}});
    backend_->AddFolder(QStringLiteral("D:/lib/B"), {{QStringLiteral("b.jpg"), NodeKind::Image}});
    archives_->AddArchiveFolder(VfsPath{QStringLiteral("D:/lib/x.zip"), QString()},
                                {{QStringLiteral("inside.jpg")}});
}

void TestSubfolderSearch::cleanup()
{
    vfs_.reset();
    archives_.reset();
    backend_.reset();
}

void TestSubfolderSearch::start_levels_shallowLevelsFirstDownToThem()
{
    // A level at a time, each folder in the sort order (folders and archives
    // first); the items of the levels down to the one given.
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 2, SortOptions{});
    QVERIFY(search.IsRunning());
    QVERIFY(finished.wait());
    QVERIFY(!search.IsRunning());
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.first().first().toBool(), false);  // every level walked
    QCOMPARE(Names(search),
             (QStringList{"A", "B", "x.zip", "top.jpg", "A1", "a.jpg", "b.jpg", "deep.jpg"}));

    SubfolderSearch shallow(*vfs_);
    QSignalSpy shallow_finished(&shallow, &SubfolderSearch::Finished);
    shallow.Start(Host(QStringLiteral("D:/lib")), 1, SortOptions{});
    QVERIFY(shallow_finished.wait());
    QCOMPARE(Names(shallow), (QStringList{"A", "B", "x.zip", "top.jpg", "A1", "a.jpg", "b.jpg"}));
}

void TestSubfolderSearch::start_levelsZero_theRootsItemsOnly()
{
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 0, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(Names(search), (QStringList{"A", "B", "x.zip", "top.jpg"}));
    QCOMPARE(Relatives(search), QStringList{QString()});
}

void TestSubfolderSearch::start_folders_relativeToTheRootWithTheirPaths()
{
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QVERIFY(finished.wait());
    // The folders listed, in the order they were found: the root first.
    QCOMPARE(Relatives(search), (QStringList{"", "A", "B", "A/A1"}));
    QCOMPARE(search.GetFolders().at(3).path, Host(QStringLiteral("D:/lib/A/A1")));
    QCOMPARE(PathOf(search, QStringLiteral("deep.jpg")),
             Host(QStringLiteral("D:/lib/A/A1/deep.jpg")));
    QCOMPARE(PathOf(search, QStringLiteral("top.jpg")), Host(QStringLiteral("D:/lib/top.jpg")));
    QCOMPARE(PathOf(search, QStringLiteral("x.zip")), Host(QStringLiteral("D:/lib/x.zip")));
}

void TestSubfolderSearch::start_archive_isAnItemNotEntered()
{
    // 待確認問題 3: an archive is matched by its name only.
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QVERIFY(Names(search).contains(QStringLiteral("x.zip")));
    QVERIFY(!Names(search).contains(QStringLiteral("inside.jpg")));
    QCOMPARE(archives_->GetListCount(), 0);
}

void TestSubfolderSearch::start_rootIsAnArchive_walksInsideIt()
{
    // The location in an archive (it is open): its folders walked.
    const QString zip = QStringLiteral("D:/vol.zip");
    archives_->AddArchiveFolder(
        VfsPath{zip, QString()},
        {{QStringLiteral("001.jpg")}, {QStringLiteral("ch1"), NodeKind::Folder}});
    archives_->AddArchiveFolder(VfsPath{zip, QStringLiteral("ch1")}, {{QStringLiteral("002.jpg")}});
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(VfsPath{zip, QString()}, 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(Names(search), (QStringList{"ch1", "001.jpg", "002.jpg"}));
    QCOMPARE(Relatives(search), (QStringList{"", "ch1"}));
    QVERIFY(search.GetFolders().at(0).in_archive);
    QCOMPARE(PathOf(search, QStringLiteral("001.jpg")), (VfsPath{zip, QStringLiteral("001.jpg")}));
    QCOMPARE(PathOf(search, QStringLiteral("002.jpg")),
             (VfsPath{zip, QStringLiteral("ch1/002.jpg")}));
}

void TestSubfolderSearch::start_maxItems_stopsWithThatManyPartial()
{
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.SetMaxItems(5);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(finished.first().first().toBool(), true);
    QVERIFY(search.IsPartial());
    QCOMPARE(Names(search), (QStringList{"A", "B", "x.zip", "top.jpg", "A1"}));
}

void TestSubfolderSearch::start_foldersAndArchivesOnly_keepsAndCountsThemOnly()
{
    // M29-10: for a search of folders and archives, the images and the other
    // files are not kept, and do not count toward the limit.
    SubfolderSearch all(*vfs_);
    QSignalSpy all_finished(&all, &SubfolderSearch::Finished);
    all.SetMaxItems(4);
    all.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QVERIFY(!all.IsContainersOnly());
    QVERIFY(all_finished.wait());
    QVERIFY(all.IsPartial());  // top.jpg the fourth: A1 not reached

    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.SetMaxItems(4);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{}, true);
    QVERIFY(search.IsContainersOnly());
    QVERIFY(finished.wait());
    QCOMPARE(finished.first().first().toBool(), false);  // the four there are
    QCOMPARE(Names(search), (QStringList{"A", "B", "x.zip", "A1"}));
    QCOMPARE(Relatives(search), (QStringList{"", "A", "B", "A/A1"}));
    // Whether the folders hold images of their own: from their whole
    // listings, as before.
    QCOMPARE(search.GetHoldsImages(), (QList<std::optional<bool>>{true, true, true, true}));
    search.Clear();
    QVERIFY(!search.IsContainersOnly());
}

void TestSubfolderSearch::start_subfolderCannotBeListed_isSkipped()
{
    backend_->SetError(QStringLiteral("D:/lib/A"), VfsError::Kind::AccessDenied);
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(finished.first().first().toBool(), false);
    QCOMPARE(Names(search), (QStringList{"A", "B", "x.zip", "top.jpg", "b.jpg"}));
}

void TestSubfolderSearch::start_items_haveTheirNamesNormalized()
{
    backend_->AddFolder(QStringLiteral("D:/wide"),
                        {{QStringLiteral("ＶＯＬ　２.jpg"), NodeKind::Image}});
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/wide")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(search.GetItems().size(), 1);
    QCOMPARE(search.GetItems().first().normalized_name,
             NameFilter::Normalize(QStringLiteral("ＶＯＬ　２.jpg")));
    QVERIFY(NameFilter(QStringLiteral("vol 2"))
                .MatchesNormalized(search.GetItems().first().normalized_name));
}

void TestSubfolderSearch::stop_whileWalking_nothingMoreArrives()
{
    backend_->Block(QStringLiteral("D:/lib/A"));
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QTRY_VERIFY(backend_->GetListCount() >= 1);  // the root: then A, which waits
    search.Stop();
    QVERIFY(!search.IsRunning());
    QVERIFY(search.IsStarted());  // what was found is kept
    QCOMPARE(search.GetRoot(), Host(QStringLiteral("D:/lib")));
    const qsizetype before = search.GetItems().size();
    backend_->Unblock(QStringLiteral("D:/lib/A"));
    search.WaitForBackground();
    QCoreApplication::processEvents();
    QCOMPARE(search.GetItems().size(), before);
    QCOMPARE(finished.count(), 0);
}

void TestSubfolderSearch::start_again_dropsTheWalkBefore()
{
    backend_->Block(QStringLiteral("D:/lib/A"));
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QTRY_VERIFY(backend_->GetListCount() >= 1);  // the root: then A, which waits
    search.Start(Host(QStringLiteral("D:/lib/B")), 5, SortOptions{});
    QVERIFY(finished.wait());
    backend_->Unblock(QStringLiteral("D:/lib/A"));
    search.WaitForBackground();
    QCoreApplication::processEvents();
    QCOMPARE(finished.count(), 1);
    QCOMPARE(Names(search), QStringList{QStringLiteral("b.jpg")});
}

void TestSubfolderSearch::start_folderLinkOnTheDisk_isNotFollowed()
{
    // A link to a folder could lead anywhere, even to one that holds it: an
    // item, not walked (a junction on Windows, a symbolic link elsewhere).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir().mkpath(dir.filePath(QStringLiteral("real"))));
    QFile file(dir.filePath(QStringLiteral("real/a.jpg")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    const QString link = dir.filePath(QStringLiteral("link"));
#ifdef Q_OS_WIN
    QCOMPARE(QProcess::execute(QStringLiteral("cmd.exe"),
                               {QStringLiteral("/c"), QStringLiteral("mklink"),
                                QStringLiteral("/J"), QDir::toNativeSeparators(link),
                                QDir::toNativeSeparators(dir.filePath(QStringLiteral("real")))}),
             0);
#else
    QVERIFY(QFile::link(dir.filePath(QStringLiteral("real")), link));
#endif
    FileSystemBackend file_system;
    Vfs vfs(file_system);
    SubfolderSearch search(vfs);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(dir.path()), 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(Relatives(search), (QStringList{"", "real"}));
    QCOMPARE(Names(search).count(QStringLiteral("a.jpg")), 1);
#ifdef Q_OS_WIN
    QDir().rmdir(link);  // the junction itself, not what it points to
#else
    QFile::remove(link);
#endif
}

void TestSubfolderSearch::AddSameNames()
{
    backend_->AddFolder(QStringLiteral("D:/s"), {{QStringLiteral("x.jpg")},
                                                 {QStringLiteral("B"), NodeKind::Folder},
                                                 {QStringLiteral("A"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/s/A"),
                        {{QStringLiteral("x.jpg")}, {QStringLiteral("A2"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/s/A/A2"), {{QStringLiteral("x.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/s/B"),
                        {{QStringLiteral("y.jpg")}, {QStringLiteral("x.jpg")}});
}

void TestSubfolderSearch::start_folders_knowTheirParentsAndItems()
{
    // The tree of the folders: each one's parent among them and its own item.
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(Relatives(search), (QStringList{"", "A", "B", "A/A1"}));
    const QList<SubfolderSearch::Folder>& folders = search.GetFolders();
    QCOMPARE(folders.at(0).parent, -1);
    QCOMPARE(folders.at(0).item, -1);
    QCOMPARE(folders.at(1).parent, 0);
    QCOMPARE(folders.at(2).parent, 0);
    QCOMPARE(folders.at(3).parent, 1);
    for (int folder = 1; folder < int(folders.size()); ++folder) {
        const SubfolderSearch::Item& item = search.GetItems().at(folders.at(folder).item);
        QCOMPARE(item.kind, NodeKind::Folder);
        QCOMPARE(SubfolderSearch::PathOf(folders.at(item.folder), item.name),
                 folders.at(folder).path);
    }
    QCOMPARE(FolderOrder(search), (QStringList{"", "A", "A/A1", "B"}));
}

void TestSubfolderSearch::order_byName_foldersFirstThenNamesThenTheTreesOrder()
{
    // 設計重點 2.4: folders and archives first; equal names by folder, in
    // the tree's order (A/A2 before B, though B was found first).
    AddSameNames();
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/s")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(Ordered(search), (QStringList{"A", "A2 in A", "B", "x.jpg", "x.jpg in A",
                                           "x.jpg in A/A2", "x.jpg in B", "y.jpg in B"}));
    QCOMPARE(FolderOrder(search), (QStringList{"", "A", "A/A2", "B"}));
    QCOMPARE(search.GetSort(), SortOptions{});
}

void TestSubfolderSearch::order_descending_reversesTheNamesFoldersStayInTheTree()
{
    // Descending: the names reversed, folders and archives still first; equal
    // names in the tree's order, which the folders' listings reverse.
    AddSameNames();
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/s")), 5, SortOptions{SortKey::Name, true});
    QVERIFY(finished.wait());
    QCOMPARE(Ordered(search), (QStringList{"B", "A2 in A", "A", "y.jpg in B", "x.jpg", "x.jpg in B",
                                           "x.jpg in A", "x.jpg in A/A2"}));
    QCOMPARE(FolderOrder(search), (QStringList{"", "B", "A", "A/A2"}));
}

void TestSubfolderSearch::order_bySize_thenByNameThenFolder()
{
    backend_->AddFolder(QStringLiteral("D:/z"),
                        {{QStringLiteral("big.jpg"), NodeKind::Image, 300},
                         {QStringLiteral("small.jpg"), NodeKind::Image, 100},
                         {QStringLiteral("F"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/z/F"),
                        {{QStringLiteral("mid.jpg"), NodeKind::Image, 200},
                         {QStringLiteral("small.jpg"), NodeKind::Image, 100},
                         {QStringLiteral("a.jpg"), NodeKind::Image, 100}});
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/z")), 5, SortOptions{SortKey::Size});
    QVERIFY(finished.wait());
    QCOMPARE(Ordered(search), (QStringList{"F", "a.jpg in F", "small.jpg", "small.jpg in F",
                                           "mid.jpg in F", "big.jpg"}));
}

void TestSubfolderSearch::order_numbersByValueOff_digitsAsText()
{
    // viewer.sort.natural (設計重點 5) orders the results too.
    backend_->AddFolder(QStringLiteral("D:/n"),
                        {{QStringLiteral("10.jpg")}, {QStringLiteral("2.jpg")}});
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/n")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(Ordered(search), (QStringList{"2.jpg", "10.jpg"}));
    search.Start(Host(QStringLiteral("D:/n")), 5, SortOptions{SortKey::Name, false, false});
    QVERIFY(finished.wait());
    QCOMPARE(Ordered(search), (QStringList{"10.jpg", "2.jpg"}));
}

void TestSubfolderSearch::setSort_afterTheWalk_ordersAgainInTheBackground()
{
    // 設計重點 2.7: another sort orders what was found, not walked again.
    AddSameNames();
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy ordered(&search, &SubfolderSearch::Ordered);
    search.Start(Host(QStringLiteral("D:/s")), 5, SortOptions{});
    QVERIFY(finished.wait());
    const int listed = backend_->GetListCount();
    const SortOptions descending{SortKey::Name, true};
    search.SetSort(descending);
    QCOMPARE(search.GetSort(), SortOptions{});  // until ordered
    QVERIFY(ordered.wait());
    QCOMPARE(search.GetSort(), descending);
    QCOMPARE(Ordered(search), (QStringList{"B", "A2 in A", "A", "y.jpg in B", "x.jpg", "x.jpg in B",
                                           "x.jpg in A", "x.jpg in A/A2"}));
    QCOMPARE(FolderOrder(search), (QStringList{"", "B", "A", "A/A2"}));
    QCOMPARE(backend_->GetListCount(), listed);
    QCOMPARE(finished.count(), 1);
}

void TestSubfolderSearch::setSort_whileWalking_ordersOnceWalked()
{
    AddSameNames();
    backend_->Block(QStringLiteral("D:/s/A"));
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy ordered(&search, &SubfolderSearch::Ordered);
    search.Start(Host(QStringLiteral("D:/s")), 5, SortOptions{});
    QTRY_VERIFY(backend_->GetListCount() >= 1);  // the root: then A, which waits
    const SortOptions descending{SortKey::Name, true};
    search.SetSort(descending);
    backend_->Unblock(QStringLiteral("D:/s/A"));
    QVERIFY(finished.wait());
    QVERIFY(ordered.count() == 1 || ordered.wait());
    QCOMPARE(search.GetSort(), descending);
    QCOMPARE(Ordered(search), (QStringList{"B", "A2 in A", "A", "y.jpg in B", "x.jpg", "x.jpg in B",
                                           "x.jpg in A", "x.jpg in A/A2"}));
}

void TestSubfolderSearch::setSort_theSortThereIs_nothingToDo()
{
    AddSameNames();
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy ordered(&search, &SubfolderSearch::Ordered);
    search.Start(Host(QStringLiteral("D:/s")), 5, SortOptions{});
    QVERIFY(finished.wait());
    search.SetSort(SortOptions{});
    search.WaitForBackground();
    QCoreApplication::processEvents();
    QCOMPARE(ordered.count(), 0);
}

void TestSubfolderSearch::setSort_backWhileOrdering_keepsTheOrder()
{
    // Set back before ordered: the order there is stays, nothing arrives.
    AddSameNames();
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy ordered(&search, &SubfolderSearch::Ordered);
    search.Start(Host(QStringLiteral("D:/s")), 5, SortOptions{});
    QVERIFY(finished.wait());
    const QList<int> order = search.GetOrder();
    search.SetSort(SortOptions{SortKey::Name, true});
    search.SetSort(SortOptions{});
    search.WaitForBackground();
    QCoreApplication::processEvents();
    QCOMPARE(ordered.count(), 0);
    QCOMPARE(search.GetSort(), SortOptions{});
    QCOMPARE(search.GetOrder(), order);
}

void TestSubfolderSearch::clear_forgetsWhatWasFound()
{
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.SetMaxItems(5);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QVERIFY(search.IsStarted());
    QVERIFY(search.IsPartial());
    search.Clear();
    QVERIFY(!search.IsStarted());
    QVERIFY(!search.IsPartial());
    QVERIFY(search.GetItems().isEmpty());
    QVERIFY(search.GetFolders().isEmpty());
    QVERIFY(search.GetOrder().isEmpty());
    QVERIFY(search.GetFolderOrder().isEmpty());
    QCOMPARE(search.GetRoot(), VfsPath());
}

void TestSubfolderSearch::found_inBatches_orderedWithThoseBefore()
{
    // A batch after every folder: each one's items ordered in among those
    // handed over before, as one batch would order them.
    AddSameNames();
    SubfolderSearch search(*vfs_);
    search.SetBatchInterval(0);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QList<QStringList> batches;
    connect(&search, &SubfolderSearch::Found, this,
            [&search, &batches] { batches << Ordered(search); });
    search.Start(Host(QStringLiteral("D:/s")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(batches.size(), 4);  // the root, A, B, A/A2
    QCOMPARE(batches.at(0), (QStringList{"A", "B", "x.jpg"}));
    QCOMPARE(batches.at(1), (QStringList{"A", "A2 in A", "B", "x.jpg", "x.jpg in A"}));
    QCOMPARE(batches.at(2),
             (QStringList{"A", "A2 in A", "B", "x.jpg", "x.jpg in A", "x.jpg in B", "y.jpg in B"}));
    QCOMPARE(batches.at(3), (QStringList{"A", "A2 in A", "B", "x.jpg", "x.jpg in A",
                                         "x.jpg in A/A2", "x.jpg in B", "y.jpg in B"}));
    QCOMPARE(FolderOrder(search), (QStringList{"", "A", "A/A2", "B"}));
}

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.7: what the
// program's file operations change, followed.
void TestSubfolderSearch::relist_itemGone_droppedWithWhatWasFoundInIt()
{
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy changed(&search, &SubfolderSearch::Changed);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(Ordered(search), (QStringList{"A", "A1 in A", "B", "x.zip", "a.jpg in A", "b.jpg in B",
                                           "deep.jpg in A/A1", "top.jpg"}));
    // A deleted.
    backend_->AddFolder(QStringLiteral("D:/lib"), {{QStringLiteral("top.jpg"), NodeKind::Image},
                                                   {QStringLiteral("B"), NodeKind::Folder},
                                                   {QStringLiteral("x.zip"), NodeKind::Archive}});
    search.Relist({QStringLiteral("D:/lib")});
    QVERIFY(changed.wait());
    QCOMPARE(Ordered(search), (QStringList{"B", "x.zip", "b.jpg in B", "top.jpg"}));
    QCOMPARE(FolderOrder(search), (QStringList{"", "B"}));
    QVERIFY(search.GetFolders().at(1).removed);  // A
    QVERIFY(search.GetFolders().at(3).removed);  // A/A1
    QCOMPARE(finished.count(), 1);
}

void TestSubfolderSearch::relist_itemNew_foundAndItsFolderWalked()
{
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy changed(&search, &SubfolderSearch::Changed);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QVERIFY(finished.wait());
    backend_->AddFolder(QStringLiteral("D:/lib/C"), {{QStringLiteral("c.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/lib"), {{QStringLiteral("top.jpg"), NodeKind::Image},
                                                   {QStringLiteral("B"), NodeKind::Folder},
                                                   {QStringLiteral("C"), NodeKind::Folder},
                                                   {QStringLiteral("x.zip"), NodeKind::Archive},
                                                   {QStringLiteral("A"), NodeKind::Folder}});
    const int listed = backend_->GetListCount();
    search.Relist({QStringLiteral("D:/lib")});
    QVERIFY(changed.wait());
    QCOMPARE(Ordered(search),
             (QStringList{"A", "A1 in A", "B", "C", "x.zip", "a.jpg in A", "b.jpg in B",
                          "c.jpg in C", "deep.jpg in A/A1", "top.jpg"}));
    QCOMPARE(FolderOrder(search), (QStringList{"", "A", "A/A1", "B", "C"}));
    QCOMPARE(backend_->GetListCount(), listed + 2);  // the folder, and C: not A or B again
}

void TestSubfolderSearch::relist_foldersAndArchivesOnly_theNewOtherItemsNotKept()
{
    // M29-10: listed again after a file operation, as walked.
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy changed(&search, &SubfolderSearch::Changed);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{}, true);
    QVERIFY(finished.wait());
    backend_->AddFolder(QStringLiteral("D:/lib/C"),
                        {{QStringLiteral("c.jpg")}, {QStringLiteral("C1"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/lib/C/C1"),
                        {{QStringLiteral("c1.txt"), NodeKind::Other}});
    backend_->AddFolder(QStringLiteral("D:/lib"), {{QStringLiteral("top.jpg"), NodeKind::Image},
                                                   {QStringLiteral("new.jpg"), NodeKind::Image},
                                                   {QStringLiteral("B"), NodeKind::Folder},
                                                   {QStringLiteral("C"), NodeKind::Folder},
                                                   {QStringLiteral("x.zip"), NodeKind::Archive},
                                                   {QStringLiteral("A"), NodeKind::Folder}});
    search.Relist({QStringLiteral("D:/lib")});
    QVERIFY(changed.wait());
    QCOMPARE(Ordered(search), (QStringList{"A", "A1 in A", "B", "C", "C1 in C", "x.zip"}));
    QCOMPARE(FolderOrder(search), (QStringList{"", "A", "A/A1", "B", "C", "C/C1"}));
}

void TestSubfolderSearch::relist_folderRenamed_theOldGoneTheNewWalked()
{
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy changed(&search, &SubfolderSearch::Changed);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QVERIFY(finished.wait());
    backend_->AddFolder(QStringLiteral("D:/lib/Z"), {{QStringLiteral("b.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/lib"), {{QStringLiteral("top.jpg"), NodeKind::Image},
                                                   {QStringLiteral("Z"), NodeKind::Folder},
                                                   {QStringLiteral("x.zip"), NodeKind::Archive},
                                                   {QStringLiteral("A"), NodeKind::Folder}});
    search.Relist({QStringLiteral("D:/lib")});
    QVERIFY(changed.wait());
    QCOMPARE(Ordered(search), (QStringList{"A", "A1 in A", "x.zip", "Z", "a.jpg in A", "b.jpg in Z",
                                           "deep.jpg in A/A1", "top.jpg"}));
    QCOMPARE(PathOf(search, QStringLiteral("b.jpg")), Host(QStringLiteral("D:/lib/Z/b.jpg")));
}

void TestSubfolderSearch::relist_sizeChanged_orderedAgain()
{
    // Replaced by a paste: what it is by changed, its place too.
    backend_->AddFolder(QStringLiteral("D:/z"), {{QStringLiteral("a.jpg"), NodeKind::Image, 100},
                                                 {QStringLiteral("b.jpg"), NodeKind::Image, 200}});
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy changed(&search, &SubfolderSearch::Changed);
    search.Start(Host(QStringLiteral("D:/z")), 5, SortOptions{SortKey::Size});
    QVERIFY(finished.wait());
    QCOMPARE(Ordered(search), (QStringList{"a.jpg", "b.jpg"}));
    backend_->AddFolder(QStringLiteral("D:/z"), {{QStringLiteral("a.jpg"), NodeKind::Image, 300},
                                                 {QStringLiteral("b.jpg"), NodeKind::Image, 200}});
    search.Relist({QStringLiteral("D:/z")});
    QVERIFY(changed.wait());
    QCOMPARE(Ordered(search), (QStringList{"b.jpg", "a.jpg"}));
    QCOMPARE(search.GetItems().size(), 2);  // the same items
}

void TestSubfolderSearch::relist_whileWalking_onceWalked()
{
    // A listed, then B waits; A changed meanwhile.
    backend_->Block(QStringLiteral("D:/lib/B"));
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy changed(&search, &SubfolderSearch::Changed);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QTRY_VERIFY(backend_->GetListCount() >= 2);
    backend_->AddFolder(QStringLiteral("D:/lib/A"), {{QStringLiteral("a.jpg"), NodeKind::Image},
                                                     {QStringLiteral("new.jpg"), NodeKind::Image},
                                                     {QStringLiteral("A1"), NodeKind::Folder}});
    search.Relist({QStringLiteral("D:/lib/A")});
    QVERIFY(search.IsRunning());
    QCOMPARE(changed.count(), 0);
    backend_->Unblock(QStringLiteral("D:/lib/B"));
    QVERIFY(finished.wait());
    QVERIFY(changed.count() == 1 || changed.wait());
    QVERIFY(Ordered(search).contains(QStringLiteral("new.jpg in A")));
}

void TestSubfolderSearch::relist_folderNotWalked_nothingChanges()
{
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy changed(&search, &SubfolderSearch::Changed);
    search.Start(Host(QStringLiteral("D:/lib")), 1, SortOptions{});
    QVERIFY(finished.wait());
    const QStringList before = Ordered(search);
    // Elsewhere, and below the levels walked (A/A1's items are not found).
    search.Relist({QStringLiteral("D:/elsewhere"), QStringLiteral("D:/lib/A/A1")});
    search.WaitForBackground();
    QCoreApplication::processEvents();
    QCOMPARE(changed.count(), 0);
    QCOMPARE(Ordered(search), before);
}

void TestSubfolderSearch::relist_atTheLimit_theItemsStillThereKept()
{
    // Stopped at the limit: a new item is not found, and those after it in
    // the listing are still there, not gone (code review).
    backend_->AddFolder(
        QStringLiteral("D:/lim"),
        {{QStringLiteral("a.jpg")}, {QStringLiteral("c.jpg")}, {QStringLiteral("d.jpg")}});
    SubfolderSearch search(*vfs_);
    search.SetMaxItems(3);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy changed(&search, &SubfolderSearch::Changed);
    search.Start(Host(QStringLiteral("D:/lim")), 5, SortOptions{});
    QVERIFY(finished.wait());
    backend_->AddFolder(QStringLiteral("D:/lim"), {{QStringLiteral("a.jpg")},
                                                   {QStringLiteral("b.jpg")},
                                                   {QStringLiteral("c.jpg")},
                                                   {QStringLiteral("d.jpg")}});
    search.Relist({QStringLiteral("D:/lim")});
    QVERIFY(changed.wait());
    QCOMPARE(Ordered(search), (QStringList{"a.jpg", "c.jpg", "d.jpg"}));
    QVERIFY(search.IsPartial());
}

void TestSubfolderSearch::AddImageFolders()
{
    backend_->AddFolder(QStringLiteral("D:/h"), {{QStringLiteral("series"), NodeKind::Folder},
                                                 {QStringLiteral("covers"), NodeKind::Folder},
                                                 {QStringLiteral("v0"), NodeKind::Folder},
                                                 {QStringLiteral("empty"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/h/series"),
                        {{QStringLiteral("v1"), NodeKind::Folder},
                         {QStringLiteral("v2"), NodeKind::Folder},
                         {QStringLiteral("v3.zip"), NodeKind::Archive}});
    backend_->AddFolder(QStringLiteral("D:/h/series/v1"), {{QStringLiteral("001.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/h/series/v2"),
                        {{QStringLiteral("notes.txt"), NodeKind::Other}});
    backend_->AddFolder(QStringLiteral("D:/h/covers"),
                        {{QStringLiteral("cover.jpg")},
                         {QStringLiteral("Folder.PNG")},
                         {QStringLiteral("x.zip"), NodeKind::Archive}});
    backend_->AddFolder(QStringLiteral("D:/h/v0"), {{QStringLiteral("001.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/h/empty"), {});
}

void TestSubfolderSearch::start_folders_knowWhetherTheyHoldImagesOfTheirOwn()
{
    // docs/milestones/M29-search-covers-sort.md, M29-01: an image of its own,
    // not below it; the covers (cover, folder) are not; the folders
    // listed once.
    AddImageFolders();
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/h")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(search.GetHoldsImages().size(), search.GetFolders().size());
    QCOMPARE(HoldsImages(search, QString()), std::optional(false));  // the root: folders only
    QCOMPARE(HoldsImages(search, QStringLiteral("series")), std::optional(false));
    QCOMPARE(HoldsImages(search, QStringLiteral("series/v1")), std::optional(true));
    QCOMPARE(HoldsImages(search, QStringLiteral("series/v2")), std::optional(false));
    QCOMPARE(HoldsImages(search, QStringLiteral("covers")), std::optional(false));
    QCOMPARE(HoldsImages(search, QStringLiteral("v0")), std::optional(true));
    QCOMPARE(HoldsImages(search, QStringLiteral("empty")), std::optional(false));
}

void TestSubfolderSearch::start_folderItems_knowTheFolderWalked()
{
    // A folder found is the folder walked; one below the levels is not walked.
    AddImageFolders();
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/h")), 1, SortOptions{});
    QVERIFY(finished.wait());
    for (const QString& name : {QStringLiteral("series"), QStringLiteral("v0")}) {
        const SubfolderSearch::Item* item = ItemOf(search, name);
        QVERIFY(item != nullptr);
        QVERIFY(item->walked > 0);
        QCOMPARE(search.GetFolders().at(item->walked).relative, name);
    }
    for (const QString& name :
         {QStringLiteral("v1"), QStringLiteral("v3.zip"), QStringLiteral("001.jpg")}) {
        const SubfolderSearch::Item* item = ItemOf(search, name);
        QVERIFY(item != nullptr);
        QCOMPARE(item->walked, -1);
    }
    QCOMPARE(HoldsImages(search, QStringLiteral("series/v1")), std::nullopt);  // not walked
}

void TestSubfolderSearch::start_stoppedAtTheLimit_theFoldersNotListedUnknown()
{
    // Stopped in the middle of a folder: whether it holds images from its
    // whole listing; the folders not listed yet, unknown.
    backend_->AddFolder(QStringLiteral("D:/lim"), {{QStringLiteral("a"), NodeKind::Folder},
                                                   {QStringLiteral("b"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/lim/a"),
                        {{QStringLiteral("1.txt"), NodeKind::Other}, {QStringLiteral("2.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/lim/b"), {{QStringLiteral("3.jpg")}});
    SubfolderSearch search(*vfs_);
    search.SetMaxItems(3);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lim")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QVERIFY(search.IsPartial());
    QCOMPARE(Names(search), (QStringList{"a", "b", "1.txt"}));
    QCOMPARE(HoldsImages(search, QStringLiteral("a")), std::optional(true));
    QCOMPARE(HoldsImages(search, QStringLiteral("b")), std::nullopt);
}

void TestSubfolderSearch::relist_imagesAddedOrRemoved_followsThem()
{
    // A file operation: the folders listed again know it.
    AddImageFolders();
    SubfolderSearch search(*vfs_);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy changed(&search, &SubfolderSearch::Changed);
    search.Start(Host(QStringLiteral("D:/h")), 5, SortOptions{});
    QVERIFY(finished.wait());
    backend_->AddFolder(
        QStringLiteral("D:/h/series/v2"),
        {{QStringLiteral("notes.txt"), NodeKind::Other}, {QStringLiteral("001.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/h/v0"), {});
    backend_->AddFolder(QStringLiteral("D:/h/new"), {{QStringLiteral("001.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/h"), {{QStringLiteral("series"), NodeKind::Folder},
                                                 {QStringLiteral("covers"), NodeKind::Folder},
                                                 {QStringLiteral("v0"), NodeKind::Folder},
                                                 {QStringLiteral("empty"), NodeKind::Folder},
                                                 {QStringLiteral("new"), NodeKind::Folder}});
    search.Relist(
        {QStringLiteral("D:/h/series/v2"), QStringLiteral("D:/h/v0"), QStringLiteral("D:/h")});
    QVERIFY(changed.wait());
    QCOMPARE(search.GetHoldsImages().size(), search.GetFolders().size());
    QCOMPARE(HoldsImages(search, QStringLiteral("series/v2")), std::optional(true));
    QCOMPARE(HoldsImages(search, QStringLiteral("v0")), std::optional(false));
    QCOMPARE(HoldsImages(search, QStringLiteral("new")), std::optional(true));
    const SubfolderSearch::Item* item = ItemOf(search, QStringLiteral("new"));
    QVERIFY(item != nullptr);
    QCOMPARE(search.GetFolders().at(item->walked).relative, QStringLiteral("new"));
}

void TestSubfolderSearch::relist_renamedAtTheLimit_theNewNameKept()
{
    // At the limit, an item renamed is not dropped from the results: the old
    // name leaves first, and the new one takes its place (docs/milestones/
    // M31-bug-fixes.md).
    backend_->AddFolder(
        QStringLiteral("D:/lim"),
        {{QStringLiteral("a.jpg")}, {QStringLiteral("c.jpg")}, {QStringLiteral("d.jpg")}});
    SubfolderSearch search(*vfs_);
    search.SetMaxItems(3);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    QSignalSpy changed(&search, &SubfolderSearch::Changed);
    search.Start(Host(QStringLiteral("D:/lim")), 5, SortOptions{});
    QVERIFY(finished.wait());
    backend_->AddFolder(
        QStringLiteral("D:/lim"),
        {{QStringLiteral("a.jpg")}, {QStringLiteral("b.jpg")}, {QStringLiteral("d.jpg")}});
    search.Relist({QStringLiteral("D:/lim")});
    QVERIFY(changed.wait());
    QCOMPARE(Ordered(search), (QStringList{"a.jpg", "b.jpg", "d.jpg"}));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestSubfolderSearch)
#include "test_SubfolderSearch.moc"
