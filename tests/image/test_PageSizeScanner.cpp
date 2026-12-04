#include <QBuffer>
#include <QCoreApplication>
#include <QImage>
#include <QSignalSpy>
#include <QTest>
#include <QTimeZone>

#include <algorithm>
#include <memory>

#include "../vfs/FakeBackend.h"
#include "TestImages.h"
#include "WholeFrames.h"
#include "image/ImageLoader.h"
#include "image/PageSizeScanner.h"
#include "utils/TaskScheduler.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

const QString kBook = QStringLiteral("D:/book");

QByteArray Png(QSize size)
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::gray);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

// The page named name of the book, with bytes, modified on day (of January
// 2026).
VfsNode AddPage(FakeBackend& backend, const QString& name, const QByteArray& bytes, int day = 1)
{
    VfsNode node;
    node.name = name;
    node.path = VfsPath{kBook + QLatin1Char('/') + name, QString()};
    node.kind = NodeKind::Image;
    node.size = bytes.size();
    node.modified = QDateTime(QDate(2026, 1, day), QTime(12, 0), QTimeZone::UTC);
    backend.AddFile(node.path, bytes);
    return node;
}

// count upright pages of 600 x 800, named 001.png and on.
QList<VfsNode> AddPages(FakeBackend& backend, int count)
{
    QList<VfsNode> pages;
    const QByteArray upright = Png(QSize(600, 800));
    for (int i = 0; i < count; ++i) {
        pages.append(AddPage(backend, QStringLiteral("%1.png").arg(i + 1, 3, 10, QLatin1Char('0')),
                             upright));
    }
    return pages;
}

}  // namespace

class TestPageSizeScanner : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void scan_pages_readsEveryHeader();
    void scan_near_readsThePagesAroundItFirst();
    void scan_manyPages_givesTheResultsInBatches();
    void scan_otherPages_dropsTheFirst();
    void scan_samePagesAgain_knowsThemAtOnce();
    void scan_changedFile_readsItAgain();
    void scan_unreadableFile_countsAsReadWithoutASize();
    void scan_readFailedBefore_isReadAgainNextScan();
    void scan_threwBefore_isReadAgainNextScan();
    void scan_pageOnlyInTheCloud_isNotReadUntilItIsLocal();
    void learn_pageLoaded_knownAsLoadedFromThen();
    void learn_beforeItsHeaderIsRead_theHeaderDoesNotReplaceIt();
    void scan_animations_onlyWhenAskedFor();
    void scan_animationsAskedForLater_keepsTheSizesMeanwhile();
    void forget_noPagesButWhatWasReadStaysKnown();
    void stop_whileReading_givesNoMoreResults();
    void destructor_whileReading_dropsTheResults();

private:
    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ImageLoader> loader_;
    std::unique_ptr<TaskScheduler> scheduler_;
};

void TestPageSizeScanner::init()
{
    backend_ = std::make_unique<FakeBackend>();
    vfs_ = std::make_unique<Vfs>(*backend_);
    loader_ = std::make_unique<ImageLoader>(*vfs_);
    scheduler_ = std::make_unique<TaskScheduler>(2, 2);
}

void TestPageSizeScanner::cleanup()
{
    scheduler_.reset();  // its tasks use the loader
    loader_.reset();
    vfs_.reset();
    backend_.reset();
}

void TestPageSizeScanner::scan_pages_readsEveryHeader()
{
    QList<VfsNode> pages = AddPages(*backend_, 3);
    pages[1] = AddPage(*backend_, QStringLiteral("002.png"), Png(QSize(1200, 800)));
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);

    scanner.Scan(pages, 0, false);
    QVERIFY(scanner.IsScanning());
    QCOMPARE(scanner.GetShapes().size(), 3);
    QVERIFY(finished.wait());

    QVERIFY(!scanner.IsScanning());
    QCOMPARE(scanner.GetReadCount(), 3);
    QCOMPARE(scanner.GetShapes()[0].size, QSize(600, 800));
    QCOMPARE(scanner.GetShapes()[1].size, QSize(1200, 800));
    QCOMPARE(scanner.GetShapes()[2].size, QSize(600, 800));
    for (const VfsNode& page : pages) {
        QCOMPARE(backend_->GetHeadReadCount(page.path), 1);
        QCOMPARE(backend_->GetReadCount(page.path), 0);  // only their starts
    }
}

void TestPageSizeScanner::scan_near_readsThePagesAroundItFirst()
{
    // The page shown, the 8 after it and the 2 before it; then the others
    // from the first page.
    const QList<VfsNode> pages = AddPages(*backend_, 20);
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);

    scanner.Scan(pages, 10, false);
    QVERIFY(finished.wait());

    QList<int> order;
    for (const VfsPath& path : backend_->GetHeadReads()) {
        order.append(static_cast<int>(
            std::find_if(pages.cbegin(), pages.cend(),
                         [&path](const VfsNode& page) { return page.path == path; }) -
            pages.cbegin()));
    }
    QCOMPARE(order,
             (QList<int>{10, 11, 12, 13, 14, 15, 16, 17, 18, 9, 8, 0, 1, 2, 3, 4, 5, 6, 7, 19}));
}

void TestPageSizeScanner::scan_manyPages_givesTheResultsInBatches()
{
    const QList<VfsNode> pages = AddPages(*backend_, 40);
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy read(&scanner, &PageSizeScanner::ShapesRead);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);
    QList<int> counts;
    connect(&scanner, &PageSizeScanner::ShapesRead, this,
            [&scanner, &counts] { counts.append(scanner.GetReadCount()); });

    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());

    // At most kBatchPages a batch, each more than the one before.
    QVERIFY2(read.count() >= 3, qPrintable(QString::number(read.count())));
    QCOMPARE(counts.constLast(), 40);
    for (qsizetype i = 0; i < counts.size(); ++i) {
        const int before = i == 0 ? 0 : counts[i - 1];
        QVERIFY(counts[i] > before);
        QVERIFY(counts[i] - before <= PageSizeScanner::kBatchPages);
    }
}

void TestPageSizeScanner::scan_otherPages_dropsTheFirst()
{
    // Another book while the first is read: what the first gives later is
    // dropped.
    const QList<VfsNode> first = AddPages(*backend_, 3);
    QList<VfsNode> second;
    second.append(AddPage(*backend_, QStringLiteral("wide.png"), Png(QSize(1200, 800))));
    backend_->BlockHeadRead(first[0].path);
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);

    scanner.Scan(first, 0, false);
    QTRY_COMPARE(backend_->GetHeadReadCount(first[0].path), 1);  // waiting in it
    scanner.Scan(second, 0, false);
    QVERIFY(finished.wait());
    backend_->UnblockHeadRead(first[0].path);
    QVERIFY(scheduler_->WaitForIdle(10'000));
    QCoreApplication::processEvents();  // what the first queued

    QCOMPARE(scanner.GetShapes().size(), 1);
    QCOMPARE(scanner.GetShapes()[0].size, QSize(1200, 800));
    QCOMPARE(scanner.GetReadCount(), 1);
    QCOMPARE(finished.count(), 1);
    QCOMPARE(backend_->GetHeadReadCount(first[1].path), 0);  // not read on
}

void TestPageSizeScanner::scan_samePagesAgain_knowsThemAtOnce()
{
    // Back to a book: its pages were read in this run of the program.
    const QList<VfsNode> pages = AddPages(*backend_, 3);
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);
    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());
    // Another book between.
    scanner.Scan({AddPage(*backend_, QStringLiteral("other.png"), Png(QSize(600, 800)))}, 0, false);
    QVERIFY(finished.wait());

    scanner.Scan(pages, 2, false);

    QVERIFY(!scanner.IsScanning());
    QCOMPARE(scanner.GetReadCount(), 3);
    QCOMPARE(scanner.GetShapes()[2].size, QSize(600, 800));
    QCOMPARE(backend_->GetHeadReadCount(pages[2].path), 1);
}

void TestPageSizeScanner::scan_changedFile_readsItAgain()
{
    // A page changed since it was read (its time or size): read again.
    QList<VfsNode> pages = AddPages(*backend_, 2);
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);
    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());

    pages[0] = AddPage(*backend_, pages[0].name, Png(QSize(1200, 800)), 2);
    scanner.Scan(pages, 0, false);
    QCOMPARE(scanner.GetReadCount(), 1);  // the other one is known
    QVERIFY(finished.wait());

    QCOMPARE(scanner.GetShapes()[0].size, QSize(1200, 800));
    QCOMPARE(backend_->GetHeadReadCount(pages[0].path), 2);
    QCOMPARE(backend_->GetHeadReadCount(pages[1].path), 1);
}

void TestPageSizeScanner::scan_unreadableFile_countsAsReadWithoutASize()
{
    // Damaged, missing: upright for the pairing. Damaged, it is not read
    // again; one that could not be read is, at the next Scan()
    // (scan_readFailedBefore_isReadAgainNextScan, M24).
    QList<VfsNode> pages = AddPages(*backend_, 3);
    pages[1] = AddPage(*backend_, QStringLiteral("002.png"), QByteArray("not an image"));
    VfsNode missing = pages[2];
    missing.path = VfsPath{kBook + QStringLiteral("/missing.png"), QString()};
    pages[2] = missing;
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);

    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());

    QCOMPARE(scanner.GetReadCount(), 3);
    QCOMPARE(scanner.GetShapes()[0].size, QSize(600, 800));
    QVERIFY(scanner.GetShapes()[1].size.isEmpty());
    QVERIFY(scanner.GetShapes()[2].size.isEmpty());
    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());  // the missing one, again
    QCOMPARE(backend_->GetHeadReadCount(pages[1].path), 1);
}

void TestPageSizeScanner::scan_readFailedBefore_isReadAgainNextScan()
{
    // A file that could not be read (not there, or a network drive gone for
    // a moment) is read again at the next Scan() of the same file: F5, back
    // in the folder, the double page turned on (docs/milestones/
    // M24-core-fixes.md).
    QList<VfsNode> pages = AddPages(*backend_, 1);
    const QByteArray wide = Png(QSize(800, 600));
    VfsNode later;
    later.name = QStringLiteral("later.png");
    later.path = VfsPath{kBook + QStringLiteral("/later.png"), QString()};
    later.kind = NodeKind::Image;
    later.size = wide.size();
    later.modified = QDateTime(QDate(2026, 1, 1), QTime(12, 0), QTimeZone::UTC);
    pages.append(later);
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);
    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());
    QVERIFY(scanner.GetShapes()[1].size.isEmpty());  // upright meanwhile
    backend_->AddFile(later.path, wide);
    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());
    QCOMPARE(scanner.GetShapes()[1].size, QSize(800, 600));
}

void TestPageSizeScanner::scan_threwBefore_isReadAgainNextScan()
{
    // An exception (memory running out while reading, for example): as a
    // file that could not be read.
    const QList<VfsNode> pages = AddPages(*backend_, 2);
    backend_->ThrowOnRead(pages[1].path.host);
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);
    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());
    QVERIFY(scanner.GetShapes()[1].size.isEmpty());
    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());
    QCOMPARE(backend_->GetHeadReadCount(pages[0].path), 1);
    QCOMPARE(backend_->GetHeadReadCount(pages[1].path), 2);
}

void TestPageSizeScanner::scan_pageOnlyInTheCloud_isNotReadUntilItIsLocal()
{
    // Reading its header would download all of it (docs/milestones/
    // M25-fixes-and-release.md): upright meanwhile, as a page not read yet;
    // read at a Scan() once it is on the computer (opened, so downloaded).
    const QList<VfsNode> pages = AddPages(*backend_, 2);
    backend_->SetOnlyInTheCloud(pages[1].path.host);
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);

    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());
    QCOMPARE(backend_->GetHeadReadCount(pages[1].path), 0);
    QCOMPARE(backend_->GetReadCount(pages[1].path), 0);
    QCOMPARE(scanner.GetShapes()[0].size, QSize(600, 800));
    QVERIFY(scanner.GetShapes()[1].size.isEmpty());

    backend_->SetLocal(pages[1].path.host);
    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());
    QCOMPARE(backend_->GetHeadReadCount(pages[1].path), 1);
    QCOMPARE(scanner.GetShapes()[1].size, QSize(600, 800));
}

void TestPageSizeScanner::learn_pageLoaded_knownAsLoadedFromThen()
{
    // An animation of one frame, by its header's flag one, is loaded: a page
    // as any other from then on, also at the next Scan() (M24: the pairing
    // changed back when it left the cache).
    QList<VfsNode> pages = AddPages(*backend_, 1);
    pages.append(AddPage(*backend_, QStringLiteral("002.webp"), test::LargeOneFrameAnimation()));
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);
    scanner.Scan(pages, 0, true);
    QVERIFY(finished.wait());
    QVERIFY(scanner.GetShapes()[1].animated);  // by its header

    scanner.Learn(pages[1], PageShape{QSize(64, 48), false});
    QVERIFY(!scanner.GetShapes()[1].animated);
    QCOMPARE(scanner.GetShapes()[1].size, QSize(64, 48));
    scanner.Scan(pages, 0, true);
    QVERIFY(!scanner.IsScanning());  // known
    QVERIFY(!scanner.GetShapes()[1].animated);
    QCOMPARE(backend_->GetHeadReadCount(pages[1].path), 1);
}

void TestPageSizeScanner::learn_beforeItsHeaderIsRead_theHeaderDoesNotReplaceIt()
{
    // Loaded while its header was being read: as it was loaded.
    QList<VfsNode> pages = AddPages(*backend_, 1);
    pages.append(AddPage(*backend_, QStringLiteral("002.webp"), test::LargeOneFrameAnimation()));
    backend_->BlockHeadRead(pages[1].path);
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);
    scanner.Scan(pages, 0, true);
    QTRY_COMPARE(backend_->GetHeadReadCount(pages[1].path), 1);  // waiting in it
    scanner.Learn(pages[1], PageShape{QSize(64, 48), false});
    backend_->UnblockHeadRead(pages[1].path);
    QVERIFY(finished.wait());
    QVERIFY(!scanner.GetShapes()[1].animated);
    scanner.Scan(pages, 0, true);
    QVERIFY(!scanner.IsScanning());
    QVERIFY(!scanner.GetShapes()[1].animated);
}

void TestPageSizeScanner::scan_animations_onlyWhenAskedFor()
{
    // Whether each page is an animation, only when the double page shows
    // animations alone: read again when it was not asked for.
    QList<VfsNode> pages = AddPages(*backend_, 2);
    pages[1] = AddPage(*backend_, QStringLiteral("002.gif"),
                       ReadTestImage(QStringLiteral("qt/animation.gif")));
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);

    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());
    QVERIFY(!scanner.GetShapes()[1].animated);

    scanner.Scan(pages, 0, true);
    QVERIFY(finished.wait());
    QVERIFY(!scanner.GetShapes()[0].animated);
    QVERIFY(scanner.GetShapes()[1].animated);
    QCOMPARE(backend_->GetHeadReadCount(pages[1].path), 2);

    scanner.Scan(pages, 0, false);  // known, with more than needed
    QVERIFY(!scanner.IsScanning());
}

void TestPageSizeScanner::scan_animationsAskedForLater_keepsTheSizesMeanwhile()
{
    // Code review: read again for whether they are animations, the sizes
    // known stay meanwhile (a wide page is paired as one, not as unknown).
    QList<VfsNode> pages = AddPages(*backend_, 2);
    pages[1] = AddPage(*backend_, QStringLiteral("002.png"), Png(QSize(1200, 800)));
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);
    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());

    backend_->BlockHeadRead(pages[0].path);
    backend_->BlockHeadRead(pages[1].path);
    scanner.Scan(pages, 0, true);
    QVERIFY(scanner.IsScanning());
    QCOMPARE(scanner.GetShapes()[0].size, QSize(600, 800));
    QCOMPARE(scanner.GetShapes()[1].size, QSize(1200, 800));
    backend_->UnblockHeadRead(pages[0].path);
    backend_->UnblockHeadRead(pages[1].path);
    QVERIFY(finished.wait());
    QCOMPARE(scanner.GetShapes()[1].size, QSize(1200, 800));
}

void TestPageSizeScanner::forget_noPagesButWhatWasReadStaysKnown()
{
    const QList<VfsNode> pages = AddPages(*backend_, 3);
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);
    scanner.Scan(pages, 0, false);
    QVERIFY(finished.wait());
    scanner.Forget();
    QVERIFY(scanner.GetShapes().isEmpty());
    QCOMPARE(scanner.GetReadCount(), 0);
    scanner.Scan(pages, 0, false);  // known at once
    QVERIFY(!scanner.IsScanning());
    QCOMPARE(scanner.GetReadCount(), 3);
    QCOMPARE(backend_->GetHeadReadCount(pages[0].path), 1);
}

void TestPageSizeScanner::stop_whileReading_givesNoMoreResults()
{
    const QList<VfsNode> pages = AddPages(*backend_, 3);
    backend_->BlockHeadRead(pages[0].path);
    PageSizeScanner scanner(*loader_, *scheduler_);
    QSignalSpy read(&scanner, &PageSizeScanner::ShapesRead);
    QSignalSpy finished(&scanner, &PageSizeScanner::Finished);

    scanner.Scan(pages, 0, false);
    QTRY_COMPARE(backend_->GetHeadReadCount(pages[0].path), 1);  // waiting in it
    scanner.Stop();
    QVERIFY(!scanner.IsScanning());
    backend_->UnblockHeadRead(pages[0].path);
    QVERIFY(scheduler_->WaitForIdle(10'000));
    QCoreApplication::processEvents();

    QCOMPARE(read.count(), 0);
    QCOMPARE(finished.count(), 0);
    QCOMPARE(backend_->GetHeadReadCount(pages[1].path), 0);
}

void TestPageSizeScanner::destructor_whileReading_dropsTheResults()
{
    const QList<VfsNode> pages = AddPages(*backend_, 2);
    backend_->BlockHeadRead(pages[0].path);
    {
        PageSizeScanner scanner(*loader_, *scheduler_);
        scanner.Scan(pages, 0, false);
        QTRY_COMPARE(backend_->GetHeadReadCount(pages[0].path), 1);
    }
    backend_->UnblockHeadRead(pages[0].path);
    QVERIFY(scheduler_->WaitForIdle(10'000));
    QCoreApplication::processEvents();  // nothing to deliver to
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestPageSizeScanner)
#include "test_PageSizeScanner.moc"
