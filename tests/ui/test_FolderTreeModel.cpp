#include <QAbstractItemModelTester>
#include <QDir>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>
#include <memory>

#include "../vfs/FakeBackend.h"
#include "ui/FolderTreeModel.h"
#include "ui/Icons.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

using Entry = FakeBackend::Entry;

}  // namespace

// docs/milestones/M28.5-left-bar.md, 設計重點 4, 5 (工作項目 4): the roots,
// their folders and archives listed in the background when expanded, in the
// thumbnails' order; the location's from the thumbnails; listed again with
// F5. On a file system in memory, its roots made up.
class TestFolderTreeModel : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void roots_asGiven_eachExpandable();
    void decoration_eachKind_oneIconKeptNotMadeAgain();
    void fetchMore_loadingMeanwhile_thenTheFoldersAndArchivesInOrder();
    void fetchMore_noFolders_noArrow();
    void fetchMore_cannotBeListed_noItemsAndWhy();
    void fetchMore_listingThrows_noItemsAndWhy();
    void roots_labelReaderThrows_theRootKeepsItsName();
    void updateRoots_oneNewOneGone_theOthersKeptAsTheyAre();
    void archives_listedButNotExpanded();
    void setSortOptions_listedItemsSortedAgain();
    void setSortOptions_whileALevelIsListed_itsItemsInTheNewOrder();
    void setListing_theLocationsItemsFromTheThumbnails_keptBelow();
    void setLocation_itsItemsTheThumbnailsOnceInTheTree();
    void refreshListed_theOthersListedAgain();
    void refreshItem_whileBeingListed_whatCameBeforeNotApplied();
    void renamePaths_whileBeingListed_listedAgainByItsNewName();
    void rootInsideAnother_itsFoldersListedUnderBoth();
    void labelsHeldUp_foldersListedMeanwhile();
    void setItems_manyFolders_addedAndSortedAtOnce();
    void chainTo_andIndexOf_downToTheLocationListedOneByOne();
    void blockedRoot_theOthersListedMeanwhile();
    void titleOf_folderArchiveOrRoot_itsNameTheArchivesOrTheRoot();
    void labels_readInTheBackground_namedLikeFileExplorer();
    void setNetworkRoot_lastWhileTheLocationIsInIt();
    void hiddenOnTheWay_listedFaintWhileTheLocationIsInIt();
    void hiddenOnTheWay_itsFolderListedBefore_lookedUpWhenAsked();
    void hiddenOnTheWay_listedAgainSortedOrShown_keptOrNotFaint();
    void hiddenShown_listedByItsFolder_isFaint();
    void everyChange_reportedAsTheTesterOfModelsChecks();

private:
    // A tree of C:/ and D:/, D:/ with Comics (series with vol1, vol2 and
    // vol3.zip; Novels) and Photos.
    void MakeModel(FolderTreeModel::LabelReader read_label = {});
    // Lists the item and waits for its items.
    void Expand(const QModelIndex& index);
    // Every folder of the tree listed, the roots' too.
    void ExpandAll(const QModelIndex& parent = {});
    QModelIndex Find(const QString& host) const;
    QStringList Names(const QModelIndex& parent) const;
    // D:/Comics/Unlisted (with inside and other), which D:/Comics does not
    // list: a hidden folder.
    void AddHiddenFolder();

    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<FolderTreeModel> model_;
    std::unique_ptr<QAbstractItemModelTester> tester_;
};

void TestFolderTreeModel::init()
{
    backend_ = std::make_unique<FakeBackend>();
    backend_->AddFolder(QStringLiteral("C:/"),
                        {Entry{QStringLiteral("Windows"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/"),
                        {Entry{QStringLiteral("Photos"), NodeKind::Folder, 0, 3},
                         Entry{QStringLiteral("Comics"), NodeKind::Folder, 0, 2},
                         Entry{QStringLiteral("readme.txt"), NodeKind::Other},
                         Entry{QStringLiteral("cover.png"), NodeKind::Image}});
    backend_->AddFolder(QStringLiteral("D:/Comics"),
                        {Entry{QStringLiteral("series"), NodeKind::Folder},
                         Entry{QStringLiteral("Novels"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/Comics/series"),
                        {Entry{QStringLiteral("vol10"), NodeKind::Folder, 0, 1},
                         Entry{QStringLiteral("vol2"), NodeKind::Folder, 0, 5},
                         Entry{QStringLiteral("vol3.zip"), NodeKind::Archive, 500, 4},
                         Entry{QStringLiteral("001.png"), NodeKind::Image}});
    backend_->AddFolder(QStringLiteral("D:/Comics/series/vol2"),
                        {Entry{QStringLiteral("001.png"), NodeKind::Image}});
    backend_->AddFolder(QStringLiteral("D:/Comics/series/vol10"), {});
    backend_->AddFolder(QStringLiteral("D:/Comics/Novels"), {});
    backend_->AddFolder(QStringLiteral("D:/Photos"), {});
    vfs_ = std::make_unique<Vfs>(*backend_);
}

void TestFolderTreeModel::cleanup()
{
    tester_.reset();
    model_.reset();
    vfs_.reset();
    backend_.reset();
}

void TestFolderTreeModel::MakeModel(FolderTreeModel::LabelReader read_label)
{
    model_ = std::make_unique<FolderTreeModel>(
        *vfs_,
        QList<FolderTreeModel::Root>{
            {VfsPath{QStringLiteral("C:/"), QString()}, QStringLiteral("C:")},
            {VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}},
        std::move(read_label));
}

void TestFolderTreeModel::Expand(const QModelIndex& index)
{
    QVERIFY(index.isValid());
    if (model_->IsListed(index)) {
        return;
    }
    QVERIFY(model_->canFetchMore(index));
    model_->fetchMore(index);
    QTRY_VERIFY(model_->IsListed(index));
}

void TestFolderTreeModel::ExpandAll(const QModelIndex& parent)
{
    for (int row = 0; row < model_->rowCount(parent); ++row) {
        const QModelIndex item = model_->index(row, 0, parent);
        if (model_->canFetchMore(item)) {
            Expand(item);
        }
        ExpandAll(item);
    }
}

QModelIndex TestFolderTreeModel::Find(const QString& host) const
{
    return model_->IndexOf(VfsPath{host, QString()});
}

QStringList TestFolderTreeModel::Names(const QModelIndex& parent) const
{
    QStringList names;
    for (int row = 0; row < model_->rowCount(parent); ++row) {
        names << model_->index(row, 0, parent).data().toString();
    }
    return names;
}

void TestFolderTreeModel::AddHiddenFolder()
{
    backend_->AddFolder(QStringLiteral("D:/Comics/Unlisted"),
                        {Entry{QStringLiteral("inside"), NodeKind::Folder},
                         Entry{QStringLiteral("other"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/Comics/Unlisted/inside"),
                        {Entry{QStringLiteral("001.png"), NodeKind::Image}});
    backend_->AddFolder(QStringLiteral("D:/Comics/Unlisted/other"), {});
}

namespace {

// Whether an item is drawn faint: its icon in the disabled colour, as a
// hidden folder on the way to the location is (設計重點 4.2).
bool IsFaint(const QModelIndex& index, const QString& icon = QStringLiteral("folder"))
{
    const QSize size(16, 16);
    return index.data(Qt::DecorationRole).value<QIcon>().pixmap(size).toImage() ==
           ThemedIcon(icon).pixmap(size, QIcon::Disabled).toImage();
}

}  // namespace

void TestFolderTreeModel::roots_asGiven_eachExpandable()
{
    // 設計重點 4.1, 5.2: the roots in their order, each with its arrow before
    // it is listed; nothing listed before it is expanded.
    MakeModel();
    QCOMPARE(Names({}), (QStringList{"C:", "D:"}));
    for (int row = 0; row < 2; ++row) {
        const QModelIndex root = model_->index(row, 0);
        QVERIFY(model_->hasChildren(root));
        QVERIFY(model_->canFetchMore(root));
        QCOMPARE(model_->rowCount(root), 0);
        QVERIFY(!model_->IsListed(root));
        QVERIFY(model_->flags(root).testFlag(Qt::ItemIsSelectable));
    }
    QCOMPARE(*model_->PathOf(model_->index(1, 0)), (VfsPath{QStringLiteral("D:/"), QString()}));
    QCOMPARE(model_->index(1, 0).data(Qt::DecorationRole).value<QIcon>().name(),
             QStringLiteral("drive"));
}

void TestFolderTreeModel::decoration_eachKind_oneIconKeptNotMadeAgain()
{
    // docs/milestones/M29.5-tree-jump-redo.md, 設計重點 3: an item's icon is
    // asked for at each paint and each measure of it; one for each kind,
    // made once, keeps its drawings (it follows the theme as it is drawn).
    MakeModel();
    const auto key = [](const QModelIndex& index) {
        return index.data(Qt::DecorationRole).value<QIcon>().cacheKey();
    };
    const QModelIndex d = model_->index(1, 0);
    QCOMPARE(key(d), key(d));
    QCOMPARE(key(model_->index(0, 0)), key(d));  // both drives
    Expand(d);
    Expand(Find(QStringLiteral("D:/Comics")));
    Expand(Find(QStringLiteral("D:/Comics/series")));
    const QModelIndex series = Find(QStringLiteral("D:/Comics/series"));
    const QModelIndex folder = model_->index(0, 0, series);   // vol2
    const QModelIndex archive = model_->index(1, 0, series);  // vol3.zip
    QCOMPARE(key(folder), key(model_->index(2, 0, series)));  // vol10
    QCOMPARE(key(folder), key(Find(QStringLiteral("D:/Comics"))));
    QVERIFY(key(folder) != key(archive));
    QVERIFY(key(folder) != key(d));
    QCOMPARE(key(archive), key(archive));
}

void TestFolderTreeModel::fetchMore_loadingMeanwhile_thenTheFoldersAndArchivesInOrder()
{
    // 設計重點 4.2, 4.3, 5.1: "Loading…" under it until listed in the
    // background; then its folders and archives only, in the order (by name
    // by default, naturally: vol2 before vol10), folders and archives mixed.
    MakeModel();
    backend_->Block(QStringLiteral("D:/"));
    const QModelIndex d = model_->index(1, 0);
    model_->fetchMore(d);
    QCOMPARE(Names(d), (QStringList{"Loading…"}));
    QCOMPARE(model_->flags(model_->index(0, 0, d)), Qt::NoItemFlags);
    QVERIFY(!model_->PathOf(model_->index(0, 0, d)));
    QVERIFY(!model_->canFetchMore(d));  // once
    backend_->Unblock(QStringLiteral("D:/"));
    QTRY_VERIFY(model_->IsListed(d));
    QCOMPARE(Names(d), (QStringList{"Comics", "Photos"}));
    Expand(Find(QStringLiteral("D:/Comics")));
    Expand(Find(QStringLiteral("D:/Comics/series")));
    const QModelIndex series = Find(QStringLiteral("D:/Comics/series"));
    QCOMPARE(Names(series), (QStringList{"vol2", "vol3.zip", "vol10"}));
    QCOMPARE(model_->index(0, 0, series).data(Qt::DecorationRole).value<QIcon>().name(),
             QStringLiteral("folder"));
    QCOMPARE(model_->index(1, 0, series).data(Qt::DecorationRole).value<QIcon>().name(),
             QStringLiteral("archive"));
}

void TestFolderTreeModel::fetchMore_noFolders_noArrow()
{
    // 設計重點 5.2: listed without folders or archives (images only, or
    // nothing), its arrow goes.
    MakeModel();
    Expand(model_->index(1, 0));
    Expand(Find(QStringLiteral("D:/Comics")));
    Expand(Find(QStringLiteral("D:/Comics/series")));
    const QModelIndex vol2 = Find(QStringLiteral("D:/Comics/series/vol2"));
    QVERIFY(model_->hasChildren(vol2));  // not listed yet
    Expand(vol2);
    QVERIFY(!model_->hasChildren(vol2));
    QCOMPARE(model_->rowCount(vol2), 0);
}

void TestFolderTreeModel::fetchMore_cannotBeListed_noItemsAndWhy()
{
    // 設計重點 5.3: no items, its arrow gone, and why as its tooltip.
    backend_->SetError(QStringLiteral("D:/Photos"), VfsError::Kind::AccessDenied);
    MakeModel();
    Expand(model_->index(1, 0));
    const QModelIndex photos = Find(QStringLiteral("D:/Photos"));
    Expand(photos);
    QCOMPARE(model_->rowCount(photos), 0);
    QVERIFY(!model_->hasChildren(photos));
    QVERIFY(model_->ErrorOf(photos).has_value());
    QVERIFY(!photos.data(Qt::ToolTipRole).toString().isEmpty());
    QVERIFY(Find(QStringLiteral("D:/Comics")).data(Qt::ToolTipRole).isNull());
}

void TestFolderTreeModel::archives_listedButNotExpanded()
{
    // 待確認問題 1 的 A: an archive is an item, never expanded.
    MakeModel();
    Expand(model_->index(1, 0));
    Expand(Find(QStringLiteral("D:/Comics")));
    Expand(Find(QStringLiteral("D:/Comics/series")));
    const QModelIndex archive = Find(QStringLiteral("D:/Comics/series/vol3.zip"));
    QVERIFY(archive.isValid());
    QVERIFY(!model_->hasChildren(archive));
    QVERIFY(!model_->canFetchMore(archive));
    QVERIFY(model_->flags(archive).testFlag(Qt::ItemNeverHasChildren));
    // A location in it is its archive's item.
    QCOMPARE(model_->IndexOf(
                 VfsPath{QStringLiteral("D:/Comics/series/vol3.zip"), QStringLiteral("chapter1")}),
             archive);
}

void TestFolderTreeModel::setSortOptions_listedItemsSortedAgain()
{
    // 設計重點 4.3: the thumbnails' order; changed, the items listed are
    // sorted again in it, what is under them kept.
    MakeModel();
    Expand(model_->index(1, 0));
    Expand(Find(QStringLiteral("D:/Comics")));
    Expand(Find(QStringLiteral("D:/Comics/series")));
    const QPersistentModelIndex series = Find(QStringLiteral("D:/Comics/series"));
    model_->SetSortOptions(SortOptions{SortKey::Modified, true});
    QCOMPARE(Names(model_->index(1, 0)), (QStringList{"Photos", "Comics"}));
    QCOMPARE(Names(series), (QStringList{"vol2", "vol3.zip", "vol10"}));  // days 5, 4, 1
    QVERIFY(series.isValid());
    QVERIFY(model_->IsListed(series));
    model_->SetSortOptions(SortOptions{SortKey::Name, true});
    QCOMPARE(Names(series), (QStringList{"vol10", "vol3.zip", "vol2"}));
}

void TestFolderTreeModel::setSortOptions_whileALevelIsListed_itsItemsInTheNewOrder()
{
    // Its folders and archives sorted in the background as the order was
    // then (docs/milestones/M29.5-tree-jump-redo.md, 設計重點 3); changed
    // meanwhile, they come in the new one.
    MakeModel();
    Expand(model_->index(1, 0));
    Expand(Find(QStringLiteral("D:/Comics")));
    backend_->Block(QStringLiteral("D:/Comics/series"));
    const QPersistentModelIndex series = Find(QStringLiteral("D:/Comics/series"));
    model_->fetchMore(series);
    model_->SetSortOptions(SortOptions{SortKey::Modified});
    backend_->Unblock(QStringLiteral("D:/Comics/series"));
    QTRY_VERIFY(model_->IsListed(series));
    QCOMPARE(Names(series), (QStringList{"vol10", "vol3.zip", "vol2"}));  // days 1, 4, 5
}

void TestFolderTreeModel::setListing_theLocationsItemsFromTheThumbnails_keptBelow()
{
    // 設計重點 5.5: the location's folders and archives are what the
    // thumbnails listed, not listed again; those kept keep what is under
    // them, gone ones go, new ones come. Not in the tree: nothing.
    MakeModel();
    Expand(model_->index(1, 0));
    Expand(Find(QStringLiteral("D:/Comics")));
    Expand(Find(QStringLiteral("D:/Comics/series")));
    const QPersistentModelIndex series = Find(QStringLiteral("D:/Comics/series"));
    const auto node = [](const QString& name, NodeKind kind) {
        VfsNode item;
        item.path = VfsPath{QStringLiteral("D:/Comics/") + name, QString()};
        item.name = name;
        item.kind = kind;
        return item;
    };
    QSignalSpy listed(model_.get(), &FolderTreeModel::Listed);
    model_->SetListing(VfsPath{QStringLiteral("D:/Comics"), QString()},
                       {node(QStringLiteral("Essays"), NodeKind::Folder),
                        node(QStringLiteral("series"), NodeKind::Folder),
                        node(QStringLiteral("cover.png"), NodeKind::Image)},
                       std::nullopt);
    QCOMPARE(listed.count(), 1);
    QCOMPARE(Names(Find(QStringLiteral("D:/Comics"))), (QStringList{"Essays", "series"}));
    QVERIFY(series.isValid());
    QCOMPARE(Names(series), (QStringList{"vol2", "vol3.zip", "vol10"}));
    // Not listed by the tree since: nothing waits for it.
    model_->WaitForBackgroundListing();
    QCoreApplication::processEvents();
    QCOMPARE(listed.count(), 1);
    // Inside an archive, and what is not in the tree: nothing.
    model_->SetListing(VfsPath{QStringLiteral("D:/Comics/series/vol3.zip"), QString()}, {},
                       std::nullopt);
    model_->SetListing(VfsPath{QStringLiteral("E:/elsewhere"), QString()}, {}, std::nullopt);
    QCOMPARE(listed.count(), 1);
}

void TestFolderTreeModel::setLocation_itsItemsTheThumbnailsOnceInTheTree()
{
    // 設計重點 5.5: the location's items are the thumbnails' list, not
    // listed by the tree: until it comes, it is not listed; given before
    // the location is in the tree, they are its items once it is.
    VfsNode only;
    only.path = VfsPath{QStringLiteral("D:/Comics/series/vol2"), QString()};
    only.name = QStringLiteral("vol2");
    only.kind = NodeKind::Folder;
    const VfsPath series{QStringLiteral("D:/Comics/series"), QString()};
    MakeModel();
    model_->SetLocation(series);
    Expand(model_->index(1, 0));
    Expand(Find(QStringLiteral("D:/Comics")));
    const QModelIndex index = model_->IndexOf(series);
    QVERIFY(index.isValid());
    QVERIFY(model_->hasChildren(index));
    QVERIFY(!model_->canFetchMore(index));  // waiting for the thumbnails
    model_->SetListing(series, {only}, std::nullopt);
    QVERIFY(model_->IsListed(index));
    QCOMPARE(Names(index), (QStringList{"vol2"}));

    MakeModel();
    model_->SetLocation(series);
    model_->SetListing(series, {only}, std::nullopt);
    Expand(model_->index(1, 0));
    Expand(Find(QStringLiteral("D:/Comics")));
    QVERIFY(model_->IsListed(Find(QStringLiteral("D:/Comics/series"))));
    QCOMPARE(Names(Find(QStringLiteral("D:/Comics/series"))), (QStringList{"vol2"}));
}

void TestFolderTreeModel::refreshListed_theOthersListedAgain()
{
    // 設計重點 5.5: F5 lists the folders listed again, in the background,
    // except the location, the thumbnails'; no "Loading…" meanwhile.
    MakeModel();
    Expand(model_->index(1, 0));
    Expand(Find(QStringLiteral("D:/Comics")));
    backend_->AddFolder(QStringLiteral("D:/"), {Entry{QStringLiteral("Comics"), NodeKind::Folder},
                                                Entry{QStringLiteral("Music"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/Comics"),
                        {Entry{QStringLiteral("series"), NodeKind::Folder}});
    model_->RefreshListed(VfsPath{QStringLiteral("D:/Comics"), QString()});
    QCOMPARE(Names(model_->index(1, 0)), (QStringList{"Comics", "Photos"}));  // until listed
    model_->WaitForBackgroundListing();
    QTRY_COMPARE(Names(model_->index(1, 0)), (QStringList{"Comics", "Music"}));
    // The location's as the thumbnails had it.
    QCOMPARE(Names(Find(QStringLiteral("D:/Comics"))), (QStringList{"Novels", "series"}));
}

void TestFolderTreeModel::refreshItem_whileBeingListed_whatCameBeforeNotApplied()
{
    // 設計重點 5.5: a file operation changed a folder while it was being
    // listed (expanded while dragging over it, 設計重點 9.4): listed again,
    // what came of the listing before the change not applied. One not
    // listed is left so: listed when expanded.
    MakeModel();
    Expand(model_->index(1, 0));
    model_->fetchMore(Find(QStringLiteral("D:/Photos")));
    model_->WaitForBackgroundListing();  // listed as it was; not applied yet
    backend_->AddFolder(QStringLiteral("D:/Photos"),
                        {Entry{QStringLiteral("2024"), NodeKind::Folder}});
    model_->RefreshItem(VfsPath{QStringLiteral("D:/Photos"), QString()});
    QTRY_VERIFY(model_->IsListed(Find(QStringLiteral("D:/Photos"))));
    QCOMPARE(Names(Find(QStringLiteral("D:/Photos"))), QStringList{QStringLiteral("2024")});
    model_->RefreshItem(VfsPath{QStringLiteral("D:/Comics"), QString()});
    QVERIFY(!model_->IsListed(Find(QStringLiteral("D:/Comics"))));
    QVERIFY(model_->canFetchMore(Find(QStringLiteral("D:/Comics"))));
    QCOMPARE(model_->rowCount(Find(QStringLiteral("D:/Comics"))), 0);
}

void TestFolderTreeModel::renamePaths_whileBeingListed_listedAgainByItsNewName()
{
    // Code review: a folder renamed while it was being listed is listed
    // again by its new name (what comes for the old one is not applied),
    // not left "Loading…".
    MakeModel();
    Expand(model_->index(1, 0));
    Expand(Find(QStringLiteral("D:/Comics")));
    backend_->Block(QStringLiteral("D:/Comics/series"));
    model_->fetchMore(Find(QStringLiteral("D:/Comics/series")));
    QCOMPARE(Names(Find(QStringLiteral("D:/Comics/series"))),
             QStringList{QStringLiteral("Loading…")});
    backend_->AddFolder(QStringLiteral("D:/Comics/saga"),
                        {Entry{QStringLiteral("vol1"), NodeKind::Folder}});
    model_->RenamePaths(QStringLiteral("D:/Comics/series"), QStringLiteral("D:/Comics/saga"));
    backend_->Unblock(QStringLiteral("D:/Comics/series"));
    QTRY_VERIFY(model_->IsListed(Find(QStringLiteral("D:/Comics/saga"))));
    QCOMPARE(Names(Find(QStringLiteral("D:/Comics/saga"))), QStringList{QStringLiteral("vol1")});
}

void TestFolderTreeModel::rootInsideAnother_itsFoldersListedUnderBoth()
{
    // Code review: a root inside another (on Linux, the home folder and /):
    // its folders listed under the outer root too, and listed again under
    // both.
    model_ = std::make_unique<FolderTreeModel>(
        *vfs_, QList<FolderTreeModel::Root>{
                   {VfsPath{QStringLiteral("D:/Comics"), QString()}, QStringLiteral("Home")},
                   {VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}});
    Expand(model_->index(1, 0));
    QCOMPARE(Names(model_->index(1, 0)), (QStringList{"Comics", "Photos"}));
    const QPersistentModelIndex inner = model_->index(0, 0, model_->index(1, 0));
    Expand(inner);
    QCOMPARE(Names(inner), (QStringList{"Novels", "series"}));
    Expand(model_->index(0, 0));
    backend_->AddFolder(QStringLiteral("D:/Comics"),
                        {Entry{QStringLiteral("series"), NodeKind::Folder},
                         Entry{QStringLiteral("Novels"), NodeKind::Folder},
                         Entry{QStringLiteral("Art"), NodeKind::Folder}});
    model_->RefreshItem(VfsPath{QStringLiteral("D:/Comics"), QString()});
    model_->WaitForBackgroundListing();
    QTRY_COMPARE(Names(model_->index(0, 0)), (QStringList{"Art", "Novels", "series"}));
    QTRY_COMPARE(Names(inner), (QStringList{"Art", "Novels", "series"}));
}

void TestFolderTreeModel::labelsHeldUp_foldersListedMeanwhile()
{
    // Code review: drives whose labels take long (one that does not answer)
    // do not hold up the listings: the labels are read apart.
    auto held = std::make_shared<QSemaphore>(0);
    QList<FolderTreeModel::Root> roots;
    for (const char* letter : {"C", "D", "E", "F", "G"}) {
        roots << FolderTreeModel::Root{
            VfsPath{QStringLiteral("%1:/").arg(QLatin1String(letter)), QString()},
            QStringLiteral("%1:").arg(QLatin1String(letter))};
    }
    model_ = std::make_unique<FolderTreeModel>(*vfs_, roots, [held](const QString&) {
        held->acquire();
        return QString();
    });
    const auto let_go = qScopeGuard([held] { held->release(static_cast<int>(5)); });
    Expand(model_->index(1, 0));
    QCOMPARE(Names(model_->index(1, 0)), (QStringList{"Comics", "Photos"}));
}

void TestFolderTreeModel::setItems_manyFolders_addedAndSortedAtOnce()
{
    // Code review: a folder of many folders: its items added at once, and
    // put in a new order at once, not one by one.
    QList<Entry> many;
    for (int each = 0; each < 1000; ++each) {
        many << Entry{QStringLiteral("%1").arg(each, 4, 10, QChar(u'0')), NodeKind::Folder};
    }
    backend_->AddFolder(QStringLiteral("D:/Photos"), many);
    MakeModel();
    Expand(model_->index(1, 0));
    QSignalSpy inserted(model_.get(), &QAbstractItemModel::rowsInserted);
    QSignalSpy moved(model_.get(), &QAbstractItemModel::rowsMoved);
    QSignalSpy laid_out(model_.get(), &QAbstractItemModel::layoutChanged);
    Expand(Find(QStringLiteral("D:/Photos")));
    const QModelIndex photos = Find(QStringLiteral("D:/Photos"));
    QCOMPARE(model_->rowCount(photos), 1000);
    QCOMPARE(inserted.count(), 2);  // the "Loading…" row, then all of them
    const QPersistentModelIndex first = model_->index(0, 0, photos);
    QCOMPARE(first.data().toString(), QStringLiteral("0000"));
    model_->SetSortOptions(SortOptions{SortKey::Name, true});
    QCOMPARE(moved.count(), 0);
    QCOMPARE(laid_out.count(), 2);  // D:/ and its photos, in their new orders
    QCOMPARE(model_->index(0, 0, Find(QStringLiteral("D:/Photos"))).data().toString(),
             QStringLiteral("0999"));
    QVERIFY(first.isValid());
    QCOMPARE(first.data().toString(), QStringLiteral("0000"));  // followed where it went
}

void TestFolderTreeModel::chainTo_andIndexOf_downToTheLocationListedOneByOne()
{
    // 設計重點 6.1: down to a location, each level listed in turn; in the
    // tree once its parents are listed. A path under no root: no chain.
    MakeModel();
    const VfsPath location{QStringLiteral("D:/Comics/series/vol2"), QString()};
    const QList<VfsPath> chain = model_->ChainTo(location);
    QCOMPARE(chain, (QList<VfsPath>{{QStringLiteral("D:/"), QString()},
                                    {QStringLiteral("D:/Comics"), QString()},
                                    {QStringLiteral("D:/Comics/series"), QString()},
                                    location}));
    QVERIFY(!model_->IndexOf(location).isValid());
    for (qsizetype step = 0; step + 1 < chain.size(); ++step) {
        Expand(model_->IndexOf(chain[step]));
    }
    const QModelIndex found = model_->IndexOf(location);
    QVERIFY(found.isValid());
    QCOMPARE(found.data().toString(), QStringLiteral("vol2"));
    QCOMPARE(*model_->PathOf(found), location);
    QVERIFY(model_->ChainTo(VfsPath{QStringLiteral("E:/elsewhere"), QString()}).isEmpty());
}

void TestFolderTreeModel::blockedRoot_theOthersListedMeanwhile()
{
    // 設計重點 5.4: a drive that does not answer holds up its own item only.
    MakeModel();
    backend_->Block(QStringLiteral("C:/"));
    model_->fetchMore(model_->index(0, 0));
    Expand(model_->index(1, 0));
    Expand(Find(QStringLiteral("D:/Comics")));
    QCOMPARE(Names(model_->index(0, 0)), (QStringList{"Loading…"}));
    backend_->Unblock(QStringLiteral("C:/"));
    QTRY_COMPARE(Names(model_->index(0, 0)), (QStringList{"Windows"}));
}

void TestFolderTreeModel::labels_readInTheBackground_namedLikeFileExplorer()
{
    // 設計重點 4.1: a drive's label, read in the background, before its
    // letter as File Explorer names it; none, its letter.
    MakeModel([](const QString& root) {
        return root == QStringLiteral("D:/") ? QStringLiteral("Data") : QString();
    });
    QTRY_COMPARE(Names({}), (QStringList{"C:", "Data (D:)"}));
}

void TestFolderTreeModel::setNetworkRoot_lastWhileTheLocationIsInIt()
{
    // 設計重點 4.1: the network share of the location, the last root; the
    // location elsewhere, gone.
    backend_->AddFolder(QStringLiteral("//server/share"),
                        {Entry{QStringLiteral("books"), NodeKind::Folder}});
    MakeModel();
    const VfsPath share{QStringLiteral("//server/share"), QString()};
    model_->SetNetworkRoot(share);
    QCOMPARE(model_->rowCount(), 3);
    QCOMPARE(*model_->PathOf(model_->index(2, 0)), share);
    QCOMPARE(model_->index(2, 0).data().toString(), share.ToDisplayString());
    model_->SetNetworkRoot(share);  // the same: kept
    QCOMPARE(model_->rowCount(), 3);
    Expand(model_->index(2, 0));
    QCOMPARE(Names(model_->index(2, 0)), (QStringList{"books"}));
    QCOMPARE(model_->ChainTo(VfsPath{QStringLiteral("//server/share/books"), QString()}).size(), 2);
    model_->SetNetworkRoot(std::nullopt);
    QCOMPARE(model_->rowCount(), 2);
}

// viewer.show_hidden_items (docs/milestones/M29-search-covers-sort.md, 設計
// 重點 6): a hidden folder its folder lists, faint as one on the way is.
void TestFolderTreeModel::hiddenShown_listedByItsFolder_isFaint()
{
    backend_->AddFolder(QStringLiteral("D:/Comics"),
                        {Entry{QStringLiteral("series"), NodeKind::Folder},
                         Entry{QStringLiteral("Novels"), NodeKind::Folder},
                         Entry{QStringLiteral("Drafts"), NodeKind::Folder, 0, 1, true}});
    backend_->AddFolder(QStringLiteral("D:/Comics/Drafts"), {});
    MakeModel();
    Expand(model_->index(1, 0));
    Expand(Find(QStringLiteral("D:/Comics")));
    QCOMPARE(Names(Find(QStringLiteral("D:/Comics"))), (QStringList{"Drafts", "Novels", "series"}));
    QVERIFY(IsFaint(Find(QStringLiteral("D:/Comics/Drafts"))));
    QVERIFY(!IsFaint(Find(QStringLiteral("D:/Comics/series"))));
}

void TestFolderTreeModel::hiddenOnTheWay_listedFaintWhileTheLocationIsInIt()
{
    // 設計重點 4.2 (M28.5-05): a hidden folder on the way to the location,
    // which its folder does not list: listed as its folder is, drawn faint,
    // what is under it listed as anywhere; the location elsewhere, gone with
    // what is under it. Not one that is not there.
    AddHiddenFolder();
    MakeModel();
    QVERIFY(ThemedIcon(QStringLiteral("folder")).pixmap(QSize(16, 16)).toImage() !=
            ThemedIcon(QStringLiteral("folder")).pixmap(QSize(16, 16), QIcon::Disabled).toImage());
    model_->SetLocation(VfsPath{QStringLiteral("D:/Comics/Unlisted/inside"), QString()});
    Expand(model_->index(1, 0));
    QCOMPARE(Names(model_->index(1, 0)), (QStringList{"Comics", "Photos"}));
    Expand(Find(QStringLiteral("D:/Comics")));
    QCOMPARE(Names(Find(QStringLiteral("D:/Comics"))),
             (QStringList{"Novels", "series", "Unlisted"}));
    const QModelIndex hidden = Find(QStringLiteral("D:/Comics/Unlisted"));
    QVERIFY(IsFaint(hidden));
    QCOMPARE(hidden.data(Qt::DecorationRole).value<QIcon>().name(), QStringLiteral("folder"));
    QVERIFY(!IsFaint(Find(QStringLiteral("D:/Comics/series"))));
    QVERIFY(model_->flags(hidden).testFlag(Qt::ItemIsEditable));  // a folder as the others
    Expand(hidden);
    QCOMPARE(Names(hidden), (QStringList{"inside", "other"}));
    QVERIFY(!IsFaint(Find(QStringLiteral("D:/Comics/Unlisted/inside"))));

    model_->SetLocation(VfsPath{QStringLiteral("D:/Comics/Unlisted/other"), QString()});
    QVERIFY(Find(QStringLiteral("D:/Comics/Unlisted")).isValid());  // still on the way
    model_->SetLocation(VfsPath{QStringLiteral("D:/Comics/series"), QString()});
    QCOMPARE(Names(Find(QStringLiteral("D:/Comics"))), (QStringList{"Novels", "series"}));
    QVERIFY(!Find(QStringLiteral("D:/Comics/Unlisted/inside")).isValid());

    // Not there: not listed.
    model_->SetLocation(VfsPath{QStringLiteral("D:/Photos/Missing/x"), QString()});
    Expand(Find(QStringLiteral("D:/Photos")));
    QCOMPARE(Names(Find(QStringLiteral("D:/Photos"))), QStringList());
}

void TestFolderTreeModel::hiddenOnTheWay_itsFolderListedBefore_lookedUpWhenAsked()
{
    // 設計重點 4.2, 5.6 (M28.5-05): its folder listed before the location
    // went under it: looked for when the tree goes down there (its panel
    // shows), its folder listed again quietly, Listed() once it is; nothing
    // to look for once it is there, or under a folder not on the way.
    AddHiddenFolder();
    MakeModel();
    Expand(model_->index(1, 0));
    const QModelIndex comics = Find(QStringLiteral("D:/Comics"));
    Expand(comics);
    model_->SetLocation(VfsPath{QStringLiteral("D:/Comics/Unlisted/inside"), QString()});
    QCOMPARE(Names(comics), (QStringList{"Novels", "series"}));
    QVERIFY(!model_->LookUpHidden(model_->index(1, 0)));                // its next folder there
    QVERIFY(!model_->LookUpHidden(Find(QStringLiteral("D:/Photos"))));  // not on the way
    QSignalSpy listed(model_.get(), &FolderTreeModel::Listed);
    QVERIFY(model_->LookUpHidden(comics));
    QCOMPARE(Names(comics), (QStringList{"Novels", "series"}));  // quietly, no "Loading…"
    QTRY_COMPARE(listed.count(), 1);
    QCOMPARE(listed.at(0).at(0).value<QModelIndex>(), comics);
    QCOMPARE(Names(comics), (QStringList{"Novels", "series", "Unlisted"}));
    QVERIFY(IsFaint(Find(QStringLiteral("D:/Comics/Unlisted"))));
    QVERIFY(!model_->LookUpHidden(comics));  // there now

    // One that is not there: looked for, not found.
    model_->SetLocation(VfsPath{QStringLiteral("D:/Comics/Missing/x"), QString()});
    QCOMPARE(Names(comics), (QStringList{"Novels", "series"}));  // off the way
    QVERIFY(model_->LookUpHidden(comics));
    QTRY_COMPARE(listed.count(), 2);
    QCOMPARE(Names(comics), (QStringList{"Novels", "series"}));
}

void TestFolderTreeModel::hiddenOnTheWay_listedAgainSortedOrShown_keptOrNotFaint()
{
    // 設計重點 4.2, 4.3, 5.5 (M28.5-05): listed again (F5) or sorted
    // otherwise, a hidden folder on the way stays, faint; shown by its
    // folder since (no longer hidden), as the others.
    AddHiddenFolder();
    MakeModel();
    model_->SetLocation(VfsPath{QStringLiteral("D:/Comics/Unlisted/inside"), QString()});
    Expand(model_->index(1, 0));
    const QModelIndex comics = Find(QStringLiteral("D:/Comics"));
    Expand(comics);
    QSignalSpy listed(model_.get(), &FolderTreeModel::Listed);
    model_->RefreshListed(VfsPath{QStringLiteral("D:/Comics/Unlisted/inside"), QString()});
    QTRY_VERIFY(std::any_of(listed.cbegin(), listed.cend(), [&comics](const QList<QVariant>& args) {
        return args.at(0).value<QModelIndex>() == comics;
    }));
    QCOMPARE(Names(comics), (QStringList{"Novels", "series", "Unlisted"}));
    QVERIFY(IsFaint(Find(QStringLiteral("D:/Comics/Unlisted"))));
    model_->SetSortOptions(SortOptions{SortKey::Name, true});
    QCOMPARE(Names(comics), (QStringList{"Unlisted", "series", "Novels"}));
    QVERIFY(IsFaint(Find(QStringLiteral("D:/Comics/Unlisted"))));

    backend_->AddFolder(QStringLiteral("D:/Comics"),
                        {Entry{QStringLiteral("series"), NodeKind::Folder},
                         Entry{QStringLiteral("Novels"), NodeKind::Folder},
                         Entry{QStringLiteral("Unlisted"), NodeKind::Folder}});
    listed.clear();
    model_->RefreshItem(VfsPath{QStringLiteral("D:/Comics"), QString()});
    QTRY_VERIFY(!listed.isEmpty());
    QCOMPARE(Names(comics), (QStringList{"Unlisted", "series", "Novels"}));
    QVERIFY(!IsFaint(Find(QStringLiteral("D:/Comics/Unlisted"))));
}

void TestFolderTreeModel::everyChange_reportedAsTheTesterOfModelsChecks()
{
    // Its changes as a model says them (QAbstractItemModelTester): rows
    // inserted, removed and moved; the tree listed first, as the tester
    // lists what it can and would start listings while the model changes,
    // which a view does not do. A hidden folder on the way to the location
    // too (設計重點 4.2): added, drawn faint, gone.
    AddHiddenFolder();
    MakeModel();
    ExpandAll();
    tester_ = std::make_unique<QAbstractItemModelTester>(
        model_.get(), QAbstractItemModelTester::FailureReportingMode::QtTest);
    tester_->setUseFetchMore(false);
    model_->SetSortOptions(SortOptions{SortKey::Modified, true});
    model_->SetSortOptions(SortOptions{SortKey::Name, false});
    const auto node = [](const QString& name) {
        VfsNode item;
        item.path = VfsPath{QStringLiteral("D:/Comics/") + name, QString()};
        item.name = name;
        item.kind = NodeKind::Folder;
        return item;
    };
    model_->SetListing(VfsPath{QStringLiteral("D:/Comics"), QString()},
                       {node(QStringLiteral("Essays")), node(QStringLiteral("series"))},
                       std::nullopt);
    model_->SetListing(VfsPath{QStringLiteral("D:/Comics"), QString()},
                       {node(QStringLiteral("series")), node(QStringLiteral("Zines")),
                        node(QStringLiteral("Essays"))},
                       std::nullopt);
    QCOMPARE(Names(Find(QStringLiteral("D:/Comics"))), (QStringList{"series", "Zines", "Essays"}));
    backend_->AddFolder(QStringLiteral("D:/"), {Entry{QStringLiteral("Music"), NodeKind::Folder},
                                                Entry{QStringLiteral("Comics"), NodeKind::Folder}});
    model_->RefreshListed(VfsPath{QStringLiteral("D:/Comics"), QString()});
    model_->WaitForBackgroundListing();
    QTRY_COMPARE(Names(model_->index(1, 0)), (QStringList{"Comics", "Music"}));
    model_->SetNetworkRoot(VfsPath{QStringLiteral("//server/share"), QString()});
    model_->SetNetworkRoot(std::nullopt);
    QCOMPARE(model_->rowCount(), 2);
    model_->SetLocation(VfsPath{QStringLiteral("D:/Comics/Unlisted/inside"), QString()});
    QVERIFY(model_->LookUpHidden(Find(QStringLiteral("D:/Comics"))));
    QTRY_VERIFY(Find(QStringLiteral("D:/Comics/Unlisted")).isValid());
    Expand(Find(QStringLiteral("D:/Comics/Unlisted")));
    model_->SetLocation(VfsPath{QStringLiteral("D:/Photos"), QString()});
    QVERIFY(!Find(QStringLiteral("D:/Comics/Unlisted")).isValid());
}

void TestFolderTreeModel::titleOf_folderArchiveOrRoot_itsNameTheArchivesOrTheRoot()
{
    // M28.5-12 (設計重點 8.1): the panel's title for the location: a folder's
    // name; an archive's, also in one of its folders; a root as it is shown,
    // no separator after its letter; none open, none.
    QCOMPARE(FolderTreeModel::TitleOf(VfsPath{QStringLiteral("D:/Comics/series"), QString()}),
             QStringLiteral("series"));
    QCOMPARE(FolderTreeModel::TitleOf(VfsPath{QStringLiteral("D:/Comics/vol3.zip"), QString()}),
             QStringLiteral("vol3.zip"));
    QCOMPARE(FolderTreeModel::TitleOf(
                 VfsPath{QStringLiteral("D:/Comics/vol3.zip"), QStringLiteral("第1話/特典")}),
             QStringLiteral("vol3.zip"));
    QCOMPARE(FolderTreeModel::TitleOf(VfsPath{QStringLiteral("D:/"), QString()}),
             QStringLiteral("D:"));
    QCOMPARE(FolderTreeModel::TitleOf(VfsPath{QStringLiteral("/"), QString()}),
             QDir::toNativeSeparators(QStringLiteral("/")));
    QCOMPARE(FolderTreeModel::TitleOf(VfsPath{QStringLiteral("//server/share"), QString()}),
             QDir::toNativeSeparators(QStringLiteral("//server/share")));
    QCOMPARE(FolderTreeModel::TitleOf(VfsPath{}), QString());
}

void TestFolderTreeModel::fetchMore_listingThrows_noItemsAndWhy()
{
    // Thrown while listed in the background (docs/milestones/
    // M31-bug-fixes.md): as a listing that fails, not "Loading…" for ever,
    // nor the program ended.
    backend_->ThrowOnList(QStringLiteral("D:/Photos"));
    MakeModel();
    Expand(model_->index(1, 0));
    const QModelIndex photos = Find(QStringLiteral("D:/Photos"));
    Expand(photos);
    QCOMPARE(model_->rowCount(photos), 0);
    QVERIFY(model_->ErrorOf(photos).has_value());
}

void TestFolderTreeModel::roots_labelReaderThrows_theRootKeepsItsName()
{
    // The same for a drive's label read in the background: C:'s throws.
    MakeModel([](const QString& root) -> QString {
        if (root.startsWith(QLatin1Char('C'))) {
            throw std::runtime_error("no label");
        }
        return QStringLiteral("Data");
    });
    QTRY_COMPARE(model_->index(1, 0).data().toString(), QStringLiteral("Data (D:)"));
    QCOMPARE(model_->index(0, 0).data().toString(), QStringLiteral("C:"));
    model_.reset();  // waits for its tasks, C:'s too
}

void TestFolderTreeModel::updateRoots_oneNewOneGone_theOthersKeptAsTheyAre()
{
    // A drive connected, another removed (docs/milestones/M31-bug-fixes.md):
    // the new one in its place, the one gone dropped; the others as they
    // were, listed still.
    backend_->AddFolder(QStringLiteral("E:/"), {Entry{QStringLiteral("Music"), NodeKind::Folder}});
    MakeModel();
    Expand(model_->index(1, 0));  // D:
    const int items = model_->rowCount(model_->index(1, 0));
    tester_ = std::make_unique<QAbstractItemModelTester>(
        model_.get(), QAbstractItemModelTester::FailureReportingMode::QtTest);
    tester_->setUseFetchMore(false);
    QSignalSpy inserted(model_.get(), &QAbstractItemModel::rowsInserted);
    model_->UpdateRoots({{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")},
                         {VfsPath{QStringLiteral("E:/"), QString()}, QStringLiteral("E:")}});
    QCOMPARE(model_->rowCount(), 2);
    QCOMPARE(model_->index(0, 0).data().toString(), QStringLiteral("D:"));
    QVERIFY(model_->IsListed(model_->index(0, 0)));
    QCOMPARE(model_->rowCount(model_->index(0, 0)), items);
    QCOMPARE(model_->index(1, 0).data().toString(), QStringLiteral("E:"));
    QVERIFY(model_->canFetchMore(model_->index(1, 0)));
    QCOMPARE(inserted.count(), 1);
    // The same again: nothing changed.
    model_->UpdateRoots({{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")},
                         {VfsPath{QStringLiteral("E:/"), QString()}, QStringLiteral("E:")}});
    QCOMPARE(inserted.count(), 1);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestFolderTreeModel)
#include "test_FolderTreeModel.moc"
