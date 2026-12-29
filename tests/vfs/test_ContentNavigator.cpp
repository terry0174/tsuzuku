#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>

#include <memory>

#include "FakeBackend.h"
#include "vfs/ContentNavigator.h"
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

class TestContentNavigator : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void construct_beforeNavigate_hasNoLocation();
    void navigate_folder_emitsLocationChangedThenItemsReady();
    void navigate_select_isReportedWhenReady();
    void navigate_fromASubfolderToItsFolderWithASelection_selectsThat();
    void navigate_hiddenItemToSelect_isListedWithTheOthers();
    void navigate_child_thenGoBack_selectsChild();
    void goUp_fromSubfolder_selectsFolderLeft();
    void goUp_atRoot_returnsFalse();
    void goBackAndForward_threeLocations_followHistory();
    void historyTag_backAndForward_keptWithItsPlace();
    void navigate_afterGoBack_dropsForwardHistory();
    void navigate_sameLocation_refreshesWithoutNewHistory();
    void refresh_sameLocation_listsAgainWithoutLocationChange();
    void renamePaths_locationInIt_sameLocationByItsNewNameListedAgain();
    void renamePaths_elsewhere_historyRenamedLocationKept();
    void listing_fails_reportsErrorWhenReady();
    void listing_throws_reportsTheErrorWhenReady();
    void navigate_quickly_onlyLastResultIsUsed();
    void navigate_toldBeforeTheBackendIsAsked();
    void setSortOptions_afterListing_resortsWithoutListingAgain();
    void setSortOptions_manyItems_sortsInTheBackground();
    void setSortOptions_manyItemsSortedAgainMeanwhile_onlyTheLastOrderArrives();
    void setSortOptions_manyItemsListedAgainMeanwhile_onlyTheListingArrives();
    void setSortOptions_manyItemsWhileListing_arriveInTheNewOrder();
    void setSortOptions_manyItemsWhileLookingBeside_notWaitingForIt();
    void moveSelection_whileSorting_selectedOnceSorted();
    void moveSelection_notSorting_keepsTheSelection();
    void getImages_mixedItems_returnsOnlyImages();
    void clear_whileListing_forgetsLocationAndHistory();
    void setSortOptions_noLocation_onlyStoresTheOrder();
    void refresh_whileListing_keepsTheSelectionToRestore();
    void goToNextSibling_insideVolume_movesToNextVolume();
    void goToPreviousSibling_atFirst_saysFolderNotFound();
    void goToSibling_series_stopsAtEveryFolderAndArchive();
    void goToSibling_whileFinding_doesNotSearchAgain();
    void resetPathsInArchives_whileFindingAFolder_toldTheSearchEnded();
    void goToSibling_locationChangesMeanwhile_dropsTheSearch();
    void goToSibling_locationChangesWhileFinding_toldCanceled();
    void goToSibling_locationChangesBeforeTheFolderFoundIsListed_toldCanceled();
    void goToSibling_folderFoundListed_nothingCanceledAfter();
    void goToSibling_anotherLocationAsItIsGoneTo_toldCanceledOnce();
    void findSibling_next_toldWithoutGoingThere();
    void findSibling_atTheEnd_toldWhyNone();
    void findSibling_parentThrows_toldWhyNone();
    void findSibling_locationChangesMeanwhile_notTold();
    void goToSibling_noneFound_saysWhy_data();
    void goToSibling_noneFound_saysWhy();
    void goToSibling_parentThrows_saysWhy();
    void navigate_fileInArchive_selectsItInItsFolder();
    void resetPathsInArchives_history_goesToTheArchivesRoots();
    void resetPathsInArchives_oneArchive_othersStay();
    void cancelFolderSearch_whileFinding_dropsTheSearch();
    void isBusy_navigateAndRefresh_untilListed();
    void isBusy_goToNextSibling_untilTheFolderFoundIsListed();
    void isBusy_findSibling_notBusy();
    void isBusy_clearOrCancel_notBusy();
    // Browsing the results of a search (docs/milestones/
    // M29-search-covers-sort.md, M29-02).
    void openResult_nextAndPrevious_theResultsInTheirOrder();
    void findSibling_browsingResults_theResultBeside();
    void browsingResults_elsewhere_notBrowsingBackBrowsesAgain();
    void stopBrowsingResults_theFoldersBesideAgain();
    void goBackToResults_toThePlaceShowingThem();
    void setResults_moreFound_browsedAndTold();
    void renamePaths_results_followTheNewNames();
    void openResult_anotherSearch_endsTheFirst();
    void goUp_intoAResultBrowsed_browsingThemAgain();
    void goUp_intoAResultFromElsewhere_notBrowsingThem();

private:
    // At manga_, tagged 9, opens volume3_ of results (volume3_, volume1_,
    // volume2_: not in their folder's order) and waits until it is listed.
    void OpenResultAndWait(const QList<VfsPath>& results, const VfsPath& result);
    // Lists location and waits until it is ready.
    // A folder of ContentNavigator::kBackgroundSortItems pages, 0000.jpg on,
    // each larger than the one before.
    QString AddManyPages();
    void NavigateAndWait(const VfsPath& location,
                         const std::optional<VfsPath>& select = std::nullopt);

    const QString root_ = QStringLiteral("D:/");
    const QString manga_ = QStringLiteral("D:/漫畫");
    const QString work_ = QStringLiteral("D:/漫畫/作品A");
    const QString volume1_ = QStringLiteral("D:/漫畫/作品A/第01卷.zip");
    const QString volume2_ = QStringLiteral("D:/漫畫/作品A/第02卷.zip");
    const QString volume3_ = QStringLiteral("D:/漫畫/作品A/第03卷");
    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ContentNavigator> navigator_;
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

void TestContentNavigator::init()
{
    backend_ = std::make_unique<FakeBackend>();
    backend_->AddFolder(root_, {{QStringLiteral("漫畫"), NodeKind::Folder}});
    backend_->AddFolder(manga_, {{QStringLiteral("作品A"), NodeKind::Folder}});
    backend_->AddFolder(work_, {
                                   {QStringLiteral("cover.jpg"), NodeKind::Image, 10, 5},
                                   {QStringLiteral("第03卷"), NodeKind::Folder, 0, 1},
                                   {QStringLiteral("第02卷.zip"), NodeKind::Archive, 300, 3},
                                   {QStringLiteral("第01卷.zip"), NodeKind::Archive, 200, 2},
                                   {QStringLiteral("notes.txt"), NodeKind::Other, 5, 4},
                               });
    backend_->AddFolder(volume1_, {{QStringLiteral("001.jpg")}});
    backend_->AddFolder(volume2_, {{QStringLiteral("001.jpg")}});
    backend_->AddFolder(volume3_, {{QStringLiteral("001.jpg")}, {QStringLiteral("002.jpg")}});
    vfs_ = std::make_unique<Vfs>(*backend_);
    navigator_ = std::make_unique<ContentNavigator>(*vfs_);
}

void TestContentNavigator::cleanup()
{
    navigator_.reset();  // waits for listings still running
    vfs_.reset();
    backend_.reset();
}

void TestContentNavigator::NavigateAndWait(const VfsPath& location,
                                           const std::optional<VfsPath>& select)
{
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(location, select);
    QVERIFY(ready.wait());
}

void TestContentNavigator::construct_beforeNavigate_hasNoLocation()
{
    QVERIFY(navigator_->GetLocation().host.isEmpty());
    QVERIFY(navigator_->GetItems().isEmpty());
    QVERIFY(!navigator_->IsListing());
    QVERIFY(!navigator_->CanGoUp());
    QVERIFY(!navigator_->CanGoBack());
    QVERIFY(!navigator_->CanGoForward());
    QVERIFY(!navigator_->GoUp());
    QVERIFY(!navigator_->GoBack());
}

void TestContentNavigator::navigate_folder_emitsLocationChangedThenItemsReady()
{
    QSignalSpy location_changed(navigator_.get(), &ContentNavigator::LocationChanged);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);

    navigator_->Navigate(Host(work_));

    // The location changes at once; the items come later from a background thread.
    QCOMPARE(location_changed.count(), 1);
    QCOMPARE(location_changed[0][0].value<VfsPath>(), Host(work_));
    QCOMPARE(navigator_->GetLocation(), Host(work_));
    QVERIFY(navigator_->IsListing());
    QVERIFY(ready.wait());
    QVERIFY(!navigator_->IsListing());
    QVERIFY(!navigator_->GetError().has_value());
    QCOMPARE(Names(navigator_->GetItems()),
             (QStringList{QStringLiteral("第01卷.zip"), QStringLiteral("第02卷.zip"),
                          QStringLiteral("第03卷"), QStringLiteral("cover.jpg"),
                          QStringLiteral("notes.txt")}));
    QCOMPARE(navigator_->GetSelection(), std::nullopt);
}

void TestContentNavigator::navigate_select_isReportedWhenReady()
{
    // For example an image opened from the command line: its folder opens with it selected.
    NavigateAndWait(Host(work_), Host(work_ + QStringLiteral("/cover.jpg")));
    QCOMPARE(navigator_->GetSelection(), std::optional(Host(work_ + QStringLiteral("/cover.jpg"))));
}

void TestContentNavigator::navigate_fromASubfolderToItsFolderWithASelection_selectsThat()
{
    // A file of the folder above opened by its path (the command line, a
    // drop) from a folder in it: that file selected, not the folder left
    // (M31.5, VFS-06). Without one, the folder left, as going up selects it.
    NavigateAndWait(Host(volume3_));
    NavigateAndWait(Host(work_), Host(work_ + QStringLiteral("/notes.txt")));
    QCOMPARE(navigator_->GetSelection(), std::optional(Host(work_ + QStringLiteral("/notes.txt"))));
    NavigateAndWait(Host(volume3_));
    NavigateAndWait(Host(work_));
    QCOMPARE(navigator_->GetSelection(), std::optional(Host(volume3_)));
}

// Opened by its path while the hidden items are not shown (docs/milestones/
// M29-search-covers-sort.md, 設計重點 6): listed with the others while it is
// the one to select, in its place; not when another is.
void TestContentNavigator::navigate_hiddenItemToSelect_isListedWithTheOthers()
{
    VfsNode hidden;
    hidden.path = Host(work_ + QStringLiteral("/000.jpg"));
    hidden.name = QStringLiteral("000.jpg");
    hidden.kind = NodeKind::Image;
    backend_->AddHiddenItem(hidden);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(Host(work_), hidden.path);
    QVERIFY(ready.wait());
    QCOMPARE(Names(navigator_->GetItems()),
             (QStringList{QStringLiteral("第01卷.zip"), QStringLiteral("第02卷.zip"),
                          QStringLiteral("第03卷"), QStringLiteral("000.jpg"),
                          QStringLiteral("cover.jpg"), QStringLiteral("notes.txt")}));
    QVERIFY(navigator_->GetItems().at(3).hidden);

    navigator_->Refresh(Host(work_ + QStringLiteral("/cover.jpg")));
    QVERIFY(ready.wait());
    QVERIFY(!Names(navigator_->GetItems()).contains(QStringLiteral("000.jpg")));
}

void TestContentNavigator::navigate_child_thenGoBack_selectsChild()
{
    NavigateAndWait(Host(manga_));
    NavigateAndWait(Host(work_));

    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(manga_));
    QCOMPARE(navigator_->GetSelection(), std::optional(Host(work_)));
}

void TestContentNavigator::goUp_fromSubfolder_selectsFolderLeft()
{
    NavigateAndWait(Host(volume3_));

    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->CanGoUp());
    QVERIFY(navigator_->GoUp());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(work_));
    QCOMPARE(navigator_->GetSelection(), std::optional(Host(volume3_)));
    // Going up is a step in the history: back returns to the volume.
    QVERIFY(navigator_->CanGoBack());
}

void TestContentNavigator::goUp_atRoot_returnsFalse()
{
    NavigateAndWait(Host(root_));
    QSignalSpy location_changed(navigator_.get(), &ContentNavigator::LocationChanged);
    QVERIFY(!navigator_->CanGoUp());
    QVERIFY(!navigator_->GoUp());
    QCOMPARE(location_changed.count(), 0);
}

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.7: the thumbnails
// know a place of the history again.
void TestContentNavigator::historyTag_backAndForward_keptWithItsPlace()
{
    QCOMPARE(navigator_->GetHistoryTag(), quint64(0));
    navigator_->SetHistoryTag(5);  // no place yet: nothing
    QCOMPARE(navigator_->GetHistoryTag(), quint64(0));
    NavigateAndWait(Host(root_));
    navigator_->SetHistoryTag(7);
    NavigateAndWait(Host(manga_));
    QCOMPARE(navigator_->GetHistoryTag(), quint64(0));  // a new place
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoBack());
    QCOMPARE(navigator_->GetHistoryTag(), quint64(7));
    QVERIFY(ready.wait());
    QVERIFY(navigator_->GoForward());
    QCOMPARE(navigator_->GetHistoryTag(), quint64(0));
    QVERIFY(ready.wait());
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    // The same location again: the same place.
    NavigateAndWait(Host(root_));
    QCOMPARE(navigator_->GetHistoryTag(), quint64(7));
    // Another visit of the location: another place.
    NavigateAndWait(Host(manga_));
    NavigateAndWait(Host(root_));
    QCOMPARE(navigator_->GetHistoryTag(), quint64(0));
}

void TestContentNavigator::goBackAndForward_threeLocations_followHistory()
{
    NavigateAndWait(Host(root_));
    NavigateAndWait(Host(manga_));
    NavigateAndWait(Host(work_));
    QVERIFY(navigator_->CanGoBack());
    QVERIFY(!navigator_->CanGoForward());

    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(manga_));
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(root_));
    QVERIFY(!navigator_->CanGoBack());
    QVERIFY(!navigator_->GoBack());

    QVERIFY(navigator_->CanGoForward());
    QVERIFY(navigator_->GoForward());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(manga_));
    QVERIFY(navigator_->GoForward());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(work_));
    QVERIFY(!navigator_->CanGoForward());
}

void TestContentNavigator::navigate_afterGoBack_dropsForwardHistory()
{
    NavigateAndWait(Host(manga_));
    NavigateAndWait(Host(work_));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());

    NavigateAndWait(Host(root_));
    QVERIFY(!navigator_->CanGoForward());
    QVERIFY(navigator_->CanGoBack());
}

void TestContentNavigator::navigate_sameLocation_refreshesWithoutNewHistory()
{
    NavigateAndWait(Host(work_));
    QSignalSpy location_changed(navigator_.get(), &ContentNavigator::LocationChanged);
    const int listed = backend_->GetListCount();

    NavigateAndWait(Host(work_), Host(work_ + QStringLiteral("/cover.jpg")));

    QCOMPARE(location_changed.count(), 0);
    QCOMPARE(backend_->GetListCount(), listed + 1);
    QVERIFY(!navigator_->CanGoBack());
    QCOMPARE(navigator_->GetSelection(), std::optional(Host(work_ + QStringLiteral("/cover.jpg"))));
}

void TestContentNavigator::refresh_sameLocation_listsAgainWithoutLocationChange()
{
    NavigateAndWait(Host(volume3_));
    backend_->AddFolder(volume3_, {{QStringLiteral("001.jpg")}, {QStringLiteral("new.jpg")}});
    QSignalSpy location_changed(navigator_.get(), &ContentNavigator::LocationChanged);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);

    navigator_->Refresh(Host(volume3_ + QStringLiteral("/new.jpg")));

    // The old items stay until the new ones are ready, so the view does not flicker.
    QCOMPARE(Names(navigator_->GetItems()),
             (QStringList{QStringLiteral("001.jpg"), QStringLiteral("002.jpg")}));
    QVERIFY(ready.wait());
    QCOMPARE(location_changed.count(), 0);
    QCOMPARE(Names(navigator_->GetItems()),
             (QStringList{QStringLiteral("001.jpg"), QStringLiteral("new.jpg")}));
    QCOMPARE(navigator_->GetSelection(),
             std::optional(Host(volume3_ + QStringLiteral("/new.jpg"))));
}

void TestContentNavigator::renamePaths_locationInIt_sameLocationByItsNewNameListedAgain()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 9.3: the folder holding
    // the location renamed: the same place by its new name, not another
    // location; listed again there, what is selected kept; the history's
    // back named as it is now.
    NavigateAndWait(Host(work_));
    NavigateAndWait(Host(volume3_));
    const QString renamed = QStringLiteral("D:/漫畫/作品甲");
    const QString volume = renamed + QStringLiteral("/第03卷");
    backend_->AddFolder(volume, {{QStringLiteral("001.jpg")}, {QStringLiteral("002.jpg")}});
    backend_->AddFolder(renamed, {{QStringLiteral("第03卷"), NodeKind::Folder}});
    navigator_->Refresh(Host(volume3_ + QStringLiteral("/002.jpg")));
    QSignalSpy first(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(first.wait());
    QSignalSpy location_changed(navigator_.get(), &ContentNavigator::LocationChanged);
    QSignalSpy renamed_signal(navigator_.get(), &ContentNavigator::LocationRenamed);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);

    navigator_->RenamePaths(work_, renamed);

    QCOMPARE(navigator_->GetLocation(), Host(volume));
    QCOMPARE(renamed_signal.count(), 1);
    QCOMPARE(renamed_signal.at(0).at(0).value<VfsPath>(), Host(volume));
    QCOMPARE(navigator_->GetItems().first().path, Host(volume + QStringLiteral("/001.jpg")));
    QVERIFY(ready.wait());
    QCOMPARE(location_changed.count(), 0);
    QCOMPARE(navigator_->GetSelection(), std::optional(Host(volume + QStringLiteral("/002.jpg"))));
    QVERIFY(navigator_->GoBack());
    QCOMPARE(navigator_->GetLocation(), Host(renamed));
}

void TestContentNavigator::renamePaths_elsewhere_historyRenamedLocationKept()
{
    // Elsewhere: the location stays, nothing listed; the history renamed.
    NavigateAndWait(Host(volume3_));
    NavigateAndWait(Host(manga_));
    QSignalSpy renamed_signal(navigator_.get(), &ContentNavigator::LocationRenamed);
    navigator_->RenamePaths(volume3_, QStringLiteral("D:/漫畫/作品A/第三卷"));
    QCOMPARE(renamed_signal.count(), 0);
    QVERIFY(!navigator_->IsListing());
    QCOMPARE(navigator_->GetLocation(), Host(manga_));
    backend_->AddFolder(QStringLiteral("D:/漫畫/作品A/第三卷"), {{QStringLiteral("001.jpg")}});
    QVERIFY(navigator_->GoBack());
    QCOMPARE(navigator_->GetLocation(), Host(QStringLiteral("D:/漫畫/作品A/第三卷")));
}

void TestContentNavigator::listing_fails_reportsErrorWhenReady()
{
    backend_->SetError(work_, VfsError::Kind::AccessDenied);
    NavigateAndWait(Host(work_));
    QVERIFY(navigator_->GetItems().isEmpty());
    QVERIFY(navigator_->GetError().has_value());
    QCOMPARE(navigator_->GetError()->kind, VfsError::Kind::AccessDenied);
    QCOMPARE(navigator_->GetLocation(), Host(work_));
    // Going up still works, so the user can leave.
    QVERIFY(navigator_->CanGoUp());
}

void TestContentNavigator::listing_throws_reportsTheErrorWhenReady()
{
    // Memory running out while listing (an archive's tree): told as the
    // error of the listing, the program going on.
    backend_->ThrowOnList(work_);
    NavigateAndWait(Host(work_));
    QVERIFY(navigator_->GetItems().isEmpty());
    QVERIFY(navigator_->GetError().has_value());
    QCOMPARE(navigator_->GetError()->kind, VfsError::Kind::OutOfMemory);
    QCOMPARE(navigator_->GetError()->path, Host(work_));
    QVERIFY(!navigator_->IsBusy());
}

void TestContentNavigator::navigate_toldBeforeTheBackendIsAsked()
{
    // So that the window can mark the archive being read before its listing
    // asks for it (docs/milestones/M24-core-fixes.md).
    const int listed_before = backend_->GetListCount();
    QList<std::pair<VfsPath, int>> told;  // the location, listings asked by then
    connect(navigator_.get(), &ContentNavigator::ListingStarts, this,
            [this, &told, listed_before](const VfsPath& location) {
                told.append({location, backend_->GetListCount() - listed_before});
            });
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(Host(manga_));
    QCOMPARE(told, (QList<std::pair<VfsPath, int>>{{Host(manga_), 0}}));
    QVERIFY(ready.wait());
    // Listed again: told again.
    navigator_->Refresh();
    QCOMPARE(told.size(), 2);
    QCOMPARE(told[1].second, 1);
    QVERIFY(ready.wait());
}

void TestContentNavigator::navigate_quickly_onlyLastResultIsUsed()
{
    backend_->Block(manga_);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(Host(manga_));  // stays in the backend until unblocked
    navigator_->Navigate(Host(volume3_));
    QVERIFY(ready.wait());
    QCOMPARE(ready.count(), 1);
    QCOMPARE(navigator_->GetLocation(), Host(volume3_));

    // The older listing finishes last: its result is dropped.
    backend_->Unblock(manga_);
    navigator_->WaitForBackgroundListing();
    QCoreApplication::processEvents();
    QCOMPARE(ready.count(), 1);
    QCOMPARE(navigator_->GetLocation(), Host(volume3_));
    QCOMPARE(Names(navigator_->GetItems()),
             (QStringList{QStringLiteral("001.jpg"), QStringLiteral("002.jpg")}));
}

QString TestContentNavigator::AddManyPages()
{
    const QString folder = manga_ + QStringLiteral("/many");
    QList<FakeBackend::Entry> pages;
    for (int i = 0; i < ContentNavigator::kBackgroundSortItems; ++i) {
        pages.append(
            {QStringLiteral("%1.jpg").arg(i, 4, 10, QLatin1Char('0')), NodeKind::Image, i + 1});
    }
    backend_->AddFolder(folder, pages);
    return folder;
}

void TestContentNavigator::setSortOptions_manyItems_sortsInTheBackground()
{
    // As many items as take long to sort (docs/milestones/
    // M32-performance-settings.md, VFS-09): sorted on a listing thread, the
    // window not stopped meanwhile; the items as they were until then.
    const QString folder = AddManyPages();
    NavigateAndWait(Host(folder));
    const QStringList before = Names(navigator_->GetItems());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QSignalSpy busy(navigator_.get(), &ContentNavigator::BusyChanged);

    navigator_->SetSortOptions(SortOptions{SortKey::Size, true});

    QCOMPARE(ready.count(), 0);
    QVERIFY(navigator_->IsSorting());
    QVERIFY(navigator_->IsBusy());
    QCOMPARE(Names(navigator_->GetItems()), before);
    QVERIFY(ready.wait());
    QVERIFY(!navigator_->IsSorting());
    QVERIFY(!navigator_->IsBusy());
    QCOMPARE(busy.count(), 2);
    QCOMPARE(navigator_->GetItems().constFirst().name, before.constLast());  // the largest first
    QCOMPARE(navigator_->GetItems().constLast().name, before.constFirst());
}

void TestContentNavigator::setSortOptions_manyItemsSortedAgainMeanwhile_onlyTheLastOrderArrives()
{
    const QString folder = AddManyPages();
    NavigateAndWait(Host(folder));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->SetSortOptions(SortOptions{SortKey::Size, true});
    navigator_->SetSortOptions(SortOptions{SortKey::Size, false});
    QTRY_COMPARE(ready.count(), 1);
    navigator_->WaitForBackgroundListing();
    QCoreApplication::processEvents();
    QCOMPARE(ready.count(), 1);
    QCOMPARE(navigator_->GetItems().constFirst().name, QStringLiteral("0000.jpg"));
}

void TestContentNavigator::setSortOptions_manyItemsListedAgainMeanwhile_onlyTheListingArrives()
{
    // The listing has the new order: the sort's result is not waited for.
    const QString folder = AddManyPages();
    NavigateAndWait(Host(folder));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->SetSortOptions(SortOptions{SortKey::Size, true});
    navigator_->Refresh();
    QVERIFY(!navigator_->IsSorting());
    QTRY_COMPARE(ready.count(), 1);
    navigator_->WaitForBackgroundListing();
    QCoreApplication::processEvents();
    QCOMPARE(ready.count(), 1);
    QCOMPARE(navigator_->GetItems().constFirst().name, QStringLiteral("0999.jpg"));
}

void TestContentNavigator::setSortOptions_manyItemsWhileListing_arriveInTheNewOrder()
{
    // The order changed while listing: the result sorted again in the
    // background, not on the main thread, nor listed again.
    const QString folder = AddManyPages();
    const int listed = backend_->GetListCount();
    backend_->Block(folder);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(Host(folder));
    navigator_->SetSortOptions(SortOptions{SortKey::Size, true});
    backend_->Unblock(folder);
    QTRY_COMPARE(ready.count(), 1);
    navigator_->WaitForBackgroundListing();
    QCoreApplication::processEvents();
    QCOMPARE(ready.count(), 1);
    QCOMPARE(navigator_->GetItems().constFirst().name, QStringLiteral("0999.jpg"));
    QCOMPARE(backend_->GetListCount(), listed + 1);
}

void TestContentNavigator::setSortOptions_manyItemsWhileLookingBeside_notWaitingForIt()
{
    // Sorting again has a thread of its own (the code review of the first
    // delivery, docs/milestones/M32-performance-settings.md): the folders
    // beside looked for on the listing threads (FindSibling(), the panels at
    // the last page; a slow parent on a network) do not hold it up.
    const QString folder = AddManyPages();
    NavigateAndWait(Host(folder));
    backend_->Block(manga_);  // the parent: looking beside waits
    const auto unblock = qScopeGuard([this] { backend_->Unblock(manga_); });
    for (int i = 0; i < 4; ++i) {  // each listing thread (kListingThreads)
        navigator_->FindSibling(1);
    }
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->SetSortOptions(SortOptions{SortKey::Size, true});
    QTRY_COMPARE(ready.count(), 1);
    QCOMPARE(navigator_->GetItems().constFirst().name, QStringLiteral("0999.jpg"));
}

void TestContentNavigator::moveSelection_whileSorting_selectedOnceSorted()
{
    // The current item moved while sorting (the thumbnails view tells): that
    // one is selected once sorted, not the one current when it started.
    const QString folder = AddManyPages();
    NavigateAndWait(Host(folder));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->SetSortOptions(SortOptions{SortKey::Size, true},
                               Host(folder + QStringLiteral("/0001.jpg")));
    navigator_->MoveSelection(Host(folder + QStringLiteral("/0002.jpg")));
    QTRY_COMPARE(ready.count(), 1);
    QCOMPARE(navigator_->GetSelection(), Host(folder + QStringLiteral("/0002.jpg")));
}

void TestContentNavigator::moveSelection_notSorting_keepsTheSelection()
{
    NavigateAndWait(Host(work_));
    navigator_->SetSortOptions(SortOptions{SortKey::Size, true}, Host(volume3_));
    navigator_->MoveSelection(Host(volume1_));
    QCOMPARE(navigator_->GetSelection(), Host(volume3_));
}

void TestContentNavigator::setSortOptions_afterListing_resortsWithoutListingAgain()
{
    NavigateAndWait(Host(work_));
    const int listed = backend_->GetListCount();
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);

    navigator_->SetSortOptions(SortOptions{SortKey::Size, true}, Host(volume3_));

    QCOMPARE(ready.count(), 1);  // at once: the items are sorted in memory
    QCOMPARE(backend_->GetListCount(), listed);
    QCOMPARE(navigator_->GetSortOptions(), (SortOptions{SortKey::Size, true}));
    QCOMPARE(Names(navigator_->GetItems()),
             (QStringList{QStringLiteral("第02卷.zip"), QStringLiteral("第01卷.zip"),
                          QStringLiteral("第03卷"), QStringLiteral("cover.jpg"),
                          QStringLiteral("notes.txt")}));
    QCOMPARE(navigator_->GetSelection(), std::optional(Host(volume3_)));
}

void TestContentNavigator::getImages_mixedItems_returnsOnlyImages()
{
    NavigateAndWait(Host(work_));
    QCOMPARE(Names(navigator_->GetImages()), QStringList{QStringLiteral("cover.jpg")});
}

void TestContentNavigator::goToNextSibling_insideVolume_movesToNextVolume()
{
    // Found in the background (M7-R5): the location changes once found.
    NavigateAndWait(Host(volume1_));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QSignalSpy not_found(navigator_.get(), &ContentNavigator::FolderNotFound);
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(navigator_->IsFindingFolder());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume2_));
    QVERIFY(!navigator_->IsFindingFolder());
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume3_));
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(not_found.wait());  // the last volume
    QCOMPARE(not_found.takeFirst().at(0).toInt(), 1);
    QCOMPARE(navigator_->GetLocation(), Host(volume3_));
}

void TestContentNavigator::goToPreviousSibling_atFirst_saysFolderNotFound()
{
    NavigateAndWait(Host(volume2_));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QSignalSpy not_found(navigator_.get(), &ContentNavigator::FolderNotFound);
    QVERIFY(navigator_->GoToPreviousSibling());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume1_));
    QVERIFY(navigator_->GoToPreviousSibling());
    QVERIFY(not_found.wait());
    QCOMPARE(not_found.takeFirst().at(0).toInt(), -1);
    QCOMPARE(navigator_->GetLocation(), Host(volume1_));
}

void TestContentNavigator::goToSibling_series_stopsAtEveryFolderAndArchive()
{
    // As in a file manager, every folder and archive: those without images
    // too, and those that cannot be read (this Vfs has no archive backend),
    // in both modes (docs/milestones/M9.5-keyboard.md, 切換資料夾的規則).
    const QString series = QStringLiteral("D:/漫畫/作品B");
    backend_->AddFolder(series, {{QStringLiteral("第01卷"), NodeKind::Folder},
                                 {QStringLiteral("第02卷"), NodeKind::Folder},
                                 {QStringLiteral("第03卷.zip"), NodeKind::Archive},
                                 {QStringLiteral("第04卷"), NodeKind::Folder}});
    backend_->AddFolder(series + QStringLiteral("/第01卷"), {{QStringLiteral("001.jpg")}});
    backend_->AddFolder(series + QStringLiteral("/第02卷"),
                        {{QStringLiteral("notes.txt"), NodeKind::Other}});
    backend_->AddFolder(series + QStringLiteral("/第04卷"), {{QStringLiteral("001.jpg")}});
    NavigateAndWait(Host(series + QStringLiteral("/第01卷")));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QSignalSpy not_found(navigator_.get(), &ContentNavigator::FolderNotFound);
    for (const char* volume : {"/第02卷", "/第03卷.zip", "/第04卷"}) {
        QVERIFY(navigator_->GoToNextSibling());
        QVERIFY(ready.wait());
        QCOMPARE(navigator_->GetLocation(), Host(series + QString::fromUtf8(volume)));
    }
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(not_found.wait());  // the last
    QCOMPARE(not_found.takeFirst().at(0).toInt(), 1);
    QVERIFY(navigator_->GoToPreviousSibling());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(series + QStringLiteral("/第03卷.zip")));
    QVERIFY(navigator_->GoBack());  // each a step in the history
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(series + QStringLiteral("/第04卷")));
}

void TestContentNavigator::goToSibling_whileFinding_doesNotSearchAgain()
{
    NavigateAndWait(Host(volume3_));
    backend_->Block(work_);  // the parent: the search waits there
    QVERIFY(navigator_->GoToPreviousSibling());
    QVERIFY(!navigator_->GoToPreviousSibling());
    QVERIFY(!navigator_->GoToNextSibling());
    QSignalSpy location_changed(navigator_.get(), &ContentNavigator::LocationChanged);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    backend_->Unblock(work_);
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume2_));
    QCOMPARE(location_changed.count(), 1);
}

void TestContentNavigator::resetPathsInArchives_whileFindingAFolder_toldTheSearchEnded()
{
    // A search dropped without a listing to follow (a folder, not an
    // archive, shown): who waits for it is told (docs/milestones/
    // M24-core-fixes.md).
    NavigateAndWait(Host(volume3_));
    QSignalSpy canceled(navigator_.get(), &ContentNavigator::FolderSearchCanceled);
    navigator_->CancelFolderSearch();  // none running: nothing to tell
    QCOMPARE(canceled.count(), 0);
    backend_->Block(work_);  // the parent: the search waits there
    const auto unblock = qScopeGuard([this] { backend_->Unblock(work_); });
    QVERIFY(navigator_->GoToPreviousSibling());
    navigator_->ResetPathsInArchives();
    QVERIFY(!navigator_->IsFindingFolder());
    QCOMPARE(canceled.count(), 1);
}

void TestContentNavigator::goToSibling_locationChangesMeanwhile_dropsTheSearch()
{
    NavigateAndWait(Host(volume3_));
    backend_->Block(work_);  // the parent: the search waits there
    QVERIFY(navigator_->GoToPreviousSibling());
    NavigateAndWait(Host(manga_));  // elsewhere meanwhile
    QVERIFY(!navigator_->IsFindingFolder());
    QSignalSpy location_changed(navigator_.get(), &ContentNavigator::LocationChanged);
    QSignalSpy not_found(navigator_.get(), &ContentNavigator::FolderNotFound);
    backend_->Unblock(work_);
    navigator_->WaitForBackgroundListing();
    QCoreApplication::processEvents();
    QCOMPARE(location_changed.count(), 0);
    QCOMPARE(not_found.count(), 0);
    QCOMPARE(navigator_->GetLocation(), Host(manga_));
}

void TestContentNavigator::goToSibling_locationChangesWhileFinding_toldCanceled()
{
    // RD-03, PV-01 (M31.5): another location gone to while the folder beside
    // was looked for dropped the search without a word: the modes of pages,
    // waiting for it, took the location gone to for it (its first or last
    // page, the hint with its name). Told as CancelFolderSearch() tells it.
    NavigateAndWait(Host(volume3_));
    backend_->Block(work_);  // the parent: the search waits there
    const auto unblock = qScopeGuard([this] { backend_->Unblock(work_); });
    QVERIFY(navigator_->GoToPreviousSibling());
    QSignalSpy canceled(navigator_.get(), &ContentNavigator::FolderSearchCanceled);
    NavigateAndWait(Host(manga_));
    QCOMPARE(canceled.count(), 1);
    backend_->Unblock(work_);
    navigator_->WaitForBackgroundListing();
    QCoreApplication::processEvents();
    QCOMPARE(canceled.count(), 1);
}

void TestContentNavigator::goToSibling_locationChangesBeforeTheFolderFoundIsListed_toldCanceled()
{
    // RD-03, PV-01 (M31.5): found and gone to, not listed yet (the modes
    // of pages wait for its listing): another location gone to then was
    // taken for it too.
    NavigateAndWait(Host(volume1_));
    QSignalSpy changed(navigator_.get(), &ContentNavigator::LocationChanged);
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(changed.wait());  // gone there; its listing comes later
    QCOMPARE(navigator_->GetLocation(), Host(volume2_));
    QVERIFY(!navigator_->IsFindingFolder());
    QSignalSpy canceled(navigator_.get(), &ContentNavigator::FolderSearchCanceled);
    NavigateAndWait(Host(manga_));
    QCOMPARE(canceled.count(), 1);
}

void TestContentNavigator::goToSibling_folderFoundListed_nothingCanceledAfter()
{
    // Listed, it was reached: another location after it is only another.
    NavigateAndWait(Host(volume1_));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoToNextSibling());
    QTRY_VERIFY(!ready.isEmpty() && navigator_->GetLocation() == Host(volume2_) &&
                !navigator_->IsListing());
    QSignalSpy canceled(navigator_.get(), &ContentNavigator::FolderSearchCanceled);
    NavigateAndWait(Host(manga_));
    QCOMPARE(canceled.count(), 0);
}

void TestContentNavigator::goToSibling_anotherLocationAsItIsGoneTo_toldCanceledOnce()
{
    // A slot of LocationChanged goes elsewhere as the folder found is gone to
    // (code review, M31.5): the folder found is not reached, told at once;
    // the location reached is not taken for it, nor is a later one told.
    NavigateAndWait(Host(volume1_));
    QSignalSpy canceled(navigator_.get(), &ContentNavigator::FolderSearchCanceled);
    bool redirected = false;
    const QMetaObject::Connection redirect =
        connect(navigator_.get(), &ContentNavigator::LocationChanged, this,
                [this, &redirected](const VfsPath& location) {
                    if (!redirected && location == Host(volume2_)) {
                        redirected = true;
                        navigator_->Navigate(Host(manga_));
                    }
                });
    const auto disconnect_it = qScopeGuard([&redirect] { QObject::disconnect(redirect); });
    QVERIFY(navigator_->GoToNextSibling());
    QTRY_VERIFY(redirected && navigator_->GetLocation() == Host(manga_) &&
                !navigator_->IsListing());
    QCOMPARE(canceled.count(), 1);
    NavigateAndWait(Host(volume3_));
    QCOMPARE(canceled.count(), 1);
}

void TestContentNavigator::findSibling_next_toldWithoutGoingThere()
{
    // The name of the next volume, for the end of the reading mode
    // (docs/milestones/M14-reading-mode.md, 一本的結尾): the location stays.
    NavigateAndWait(Host(volume1_));
    QSignalSpy found(navigator_.get(), &ContentNavigator::SiblingFound);
    QSignalSpy location_changed(navigator_.get(), &ContentNavigator::LocationChanged);
    navigator_->FindSibling(1);
    QVERIFY(!navigator_->IsFindingFolder());  // going there still possible
    QVERIFY(found.wait());
    QCOMPARE(found.first().at(0).toInt(), 1);
    const auto result = found.first().at(1).value<SiblingResult>();
    QVERIFY(result.folder.has_value());
    QCOMPARE(*result.folder, Host(volume2_));
    QCOMPARE(location_changed.count(), 0);
    QCOMPARE(navigator_->GetLocation(), Host(volume1_));
}

void TestContentNavigator::findSibling_atTheEnd_toldWhyNone()
{
    NavigateAndWait(Host(volume3_));
    QSignalSpy found(navigator_.get(), &ContentNavigator::SiblingFound);
    navigator_->FindSibling(1);
    QVERIFY(found.wait());
    const auto result = found.first().at(1).value<SiblingResult>();
    QVERIFY(!result.folder.has_value());
    QCOMPARE(result.failure, SiblingFailure::AtEnd);
}

void TestContentNavigator::findSibling_parentThrows_toldWhyNone()
{
    NavigateAndWait(Host(volume3_));
    backend_->ThrowOnList(work_);  // the parent
    QSignalSpy found(navigator_.get(), &ContentNavigator::SiblingFound);
    navigator_->FindSibling(1);
    QVERIFY(found.wait());
    const auto result = found.first().at(1).value<SiblingResult>();
    QVERIFY(!result.folder.has_value());
    QCOMPARE(result.failure, SiblingFailure::ParentNotListed);
    QVERIFY(result.error.has_value());
    QCOMPARE(result.error->kind, VfsError::Kind::OutOfMemory);
    QCOMPARE(result.error->path, Host(work_));
}

void TestContentNavigator::findSibling_locationChangesMeanwhile_notTold()
{
    NavigateAndWait(Host(volume3_));
    backend_->Block(work_);  // the parent: the search waits there
    navigator_->FindSibling(-1);
    NavigateAndWait(Host(manga_));  // elsewhere meanwhile
    QSignalSpy found(navigator_.get(), &ContentNavigator::SiblingFound);
    backend_->Unblock(work_);
    navigator_->WaitForBackgroundListing();
    QCoreApplication::processEvents();
    QCOMPARE(found.count(), 0);
}

void TestContentNavigator::cancelFolderSearch_whileFinding_dropsTheSearch()
{
    const QString series = QStringLiteral("D:/漫畫/作品B");
    backend_->AddFolder(series, {{QStringLiteral("第01卷"), NodeKind::Folder},
                                 {QStringLiteral("第02卷"), NodeKind::Folder}});
    backend_->AddFolder(series + QStringLiteral("/第01卷"), {{QStringLiteral("001.jpg")}});
    backend_->AddFolder(series + QStringLiteral("/第02卷"), {{QStringLiteral("001.jpg")}});
    NavigateAndWait(Host(series + QStringLiteral("/第01卷")));
    backend_->Block(series);
    QVERIFY(navigator_->GoToNextSibling());
    navigator_->CancelFolderSearch();
    QVERIFY(!navigator_->IsFindingFolder());
    QSignalSpy location_changed(navigator_.get(), &ContentNavigator::LocationChanged);
    backend_->Unblock(series);
    navigator_->WaitForBackgroundListing();
    QCoreApplication::processEvents();
    QCOMPARE(location_changed.count(), 0);  // found, but not gone to
    QCOMPARE(navigator_->GetLocation(), Host(series + QStringLiteral("/第01卷")));
    QVERIFY(navigator_->GoToNextSibling());  // a new search
}

void TestContentNavigator::navigate_fileInArchive_selectsItInItsFolder()
{
    // A file in an archive as the location (a path on the command line,
    // where only images are known by their names): its folder, with the
    // file selected, as for a file on the disk. In place of the file in the
    // history: going back does not come to it again.
    const QString zip = QStringLiteral("D:/漫畫/第1卷.zip");
    FakeBackend archives;
    archives.AddArchiveFolder(
        VfsPath{zip, QString()},
        {{QStringLiteral("readme.txt"), NodeKind::Other}, {QStringLiteral("001.jpg")}});
    archives.SetError(VfsPath{zip, QStringLiteral("readme.txt")}, VfsError::Kind::NotAFolder);
    Vfs vfs(*backend_, archives);
    ContentNavigator navigator(vfs);
    QSignalSpy location_changed(&navigator, &ContentNavigator::LocationChanged);
    QSignalSpy ready(&navigator, &ContentNavigator::ItemsReady);
    navigator.Navigate(VfsPath{zip, QStringLiteral("readme.txt")});
    QVERIFY(ready.wait());
    QCOMPARE(navigator.GetLocation(), (VfsPath{zip, QString()}));
    QVERIFY(!navigator.GetError());
    QCOMPARE(navigator.GetItems().size(), 2);
    QCOMPARE(navigator.GetSelection(), std::optional(VfsPath{zip, QStringLiteral("readme.txt")}));
    QVERIFY(!navigator.CanGoBack());
    QCOMPARE(location_changed.count(), 2);  // the file, then its folder
    QCOMPARE(location_changed.last().at(0).value<VfsPath>(), (VfsPath{zip, QString()}));
}

void TestContentNavigator::resetPathsInArchives_history_goesToTheArchivesRoots()
{
    // The names in archives decoded with another encoding: the paths in them
    // in the history may not be found. Those steps go to the archive's root,
    // as one step; nothing in it is selected by a path of the names before.
    const QString zip = QStringLiteral("D:/漫畫/第1卷.zip");
    FakeBackend archives;
    archives.AddArchiveFolder(VfsPath{zip, QString()},
                              {{QStringLiteral("第1話"), NodeKind::Folder}});
    archives.AddArchiveFolder(VfsPath{zip, QStringLiteral("第1話")},
                              {{QStringLiteral("sub"), NodeKind::Folder}});
    archives.AddArchiveFolder(VfsPath{zip, QStringLiteral("第1話/sub")},
                              {{QStringLiteral("001.jpg")}});
    Vfs vfs(*backend_, archives);
    ContentNavigator navigator(vfs);
    QSignalSpy ready(&navigator, &ContentNavigator::ItemsReady);
    for (const VfsPath& location :
         {Host(manga_), VfsPath{zip, QString()}, VfsPath{zip, QStringLiteral("第1話")},
          VfsPath{zip, QStringLiteral("第1話/sub")}}) {
        navigator.Navigate(location);
        QVERIFY(ready.wait());
    }
    QVERIFY(navigator.GoBack());  // to 第1話, with sub forward
    QVERIFY(ready.wait());

    navigator.ResetPathsInArchives();
    QVERIFY(ready.wait());
    QCOMPARE(navigator.GetLocation(), (VfsPath{zip, QString()}));
    QVERIFY(!navigator.GetSelection());
    QVERIFY(!navigator.CanGoForward());  // sub: the same root
    QVERIFY(navigator.GoBack());         // the folder, not the archive again
    QVERIFY(ready.wait());
    QCOMPARE(navigator.GetLocation(), Host(manga_));
    QCOMPARE(navigator.GetSelection(), std::optional(VfsPath{zip, QString()}));
    QVERIFY(!navigator.CanGoBack());
}

void TestContentNavigator::resetPathsInArchives_oneArchive_othersStay()
{
    // An encoding chosen for one archive (M17): its paths go, another
    // archive's stay; elsewhere the location stays, not listed again.
    const QString first = QStringLiteral("D:/漫畫/第1卷.zip");
    const QString second = QStringLiteral("D:/漫畫/第2卷.zip");
    FakeBackend archives;
    for (const QString& zip : {first, second}) {
        archives.AddArchiveFolder(VfsPath{zip, QString()},
                                  {{QStringLiteral("第1話"), NodeKind::Folder}});
        archives.AddArchiveFolder(VfsPath{zip, QStringLiteral("第1話")},
                                  {{QStringLiteral("001.jpg")}});
    }
    Vfs vfs(*backend_, archives);
    ContentNavigator navigator(vfs);
    QSignalSpy ready(&navigator, &ContentNavigator::ItemsReady);
    for (const VfsPath& location : {VfsPath{first, QStringLiteral("第1話")},
                                    VfsPath{second, QStringLiteral("第1話")}, Host(manga_)}) {
        navigator.Navigate(location);
        QVERIFY(ready.wait());
    }
    QSignalSpy location_changed(&navigator, &ContentNavigator::LocationChanged);
    navigator.ResetPathsInArchives(first);
    QCOMPARE(location_changed.count(), 0);  // not in it
    QVERIFY(navigator.GoBack());
    QVERIFY(ready.wait());
    QCOMPARE(navigator.GetLocation(), (VfsPath{second, QStringLiteral("第1話")}));
    QVERIFY(navigator.GoBack());
    QVERIFY(ready.wait());
    QCOMPARE(navigator.GetLocation(), (VfsPath{first, QString()}));
}

void TestContentNavigator::clear_whileListing_forgetsLocationAndHistory()
{
    NavigateAndWait(Host(manga_));
    backend_->Block(work_);
    navigator_->Navigate(Host(work_));  // still listing
    QSignalSpy location_changed(navigator_.get(), &ContentNavigator::LocationChanged);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);

    navigator_->Clear();

    QCOMPARE(location_changed.count(), 1);
    QVERIFY(location_changed[0][0].value<VfsPath>().host.isEmpty());
    QVERIFY(navigator_->GetLocation().host.isEmpty());
    QVERIFY(navigator_->GetItems().isEmpty());
    QVERIFY(!navigator_->IsListing());
    QVERIFY(!navigator_->CanGoBack());
    QVERIFY(!navigator_->CanGoUp());
    // The listing that was still running is dropped.
    backend_->Unblock(work_);
    navigator_->WaitForBackgroundListing();
    QCoreApplication::processEvents();
    QCOMPARE(ready.count(), 0);
}

void TestContentNavigator::setSortOptions_noLocation_onlyStoresTheOrder()
{
    // With the prompt on screen, there is no folder to show as empty.
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->SetSortOptions(SortOptions{SortKey::Size, true});
    QCOMPARE(ready.count(), 0);
    QCOMPARE(navigator_->GetSortOptions(), (SortOptions{SortKey::Size, true}));

    NavigateAndWait(Host(manga_));
    navigator_->Clear();
    navigator_->SetSortOptions(SortOptions{});
    QCOMPARE(ready.count(), 1);  // only the listing of manga_
}

void TestContentNavigator::refresh_whileListing_keepsTheSelectionToRestore()
{
    NavigateAndWait(Host(volume3_));
    backend_->Block(work_);
    QVERIFY(navigator_->GoUp());  // will select volume3_ once listed
    navigator_->Refresh();        // nothing selected yet: keep volume3_
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    backend_->Unblock(work_);
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetSelection(), std::optional(Host(volume3_)));
}

void TestContentNavigator::goToSibling_noneFound_saysWhy_data()
{
    // docs/milestones/M10-progress-diagnostics.md (M9.5-R2): not always the
    // end; the user is told which.
    QTest::addColumn<QString>("location");
    QTest::addColumn<int>("step");
    QTest::addColumn<QString>("change");  // what happens to the parent before the search
    QTest::addColumn<int>("failure");
    QTest::addColumn<bool>("with_error");

    QTest::newRow("the last") << volume3_ << 1 << QString() << int(SiblingFailure::AtEnd) << false;
    QTest::newRow("the first") << volume1_ << -1 << QString() << int(SiblingFailure::AtEnd)
                               << false;
    QTest::newRow("a root") << root_ << 1 << QString() << int(SiblingFailure::AtRoot) << false;
    QTest::newRow("parent not listed")
        << volume1_ << 1 << QStringLiteral("deny") << int(SiblingFailure::ParentNotListed) << true;
    QTest::newRow("not in the parent")
        << volume1_ << 1 << QStringLiteral("rename") << int(SiblingFailure::NotInParent) << false;
}

void TestContentNavigator::goToSibling_noneFound_saysWhy()
{
    QFETCH(QString, location);
    QFETCH(int, step);
    QFETCH(QString, change);
    QFETCH(int, failure);
    QFETCH(bool, with_error);
    NavigateAndWait(Host(location));
    if (change == u"deny") {
        backend_->SetError(work_, VfsError::Kind::AccessDenied);
    } else if (change == u"rename") {
        // Renamed elsewhere: the parent lists it by another name.
        backend_->AddFolder(work_, {{QStringLiteral("第01卷（改名）.zip"), NodeKind::Archive},
                                    {QStringLiteral("第02卷.zip"), NodeKind::Archive}});
    }
    QSignalSpy not_found(navigator_.get(), &ContentNavigator::FolderNotFound);

    QVERIFY(step > 0 ? navigator_->GoToNextSibling() : navigator_->GoToPreviousSibling());
    QVERIFY(not_found.wait());

    QCOMPARE(not_found.takeFirst().at(0).toInt(), step);
    const SiblingResult& result = navigator_->GetFolderNotFound();
    QVERIFY(!result.folder);
    QCOMPARE(int(result.failure), failure);
    QCOMPARE(result.error.has_value(), with_error);
    if (with_error) {
        QCOMPARE(result.error->kind, VfsError::Kind::AccessDenied);
        QCOMPARE(result.error->path, Host(work_));
    }
    QCOMPARE(navigator_->GetLocation(), Host(location));
}

void TestContentNavigator::goToSibling_parentThrows_saysWhy()
{
    NavigateAndWait(Host(volume1_));
    backend_->ThrowOnList(work_);  // the parent
    QSignalSpy not_found(navigator_.get(), &ContentNavigator::FolderNotFound);
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(not_found.wait());
    const SiblingResult& result = navigator_->GetFolderNotFound();
    QVERIFY(!result.folder);
    QCOMPARE(result.failure, SiblingFailure::ParentNotListed);
    QVERIFY(result.error.has_value());
    QCOMPARE(result.error->kind, VfsError::Kind::OutOfMemory);
    QCOMPARE(navigator_->GetLocation(), Host(volume1_));
    QVERIFY(!navigator_->IsBusy());
}

void TestContentNavigator::isBusy_navigateAndRefresh_untilListed()
{
    // What the user waits for (docs/milestones/
    // M16.5-loading-and-reading-animation.md, 載入提示): a listing, told
    // when it starts and ends.
    QSignalSpy busy(navigator_.get(), &ContentNavigator::BusyChanged);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(!navigator_->IsBusy());
    navigator_->Navigate(Host(work_));
    QVERIFY(navigator_->IsBusy());
    QCOMPARE(busy.count(), 1);
    QVERIFY(ready.wait());
    QVERIFY(!navigator_->IsBusy());
    QCOMPARE(busy.count(), 2);
    navigator_->Refresh();
    QVERIFY(navigator_->IsBusy());
    QCOMPARE(busy.count(), 3);
    QVERIFY(ready.wait());
    QVERIFY(!navigator_->IsBusy());
    QCOMPARE(busy.count(), 4);
}

void TestContentNavigator::isBusy_goToNextSibling_untilTheFolderFoundIsListed()
{
    // The next volume found, then listed: one wait, not ended between.
    NavigateAndWait(Host(volume1_));
    QSignalSpy busy(navigator_.get(), &ContentNavigator::BusyChanged);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(navigator_->IsBusy());
    QCOMPARE(busy.count(), 1);
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume2_));
    QVERIFY(!navigator_->IsBusy());
    QCOMPARE(busy.count(), 2);
    // None after the last: the search ends.
    NavigateAndWait(Host(volume3_));
    busy.clear();
    QSignalSpy not_found(navigator_.get(), &ContentNavigator::FolderNotFound);
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(not_found.wait());
    QVERIFY(!navigator_->IsBusy());
    QCOMPARE(busy.count(), 2);
}

void TestContentNavigator::isBusy_findSibling_notBusy()
{
    // The name of the next volume, looked up in the background (M14, 一本
    // 的結尾): nothing the user waits for.
    NavigateAndWait(Host(volume1_));
    QSignalSpy busy(navigator_.get(), &ContentNavigator::BusyChanged);
    QSignalSpy found(navigator_.get(), &ContentNavigator::SiblingFound);
    navigator_->FindSibling(1);
    QVERIFY(!navigator_->IsBusy());
    QVERIFY(found.wait());
    QVERIFY(!navigator_->IsBusy());
    QCOMPARE(busy.count(), 0);
}

void TestContentNavigator::isBusy_clearOrCancel_notBusy()
{
    QSignalSpy busy(navigator_.get(), &ContentNavigator::BusyChanged);
    navigator_->Navigate(Host(work_));
    QVERIFY(navigator_->IsBusy());
    navigator_->Clear();
    QVERIFY(!navigator_->IsBusy());
    QCOMPARE(busy.count(), 2);
    NavigateAndWait(Host(volume1_));
    busy.clear();
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(navigator_->IsBusy());
    navigator_->CancelFolderSearch();
    QVERIFY(!navigator_->IsBusy());
    QCOMPARE(busy.count(), 2);
}

void TestContentNavigator::OpenResultAndWait(const QList<VfsPath>& results, const VfsPath& result)
{
    NavigateAndWait(Host(manga_));
    navigator_->SetHistoryTag(9);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->OpenResult(9, QStringLiteral("卷"), results, result);
    QVERIFY(ready.wait());
}

void TestContentNavigator::openResult_nextAndPrevious_theResultsInTheirOrder()
{
    QSignalSpy browsing(navigator_.get(), &ContentNavigator::ResultsBrowsingChanged);
    OpenResultAndWait({Host(volume3_), Host(volume1_), Host(volume2_)}, Host(volume3_));
    QCOMPARE(navigator_->GetLocation(), Host(volume3_));
    QVERIFY(navigator_->IsBrowsingResults());
    QCOMPARE(navigator_->GetResultsTag(), quint64(9));
    QCOMPARE(navigator_->GetResultsText(), QStringLiteral("卷"));
    QCOMPARE(navigator_->GetResultIndex(), 0);
    QCOMPARE(navigator_->GetResultCount(), 3);
    QCOMPARE(browsing.count(), 1);
    // The results' order, not the folder's (第03卷 is its last).
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(navigator_->IsFindingFolder());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume1_));
    QCOMPARE(navigator_->GetResultIndex(), 1);
    QCOMPARE(browsing.count(), 2);
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume2_));
    // At their end: said so.
    QSignalSpy not_found(navigator_.get(), &ContentNavigator::FolderNotFound);
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(not_found.wait());
    QCOMPARE(not_found.first().at(0).toInt(), 1);
    QVERIFY(navigator_->GetFolderNotFound().in_results);
    QCOMPARE(navigator_->GetFolderNotFound().failure, SiblingFailure::AtEnd);
    QCOMPARE(navigator_->GetLocation(), Host(volume2_));
    QVERIFY(!navigator_->IsFindingFolder());
    QVERIFY(navigator_->GoToPreviousSibling());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume1_));
    // Each a place in the history, browsing them.
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume2_));
    QCOMPARE(navigator_->GetResultIndex(), 2);
    QVERIFY(navigator_->GoBack());
    QVERIFY(navigator_->GoBack());
    QCOMPARE(navigator_->GetLocation(), Host(volume3_));
    QVERIFY(navigator_->IsBrowsingResults());
    QVERIFY(navigator_->GoBack());
    QCOMPARE(navigator_->GetLocation(), Host(manga_));  // the place showing them: not browsing
    QVERIFY(!navigator_->IsBrowsingResults());
    QCOMPARE(navigator_->GetHistoryTag(), quint64(9));
}

void TestContentNavigator::findSibling_browsingResults_theResultBeside()
{
    OpenResultAndWait({Host(volume3_), Host(volume1_)}, Host(volume3_));
    QSignalSpy found(navigator_.get(), &ContentNavigator::SiblingFound);
    navigator_->FindSibling(1);
    QVERIFY(found.wait());
    auto result = found.first().at(1).value<SiblingResult>();
    QVERIFY(result.in_results);
    QCOMPARE(result.folder, std::optional(Host(volume1_)));
    navigator_->FindSibling(-1);
    QVERIFY(found.wait());
    result = found.last().at(1).value<SiblingResult>();
    QVERIFY(result.in_results);
    QVERIFY(!result.folder.has_value());
    QCOMPARE(navigator_->GetLocation(), Host(volume3_));
}

void TestContentNavigator::browsingResults_elsewhere_notBrowsingBackBrowsesAgain()
{
    OpenResultAndWait({Host(volume3_), Host(volume1_)}, Host(volume3_));
    QSignalSpy browsing(navigator_.get(), &ContentNavigator::ResultsBrowsingChanged);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoUp());
    QVERIFY(ready.wait());
    QVERIFY(!navigator_->IsBrowsingResults());
    QCOMPARE(navigator_->GetResultIndex(), -1);
    QCOMPARE(browsing.count(), 1);
    // The folders beside.
    QSignalSpy not_found(navigator_.get(), &ContentNavigator::FolderNotFound);
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(not_found.wait());
    QVERIFY(!navigator_->GetFolderNotFound().in_results);
    // Back where it was browsing them.
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QVERIFY(navigator_->IsBrowsingResults());
    QCOMPARE(browsing.count(), 2);
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume1_));
}

void TestContentNavigator::stopBrowsingResults_theFoldersBesideAgain()
{
    OpenResultAndWait({Host(volume3_), Host(volume1_)}, Host(volume3_));
    QSignalSpy browsing(navigator_.get(), &ContentNavigator::ResultsBrowsingChanged);
    navigator_->StopBrowsingResults();
    QVERIFY(!navigator_->IsBrowsingResults());
    QCOMPARE(navigator_->GetResultsTag(), quint64(0));
    QVERIFY(navigator_->GetResultsText().isEmpty());
    QCOMPARE(browsing.count(), 1);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoToPreviousSibling());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume2_));  // beside it
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QVERIFY(!navigator_->IsBrowsingResults());  // nor where it was
}

void TestContentNavigator::goBackToResults_toThePlaceShowingThem()
{
    QVERIFY(!navigator_->GoBackToResults());
    OpenResultAndWait({Host(volume3_), Host(volume1_)}, Host(volume3_));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(ready.wait());
    QVERIFY(navigator_->GoBackToResults());
    QCOMPARE(navigator_->GetLocation(), Host(manga_));
    QCOMPARE(navigator_->GetHistoryTag(), quint64(9));
    QVERIFY(ready.wait());
    QVERIFY(navigator_->CanGoForward());      // the results opened, forward
    QVERIFY(!navigator_->GoBackToResults());  // not browsing them there
    QVERIFY(navigator_->GoForward());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume3_));
    QVERIFY(navigator_->IsBrowsingResults());
}

void TestContentNavigator::setResults_moreFound_browsedAndTold()
{
    OpenResultAndWait({Host(volume3_)}, Host(volume3_));
    QSignalSpy browsing(navigator_.get(), &ContentNavigator::ResultsBrowsingChanged);
    navigator_->SetResults(8, {Host(volume3_), Host(volume2_)});  // another search's
    QCOMPARE(navigator_->GetResultCount(), 1);
    QCOMPARE(browsing.count(), 0);
    navigator_->SetResults(9, {Host(volume3_), Host(volume2_)});
    QCOMPARE(navigator_->GetResultCount(), 2);
    QCOMPARE(browsing.count(), 1);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume2_));
}

void TestContentNavigator::renamePaths_results_followTheNewNames()
{
    const QString renamed = QStringLiteral("D:/漫畫/作品A/第01卷 改.zip");
    backend_->AddFolder(renamed, {{QStringLiteral("001.jpg")}});
    OpenResultAndWait({Host(volume3_), Host(volume1_)}, Host(volume3_));
    navigator_->RenamePaths(volume1_, renamed);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoToNextSibling());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(renamed));
    QCOMPARE(navigator_->GetResultIndex(), 1);
}

void TestContentNavigator::openResult_anotherSearch_endsTheFirst()
{
    OpenResultAndWait({Host(volume3_), Host(volume1_)}, Host(volume3_));
    navigator_->SetHistoryTag(10);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->OpenResult(10, QStringLiteral("zip"), {Host(volume1_), Host(volume2_)},
                           Host(volume2_));
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetResultIndex(), 1);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume3_));
    QVERIFY(!navigator_->IsBrowsingResults());  // the first search's: ended
}

void TestContentNavigator::goUp_intoAResultBrowsed_browsingThemAgain()
{
    // M29-07: a folder entered from a result, then up: the result, browsed
    // again; up from it, elsewhere.
    backend_->AddFolder(volume3_ + QStringLiteral("/extra"), {{QStringLiteral("001.jpg")}});
    OpenResultAndWait({Host(volume3_), Host(volume1_)}, Host(volume3_));
    NavigateAndWait(Host(volume3_ + QStringLiteral("/extra")));
    QVERIFY(!navigator_->IsBrowsingResults());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoUp());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume3_));
    QVERIFY(navigator_->IsBrowsingResults());
    QCOMPARE(navigator_->GetResultIndex(), 0);
    QVERIFY(navigator_->GoUp());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(work_));
    QVERIFY(!navigator_->IsBrowsingResults());
}

void TestContentNavigator::goUp_intoAResultFromElsewhere_notBrowsingThem()
{
    // Code review: a folder in a result not reached from it (a path typed,
    // the folder tree): up into the result is not browsing them.
    backend_->AddFolder(volume3_ + QStringLiteral("/extra"), {{QStringLiteral("001.jpg")}});
    OpenResultAndWait({Host(volume3_), Host(volume1_)}, Host(volume3_));
    NavigateAndWait(Host(work_));
    NavigateAndWait(Host(volume3_ + QStringLiteral("/extra")));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoUp());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), Host(volume3_));
    QVERIFY(!navigator_->IsBrowsingResults());
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestContentNavigator)
#include "test_ContentNavigator.moc"
