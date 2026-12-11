#include <QBuffer>
#include <QCoreApplication>
#include <QHash>
#include <QImage>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>
#include <QThread>
#include <QTransform>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <new>

#include "../vfs/FakeBackend.h"
#include "TestImages.h"
#include "core/PageGeometry.h"
#include "image/ImageLoader.h"
#include "image/PageLoader.h"
#include "image/Resampler.h"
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

// A preview as Preview() showing pages of sizes together (M13).
PageGeometry Spread(QSize viewport, const QList<QSize>& sizes,
                    DisplayMode mode = DisplayMode::FitWindow)
{
    PageGeometry geometry = Preview(viewport, mode);
    geometry.SetPages(sizes);
    return geometry;
}

// The first page a spy on PageLoaded() caught.
LoadedPage FirstPage(const QSignalSpy& spy)
{
    return spy.first().first().value<LoadedPage>();
}

// What a spy on PageLoaded() or OriginalLoaded() caught, by slot: the paths
// of the pages, in the order they arrived.
QHash<int, QList<VfsPath>> PathsBySlot(const QSignalSpy& spy)
{
    QHash<int, QList<VfsPath>> paths;
    for (const QList<QVariant>& arguments : spy) {
        paths[arguments.at(1).toInt()].append(arguments.at(0).value<LoadedPage>().path);
    }
    return paths;
}

// Holds every thread of a lane of scheduler until released: the tasks
// queued meanwhile wait.
class LaneGate {
public:
    LaneGate(TaskScheduler& scheduler, TaskScheduler::Lane lane)
        : count_(scheduler.GetThreadCount(lane)), state_(std::make_shared<State>())
    {
        for (int i = 0; i < count_; ++i) {
            scheduler.Submit(lane, TaskScheduler::Priority::Current,
                             [state = state_](const TaskToken&) {
                                 state->started.release();
                                 state->gate.tryAcquire(1, kTimeoutMs);
                             });
        }
        state_->started.tryAcquire(count_, kTimeoutMs);
    }

    ~LaneGate() { Release(); }

    void Release()
    {
        if (!released_) {
            released_ = true;
            state_->gate.release(count_);
        }
    }

private:
    // Shared with the tasks held: released, they may still be leaving the
    // semaphore when the gate is gone (M12-R6, as M12 did for
    // test_AnimationPlayer).
    struct State {
        QSemaphore started;
        QSemaphore gate;
    };
    const int count_;
    bool released_ = false;
    std::shared_ptr<State> state_;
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
    static QImage Scale(const QImage& image, int quarter_turns, QSize size, const QRect& /*part*/,
                        Interpolation /*interpolation*/, int /*threads*/)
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

// The largest difference of a channel between two images of the same size.
int LargestDifference(const QImage& a, const QImage& b)
{
    int largest = 0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const QRgb p = a.pixel(x, y);
            const QRgb q = b.pixel(x, y);
            largest =
                std::max({largest, std::abs(qRed(p) - qRed(q)), std::abs(qGreen(p) - qGreen(q)),
                          std::abs(qBlue(p) - qBlue(q)), std::abs(qAlpha(p) - qAlpha(q))});
        }
    }
    return largest;
}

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
    void load_animation_keepsItsFileToBePlayedFrom();
    void load_shownAt100PercentOrMore_isNotScaled_data();
    void load_shownAt100PercentOrMore_isNotScaled();
    void load_highDpi_scalesToPhysicalPixels();
    void load_brokenImage_reportsTheError();
    void load_missingFile_failsInTheReadStage();
    void load_unexpectedException_failsInsteadOfStayingLoading();
    void load_signal_arrivesOnTheMainThread();
    void load_anotherPage_dropsThePageBefore();
    void cancel_pageLoading_nothingArrives();
    void cancelLoad_slot_dropsItsPageOnly();
    void scale_image_givesItTurnedAndScaled();
    void scale_again_dropsTheScalingBefore();
    void load_afterScale_dropsTheScaling();
    void cancelScale_whileLoading_dropsOnlyTheScaling();
    void destructor_workRunning_dropsTheResults();
    void preload_scaledDown_arrivesWithoutTheWholeImage();
    void preload_memoryBudget_decodesWithinIt();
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
    void load_autoRotate_decodedSmallerAsTheWidePageIsTurned();

    void load_shrunk_scalesWithTheInterpolation_data();
    void load_shrunk_scalesWithTheInterpolation();
    void load_enlargedAllInView_isScaledWhole();
    void load_enlargedBeyondTheView_scalesThePartInView();
    void load_enlargedAsDrawn_isNotScaled_data();
    void load_enlargedAsDrawn_isNotScaled();
    void preload_enlargedAllInView_keepsOnlyTheScaledPage();
    void preload_enlargedBeyondTheView_keepsTheWholeImageWithoutAPart();
    void preload_againWithAnotherInterpolation_startsThePageAgain();
    void deliver_enlargedBeyondTheView_arrivesWithThePartInView();
    void deliver_scaledAlready_arrivesAsItIs();
    void loadingChanged_loadDeliverAndCancel_toldWhenTheWaitStartsAndEnds();
    void deliver_wholeImageShownScaled_arrivesScaled_data();
    void deliver_wholeImageShownScaled_arrivesScaled();
    void load_decodedAPixelNarrower_isShrunkAsTheScaleSays();
    void load_pageBeingPreloadedWithAnotherInterpolation_isLoadedAgain();
    void loadOriginal_shownWithin_decodesSmallerWithoutScaling();
    void scale_part_givesThatPartOfThePageTurned();

    // Two pages shown together (M13), each in its slot.
    void load_twoSlots_eachScaledToItsPlace();
    void load_slotAgain_dropsOnlyThatSlotsPage();
    void load_sizeGivenWrong_scaledByItsOwnSize();
    void deliver_slot_scaledToItsPlace();
    void scale_slots_scaledApart();
    void loadOriginal_slots_loadedApart();
    void preload_pagesWithTheirPlaces_scaledToThem();
    void load_pageBeingPreloadedForTheSamePlace_arrivesAsThePageOnce();
    void load_pageBeingPreloadedBesideAnotherPage_isLoadedAgain();

    // Turned automatically (M27).
    void load_turnedAutomatically_scaledTurnedAndSaysSo();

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

void TestPageLoader::load_animation_keepsItsFileToBePlayedFrom()
{
    // The file as read, kept with an animation's first frame to be played
    // from (docs/milestones/M17-rar-7z.md, M12-R5); not with a still image.
    const QByteArray gif = ReadTestImage(QStringLiteral("qt/animation.gif"));
    backend_->AddFile(PathOf(QStringLiteral("005.gif")), gif);
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("005.gif")), Preview(QSize(64, 48)));
    QVERIFY(loaded.wait(kTimeoutMs));
    const LoadedPage animation = FirstPage(loaded);
    QVERIFY(animation.image.has_value());
    QCOMPARE(animation.image->frame_count, 5);
    QCOMPARE(animation.image->file, gif);
    loaded.clear();
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(64, 48)));
    QVERIFY(loaded.wait(kTimeoutMs));
    const LoadedPage still = FirstPage(loaded);
    QVERIFY(still.image.has_value());
    QVERIFY(still.image->file.isEmpty());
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

void TestPageLoader::cancelLoad_slot_dropsItsPageOnly()
{
    // The double page turned to a page alone (code review): the page the
    // other slot was loading is dropped, the one in slot 0 arrives.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)), 0);
    pages.Load(PathOf(QStringLiteral("002.png")), Preview(QSize(32, 32)), 1);
    pages.CancelLoad(1);
    QVERIFY(pages.IsLoading(0));
    QVERIFY(!pages.IsLoading(1));
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(loaded.first().at(1).toInt(), 0);
    QVERIFY(!pages.IsLoading());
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

void TestPageLoader::preload_memoryBudget_decodesWithinIt()
{
    // The decoding tasks say what they need (docs/milestones/M18.5-memory.md):
    // with no room for two, the pages decode one at a time.
    scheduler_->SetMemoryBudget(1);
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    const PageGeometry geometry = Preview(QSize(32, 32));
    pages.Preload({PathOf(QStringLiteral("001.jpg")), PathOf(QStringLiteral("002.png"))}, geometry);
    QVERIFY(Settle());
    QCOMPARE(preloaded.count(), 2);
    const LoadOptions options = PageLoader::DecodeOptionsFor(geometry, 1);
    const qint64 largest = std::max(
        loader_->EstimateMemory(ReadTestImage(QStringLiteral("jpeg/baseline.jpg")), options),
        loader_->EstimateMemory(ReadTestImage(QStringLiteral("png/rgba.png")), options));
    QCOMPARE(scheduler_->GetPeakMemoryInUse(), largest);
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

void TestPageLoader::loadingChanged_loadDeliverAndCancel_toldWhenTheWaitStartsAndEnds()
{
    // The window's loading indicator waits for the pages shown (docs/
    // milestones/M16.5-loading-and-reading-animation.md, 載入提示): told
    // once when a page is asked for and once when it arrives; another asked
    // for instead meanwhile does not end the wait.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy changed(&pages, &PageLoader::LoadingChanged);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)));
    QCOMPARE(changed.count(), 1);
    pages.Load(PathOf(QStringLiteral("002.png")), Preview(QSize(32, 32)));
    QCOMPARE(changed.count(), 1);
    QVERIFY(loaded.wait(kTimeoutMs));
    QVERIFY(!pages.IsLoading());
    QCOMPARE(changed.count(), 2);
    // From the cache: it arrives from the event loop, as one loaded.
    LoadedPage page;
    page.path = PathOf(QStringLiteral("001.jpg"));
    page.size = QSize(64, 48);
    page.scaled = Pattern().scaled(32, 24);
    pages.Deliver(page);
    QCOMPARE(changed.count(), 3);
    QVERIFY(loaded.wait(kTimeoutMs));
    QCOMPARE(changed.count(), 4);
    // Cancelled: no longer waited for.
    pages.Load(PathOf(QStringLiteral("002.png")), Preview(QSize(32, 32)));
    QCOMPARE(changed.count(), 5);
    pages.Cancel();
    QVERIFY(!pages.IsLoading());
    QCOMPARE(changed.count(), 6);
    QVERIFY(Settle());
    QCOMPARE(changed.count(), 6);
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
    PageLoader::SetScaler([](const QImage&, int, QSize, const QRect&, Interpolation,
                             int) -> QImage { throw std::bad_alloc(); });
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

void TestPageLoader::load_autoRotate_decodedSmallerAsTheWidePageIsTurned()
{
    // Auto-rotate (docs/milestones/M27-display-and-switching.md; code
    // review): in a viewport of 8 x 40, the 64 x 48 page is turned a quarter
    // and shown as fitted, upright, in 40 x 8: 10 x 8, from 16 x 12 decoded
    // smaller (2/8). Decoded smaller for the viewport as it is, it was 8 x 6
    // (1/8), enlarged and blurred, and never read again. A page higher than
    // wide, not turned, is decoded for the viewport as it is: 48 x 64 is
    // shown 8 x 10, from 12 x 16 (1/4), not 6 x 8.
    QImage high(48, 64, QImage::Format_RGB32);
    high.fill(Qt::darkCyan);
    QByteArray png;
    QBuffer buffer(&png);
    QVERIFY(buffer.open(QIODevice::WriteOnly) && high.save(&buffer, "PNG"));
    backend_->AddFile(JoinPath(kFolder, QStringLiteral("005.png")), png);
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    PageGeometry geometry = Preview(QSize(8, 40));
    geometry.SetAutoRotation(AutoRotation::Clockwise);
    pages.Load(PathOf(QStringLiteral("001.jpg")), geometry);
    QVERIFY(loaded.wait(kTimeoutMs));
    const LoadedPage wide = FirstPage(loaded);
    QCOMPARE(wide.scaled_turns, 1);
    QCOMPARE(wide.image->decoded_size, QSize(16, 12));
    pages.Load(PathOf(QStringLiteral("005.png")), geometry);
    QVERIFY(loaded.wait(kTimeoutMs));
    const LoadedPage tall = loaded.last().first().value<LoadedPage>();
    QCOMPARE(tall.scaled_turns, 0);
    QCOMPARE(tall.image->decoded_size, QSize(12, 16));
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

void TestPageLoader::load_shrunk_scalesWithTheInterpolation_data()
{
    QTest::addColumn<int>("interpolation");
    QTest::addColumn<int>("used");
    QTest::newRow("auto") << int(Interpolation::Auto) << int(Interpolation::Bilinear);
    QTest::newRow("nearest") << int(Interpolation::NearestNeighbor)
                             << int(Interpolation::NearestNeighbor);
    QTest::newRow("bilinear") << int(Interpolation::Bilinear) << int(Interpolation::Bilinear);
    QTest::newRow("bicubic") << int(Interpolation::Bicubic) << int(Interpolation::Bicubic);
    QTest::newRow("lanczos") << int(Interpolation::Lanczos) << int(Interpolation::Lanczos);
}

void TestPageLoader::load_shrunk_scalesWithTheInterpolation()
{
    // docs/milestones/M11-interpolation.md, 五種選項: fitted to 32×32, the
    // 64×48 page is shown at 50%, scaled as the Resampler does; the page says
    // with what, resolved (the cache compares it).
    QFETCH(int, interpolation);
    QFETCH(int, used);
    PageLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(static_cast<Interpolation>(interpolation));
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(32, 32)));
    QVERIFY(loaded.wait(kTimeoutMs));

    const LoadedPage page = FirstPage(loaded);
    QCOMPARE(page.interpolation, static_cast<Interpolation>(used));
    QVERIFY(page.IsScaledWhole());
    QCOMPARE(page.scaled_size, QSize(32, 24));
    QCOMPARE(page.scaled, Resampler::Scale(page.image->image, QSize(32, 24),
                                           static_cast<Interpolation>(interpolation)));
}

void TestPageLoader::load_enlargedAllInView_isScaledWhole()
{
    // 放大時的繪製: fitted to 200×200, the 64×48 page is enlarged to 200×150,
    // all in view: bicubic scales it whole beforehand, as it shrinks pages.
    PageLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(Interpolation::Bicubic);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(200, 200)));
    QVERIFY(loaded.wait(kTimeoutMs));

    const LoadedPage page = FirstPage(loaded);
    QVERIFY(page.IsScaledWhole());
    QCOMPARE(page.scaled_size, QSize(200, 150));
    QCOMPARE(page.interpolation, Interpolation::Bicubic);
    QCOMPARE(page.image->image.size(), QSize(64, 48));  // the page shown keeps it
    QCOMPARE(page.scaled,
             Resampler::Scale(page.image->image, QSize(200, 150), Interpolation::Bicubic));
}

void TestPageLoader::load_enlargedBeyondTheView_scalesThePartInView()
{
    // At the width of 100×40, the 64×48 page is 100×75 from its top: the
    // part in view (40 rows) and a quarter of the view below it (10 rows).
    PageLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(Interpolation::Lanczos);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(100, 40), DisplayMode::FitWidth));
    QVERIFY(loaded.wait(kTimeoutMs));

    const LoadedPage page = FirstPage(loaded);
    QCOMPARE(page.scaled_size, QSize(100, 75));
    QCOMPARE(page.scaled_part, QRect(0, 0, 100, 50));
    QVERIFY(!page.IsScaledWhole());
    QCOMPARE(page.interpolation, Interpolation::Lanczos);
    QCOMPARE(page.scaled, Resampler::ScalePart(page.image->image, QSize(100, 75),
                                               QRect(0, 0, 100, 50), Interpolation::Lanczos));
}

void TestPageLoader::load_enlargedAsDrawn_isNotScaled_data()
{
    QTest::addColumn<int>("interpolation");
    QTest::newRow("nearest") << int(Interpolation::NearestNeighbor);
    QTest::newRow("bilinear") << int(Interpolation::Bilinear);
}

void TestPageLoader::load_enlargedAsDrawn_isNotScaled()
{
    // Nearest neighbour and bilinear enlarge as the page is drawn.
    QFETCH(int, interpolation);
    PageLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(static_cast<Interpolation>(interpolation));
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("001.jpg")), Preview(QSize(200, 200)));
    QVERIFY(loaded.wait(kTimeoutMs));
    QVERIFY(FirstPage(loaded).scaled.isNull());
    QCOMPARE(FirstPage(loaded).image->image.size(), QSize(64, 48));
}

void TestPageLoader::preload_enlargedAllInView_keepsOnlyTheScaledPage()
{
    // As a page shrunk (方案 B): what is drawn is the page scaled.
    PageLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(Interpolation::Auto);  // bicubic when enlarging
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    pages.Preload({PathOf(QStringLiteral("001.jpg"))}, Preview(QSize(200, 200)));
    QVERIFY(preloaded.wait(kTimeoutMs));
    const LoadedPage page = FirstPage(preloaded);
    QVERIFY(page.IsScaledWhole());
    QCOMPARE(page.interpolation, Interpolation::Bicubic);
    QVERIFY(page.image->image.isNull());
}

void TestPageLoader::preload_enlargedBeyondTheView_keepsTheWholeImageWithoutAPart()
{
    // 放大時的繪製: the cache keeps the whole image, and the part in view is
    // scaled once the page is shown.
    PageLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(Interpolation::Lanczos);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    pages.Preload({PathOf(QStringLiteral("001.jpg"))},
                  Preview(QSize(100, 40), DisplayMode::FitWidth));
    QVERIFY(preloaded.wait(kTimeoutMs));
    const LoadedPage page = FirstPage(preloaded);
    QVERIFY(page.scaled.isNull());
    QCOMPARE(page.image->image.size(), QSize(64, 48));
}

void TestPageLoader::preload_againWithAnotherInterpolation_startsThePageAgain()
{
    // Another interpolation chosen: the page comes with it only.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    {
        LaneGate decoding(*scheduler_, TaskScheduler::Lane::Decode);
        pages.Preload({PathOf(QStringLiteral("001.jpg"))}, Preview(QSize(32, 32)));
        QTRY_COMPARE(backend_->GetReadCount(PathOf(QStringLiteral("001.jpg")).host), 1);
        pages.SetInterpolation(Interpolation::Lanczos);
        pages.Preload({PathOf(QStringLiteral("001.jpg"))}, Preview(QSize(32, 32)));
    }
    QVERIFY(Settle());
    QCOMPARE(preloaded.count(), 1);
    QCOMPARE(FirstPage(preloaded).interpolation, Interpolation::Lanczos);
}

void TestPageLoader::deliver_enlargedBeyondTheView_arrivesWithThePartInView()
{
    // A page from the cache with its whole image: its part in view is scaled
    // before it arrives (the page before stays meanwhile).
    PageLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(Interpolation::Lanczos);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    LoadedPage page;
    page.path = PathOf(QStringLiteral("001.jpg"));
    page.size = QSize(64, 48);
    page.image = LoadedImage{};
    page.image->image = Pattern();
    pages.Deliver(page, Preview(QSize(100, 40), DisplayMode::FitWidth));
    QVERIFY(pages.IsLoading());
    QVERIFY(loaded.wait(kTimeoutMs));
    QVERIFY(!pages.IsLoading());
    const LoadedPage arrived = FirstPage(loaded);
    QCOMPARE(arrived.scaled_size, QSize(100, 75));
    QCOMPARE(arrived.scaled_part, QRect(0, 0, 100, 50));
    QCOMPARE(arrived.scaled, Resampler::ScalePart(Pattern(), QSize(100, 75), QRect(0, 0, 100, 50),
                                                  Interpolation::Lanczos));
}

void TestPageLoader::deliver_scaledAlready_arrivesAsItIs()
{
    // With its whole image and its page scaled as shown: nothing to scale.
    PageLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(Interpolation::Lanczos);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    LoadedPage page;
    page.path = PathOf(QStringLiteral("001.jpg"));
    page.size = QSize(64, 48);
    page.image = LoadedImage{};
    page.image->image = Pattern();
    page.scaled = Pattern().scaled(200, 150);
    page.scaled_size = QSize(200, 150);
    page.scaled_part = QRect(0, 0, 200, 150);
    page.interpolation = Interpolation::Lanczos;
    pages.Deliver(page, Preview(QSize(200, 200)));
    QVERIFY(loaded.wait(kTimeoutMs));
    QCOMPARE(FirstPage(loaded).scaled.cacheKey(), page.scaled.cacheKey());
}

void TestPageLoader::deliver_wholeImageShownScaled_arrivesScaled_data()
{
    QTest::addColumn<QSize>("viewport");
    QTest::addColumn<int>("interpolation");
    QTest::addColumn<QSize>("size");
    QTest::newRow("shrunk") << QSize(32, 32) << int(Interpolation::Lanczos) << QSize(32, 24);
    QTest::newRow("enlarged all in view")
        << QSize(200, 200) << int(Interpolation::Bicubic) << QSize(200, 150);
}

void TestPageLoader::deliver_wholeImageShownScaled_arrivesScaled()
{
    // A page from the cache with its whole image only (kept at 100%, or as
    // bilinear enlarged it), shown scaled now: scaled before it arrives, as a
    // page loaded is, not drawn from its image first (code review).
    QFETCH(QSize, viewport);
    QFETCH(int, interpolation);
    QFETCH(QSize, size);
    PageLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(static_cast<Interpolation>(interpolation));
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    LoadedPage page;
    page.path = PathOf(QStringLiteral("001.jpg"));
    page.size = QSize(64, 48);
    page.image = LoadedImage{};
    page.image->image = Pattern();
    pages.Deliver(page, Preview(viewport));
    QVERIFY(loaded.wait(kTimeoutMs));
    const LoadedPage arrived = FirstPage(loaded);
    QVERIFY(arrived.IsScaledWhole());
    QCOMPARE(arrived.scaled_size, size);
    QCOMPARE(arrived.interpolation, static_cast<Interpolation>(interpolation));
    QCOMPARE(arrived.scaled,
             Resampler::Scale(Pattern(), size, static_cast<Interpolation>(interpolation)));
}

void TestPageLoader::load_decodedAPixelNarrower_isShrunkAsTheScaleSays()
{
    // Fitted in 30×20, the 64×48 WebP is shown at 5/12, 27×20, and decoded
    // smaller to 26×20: WebP rounds down. A pixel narrower than shown, it is
    // still shrunk: auto as bilinear (Qt's smooth scaling), as the page says
    // (code review).
    backend_->AddFile(JoinPath(kFolder, QStringLiteral("005.webp")),
                      ReadTestImage(QStringLiteral("webp/lossy.webp")));
    PageLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(Interpolation::Auto);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("005.webp")), Preview(QSize(30, 20)));
    QVERIFY(loaded.wait(kTimeoutMs));
    const LoadedPage page = FirstPage(loaded);
    QCOMPARE(page.size, QSize(64, 48));
    QCOMPARE(page.image->image.size(), QSize(26, 20));
    QCOMPARE(page.scaled_size, QSize(27, 20));
    QCOMPARE(page.interpolation, Interpolation::Bilinear);
    QCOMPARE(page.scaled, page.image->image.scaled(QSize(27, 20), Qt::IgnoreAspectRatio,
                                                   Qt::SmoothTransformation));
}

void TestPageLoader::load_pageBeingPreloadedWithAnotherInterpolation_isLoadedAgain()
{
    // Turned to a page being decoded for the cache with the interpolation
    // before: loaded afresh, with the one chosen since.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    const VfsPath path = PathOf(QStringLiteral("001.jpg"));
    {
        ScaleGate gate;
        pages.Preload({path}, Preview(QSize(32, 32)));
        QVERIFY(gate.WaitFor(1));  // being decoded: held as it is scaled
        pages.SetInterpolation(Interpolation::Lanczos);
        pages.Load(path, Preview(QSize(32, 32)));
    }
    QVERIFY(Settle());
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(FirstPage(loaded).interpolation, Interpolation::Lanczos);
    QCOMPARE(backend_->GetReadCount(path.host), 2);
}

void TestPageLoader::loadOriginal_shownWithin_decodesSmallerWithoutScaling()
{
    // The image of a page from the cache shown at 25% (switching the
    // interpolation): decoded smaller, as when it was loaded, not whole
    // (code review; M8, 縮小解碼).
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy original(&pages, &PageLoader::OriginalLoaded);
    pages.LoadOriginal(PathOf(QStringLiteral("001.jpg")), QSize(16, 12));
    QVERIFY(original.wait(kTimeoutMs));
    const LoadedPage page = FirstPage(original);
    QCOMPARE(page.size, QSize(64, 48));
    QCOMPARE(page.image->image.size(), QSize(16, 12));
    QVERIFY(page.scaled.isNull());
}

void TestPageLoader::scale_part_givesThatPartOfThePageTurned()
{
    // The part in view of a page turned a quarter: the part of the upright
    // page it comes from, scaled, then turned.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy scaled(&pages, &PageLoader::PageScaled);
    const QImage image = Pattern();
    const QSize size(150, 200);  // 64×48 turned and enlarged 3.125 times
    const QRect part(20, 50, 100, 80);
    pages.Scale(image, 1, size, 1.0, part, Interpolation::Bicubic);
    QVERIFY(scaled.wait(kTimeoutMs));
    const QList<QVariant> arguments = scaled.first();
    QCOMPARE(arguments.at(4).toRect(), part);
    const QImage result = arguments.at(0).value<QImage>();
    const QImage whole = Resampler::Scale(image, QSize(200, 150), Interpolation::Bicubic)
                             .transformed(QTransform().rotate(90));
    QCOMPARE(result.size(), part.size());
    // Computed in another order than the whole: a value may be 1 apart.
    QVERIFY(LargestDifference(result, whole.copy(part)) <= 1);
}

void TestPageLoader::load_twoSlots_eachScaledToItsPlace()
{
    // Two pages of 64×48 side by side, fitted in 64×24: each 32×24, both
    // loading at once.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    const PageGeometry spread = Spread(QSize(64, 24), {QSize(64, 48), QSize(64, 48)});
    pages.Load(PathOf(QStringLiteral("001.jpg")), spread, 0);
    pages.Load(PathOf(QStringLiteral("002.png")), spread, 1);
    QVERIFY(pages.IsLoading(0));
    QVERIFY(pages.IsLoading(1));
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 2);
    const QHash<int, QList<VfsPath>> paths = PathsBySlot(loaded);
    QCOMPARE(paths.value(0), QList<VfsPath>{PathOf(QStringLiteral("001.jpg"))});
    QCOMPARE(paths.value(1), QList<VfsPath>{PathOf(QStringLiteral("002.png"))});
    for (const QList<QVariant>& arguments : std::as_const(loaded)) {
        const LoadedPage page = arguments.at(0).value<LoadedPage>();
        QCOMPARE(page.scaled_size, QSize(32, 24));
        QCOMPARE(page.scaled.size(), QSize(32, 24));
    }
    QVERIFY(!pages.IsLoading());
}

void TestPageLoader::load_slotAgain_dropsOnlyThatSlotsPage()
{
    // Another page asked for in slot 0 drops the one asked for there before,
    // not slot 1's.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    const PageGeometry spread = Spread(QSize(64, 24), {QSize(64, 48), QSize(64, 48)});
    {
        LaneGate reading(*scheduler_, TaskScheduler::Lane::Read);
        pages.Load(PathOf(QStringLiteral("001.jpg")), spread, 0);
        pages.Load(PathOf(QStringLiteral("002.png")), spread, 1);
        pages.Load(PathOf(QStringLiteral("004.jxl")), spread, 0);
    }
    QVERIFY(Settle());
    const QHash<int, QList<VfsPath>> paths = PathsBySlot(loaded);
    QCOMPARE(paths.value(0), QList<VfsPath>{PathOf(QStringLiteral("004.jxl"))});
    QCOMPARE(paths.value(1), QList<VfsPath>{PathOf(QStringLiteral("002.png"))});
    QCOMPARE(backend_->GetReadCount(JoinPath(kFolder, QStringLiteral("001.jpg"))), 0);
}

void TestPageLoader::load_sizeGivenWrong_scaledByItsOwnSize()
{
    // Before it is decoded, a page's size may not be known: given as
    // 128×48 beside a page of 64×48, it is shown as large as it turns out to
    // be.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("002.png")),
               Spread(QSize(64, 24), {QSize(64, 48), QSize(128, 48)}), 1);
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(FirstPage(loaded).size, QSize(64, 48));
    QCOMPARE(FirstPage(loaded).scaled_size, QSize(32, 24));
}

void TestPageLoader::deliver_slot_scaledToItsPlace()
{
    // From the cache with its whole image, to show in slot 1: scaled to its
    // place first.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    LoadedPage page;
    page.path = PathOf(QStringLiteral("002.png"));
    page.size = QSize(64, 48);
    page.image = LoadedImage{};
    page.image->image = Pattern();
    pages.Deliver(page, Spread(QSize(64, 24), {QSize(64, 48), QSize(64, 48)}), 1);
    QVERIFY(pages.IsLoading(1));
    QVERIFY(!pages.IsLoading(0));
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(loaded.first().at(1).toInt(), 1);
    QCOMPARE(FirstPage(loaded).scaled_size, QSize(32, 24));
}

void TestPageLoader::scale_slots_scaledApart()
{
    // Each slot's scaling arrives with its slot; dropping one drops only it.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy scaled(&pages, &PageLoader::PageScaled);
    const QImage image = Pattern();
    {
        LaneGate decoding(*scheduler_, TaskScheduler::Lane::Decode);
        pages.Scale(image, 0, QSize(32, 24), 1.0, QRect(), Interpolation::Bilinear, 0);
        pages.Scale(image, 0, QSize(16, 12), 1.0, QRect(), Interpolation::Bilinear, 1);
        pages.CancelScale(0);
    }
    QVERIFY(Settle());
    QCOMPARE(scaled.count(), 1);
    QCOMPARE(scaled.first().at(5).toInt(), 1);
    QCOMPARE(scaled.first().at(0).value<QImage>().size(), QSize(16, 12));

    pages.Scale(image, 0, QSize(32, 24), 1.0, QRect(), Interpolation::Bilinear, 0);
    pages.Scale(image, 0, QSize(16, 12), 1.0, QRect(), Interpolation::Bilinear, 1);
    QVERIFY(Settle());
    QCOMPARE(scaled.count(), 3);  // the one does not drop the other
}

void TestPageLoader::loadOriginal_slots_loadedApart()
{
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy originals(&pages, &PageLoader::OriginalLoaded);
    {
        LaneGate reading(*scheduler_, TaskScheduler::Lane::Read);
        pages.LoadOriginal(PathOf(QStringLiteral("001.jpg")), std::nullopt, 0);
        pages.LoadOriginal(PathOf(QStringLiteral("002.png")), std::nullopt, 1);
        QVERIFY(pages.IsLoadingOriginal(0));
        QVERIFY(pages.IsLoadingOriginal(1));
        pages.CancelOriginal(1);
        QVERIFY(!pages.IsLoadingOriginal(1));
        QVERIFY(pages.IsLoadingOriginal());
    }
    QVERIFY(Settle());
    const QHash<int, QList<VfsPath>> paths = PathsBySlot(originals);
    QCOMPARE(paths.value(0), QList<VfsPath>{PathOf(QStringLiteral("001.jpg"))});
    QVERIFY(paths.value(1).isEmpty());
}

void TestPageLoader::preload_pagesWithTheirPlaces_scaledToThem()
{
    // Preloaded for the places they will be shown in, beside the other page.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    const PageGeometry spread = Spread(QSize(64, 24), {QSize(64, 48), QSize(64, 48)});
    pages.Preload(QList<PageLoader::PreloadPage>{{PathOf(QStringLiteral("001.jpg")), spread, 0},
                                                 {PathOf(QStringLiteral("002.png")), spread, 1}});
    QVERIFY(Settle());
    QCOMPARE(preloaded.count(), 2);
    for (const QList<QVariant>& arguments : std::as_const(preloaded)) {
        QCOMPARE(arguments.at(0).value<LoadedPage>().scaled_size, QSize(32, 24));
    }
}

void TestPageLoader::load_pageBeingPreloadedForTheSamePlace_arrivesAsThePageOnce()
{
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy preloaded(&pages, &PageLoader::PagePreloaded);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    const VfsPath path = PathOf(QStringLiteral("002.png"));
    const PageGeometry spread = Spread(QSize(64, 24), {QSize(64, 48), QSize(64, 48)});
    {
        ScaleGate gate;
        pages.Preload(QList<PageLoader::PreloadPage>{{path, spread, 1}});
        QVERIFY(gate.WaitFor(1));
        pages.Load(path, spread, 1);
    }
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(loaded.first().at(1).toInt(), 1);
    QCOMPARE(preloaded.count(), 0);
    QCOMPARE(FirstPage(loaded).scaled_size, QSize(32, 24));
    QCOMPARE(backend_->GetReadCount(path.host), 1);
}

void TestPageLoader::load_pageBeingPreloadedBesideAnotherPage_isLoadedAgain()
{
    // Preloaded beside a page of another size: it may be shown at another
    // size, and is read again.
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    const VfsPath path = PathOf(QStringLiteral("002.png"));
    {
        ScaleGate gate;
        pages.Preload(QList<PageLoader::PreloadPage>{
            {path, Spread(QSize(64, 24), {QSize(64, 48), QSize(64, 48)}), 1}});
        QVERIFY(gate.WaitFor(1));
        pages.Load(path, Spread(QSize(64, 24), {QSize(32, 48), QSize(64, 48)}), 1);
    }
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(backend_->GetReadCount(path.host), 2);
}

void TestPageLoader::load_turnedAutomatically_scaledTurnedAndSaysSo()
{
    // M27 (設計重點 3): the 64×48 page in 24×32, turned clockwise as the
    // geometry turns it, at 50%; the page says how its scaled image is
    // turned, which its size alone may not tell.
    PageGeometry geometry = Preview(QSize(24, 32));
    geometry.SetAutoRotation(AutoRotation::Clockwise);
    PageLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &PageLoader::PageLoaded);
    pages.Load(PathOf(QStringLiteral("001.jpg")), geometry);
    QVERIFY(loaded.wait(kTimeoutMs));
    const LoadedPage page = FirstPage(loaded);
    QCOMPARE(page.scaled_turns, 1);
    QCOMPARE(page.scaled_size, QSize(24, 32));
    QCOMPARE(
        page.scaled,
        page.image->image.scaled(QSize(32, 24), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
            .transformed(QTransform().rotate(90)));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestPageLoader)
#include "test_PageLoader.moc"
