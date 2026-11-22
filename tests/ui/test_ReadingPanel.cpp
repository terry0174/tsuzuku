#include <QBuffer>
#include <QColor>
#include <QCoreApplication>
#include <QImage>
#include <QSignalSpy>
#include <QTest>

#include <memory>

#include "../vfs/FakeBackend.h"
#include "core/Interpolation.h"
#include "image/ImageCache.h"
#include "image/ImageLoader.h"
#include "ui/ReadingPanel.h"
#include "utils/TaskScheduler.h"
#include "vfs/ContentNavigator.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

constexpr int kTimeoutMs = 10000;
const QString kBook = QStringLiteral("D:/book");
const QString kOther = QStringLiteral("D:/other");
// A strip 50x2000: in a column 100 wide, enlarged to 100x4000, four bands.
const QString kStrip = QStringLiteral("D:/strip");

QByteArray Png(QSize size, const QColor& colour)
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(colour);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

// The colour of the page of index in kBook.
QColor PageColour(int index)
{
    return QColor::fromHsv((index * 47) % 360, 200, 220);
}

QString PageName(int index)
{
    return QStringLiteral("%1.png").arg(index + 1, 3, 10, QLatin1Char('0'));
}

VfsPath PagePath(int index)
{
    return VfsPath{JoinPath(kBook, PageName(index)), QString()};
}

}  // namespace

class TestReadingPanel : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void showPage_listed_thatPageAtTheTopOfTheView();
    void showPage_beforeTheLocationIsListed_goesThereOnceListed();
    void loading_pagesInView_scaledToTheColumnWidth();
    void loading_preloadPages_thoseAroundTooNearestFirst();
    void loading_pagesLoaded_keptInTheSharedCache();
    void sizesRead_pagesAbove_theViewStaysOnThePage();
    void setWidthPercent_narrower_theViewStaysOnThePage();
    void setScroll_outOfTheColumn_clamped();
    void currentPage_scrolled_thePageAtTheMiddleOfTheView();
    void paint_pageLoaded_drawnInTheColumnOnTheBackground();
    void pageFailed_isAFailureNotLoadedAgain();
    void locationChanged_thePagesGo();
    void clear_stopsLoadingAndLetsThePagesGo();
    void bands_pageEnlarged_scaledNearTheViewAndLetGoFurther();
    void bands_bilinear_noneEnlargedAsItIsDrawn();
    void bands_widthChanged_scaledAgainAtIt();

private:
    // Navigates to folder and waits until it is listed.
    bool NavigateAndWait(const QString& folder = kBook);
    // A panel of size, shown off screen, sharing cache.
    std::unique_ptr<ReadingPanel> MakePanel(QSize size,
                                            std::shared_ptr<ImageCache> cache = nullptr);
    // Shows the page of index and waits until the pages' sizes are read and
    // the pages in view arrive.
    bool ShowAndSettle(ReadingPanel& panel, int index);

    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ContentNavigator> navigator_;
    std::unique_ptr<ImageLoader> loader_;
    std::unique_ptr<TaskScheduler> scheduler_;
};

void TestReadingPanel::init()
{
    backend_ = std::make_unique<FakeBackend>();
    // Six pages 200x300, shown 100x150 in a column 100 wide; the fifth is
    // broken.
    QList<FakeBackend::Entry> entries;
    for (int i = 0; i < 6; ++i) {
        entries.append({PageName(i)});
        backend_->AddFile(PagePath(i).host, i == 4 ? QByteArray("not an image")
                                                   : Png(QSize(200, 300), PageColour(i)));
    }
    backend_->AddFolder(kBook, entries);
    backend_->AddFolder(kOther, {{QStringLiteral("001.png")}});
    backend_->AddFile(JoinPath(kOther, QStringLiteral("001.png")), Png(QSize(100, 100), Qt::red));
    backend_->AddFolder(kStrip, {{QStringLiteral("001.png")}});
    backend_->AddFile(JoinPath(kStrip, QStringLiteral("001.png")), Png(QSize(50, 2000), Qt::blue));
    vfs_ = std::make_unique<Vfs>(*backend_);
    navigator_ = std::make_unique<ContentNavigator>(*vfs_);
    loader_ = std::make_unique<ImageLoader>(*vfs_);
    scheduler_ = std::make_unique<TaskScheduler>(2);
}

void TestReadingPanel::cleanup()
{
    // The tasks use the loader and the file system: they finish first.
    scheduler_.reset();
    loader_.reset();
    navigator_.reset();
    vfs_.reset();
    backend_.reset();
}

bool TestReadingPanel::NavigateAndWait(const QString& folder)
{
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{folder, QString()});
    return ready.wait(kTimeoutMs);
}

std::unique_ptr<ReadingPanel> TestReadingPanel::MakePanel(QSize size,
                                                          std::shared_ptr<ImageCache> cache)
{
    auto panel =
        std::make_unique<ReadingPanel>(*navigator_, *loader_, *scheduler_, std::move(cache));
    panel->resize(size);
    panel->show();
    if (!QTest::qWaitForWindowExposed(panel.get())) {
        return nullptr;
    }
    return panel;
}

bool TestReadingPanel::ShowAndSettle(ReadingPanel& panel, int index)
{
    panel.ShowPage(PagePath(index));
    // The sizes read (all but the broken page's), the page at the middle
    // loaded.
    return QTest::qWaitFor(
        [&panel] {
            return !panel.GetLayout().IsEstimated(0) && panel.GetCurrentPage() >= 0 &&
                   panel.GetLoadedPage(panel.GetCurrentPage()) != nullptr;
        },
        kTimeoutMs);
}

void TestReadingPanel::showPage_listed_thatPageAtTheTopOfTheView()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 2));
    QCOMPARE(panel->GetLayout().GetColumnWidth(), 100);
    QCOMPARE(panel->GetLayout().GetPageHeight(2), 150);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), 300, kTimeoutMs);  // 2 x 150
    QCOMPARE(panel->GetCurrentPage(), 2);
    QCOMPARE(panel->GetCurrentPath(), PagePath(2));
}

void TestReadingPanel::showPage_beforeTheLocationIsListed_goesThereOnceListed()
{
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{kBook, QString()});
    panel->ShowPage(PagePath(3));
    QCOMPARE(panel->GetPageCount(), 0);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageCount(), 6);
    QCOMPARE(panel->GetCurrentPage(), 3);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), panel->GetLayout().GetPageTop(3), kTimeoutMs);
}

void TestReadingPanel::loading_pagesInView_scaledToTheColumnWidth()
{
    // 200x300 in a column 100 wide: scaled to 100x150, without the image.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    const LoadedPage* page = panel->GetLoadedPage(0);
    QVERIFY(page != nullptr);
    QCOMPARE(page->path, PagePath(0));
    QCOMPARE(page->size, QSize(200, 300));
    QCOMPARE(page->scaled.size(), QSize(100, 150));
    QCOMPARE(page->scaled.pixel(50, 75), PageColour(0).rgb());  // as 8-bit RGB
    QVERIFY(panel->GetLoadedPage(1) == nullptr);                // not in view, none preloaded
}

void TestReadingPanel::loading_preloadPages_thoseAroundTooNearestFirst()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndSettle(*panel, 2));
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(3) != nullptr, kTimeoutMs);  // below
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(1) != nullptr, kTimeoutMs);  // above
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QVERIFY(panel->GetLoadedPage(0) == nullptr);
    QVERIFY(panel->GetLoadedPage(5) == nullptr);
}

void TestReadingPanel::loading_pagesLoaded_keptInTheSharedCache()
{
    // The cache the preview mode shares (載入與記憶體).
    QVERIFY(NavigateAndWait());
    const auto cache = std::make_shared<ImageCache>();
    const auto panel = MakePanel(QSize(100, 120), cache);
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 1));
    const VfsNode& node = panel->GetPages().at(1);
    QVERIFY(cache->Contains(ImageCache::KeyFor(node)));
    QCOMPARE(cache->Peek(ImageCache::KeyFor(node))->scaled.size(), QSize(100, 150));
}

void TestReadingPanel::sizesRead_pagesAbove_theViewStaysOnThePage()
{
    // Before the sizes are read the pages are estimated (an A4 page upright:
    // 100x141); once read, 150 high, the page at the top stays there.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->ShowPage(PagePath(3));
    QVERIFY(QTest::qWaitFor([&panel] { return !panel->GetLayout().IsEstimated(0); }, kTimeoutMs));
    QCOMPARE(panel->GetLayout().GetPageTop(3), 450);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), 450, kTimeoutMs);
    QCOMPARE(panel->GetCurrentPage(), 3);
}

void TestReadingPanel::setWidthPercent_narrower_theViewStaysOnThePage()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 2));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), 300, kTimeoutMs);
    QSignalSpy view_changed(panel.get(), &ReadingPanel::ViewChanged);
    panel->SetWidthPercent(50);  // 50 wide, pages 75 high
    QCOMPARE(panel->GetWidthPercent(), 50);
    QCOMPARE(panel->GetLayout().GetColumnWidth(), 50);
    QCOMPARE(panel->GetLayout().GetColumnLeft(), 25);
    QCOMPARE(panel->GetScroll(), 150);  // page 3's top, 2 x 75
    QVERIFY(view_changed.count() > 0);
    // Loaded again at the new width.
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetLoadedPage(2)->scaled.size(), QSize(50, 75), kTimeoutMs);
}

void TestReadingPanel::setScroll_outOfTheColumn_clamped()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->SetScroll(-50);
    QCOMPARE(panel->GetScroll(), 0);
    panel->SetScroll(100000);
    QCOMPARE(panel->GetScroll(), panel->GetLayout().GetMaxScroll());
    QCOMPARE(panel->GetLayout().GetMaxScroll(), 6 * 150 - 120);
}

void TestReadingPanel::currentPage_scrolled_thePageAtTheMiddleOfTheView()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    QSignalSpy changed(panel.get(), &ReadingPanel::CurrentPageChanged);
    panel->SetScroll(89);  // the middle at 149: still page 1
    QCOMPARE(panel->GetCurrentPage(), 0);
    QCOMPARE(changed.count(), 0);
    panel->SetScroll(90);  // at 150: page 2
    QCOMPARE(panel->GetCurrentPage(), 1);
    QCOMPARE(changed.count(), 1);
}

void TestReadingPanel::paint_pageLoaded_drawnInTheColumnOnTheBackground()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(200, 120));
    QVERIFY(panel);
    panel->SetWidthPercent(50);  // 100 wide, from 50 to 150
    QVERIFY(ShowAndSettle(*panel, 0));
    const QImage shown = panel->viewport()->grab().toImage();
    const qreal ratio = shown.devicePixelRatio();
    const auto at = [&shown, ratio](int x, int y) {
        return shown.pixelColor(qRound(x * ratio), qRound(y * ratio));
    };
    QCOMPARE(at(100, 60).rgb(), PageColour(0).rgb());  // as 8-bit RGB
    QCOMPARE(at(10, 60).rgb(), panel->palette().color(QPalette::Base).rgb());
    QCOMPARE(at(190, 60).rgb(), panel->palette().color(QPalette::Base).rgb());
}

void TestReadingPanel::pageFailed_isAFailureNotLoadedAgain()
{
    // The fifth page is not an image: it fails, shown as a block, and stays
    // failed (the file itself is at fault) as the view moves.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->ShowPage(PagePath(4));
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(4) != nullptr, kTimeoutMs);
    QVERIFY(panel->GetLoadedPage(4)->error.has_value());
    panel->SetScroll(panel->GetScroll() + 1);
    QVERIFY(panel->GetLoadedPage(4) != nullptr);
    QVERIFY(panel->GetLoadedPage(4)->error.has_value());
}

void TestReadingPanel::locationChanged_thePagesGo()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 1));
    QSignalSpy changed(panel.get(), &ReadingPanel::CurrentPageChanged);
    navigator_->Navigate(VfsPath{kOther, QString()});
    QCOMPARE(panel->GetPageCount(), 0);
    QCOMPARE(panel->GetCurrentPage(), -1);
    QVERIFY(panel->GetLoadedPage(1) == nullptr);
    QCOMPARE(changed.count(), 1);
}

void TestReadingPanel::clear_stopsLoadingAndLetsThePagesGo()
{
    QVERIFY(NavigateAndWait());
    const auto cache = std::make_shared<ImageCache>();
    const auto panel = MakePanel(QSize(100, 120), cache);
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 1));
    panel->Clear();
    QVERIFY(panel->GetLoadedPage(1) == nullptr);
    QCOMPARE(cache->GetKeptBytes(), 0);
    // Moved meanwhile: nothing more loads.
    panel->SetScroll(600);
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QVERIFY(panel->GetLoadedPage(4) == nullptr);
    QVERIFY(panel->GetLoadedPage(5) == nullptr);
}

void TestReadingPanel::bands_pageEnlarged_scaledNearTheViewAndLetGoFurther()
{
    // Enlarged with bicubic: its image kept, scaled a band at a time near the
    // view (a view above and below it), those further let go.
    QVERIFY(NavigateAndWait(kStrip));
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->SetInterpolation(Interpolation::Bicubic);
    panel->ShowPage(VfsPath{JoinPath(kStrip, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    const LoadedPage* page = panel->GetLoadedPage(0);
    QVERIFY(page->scaled.isNull());
    QCOMPARE(page->image->image.size(), QSize(50, 2000));
    QCOMPARE(panel->GetLayout().GetPageHeight(0), 4000);
    QTRY_VERIFY_WITH_TIMEOUT(panel->HasBand(0, 0), kTimeoutMs);
    QVERIFY(!panel->HasBand(0, 1));  // 1024 down, more than a view below

    panel->SetScroll(1500);  // band 1 in view; band 0 more than a view above
    QTRY_VERIFY_WITH_TIMEOUT(panel->HasBand(0, 1), kTimeoutMs);
    QVERIFY(!panel->HasBand(0, 0));
}

void TestReadingPanel::bands_bilinear_noneEnlargedAsItIsDrawn()
{
    QVERIFY(NavigateAndWait(kStrip));
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->ShowPage(VfsPath{JoinPath(kStrip, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QVERIFY(!panel->HasBand(0, 0));
}

void TestReadingPanel::bands_widthChanged_scaledAgainAtIt()
{
    QVERIFY(NavigateAndWait(kStrip));
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->SetInterpolation(Interpolation::Lanczos);
    panel->ShowPage(VfsPath{JoinPath(kStrip, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->HasBand(0, 0), kTimeoutMs);
    panel->SetWidthPercent(80);      // 80 wide: 80x3200
    QVERIFY(!panel->HasBand(0, 0));  // of the size before
    QTRY_VERIFY_WITH_TIMEOUT(panel->HasBand(0, 0), kTimeoutMs);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestReadingPanel)
#include "test_ReadingPanel.moc"
