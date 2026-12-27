#include <QSignalSpy>
#include <QTest>

#include <memory>

#include "FakeBackend.h"
#include "vfs/FolderImagesCheck.h"

namespace tsuzuku {

namespace {

VfsPath Host(const QString& path)
{
    return VfsPath{path, QString()};
}

}  // namespace

// The folders a search matches, looked into in the background for whether
// they hold images of their own (docs/milestones/M29-search-covers-sort.md,
// M29-01).
class TestFolderImagesCheck : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void request_folders_lookedIntoInTheBackground();
    void request_known_notLookedIntoAgain();
    void request_again_dropsThoseNotLookedIntoYet();
    void request_cannotBeListed_withoutImages();
    void checked_batched_atOnceWhenNoneIsLeft();
    void clear_forgetsAndDropsTheOneLookedInto();
    void recheck_hosts_theFoldersAtAndDirectlyInThemKeptUntilLookedInto();
    void recheckAll_everyFolder_checkedOnce();
    void recheck_theOneBeingLookedInto_foundStale_data();
    void recheck_theOneBeingLookedInto_foundStale();
    void request_inAnArchive_lookedIntoThere();

private:
    // Requests folders and waits until none is left to look into.
    void RequestAndWait(FolderImagesCheck& check, const QList<VfsPath>& folders);

    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<FakeBackend> archives_;
    std::unique_ptr<Vfs> vfs_;
};

void TestFolderImagesCheck::init()
{
    backend_ = std::make_unique<FakeBackend>();
    archives_ = std::make_unique<FakeBackend>();
    vfs_ = std::make_unique<Vfs>(*backend_, *archives_);
    backend_->AddFolder(QStringLiteral("D:/s/a"), {{QStringLiteral("001.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/s/b"),
                        {{QStringLiteral("cover.jpg")}, {QStringLiteral("v1"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/s/c"), {{QStringLiteral("002.png")}});
    backend_->AddFolder(QStringLiteral("D:/s/b/v1"), {{QStringLiteral("001.jpg")}});
}

void TestFolderImagesCheck::cleanup()
{
    vfs_.reset();
    archives_.reset();
    backend_.reset();
}

void TestFolderImagesCheck::RequestAndWait(FolderImagesCheck& check, const QList<VfsPath>& folders)
{
    QSignalSpy checked(&check, &FolderImagesCheck::Checked);
    check.Request(folders);
    QTRY_VERIFY(!check.IsLooking());
    QVERIFY(checked.count() >= 1);
}

void TestFolderImagesCheck::request_folders_lookedIntoInTheBackground()
{
    FolderImagesCheck check(*vfs_);
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/a"))), std::nullopt);
    QVERIFY(!check.IsLooking());
    QSignalSpy checked(&check, &FolderImagesCheck::Checked);
    check.Request({Host(QStringLiteral("D:/s/a")), Host(QStringLiteral("D:/s/b"))});
    QVERIFY(check.IsLooking());
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/a"))), std::nullopt);  // not yet
    QTRY_VERIFY(!check.IsLooking());
    QVERIFY(checked.count() >= 1);
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/a"))), std::optional(true));
    // The cover is not an image of its own; v1 below it, not looked into.
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/b"))), std::optional(false));
    QCOMPARE(backend_->GetNamesListCount(), 2);
}

void TestFolderImagesCheck::request_known_notLookedIntoAgain()
{
    FolderImagesCheck check(*vfs_);
    RequestAndWait(check, {Host(QStringLiteral("D:/s/a"))});
    QSignalSpy checked(&check, &FolderImagesCheck::Checked);
    check.Request({Host(QStringLiteral("D:/s/a")), Host(QStringLiteral("D:/s/a"))});
    QVERIFY(!check.IsLooking());  // nothing to do
    QCoreApplication::processEvents();
    QCOMPARE(checked.count(), 0);
    QCOMPARE(backend_->GetNamesListCount(), 1);
}

void TestFolderImagesCheck::request_again_dropsThoseNotLookedIntoYet()
{
    // The search typed further: those it no longer matches are not looked
    // into; the one being looked into goes on.
    backend_->Block(QStringLiteral("D:/s/a"));
    FolderImagesCheck check(*vfs_);
    check.Request({Host(QStringLiteral("D:/s/a")), Host(QStringLiteral("D:/s/b")),
                   Host(QStringLiteral("D:/s/c"))});
    QTRY_COMPARE(backend_->GetWaitingListings(), 1);  // a
    check.Request({Host(QStringLiteral("D:/s/c"))});
    backend_->Unblock(QStringLiteral("D:/s/a"));
    QTRY_VERIFY(!check.IsLooking());
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/a"))), std::optional(true));
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/b"))), std::nullopt);
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/c"))), std::optional(true));
}

void TestFolderImagesCheck::request_cannotBeListed_withoutImages()
{
    backend_->SetError(QStringLiteral("D:/s/denied"), VfsError::Kind::AccessDenied);
    backend_->ThrowOnList(QStringLiteral("D:/s/throws"));
    FolderImagesCheck check(*vfs_);
    RequestAndWait(check,
                   {Host(QStringLiteral("D:/s/denied")), Host(QStringLiteral("D:/s/throws"))});
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/denied"))), std::optional(false));
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/throws"))), std::optional(false));
}

void TestFolderImagesCheck::checked_batched_atOnceWhenNoneIsLeft()
{
    // Not after every folder, but once none is left, at once: the search
    // shows it has ended.
    backend_->Block(QStringLiteral("D:/s/c"));
    FolderImagesCheck check(*vfs_);
    check.SetBatchInterval(60'000);
    QSignalSpy checked(&check, &FolderImagesCheck::Checked);
    check.Request({Host(QStringLiteral("D:/s/a")), Host(QStringLiteral("D:/s/b")),
                   Host(QStringLiteral("D:/s/c"))});
    QTRY_COMPARE(backend_->GetWaitingListings(), 1);  // c: a and b looked into
    QCoreApplication::processEvents();
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/b"))), std::optional(false));
    QCOMPARE(checked.count(), 0);
    backend_->Unblock(QStringLiteral("D:/s/c"));
    QVERIFY(checked.wait());
    QCOMPARE(checked.count(), 1);
    QVERIFY(!check.IsLooking());
}

void TestFolderImagesCheck::clear_forgetsAndDropsTheOneLookedInto()
{
    FolderImagesCheck check(*vfs_);
    RequestAndWait(check, {Host(QStringLiteral("D:/s/a"))});
    backend_->Block(QStringLiteral("D:/s/c"));
    QSignalSpy checked(&check, &FolderImagesCheck::Checked);
    check.Request({Host(QStringLiteral("D:/s/c")), Host(QStringLiteral("D:/s/b"))});
    QTRY_COMPARE(backend_->GetWaitingListings(), 1);
    check.Clear();
    QVERIFY(!check.IsLooking());
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/a"))), std::nullopt);
    // Stopped: the listing ends without waiting for c.
    QTRY_COMPARE(backend_->GetStoppedListings(), 1);
    check.WaitForBackground();
    QCoreApplication::processEvents();
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/c"))), std::nullopt);
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/b"))), std::nullopt);
    QCOMPARE(checked.count(), 0);
    backend_->Unblock(QStringLiteral("D:/s/c"));
}

void TestFolderImagesCheck::recheck_hosts_theFoldersAtAndDirectlyInThemKeptUntilLookedInto()
{
    // A file operation changed the items of D:/s/b: it and its own folders
    // are looked into again when asked for; until then, what was found
    // stays (a search does not lose them meanwhile).
    FolderImagesCheck check(*vfs_);
    backend_->AddFolder(QStringLiteral("D:/t"), {{QStringLiteral("001.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/s/b/v1/w"), {{QStringLiteral("001.jpg")}});
    const QList<VfsPath> folders{Host(QStringLiteral("D:/s/a")), Host(QStringLiteral("D:/s/b")),
                                 Host(QStringLiteral("D:/s/b/v1")),
                                 Host(QStringLiteral("D:/s/b/v1/w")), Host(QStringLiteral("D:/t"))};
    RequestAndWait(check, folders);
    QSignalSpy checked(&check, &FolderImagesCheck::Checked);
    check.Recheck({QStringLiteral("D:/s/b")});
    QCOMPARE(checked.count(), 1);  // to be asked for again
    QVERIFY(!check.IsLooking());
    for (const VfsPath& folder : folders) {
        QVERIFY(check.Get(folder).has_value());
    }
    QVERIFY(!check.IsStale(Host(QStringLiteral("D:/s/a"))));
    QVERIFY(check.IsStale(Host(QStringLiteral("D:/s/b"))));
    QVERIFY(check.IsStale(Host(QStringLiteral("D:/s/b/v1"))));
    QVERIFY(!check.IsStale(Host(QStringLiteral("D:/s/b/v1/w"))));
    QVERIFY(!check.IsStale(Host(QStringLiteral("D:/t"))));
    // Pictures put in b: looked into again, as asked for.
    backend_->AddFolder(QStringLiteral("D:/s/b"), {{QStringLiteral("002.jpg")}});
    const int listed = backend_->GetNamesListCount();
    RequestAndWait(check, folders);
    QCOMPARE(backend_->GetNamesListCount(), listed + 2);  // b, v1
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/b"))), std::optional(true));
    QVERIFY(!check.IsStale(Host(QStringLiteral("D:/s/b"))));
    // Again: nothing new to look into, nothing told.
    check.Recheck({QStringLiteral("D:/elsewhere")});
    QCOMPARE(checked.count(), 2);  // the one RequestAndWait() waited for
}

void TestFolderImagesCheck::recheckAll_everyFolder_checkedOnce()
{
    // F5, the hidden items shown or not.
    FolderImagesCheck check(*vfs_);
    RequestAndWait(check, {Host(QStringLiteral("D:/s/a")), Host(QStringLiteral("D:/s/b"))});
    QSignalSpy checked(&check, &FolderImagesCheck::Checked);
    check.RecheckAll();
    QCOMPARE(checked.count(), 1);
    QVERIFY(check.IsStale(Host(QStringLiteral("D:/s/a"))));
    QVERIFY(check.IsStale(Host(QStringLiteral("D:/s/b"))));
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/a"))), std::optional(true));
    check.RecheckAll();
    QCOMPARE(checked.count(), 1);  // stale already
}

void TestFolderImagesCheck::request_inAnArchive_lookedIntoThere()
{
    const QString zip = QStringLiteral("D:/s/vol.zip");
    archives_->AddArchiveFolder(VfsPath{zip, QStringLiteral("ch1")}, {{QStringLiteral("001.jpg")}});
    archives_->AddArchiveFolder(VfsPath{zip, QStringLiteral("ch2")},
                                {{QStringLiteral("notes.txt"), NodeKind::Other}});
    FolderImagesCheck check(*vfs_);
    RequestAndWait(check,
                   {VfsPath{zip, QStringLiteral("ch1")}, VfsPath{zip, QStringLiteral("ch2")}});
    QCOMPARE(check.Get(VfsPath{zip, QStringLiteral("ch1")}), std::optional(true));
    QCOMPARE(check.Get(VfsPath{zip, QStringLiteral("ch2")}), std::optional(false));
}

void TestFolderImagesCheck::recheck_theOneBeingLookedInto_foundStale_data()
{
    QTest::addColumn<bool>("all");
    QTest::newRow("its folder changed") << false;
    QTest::newRow("all (F5)") << true;
    QTest::newRow("unrelated") << false;
}

void TestFolderImagesCheck::recheck_theOneBeingLookedInto_foundStale()
{
    // Changed while it was being looked into: what was found may be from
    // before the change, kept as it was until looked into again (docs/
    // milestones/M31-bug-fixes.md); changed elsewhere, as found.
    QFETCH(bool, all);
    const bool unrelated = QByteArray(QTest::currentDataTag()) == "unrelated";
    backend_->Block(QStringLiteral("D:/s/a"));
    FolderImagesCheck check(*vfs_);
    check.Request({Host(QStringLiteral("D:/s/a"))});
    QTRY_COMPARE(backend_->GetWaitingListings(), 1);
    if (all) {
        check.RecheckAll();
    } else {
        check.Recheck({unrelated ? QStringLiteral("D:/t") : QStringLiteral("D:/s")});
    }
    backend_->Unblock(QStringLiteral("D:/s/a"));
    QTRY_VERIFY(!check.IsLooking());
    QCOMPARE(check.Get(Host(QStringLiteral("D:/s/a"))), std::optional(true));
    QCOMPARE(check.IsStale(Host(QStringLiteral("D:/s/a"))), !unrelated);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestFolderImagesCheck)
#include "test_FolderImagesCheck.moc"
