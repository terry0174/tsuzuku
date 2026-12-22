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

// What a walk handed over, its batches put together.
struct Collected {
    QList<SubfolderSearch::Item> items;
    QList<SubfolderSearch::Folder> folders;
    QStringList Names() const
    {
        QStringList names;
        for (const SubfolderSearch::Item& item : items) {
            names << item.name;
        }
        return names;
    }
    QStringList Relatives() const
    {
        QStringList relatives;
        for (const SubfolderSearch::Folder& folder : folders) {
            relatives << folder.relative;
        }
        return relatives;
    }
    // The path of the item called name.
    VfsPath PathOf(const QString& name) const
    {
        for (const SubfolderSearch::Item& item : items) {
            if (item.name == name) {
                return SubfolderSearch::PathOf(folders.at(item.folder), name);
            }
        }
        return {};
    }
};

void Collect(SubfolderSearch& search, Collected& collected)
{
    QObject::connect(&search, &SubfolderSearch::Found, &search,
                     [&collected](const QList<SubfolderSearch::Item>& items,
                                  const QList<SubfolderSearch::Folder>& folders) {
                         collected.items << items;
                         collected.folders << folders;
                     });
}

VfsPath Host(const QString& path)
{
    return VfsPath{path, QString()};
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

private:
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
    Collected collected;
    Collect(search, collected);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 2, SortOptions{});
    QVERIFY(search.IsRunning());
    QVERIFY(finished.wait());
    QVERIFY(!search.IsRunning());
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.first().first().toBool(), false);  // every level walked
    QCOMPARE(collected.Names(),
             (QStringList{"A", "B", "x.zip", "top.jpg", "A1", "a.jpg", "b.jpg", "deep.jpg"}));

    Collected one_level;
    SubfolderSearch shallow(*vfs_);
    Collect(shallow, one_level);
    QSignalSpy shallow_finished(&shallow, &SubfolderSearch::Finished);
    shallow.Start(Host(QStringLiteral("D:/lib")), 1, SortOptions{});
    QVERIFY(shallow_finished.wait());
    QCOMPARE(one_level.Names(),
             (QStringList{"A", "B", "x.zip", "top.jpg", "A1", "a.jpg", "b.jpg"}));
}

void TestSubfolderSearch::start_levelsZero_theRootsItemsOnly()
{
    SubfolderSearch search(*vfs_);
    Collected collected;
    Collect(search, collected);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 0, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(collected.Names(), (QStringList{"A", "B", "x.zip", "top.jpg"}));
    QCOMPARE(collected.Relatives(), QStringList{QString()});
}

void TestSubfolderSearch::start_folders_relativeToTheRootWithTheirPaths()
{
    SubfolderSearch search(*vfs_);
    Collected collected;
    Collect(search, collected);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QVERIFY(finished.wait());
    // The folders listed, in the order they were found: the root first.
    QCOMPARE(collected.Relatives(), (QStringList{"", "A", "B", "A/A1"}));
    QCOMPARE(collected.folders.at(3).path, Host(QStringLiteral("D:/lib/A/A1")));
    QCOMPARE(collected.PathOf(QStringLiteral("deep.jpg")),
             Host(QStringLiteral("D:/lib/A/A1/deep.jpg")));
    QCOMPARE(collected.PathOf(QStringLiteral("top.jpg")), Host(QStringLiteral("D:/lib/top.jpg")));
    QCOMPARE(collected.PathOf(QStringLiteral("x.zip")), Host(QStringLiteral("D:/lib/x.zip")));
}

void TestSubfolderSearch::start_archive_isAnItemNotEntered()
{
    // 待確認問題 3: an archive is matched by its name only.
    SubfolderSearch search(*vfs_);
    Collected collected;
    Collect(search, collected);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QVERIFY(collected.Names().contains(QStringLiteral("x.zip")));
    QVERIFY(!collected.Names().contains(QStringLiteral("inside.jpg")));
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
    Collected collected;
    Collect(search, collected);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(VfsPath{zip, QString()}, 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(collected.Names(), (QStringList{"ch1", "001.jpg", "002.jpg"}));
    QCOMPARE(collected.Relatives(), (QStringList{"", "ch1"}));
    QVERIFY(collected.folders.at(0).in_archive);
    QCOMPARE(collected.PathOf(QStringLiteral("001.jpg")),
             (VfsPath{zip, QStringLiteral("001.jpg")}));
    QCOMPARE(collected.PathOf(QStringLiteral("002.jpg")),
             (VfsPath{zip, QStringLiteral("ch1/002.jpg")}));
}

void TestSubfolderSearch::start_maxItems_stopsWithThatManyPartial()
{
    SubfolderSearch search(*vfs_);
    Collected collected;
    Collect(search, collected);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{}, 5);
    QVERIFY(finished.wait());
    QCOMPARE(finished.first().first().toBool(), true);
    QCOMPARE(collected.Names(), (QStringList{"A", "B", "x.zip", "top.jpg", "A1"}));
}

void TestSubfolderSearch::start_subfolderCannotBeListed_isSkipped()
{
    backend_->SetError(QStringLiteral("D:/lib/A"), VfsError::Kind::AccessDenied);
    SubfolderSearch search(*vfs_);
    Collected collected;
    Collect(search, collected);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(finished.first().first().toBool(), false);
    QCOMPARE(collected.Names(), (QStringList{"A", "B", "x.zip", "top.jpg", "b.jpg"}));
}

void TestSubfolderSearch::start_items_haveTheirNamesNormalized()
{
    backend_->AddFolder(QStringLiteral("D:/wide"),
                        {{QStringLiteral("ＶＯＬ　２.jpg"), NodeKind::Image}});
    SubfolderSearch search(*vfs_);
    Collected collected;
    Collect(search, collected);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/wide")), 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(collected.items.size(), 1);
    QCOMPARE(collected.items.first().normalized_name,
             NameFilter::Normalize(QStringLiteral("ＶＯＬ　２.jpg")));
    QVERIFY(NameFilter(QStringLiteral("vol 2"))
                .MatchesNormalized(collected.items.first().normalized_name));
}

void TestSubfolderSearch::stop_whileWalking_nothingMoreArrives()
{
    backend_->Block(QStringLiteral("D:/lib/A"));
    SubfolderSearch search(*vfs_);
    Collected collected;
    Collect(search, collected);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QTRY_VERIFY(backend_->GetListCount() >= 1);  // the root: then A, which waits
    search.Stop();
    QVERIFY(!search.IsRunning());
    const qsizetype before = collected.items.size();
    backend_->Unblock(QStringLiteral("D:/lib/A"));
    search.WaitForBackground();
    QCoreApplication::processEvents();
    QCOMPARE(collected.items.size(), before);
    QCOMPARE(finished.count(), 0);
}

void TestSubfolderSearch::start_again_dropsTheWalkBefore()
{
    backend_->Block(QStringLiteral("D:/lib/A"));
    SubfolderSearch search(*vfs_);
    Collected collected;
    Collect(search, collected);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(QStringLiteral("D:/lib")), 5, SortOptions{});
    QTRY_VERIFY(backend_->GetListCount() >= 1);  // the root: then A, which waits
    search.Start(Host(QStringLiteral("D:/lib/B")), 5, SortOptions{});
    QVERIFY(finished.wait());
    backend_->Unblock(QStringLiteral("D:/lib/A"));
    search.WaitForBackground();
    QCoreApplication::processEvents();
    QCOMPARE(finished.count(), 1);
    QCOMPARE(collected.Names(), QStringList{QStringLiteral("b.jpg")});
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
    Collected collected;
    Collect(search, collected);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    search.Start(Host(dir.path()), 5, SortOptions{});
    QVERIFY(finished.wait());
    QCOMPARE(collected.Relatives(), (QStringList{"", "real"}));
    QCOMPARE(collected.Names().count(QStringLiteral("a.jpg")), 1);
#ifdef Q_OS_WIN
    QDir().rmdir(link);  // the junction itself, not what it points to
#else
    QFile::remove(link);
#endif
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestSubfolderSearch)
#include "test_SubfolderSearch.moc"
