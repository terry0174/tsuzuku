#include <QCoreApplication>
#include <QImage>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>
#include <QThread>
#include <QTransform>

#include <memory>
#include <new>

#include "../vfs/FakeBackend.h"
#include "TestImages.h"
#include "core/PageGeometry.h"
#include "image/ImageLoader.h"
#include "image/PageLoader.h"
#include "utils/TaskScheduler.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

constexpr int kTimeoutMs = 10000;
const QString kFolder = QStringLiteral("D:/manga");

VfsPath PathOf(const QString& name)
{
    return VfsPath{JoinPath(kFolder, name), QString()};
}

// A preview of viewport logical pixels at device_pixel_ratio, showing pages
// as mode does.
PageGeometry Preview(QSize viewport, DisplayMode mode = DisplayMode::FitWindow,
                     qreal device_pixel_ratio = 1.0)
{
    PageGeometry geometry;
    geometry.SetViewport(viewport, device_pixel_ratio);
    geometry.SetDisplayMode(mode);
    return geometry;
}

// The first page a spy on PageLoaded() caught.
LoadedPage FirstPage(const QSignalSpy& spy)
{
    return spy.first().first().value<LoadedPage>();
}

// Holds every thread of a lane of scheduler until released: the tasks
// queued meanwhile wait.
class LaneGate {
public:
    LaneGate(TaskScheduler& scheduler, TaskScheduler::Lane lane)
        : count_(scheduler.GetThreadCount(lane))
    {
        for (int i = 0; i < count_; ++i) {
            scheduler.Submit(lane, TaskScheduler::Priority::Current, [this](const TaskToken&) {
                started_.release();
                gate_.tryAcquire(1, kTimeoutMs);
            });
        }
        started_.tryAcquire(count_, kTimeoutMs);
    }

    ~LaneGate() { Release(); }

    void Release()
    {
        if (!released_) {
            released_ = true;
            gate_.release(count_);
        }
    }

private:
    const int count_;
    bool released_ = false;
    QSemaphore started_;
    QSemaphore gate_;
};

// Holds the pages being scaled down (PageLoader::SetScaler) until released:
// they are being decoded meanwhile.
class ScaleGate {
public:
    ScaleGate()
    {
        Held().acquire(Held().available());
        Passed().acquire(Passed().available());
        PageLoader::SetScaler(&Scale);
    }

    ~ScaleGate()
    {
        Release();
        PageLoader::SetScaler(nullptr);
    }

    // Waits until count pages are held.
    bool WaitFor(int count) { return Passed().tryAcquire(count, kTimeoutMs); }

    void Release()
    {
        if (!released_) {
            released_ = true;
            Held().release(1000);
        }
    }

private:
    static QSemaphore& Held()
    {
        static QSemaphore semaphore;
        return semaphore;
    }
    static QSemaphore& Passed()
    {
        static QSemaphore semaphore;
        return semaphore;
    }
    static QImage Scale(const QImage& image, int quarter_turns, QSize size)
    {
        Passed().release();
        Held().acquire();
        QImage result = image.scaled(PageGeometry::Rotated(size, quarter_turns),
                                     Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        return quarter_turns % 4 == 0
                   ? result
                   : result.transformed(QTransform().rotate(90.0 * quarter_turns));
    }

    bool released_ = false;
};

// The 64×48 test pattern, as the loader gives images.
QImage Pattern()
{
    return LoadReference(QStringLiteral("reference/pattern-rgb.png"))
        .convertToFormat(QImage::Format_RGB32);
}

}  // namespace

class TestPageLoader : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void load_image_givesTheWholeImageAndItScaledDown();
    void load_shownAt100PercentOrMore_isNotScaled_data();
    void load_shownAt100PercentOrMore_isNotScaled();
    void load_highDpi_scalesToPhysicalPixels();
    void load_brokenImage_reportsTheError();
    void load_missingFile_failsInTheReadStage();
    void load_unexpectedException_failsInsteadOfStayingLoading();
    void load_signal_arrivesOnTheMainThread();
    void load_anotherPage_dropsThePageBefore();
    void cancel_pageLoading_nothingArrives();
    void scale_image_givesItTurnedAndScaled();
    void scale_again_dropsTheScalingBefore();
    void load_afterScale_dropsTheScaling();
    void cancelScale_whileLoading_dropsOnlyTheScaling();
    void destructor_workRunning_dropsTheResults();
    void preload_scaledDown_arrivesWithoutTheWholeImage();
    void preload_shownWhole_keepsTheWholeImage();
    void preload_brokenImage_arrivesFailed();
    void preload_again_dropsThePagesWaitingNoLongerAskedFor();
    void preload_again_finishesThePagesBeingRead();
    void preload_againAtAnotherSize_startsThePageAgain();
    void load_pageBeingPreloaded_arrivesAsThePageOnce();
    void load_pagePreloadedNotDecodedYet_isLoadedFirst();
    void cancel_pageWaitedForThenLoadedAgain_isReadAgain();
    void cancelOriginal_nothingArrives();
    void scale_forAScreen_hasItsPixelRatio();
    void load_pageWaitingToPreload_isLoadedInstead();
    void load_pageShownFirst_beforeThePreloads();
    void deliver_page_arrivesFromTheEventLoop();
    void deliver_thenAnotherPage_isDropped();
    void loadOriginal_givesTheWholeImageNotScaled();
    void cancel_dropsThePreloadsToo();
    void cancelPreloads_keepsThePageLoadWaitsFor();
    void load_jpegXl_decodesWithSeveralThreadsAsWithOne();
    void load_scalingThrows_isDrawnFromTheWholeImage();
    void load_shownLessThanHalf_decodesSmaller();

private:
    // Waits until the tasks finish, then hands over what they posted.
    bool Settle();

    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ImageLoader> loader_;
    std::unique_ptr<TaskScheduler> scheduler_;
};

void TestPageLoader::init()
{
    backend_ = std::make_unique<FakeBackend>();
    vfs_ = std::make_unique<Vfs>(*backend_);
    loader_ = std::make_unique<ImageLoader>(*vfs_);
    scheduler_ = std::make_unique<TaskScheduler>(2);
    const auto add = [this](const QString& name, const QString& test_image) {
        backend_->AddFile(JoinPath(kFolder, name), ReadTestImage(test_image));
    };
    add(QStringLiteral("001.jpg"), QStringLiteral("jpeg/baseline.jpg"));  // 64×48
    add(QStringLiteral("002.png"), QStringLiteral("png/rgba.png"));       // 64×48
    add(QStringLiteral("003.jpg"), QStringLiteral("broken/jpeg-corrupt.jpg"));
    add(QStringLiteral("004.jxl"), QStringLiteral("jxl/lossy.jxl"));
}

void TestPageLoader::cleanup()
{
    // The tasks use the loader and the file system: they finish first.
    scheduler_.reset();
    loader_.reset();
    vfs_.reset();
    backend_.reset();
}

bool TestPageLoader::Settle()
{
    if (!scheduler_->WaitForIdle(kTimeoutMs)) {
        return false;
    }
    QCoreApplication::sendPostedEvents();
    return true;
}

void TestPageLoader::load_image_givesTheWholeImageAndItScaledDown()
{
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)));
    QVERIFY(pages.IsLoading());
    QVERIFY(loaded.wait(kTimeoutMs));
    QVERIFY(!pages.IsLoading());

    const LoadedPage page = FirstPage(loaded);
    QCOMPARE(page.path, PathOf(QStringLiteral("001.jpg")));
    QVERIFY(!page.error.has_value());
    QVERIFY(page.image.has_value());
    QCOMPARE(page.image->image.size(), QSize(64, 48));
    QCOMPARE(page.size, QSize(64, 48));  // kept when the whole image goes (M8)
    // Fitted to 32×32, the page is shown at 50%.
    QCOMPARE(page.scaled.size(), QSize(32, 24));
    QCOMPARE(page.scaled, page.image->image.scaled(QSize(32, 24), Qt::IgnoreAspectRatio,
                                                   Qt::SmoothTransformation));
}

void TestPageLoader::load_shownAt100PercentOrMore_isNotScaled_data()
{
    QTest::addColumn<QSize>("viewport");
    QTest::addColumn<int>("mode");
    QTest::newRow("fitted and enlarged") << QSize(200, 200) << int(DisplayMode::FitWindow);
    QTest::newRow("original size") << QSize(32, 32) << int(DisplayMode::OriginalSize);
}

void TestPageLoader::load_shownAt100PercentOrMore_isNotScaled()
{
    QFETCH(QSize, viewport);
    QFETCH(int, mode);
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("002.png")),
               Preview(viewport, static_cast<DisplayMode>(mode)));
    QVERIFY(loaded.wait(kTimeoutMs));
    const LoadedPage page = FirstPage(loaded);
    QVERIFY(page.image.has_value());
    QVERIFY(page.scaled.isNull());  // drawn from the image itself
}

void TestPageLoader::load_highDpi_scalesToPhysicalPixels()
{
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("001.jpg")),
               Preview(QSize(32, 32), DisplayMode::FitWindow, 1.5));
    QVERIFY(loaded.wait(kTimeoutMs));
    // 32×32 logical pixels at 150% are 48×48 physical ones: 75%.
    QCOMPARE(FirstPage(loaded).scaled.size(), QSize(48, 36));
    // For that screen already: drawn as it is, without a copy (M8).
    QCOMPARE(FirstPage(loaded).scaled.devicePixelRatio(), 1.5);
}

void TestPageLoader::load_brokenImage_reportsTheError()
{
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    pages.Load(PathOf(QStringLiteral("003.jpg")), Preview(QSize(32, 32)));
    QVERIFY(loaded.wait(kTimeoutMs));
    const LoadedPage page = FirstPage(loaded);
    QVERIFY(!page.image.has_value());
    QVERIFY(page.scaled.isNull());
    QVERIFY(page.error.has_value());
    QCOMPARE(page.error->stage, LoadError::Stage::Decode);
    QCOMPARE(page.error->reason, LoadError::Reason::Corrupt);
    QCOMPARE(page.error->path, PathOf(QStringLiteral("003.jpg")));
    QVERIFY(!pages.IsLoading());
}

void TestPageLoader::load_missingFile_failsInTheReadStage()
{
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Read failed")));
    pages.Load(PathOf(QStringLiteral("gone.jpg")), Preview(QSize(32, 32)));
    QVERIFY(loaded.wait(kTimeoutMs));
    const LoadedPage page = FirstPage(loaded);
    QVERIFY(page.error.has_value());
    QCOMPARE(page.error->stage, LoadError::Stage::Read);
    QCOMPARE(page.error->reason, LoadError::Reason::ReadFailed);
}

void TestPageLoader::load_unexpectedException_failsInsteadOfStayingLoading()
{
    // An exception that is not a std::exception ends the loading as a
    // failure: the page does not show "loading" until the program ends.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    backend_->ThrowOnRead(JoinPath(kFolder, QStringLiteral("001.jpg")));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("unknown exception")));
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)));
    QVERIFY(loaded.wait(kTimeoutMs));
    const LoadedPage page = FirstPage(loaded);
    QVERIFY(page.error.has_value());
    QCOMPARE(page.error->stage, LoadError::Stage::Read);
    QCOMPARE(page.error->reason, LoadError::Reason::Other);
    QVERIFY(!pages.IsLoading());
}

void TestPageLoader::load_signal_arrivesOnTheMainThread()
{
    PageLoader pages(*loader_, *scheduler_);
    QThread* thread = nullptr;
    connect(&pages, &PageLoader::PageLoaded, this,
            [&thread] { thread = QThread::currentThread(); });
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)));
    QTRY_VERIFY_WITH_TIMEOUT(thread != nullptr, kTimeoutMs);
    QCOMPARE(thread, QThread::currentThread());
}

void TestPageLoader::load_anotherPage_dropsThePageBefore()
{
    // Turning pages quickly: only the page turned to last arrives.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)));
    pages.Load(PathOf(QStringLiteral("002.png")), Preview(QSize(32, 32)));
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(FirstPage(loaded).path, PathOf(QStringLiteral("002.png")));
}

void TestPageLoader::cancel_pageLoading_nothingArrives()
{
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)));
    pages.Cancel();
    QVERIFY(!pages.IsLoading());
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 0);
}

void TestPageLoader::scale_image_givesItTurnedAndScaled()
{
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy scaled(&pages, &PageLoader::PageScaled);
    const QImage image = Pattern();
    pages.Scale(image, 1, QSize(24, 32));  // a quarter turn clockwise, at 50%
    QVERIFY(scaled.wait(kTimeoutMs));
    const QList<QVariant> arguments = scaled.first();
    QCOMPARE(arguments.at(1).toInt(), 1);
    QCOMPARE(arguments.at(2).toSize(), QSize(24, 32));
    QVERIFY(arguments.at(3).toDouble() > 0.0);  // what it took (the debug overlay)
    const QImage result = arguments.at(0).value<QImage>();
    QCOMPARE(result.size(), QSize(24, 32));
    QCOMPARE(result, image.scaled(QSize(32, 24), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                         .transformed(QTransform().rotate(90)));
}

void TestPageLoader::scale_again_dropsTheScalingBefore()
{
    // Resizing the window: only the last size arrives.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy scaled(&pages, &PageLoader::PageScaled);
    const QImage image = Pattern();
    pages.Scale(image, 0, QSize(32, 24));
    pages.Scale(image, 0, QSize(16, 12));
    QVERIFY(Settle());
    QCOMPARE(scaled.count(), 1);
    QCOMPARE(scaled.first().at(2).toSize(), QSize(16, 12));
    QCOMPARE(scaled.first().at(0).value<QImage>().size(), QSize(16, 12));
}

void TestPageLoader::load_afterScale_dropsTheScaling()
{
    // The scaling was for the page before.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy scaled(&pages, &PageLoader::PageScaled);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Scale(Pattern(), 0, QSize(32, 24));
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)));
    QVERIFY(Settle());
    QCOMPARE(scaled.count(), 0);
    QCOMPARE(loaded.count(), 1);
}

void TestPageLoader::cancelScale_whileLoading_dropsOnlyTheScaling()
{
    // The next page arrived: the scaling of the one before is dropped, not
    // the loading.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy scaled(&pages, &PageLoader::PageScaled);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)));
    pages.Scale(Pattern(), 0, QSize(32, 24));
    pages.CancelScale();
    QVERIFY(pages.IsLoading());
    QVERIFY(Settle());
    QCOMPARE(scaled.count(), 0);
    QCOMPARE(loaded.count(), 1);
}

void TestPageLoader::destructor_workRunning_dropsTheResults()
{
    {
        PageLoader pages(*loader_, *scheduler_);
        pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)));
        pages.Scale(Pattern(), 0, QSize(32, 24));
    }
    // Nothing is handed to the loader destroyed.
    QVERIFY(Settle());
}

void TestPageLoader::preload_scaledDown_arrivesWithoutTheWholeImage()
{
    // docs/milestones/M8-cache-and-timing.md, 方案 B: a page shown scaled
    // down keeps only its scaled image.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Preload({PathOf(QStringLiteral("001.jpg")), PathOf(QStringLiteral("002.png"))},
                  Preview(QSize(32, 32)));
    QVERIFY(pages.IsPreloading(PathOf(QStringLiteral("001.jpg"))));
    QVERIFY(!pages.IsLoading());
    QVERIFY(Settle());
    QCOMPARE(preloaded.count(), 2);
    QCOMPARE(loaded.count(), 0);
    for (const QList<QVariant>& arguments : std::as_const(preloaded)) {
        const LoadedPage page = arguments.first().value<LoadedPage>();
        QVERIFY(page.image.has_value());
        QVERIFY(page.image->image.isNull());
        QCOMPARE(page.size, QSize(64, 48));
        QCOMPARE(page.scaled.size(), QSize(32, 24));
        QVERIFY(page.decode_ms > 0.0);
    }
    QVERIFY(!pages.IsPreloading(PathOf(QStringLiteral("001.jpg"))));
}

void TestPageLoader::preload_shownWhole_keepsTheWholeImage()
{
    // At 100% or more, the page is drawn from the whole image.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    pages.Preload({PathOf(QStringLiteral("001.jpg"))}, Preview(QSize(320, 240)));
    QVERIFY(preloaded.wait(kTimeoutMs));
    const LoadedPage page = FirstPage(preloaded);
    QCOMPARE(page.image->image.size(), QSize(64, 48));
    QVERIFY(page.scaled.isNull());
}

void TestPageLoader::preload_brokenImage_arrivesFailed()
{
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    pages.Preload({PathOf(QStringLiteral("003.jpg"))}, Preview(QSize(32, 32)));
    QVERIFY(preloaded.wait(kTimeoutMs));
    const LoadedPage page = FirstPage(preloaded);
    QVERIFY(page.error.has_value());
    QVERIFY(!page.image.has_value());
}

void TestPageLoader::preload_again_dropsThePagesWaitingNoLongerAskedFor()
{
    // Turned on: the pages gone out of reach before they were read are
    // dropped.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    {
        LaneGate reading(*scheduler_, TaskScheduler::Lane::Read);
        pages.Preload({PathOf(QStringLiteral("001.jpg")), PathOf(QStringLiteral("002.png"))},
                      Preview(QSize(32, 32)));
        pages.Preload({PathOf(QStringLiteral("002.png"))}, Preview(QSize(32, 32)));
        QVERIFY(!pages.IsPreloading(PathOf(QStringLiteral("001.jpg"))));
        QVERIFY(pages.IsPreloading(PathOf(QStringLiteral("002.png"))));
    }
    QVERIFY(Settle());
    QCOMPARE(preloaded.count(), 1);
    QCOMPARE(FirstPage(preloaded).path, PathOf(QStringLiteral("002.png")));
    QCOMPARE(backend_->GetReadCount(PathOf(QStringLiteral("001.jpg")).host), 0);
}

void TestPageLoader::preload_again_finishesThePagesBeingRead()
{
    // Read already: it is finished, for the cache.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    {
        LaneGate decoding(*scheduler_, TaskScheduler::Lane::Decode);
        pages.Preload({PathOf(QStringLiteral("001.jpg"))}, Preview(QSize(32, 32)));
        QTRY_COMPARE(backend_->GetReadCount(PathOf(QStringLiteral("001.jpg")).host), 1);
        pages.Preload({}, Preview(QSize(32, 32)));
        QVERIFY(pages.IsPreloading(PathOf(QStringLiteral("001.jpg"))));
    }
    QVERIFY(Settle());
    QCOMPARE(preloaded.count(), 1);
}

void TestPageLoader::preload_againAtAnotherSize_startsThePageAgain()
{
    // The window was resized: the page comes at the new size only.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    {
        LaneGate decoding(*scheduler_, TaskScheduler::Lane::Decode);
        pages.Preload({PathOf(QStringLiteral("001.jpg"))}, Preview(QSize(32, 32)));
        QTRY_COMPARE(backend_->GetReadCount(PathOf(QStringLiteral("001.jpg")).host), 1);
        pages.Preload({PathOf(QStringLiteral("001.jpg"))}, Preview(QSize(16, 16)));
    }
    QVERIFY(Settle());
    QCOMPARE(preloaded.count(), 1);
    QCOMPARE(FirstPage(preloaded).scaled.size(), QSize(16, 12));
}

void TestPageLoader::load_pageBeingPreloaded_arrivesAsThePageOnce()
{
    // Turned to a page being decoded for the cache: it is not read again,
    // and arrives as the page, with its whole image as a page loaded has.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    const VfsPath path = PathOf(QStringLiteral("001.jpg"));
    {
        ScaleGate gate;
        pages.Preload({path}, Preview(QSize(32, 32)));
        QVERIFY(gate.WaitFor(1));
        pages.Load(path, Preview(QSize(32, 32)));
        QVERIFY(pages.IsLoading());
    }
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(preloaded.count(), 0);
    QVERIFY(!pages.IsLoading());
    QCOMPARE(FirstPage(loaded).scaled.size(), QSize(32, 24));
    QCOMPARE(FirstPage(loaded).image->image.size(), QSize(64, 48));
    QCOMPARE(backend_->GetReadCount(path.host), 1);
}

void TestPageLoader::load_pagePreloadedNotDecodedYet_isLoadedFirst()
{
    // Read for the cache, its decoding waiting behind the other pages
    // preloaded: loaded afresh, as the page shown, first.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    const VfsPath path = PathOf(QStringLiteral("001.jpg"));
    {
        LaneGate decoding(*scheduler_, TaskScheduler::Lane::Decode);
        pages.Preload({path}, Preview(QSize(32, 32)));
        QTRY_COMPARE(backend_->GetReadCount(path.host), 1);
        pages.Load(path, Preview(QSize(32, 32)));
        QVERIFY(!pages.IsPreloading(path));
    }
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(preloaded.count(), 0);
    QCOMPARE(FirstPage(loaded).image->image.size(), QSize(64, 48));
    QCOMPARE(backend_->GetReadCount(path.host), 2);
}

void TestPageLoader::load_pageWaitingToPreload_isLoadedInstead()
{
    // Not read yet: it is loaded as the page shown, ahead of the others.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    const VfsPath path = PathOf(QStringLiteral("001.jpg"));
    {
        LaneGate reading(*scheduler_, TaskScheduler::Lane::Read);
        pages.Preload({path}, Preview(QSize(32, 32)));
        pages.Load(path, Preview(QSize(32, 32)));
        QVERIFY(!pages.IsPreloading(path));
    }
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(preloaded.count(), 0);
    QVERIFY(!FirstPage(loaded).image->image.isNull());  // with its whole image
    QCOMPARE(backend_->GetReadCount(path.host), 1);
}

void TestPageLoader::load_pageShownFirst_beforeThePreloads()
{
    // Priority::Current before Priority::Preload: with one thread reading,
    // the page shown is read before the pages preloaded asked for before it.
    // And one decoding: with more, a smaller page preloaded may be decoded
    // first (CI, M9: a busy machine).
    scheduler_->SetThreadCount(TaskScheduler::Lane::Read, 1);
    scheduler_->SetThreadCount(TaskScheduler::Lane::Decode, 1);
    PageLoader pages(*loader_, *scheduler_);
    QList<QString> arrived;
    connect(&pages, &PageLoader::PageLoaded, this,
            [&arrived](const LoadedPage& page) { arrived << page.path.GetName(); });
    connect(&pages, &PageLoader::PagePreloaded, this,
            [&arrived](const LoadedPage& page) { arrived << page.path.GetName(); });
    {
        LaneGate reading(*scheduler_, TaskScheduler::Lane::Read);
        pages.Preload({PathOf(QStringLiteral("002.png"))}, Preview(QSize(32, 32)));
        pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)));
    }
    QVERIFY(Settle());
    QCOMPARE(arrived, (QList<QString>{QStringLiteral("001.jpg"), QStringLiteral("002.png")}));
}

void TestPageLoader::deliver_page_arrivesFromTheEventLoop()
{
    // A page from the cache arrives as one loaded, not at once.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    LoadedPage page;
    page.path = PathOf(QStringLiteral("001.jpg"));
    page.size = QSize(64, 48);
    page.scaled = Pattern().scaled(32, 24);
    pages.Deliver(page);
    QVERIFY(pages.IsLoading());
    QCOMPARE(loaded.count(), 0);
    QVERIFY(loaded.wait(kTimeoutMs));
    QVERIFY(!pages.IsLoading());
    QCOMPARE(FirstPage(loaded).path, page.path);
    QCOMPARE(FirstPage(loaded).scaled.size(), QSize(32, 24));
}

void TestPageLoader::deliver_thenAnotherPage_isDropped()
{
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    LoadedPage page;
    page.path = PathOf(QStringLiteral("002.png"));
    pages.Deliver(page);
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)));
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(FirstPage(loaded).path, PathOf(QStringLiteral("001.jpg")));
}

void TestPageLoader::loadOriginal_givesTheWholeImageNotScaled()
{
    // A page from the cache, zoomed: its whole image (方案 B).
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy original(&pages, &PageLoader::OriginalLoaded);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.LoadOriginal(PathOf(QStringLiteral("001.jpg")));
    QVERIFY(pages.IsLoadingOriginal());
    QVERIFY(!pages.IsLoading());
    QVERIFY(original.wait(kTimeoutMs));
    QVERIFY(!pages.IsLoadingOriginal());
    QCOMPARE(loaded.count(), 0);
    const LoadedPage page = FirstPage(original);
    QCOMPARE(page.image->image.size(), QSize(64, 48));
    QVERIFY(page.scaled.isNull());
}

void TestPageLoader::cancel_dropsThePreloadsToo()
{
    // Leaving the preview mode.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    QSignalSpy original(&pages, &PageLoader::OriginalLoaded);
    pages.Preload({PathOf(QStringLiteral("001.jpg"))}, Preview(QSize(32, 32)));
    pages.LoadOriginal(PathOf(QStringLiteral("002.png")));
    pages.Cancel();
    QVERIFY(!pages.IsPreloading(PathOf(QStringLiteral("001.jpg"))));
    QVERIFY(!pages.IsLoadingOriginal());
    QVERIFY(Settle());
    QCOMPARE(preloaded.count(), 0);
    QCOMPARE(original.count(), 0);
}

void TestPageLoader::cancelPreloads_keepsThePageLoadWaitsFor()
{
    // Refreshing while the page shown arrives from its preloading.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    const VfsPath path = PathOf(QStringLiteral("001.jpg"));
    {
        ScaleGate gate;
        pages.Preload({path, PathOf(QStringLiteral("002.png"))}, Preview(QSize(32, 32)));
        QVERIFY(gate.WaitFor(2));  // both being decoded
        pages.Load(path, Preview(QSize(32, 32)));
        pages.CancelPreloads();
        QVERIFY(pages.IsPreloading(path));
        QVERIFY(!pages.IsPreloading(PathOf(QStringLiteral("002.png"))));
    }
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(preloaded.count(), 0);
}

void TestPageLoader::load_jpegXl_decodesWithSeveralThreadsAsWithOne()
{
    // docs/milestones/M8-cache-and-timing.md, 解碼器的執行緒: a page decodes
    // with several threads (at most 4), a thumbnail with one; the same image.
    QVERIFY(PageLoader::GetDecoderThreads() >= 1);
    QVERIFY(PageLoader::GetDecoderThreads() <= PageLoader::kMaxDecoderThreads);
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("004.jxl")), Preview(QSize(320, 240)));
    QVERIFY(loaded.wait(kTimeoutMs));
    LoadError error;
    const std::optional<LoadedImage> one = loader_->Load(PathOf(QStringLiteral("004.jxl")), &error);
    QVERIFY(one.has_value());
    QCOMPARE(FirstPage(loaded).image->image, one->image);
}

void TestPageLoader::load_scalingThrows_isDrawnFromTheWholeImage()
{
    // M7-R3: memory running out while the page is scaled down is no failure
    // to read it: it is drawn from the whole image.
    PageLoader::SetScaler([](const QImage&, int, QSize) -> QImage { throw std::bad_alloc(); });
    const auto restore = qScopeGuard([] { PageLoader::SetScaler(nullptr); });
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Could not scale")));
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)));
    QVERIFY(loaded.wait(kTimeoutMs));
    const LoadedPage page = FirstPage(loaded);
    QVERIFY(!page.error.has_value());
    QVERIFY(page.scaled.isNull());
    QCOMPARE(page.image->image.size(), QSize(64, 48));
}

void TestPageLoader::load_shownLessThanHalf_decodesSmaller()
{
    // docs/milestones/M8-cache-and-timing.md, 縮小解碼: fitted in 16 x 16, the
    // 64 x 48 page is shown at 25%; it is decoded at 1/4 and kept so, with
    // the size of the whole image.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(16, 16)));
    QVERIFY(loaded.wait(kTimeoutMs));
    const LoadedPage page = FirstPage(loaded);
    QCOMPARE(page.size, QSize(64, 48));
    QCOMPARE(page.image->decoded_size, QSize(16, 12));
    QCOMPARE(page.image->image.size(), QSize(16, 12));
    QCOMPARE(page.scaled.size(), QSize(16, 12));
    // Fitted in a window as wide as the page, but not shown smaller: whole.
    pages.Load(PathOf(QStringLiteral("001.jpg")),
               Preview(QSize(16, 16), DisplayMode::OriginalSize));
    QVERIFY(loaded.wait(kTimeoutMs));
    QCOMPARE(loaded.last().first().value<LoadedPage>().image->image.size(), QSize(64, 48));
}

void TestPageLoader::cancel_pageWaitedForThenLoadedAgain_isReadAgain()
{
    // Refreshing (F5) while the page shown arrives from its preloading: it is
    // read again, as the file may have changed.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    const VfsPath path = PathOf(QStringLiteral("001.jpg"));
    {
        ScaleGate gate;
        pages.Preload({path}, Preview(QSize(32, 32)));
        QVERIFY(gate.WaitFor(1));
        pages.Load(path, Preview(QSize(32, 32)));
        pages.Cancel();
        QVERIFY(!pages.IsPreloading(path));
        pages.Load(path, Preview(QSize(32, 32)));
    }
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(backend_->GetReadCount(path.host), 2);
}

void TestPageLoader::cancelOriginal_nothingArrives()
{
    // Another page is shown: its whole image is not needed any more.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy original(&pages, &PageLoader::OriginalLoaded);
    pages.LoadOriginal(PathOf(QStringLiteral("001.jpg")));
    pages.CancelOriginal();
    QVERIFY(!pages.IsLoadingOriginal());
    QVERIFY(Settle());
    QCOMPARE(original.count(), 0);
}

void TestPageLoader::scale_forAScreen_hasItsPixelRatio()
{
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy scaled(&pages, &PageLoader::PageScaled);
    pages.Scale(Pattern(), 0, QSize(48, 36), 1.5);
    QVERIFY(scaled.wait(kTimeoutMs));
    QCOMPARE(scaled.first().at(0).value<QImage>().devicePixelRatio(), 1.5);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestPageLoader)
#include "test_PageLoader.moc"
