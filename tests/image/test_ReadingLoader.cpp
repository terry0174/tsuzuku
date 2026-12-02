#include <QCoreApplication>
#include <QImage>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>
#include <cstdlib>
#include <memory>

#include "../vfs/FakeBackend.h"
#include "TestImages.h"
#include "image/ImageLoader.h"
#include "image/ReadingLoader.h"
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

ReadingLoader::PageRequest Page(int page, const QString& name, int width, bool in_view = true)
{
    return ReadingLoader::PageRequest{
        .page = page, .path = PathOf(name), .width = width, .in_view = in_view};
}

// Holds the threads of a lane of scheduler until released: what is asked for
// meanwhile waits, not started. The state is shared with the tasks held:
// released, they may still be leaving the semaphore when the gate is gone
// (M12-R6).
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
    struct State {
        QSemaphore started;
        QSemaphore gate;
    };
    const int count_;
    bool released_ = false;
    std::shared_ptr<State> state_;
};

// An image of width x height with a pattern that differs in every row and
// column, upright.
QImage Pattern(int width, int height)
{
    QImage image(width, height, QImage::Format_RGB32);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            image.setPixel(x, y, qRgb((x * 37 + y * 11) % 256, (y * 7) % 256, (x * 13) % 256));
        }
    }
    return image;
}

// The most a channel of two images of the same size differs by.
int LargestDifference(const QImage& a, const QImage& b)
{
    int largest = 0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const QRgb p = a.pixel(x, y);
            const QRgb q = b.pixel(x, y);
            largest = std::max({largest, std::abs(qRed(p) - qRed(q)),
                                std::abs(qGreen(p) - qGreen(q)), std::abs(qBlue(p) - qBlue(q))});
        }
    }
    return largest;
}

}  // namespace

class TestReadingLoader : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void scalingFor_widths_wholeWhenShrunkBandsWhenEnlargedBeforehand_data();
    void scalingFor_widths_wholeWhenShrunkBandsWhenEnlargedBeforehand();
    void shownSize_size_asHighAsItsWidthAllows();
    void bands_size_bandHeightFromTheTop();
    void loadPages_animation_keepsItsFileToBePlayedFrom();
    void loadPages_shrunk_arrivesScaledWholeWithoutItsImage();
    void loadPages_asWideOrWider_keepsItsImageNotScaled_data();
    void loadPages_asWideOrWider_keepsItsImageNotScaled();
    void loadPages_brokenFile_saysWhy();
    void loadPages_askedAgain_loadedOnce();
    void loadPages_noLongerAsked_droppedUnlessStarted();
    void loadPages_anotherWidth_loadedAgainAtIt();
    void loadPages_originalSize_wholeAndNotScaled();
    void loadPages_anotherInterpolation_loadedAgainWithIt();
    void scaleBands_band_isThatPartOfThePageScaledWhole();
    void scaleBands_anotherInterpolation_scaledAgainWithIt();
    void scaleBands_startedBeforeAnotherInterpolation_neverArrives();
    void scaleBands_anotherPageAtTheSamePlace_scaledFromItsImage();
    void scaleBand_notEnlargedBeforehand_null();
    void cancel_workAskedFor_nothingArrives();
    void destructor_workRunning_dropsTheResults();

private:
    // Waits until the scheduler has run everything and what it posted has
    // arrived.
    bool Settle();

    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ImageLoader> loader_;
    std::unique_ptr<TaskScheduler> scheduler_;
};

void TestReadingLoader::init()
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
}

void TestReadingLoader::cleanup()
{
    // The tasks use the loader and the file system: they finish first.
    scheduler_.reset();
    loader_.reset();
    vfs_.reset();
    backend_.reset();
}

bool TestReadingLoader::Settle()
{
    if (!scheduler_->WaitForIdle(kTimeoutMs)) {
        return false;
    }
    QCoreApplication::sendPostedEvents();
    return true;
}

void TestReadingLoader::scalingFor_widths_wholeWhenShrunkBandsWhenEnlargedBeforehand_data()
{
    QTest::addColumn<int>("width");
    QTest::addColumn<Interpolation>("interpolation");
    QTest::addColumn<ReadingLoader::Scaling>("expected");

    // Of an image 100 wide.
    QTest::newRow("shrunk") << 50 << Interpolation::Auto << ReadingLoader::Scaling::Whole;
    QTest::newRow("shrunk, nearest")
        << 50 << Interpolation::NearestNeighbor << ReadingLoader::Scaling::Whole;
    QTest::newRow("as wide") << 100 << Interpolation::Auto << ReadingLoader::Scaling::None;
    QTest::newRow("enlarged, auto") << 200 << Interpolation::Auto << ReadingLoader::Scaling::Bands;
    QTest::newRow("enlarged, bicubic")
        << 200 << Interpolation::Bicubic << ReadingLoader::Scaling::Bands;
    QTest::newRow("enlarged, lanczos")
        << 200 << Interpolation::Lanczos << ReadingLoader::Scaling::Bands;
    QTest::newRow("enlarged, bilinear: as it is drawn")
        << 200 << Interpolation::Bilinear << ReadingLoader::Scaling::None;
    QTest::newRow("enlarged, nearest: as it is drawn")
        << 200 << Interpolation::NearestNeighbor << ReadingLoader::Scaling::None;
}

void TestReadingLoader::scalingFor_widths_wholeWhenShrunkBandsWhenEnlargedBeforehand()
{
    QFETCH(int, width);
    QFETCH(Interpolation, interpolation);
    QFETCH(ReadingLoader::Scaling, expected);

    QCOMPARE(ReadingLoader::ScalingFor(100, width, interpolation), expected);
}

void TestReadingLoader::shownSize_size_asHighAsItsWidthAllows()
{
    // As ReadingLayout lays the page out (test_ReadingLayout).
    QCOMPARE(ReadingLoader::ShownSize(QSize(400, 1001), 800), QSize(800, 2002));
    QCOMPARE(ReadingLoader::ShownSize(QSize(300, 1001), 800), QSize(800, 2669));
    QCOMPARE(ReadingLoader::ShownSize(QSize(1000, 1), 10), QSize(10, 1));  // at least 1
    QVERIFY(ReadingLoader::ShownSize(QSize(), 800).isEmpty());
}

void TestReadingLoader::bands_size_bandHeightFromTheTop()
{
    const QSize size(100, 2500);
    QCOMPARE(ReadingLoader::kBandHeight, 1024);
    QCOMPARE(ReadingLoader::GetBandCount(size), 3);
    QCOMPARE(ReadingLoader::GetBandRect(size, 0), QRect(0, 0, 100, 1024));
    QCOMPARE(ReadingLoader::GetBandRect(size, 1), QRect(0, 1024, 100, 1024));
    QCOMPARE(ReadingLoader::GetBandRect(size, 2), QRect(0, 2048, 100, 452));
    QVERIFY(ReadingLoader::GetBandRect(size, 3).isEmpty());
    QVERIFY(ReadingLoader::GetBandRect(size, -1).isEmpty());
    QCOMPARE(ReadingLoader::GetBandCount(QSize(100, 1024)), 1);
    QCOMPARE(ReadingLoader::GetBandCount(QSize(100, 1)), 1);
    QCOMPARE(ReadingLoader::GetBandCount(QSize()), 0);
}

void TestReadingLoader::loadPages_animation_keepsItsFileToBePlayedFrom()
{
    // As PageLoader (docs/milestones/M17-rar-7z.md, M12-R5): the file as read,
    // kept with an animation; not with a still image.
    const QByteArray gif = ReadTestImage(QStringLiteral("qt/animation.gif"));
    backend_->AddFile(PathOf(QStringLiteral("004.gif")), gif);
    ReadingLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &ReadingLoader::PageLoaded);
    pages.LoadPages(
        {Page(0, QStringLiteral("004.gif"), 32), Page(1, QStringLiteral("001.jpg"), 32)});
    QTRY_COMPARE_WITH_TIMEOUT(loaded.size(), 2, kTimeoutMs);
    for (const QList<QVariant>& arguments : std::as_const(loaded)) {
        const auto page = arguments.at(1).value<LoadedPage>();
        QVERIFY(page.image.has_value());
        QCOMPARE(page.image->file, arguments.at(0).toInt() == 0 ? gif : QByteArray());
    }
}

void TestReadingLoader::loadPages_shrunk_arrivesScaledWholeWithoutItsImage()
{
    ReadingLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &ReadingLoader::PageLoaded);
    pages.LoadPages({Page(3, QStringLiteral("001.jpg"), 32)});
    QVERIFY(pages.IsLoading(3));
    QVERIFY(loaded.wait(kTimeoutMs));

    QCOMPARE(loaded.first().at(0).toInt(), 3);
    const auto page = loaded.first().at(1).value<LoadedPage>();
    QCOMPARE(page.path, PathOf(QStringLiteral("001.jpg")));
    QVERIFY(!page.error);
    QCOMPARE(page.size, QSize(64, 48));
    QCOMPARE(page.scaled.size(), QSize(32, 24));
    QCOMPARE(page.scaled_size, QSize(32, 24));
    QVERIFY(page.IsScaledWhole());
    QVERIFY(page.image.has_value());
    QVERIFY(page.image->image.isNull());  // only what is drawn is kept
    QVERIFY(!pages.IsLoading(3));
}

void TestReadingLoader::loadPages_asWideOrWider_keepsItsImageNotScaled_data()
{
    QTest::addColumn<int>("width");
    QTest::newRow("as wide") << 64;
    QTest::newRow("wider") << 128;
}

void TestReadingLoader::loadPages_asWideOrWider_keepsItsImageNotScaled()
{
    QFETCH(int, width);

    ReadingLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(Interpolation::Lanczos);
    QSignalSpy loaded(&pages, &ReadingLoader::PageLoaded);
    pages.LoadPages({Page(0, QStringLiteral("002.png"), width)});
    QVERIFY(loaded.wait(kTimeoutMs));

    const auto page = loaded.first().at(1).value<LoadedPage>();
    QVERIFY(page.image.has_value());
    QCOMPARE(page.image->image.size(), QSize(64, 48));
    QVERIFY(page.scaled.isNull());  // the bands are asked for apart
}

void TestReadingLoader::loadPages_brokenFile_saysWhy()
{
    ReadingLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &ReadingLoader::PageLoaded);
    pages.LoadPages({Page(5, QStringLiteral("003.jpg"), 32)});
    QVERIFY(loaded.wait(kTimeoutMs));

    QCOMPARE(loaded.first().at(0).toInt(), 5);
    const auto page = loaded.first().at(1).value<LoadedPage>();
    QVERIFY(page.error.has_value());
    QVERIFY(!page.image);
    QVERIFY(page.scaled.isNull());
}

void TestReadingLoader::loadPages_askedAgain_loadedOnce()
{
    ReadingLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &ReadingLoader::PageLoaded);
    {
        LaneGate reading(*scheduler_, TaskScheduler::Lane::Read);
        pages.LoadPages({Page(0, QStringLiteral("001.jpg"), 32, false)});
        // Scrolled: in view now, the same page at the same width.
        pages.LoadPages({Page(0, QStringLiteral("001.jpg"), 32, true)});
    }
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
}

void TestReadingLoader::loadPages_noLongerAsked_droppedUnlessStarted()
{
    ReadingLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &ReadingLoader::PageLoaded);
    {
        LaneGate reading(*scheduler_, TaskScheduler::Lane::Read);
        pages.LoadPages(
            {Page(0, QStringLiteral("001.jpg"), 32), Page(1, QStringLiteral("002.png"), 32)});
        pages.LoadPages({Page(1, QStringLiteral("002.png"), 32)});
        QVERIFY(!pages.IsLoading(0));
        QVERIFY(pages.IsLoading(1));
    }
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(loaded.first().at(0).toInt(), 1);
}

void TestReadingLoader::loadPages_anotherWidth_loadedAgainAtIt()
{
    // The window narrower before the page arrived: only the page at the new
    // width arrives. 20 wide, decoded at 32 (halved), then scaled; a quarter,
    // 16, is decoded that wide, with nothing to scale (M18.5, 工作項目 3).
    ReadingLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &ReadingLoader::PageLoaded);
    {
        LaneGate reading(*scheduler_, TaskScheduler::Lane::Read);
        pages.LoadPages({Page(0, QStringLiteral("002.png"), 32)});
        pages.LoadPages({Page(0, QStringLiteral("002.png"), 20)});
    }
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    QCOMPARE(loaded.first().at(1).value<LoadedPage>().scaled.size(), QSize(20, 15));
}

void TestReadingLoader::loadPages_originalSize_wholeAndNotScaled()
{
    // A width of 0, the original size (M14-01): decoded whole, as it is.
    ReadingLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &ReadingLoader::PageLoaded);
    pages.LoadPages({Page(0, QStringLiteral("001.jpg"), 0)});
    QVERIFY(loaded.wait(kTimeoutMs));
    const auto page = loaded.first().at(1).value<LoadedPage>();
    QVERIFY(!page.error);
    QVERIFY(page.scaled.isNull());
    QVERIFY(page.image.has_value());
    QCOMPARE(page.image->image.size(), QSize(64, 48));
    QCOMPARE(page.size, QSize(64, 48));
}

void TestReadingLoader::loadPages_anotherInterpolation_loadedAgainWithIt()
{
    // The interpolation switched (I) before the page arrived: only the page
    // scaled with the new one arrives (code review). 20 wide: decoded at 32,
    // then scaled (as in loadPages_anotherWidth_loadedAgainAtIt).
    ReadingLoader pages(*loader_, *scheduler_);
    QSignalSpy loaded(&pages, &ReadingLoader::PageLoaded);
    {
        LaneGate reading(*scheduler_, TaskScheduler::Lane::Read);
        pages.LoadPages({Page(0, QStringLiteral("002.png"), 20)});
        pages.SetInterpolation(Interpolation::Lanczos);
        pages.LoadPages({Page(0, QStringLiteral("002.png"), 20)});
    }
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 1);
    const auto page = loaded.first().at(1).value<LoadedPage>();
    QCOMPARE(page.scaled.size(), QSize(20, 15));
    QCOMPARE(page.interpolation, Interpolation::Lanczos);
}

void TestReadingLoader::scaleBands_band_isThatPartOfThePageScaledWhole()
{
    // A strip 30x700 shown twice as large, 60x1400: its second band, rows
    // 1024 to 1400, as the strip scaled whole has them (a value may be 1
    // apart, Resampler::ScalePart()).
    const QImage strip = Pattern(30, 700);
    const QSize size(60, 1400);
    ReadingLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(Interpolation::Bicubic);
    QSignalSpy scaled(&pages, &ReadingLoader::BandScaled);
    pages.ScaleBands({ReadingLoader::BandRequest{
        .page = 2, .band = 1, .image = strip, .size = size, .in_view = true}});
    QVERIFY(pages.IsScaling(2, 1));
    QVERIFY(scaled.wait(kTimeoutMs));

    QCOMPARE(scaled.first().at(0).toInt(), 2);
    QCOMPARE(scaled.first().at(1).toInt(), 1);
    QCOMPARE(scaled.first().at(2).toSize(), size);
    const auto band = scaled.first().at(3).value<QImage>();
    QCOMPARE(band.size(), QSize(60, 376));
    const QImage whole = Resampler::Scale(strip, size, Interpolation::Bicubic);
    QVERIFY(LargestDifference(band, whole.copy(0, 1024, 60, 376)) <= 1);
    QVERIFY(!pages.IsScaling(2, 1));
}

void TestReadingLoader::scaleBands_anotherInterpolation_scaledAgainWithIt()
{
    // From one interpolation that enlarges beforehand to another before the
    // band was scaled: only the band scaled with the new one arrives (code
    // review).
    const QImage strip = Pattern(30, 700);
    const QSize size(60, 1400);
    const ReadingLoader::BandRequest request{
        .page = 0, .band = 0, .image = strip, .size = size, .in_view = true};
    ReadingLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(Interpolation::Bicubic);
    QSignalSpy scaled(&pages, &ReadingLoader::BandScaled);
    {
        LaneGate decoding(*scheduler_, TaskScheduler::Lane::Decode);
        pages.ScaleBands({request});
        pages.SetInterpolation(Interpolation::Lanczos);
        pages.ScaleBands({request});
    }
    QVERIFY(Settle());
    QCOMPARE(scaled.count(), 1);
    const auto band = scaled.first().at(3).value<QImage>();
    const QImage whole = Resampler::Scale(strip, size, Interpolation::Lanczos);
    QVERIFY(LargestDifference(band, whole.copy(0, 0, 60, 1024)) <= 1);
}

void TestReadingLoader::scaleBands_startedBeforeAnotherInterpolation_neverArrives()
{
    // A band being scaled when it was no longer asked for finishes; with the
    // interpolation switched meanwhile it is of no use, and never arrives
    // (code review).
    ReadingLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(Interpolation::Bicubic);
    QSignalSpy scaled(&pages, &ReadingLoader::BandScaled);
    pages.ScaleBands({ReadingLoader::BandRequest{
        .page = 0, .band = 0, .image = Pattern(30, 700), .size = QSize(60, 1400)}});
    // Scaled, not arrived yet: it arrives through the event loop.
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    pages.ScaleBands({});  // started: it goes on
    QVERIFY(pages.IsScaling(0, 0));
    pages.SetInterpolation(Interpolation::Lanczos);
    QVERIFY(Settle());
    QCOMPARE(scaled.count(), 0);
    QVERIFY(!pages.IsScaling(0, 0));
}

void TestReadingLoader::scaleBands_anotherPageAtTheSamePlace_scaledFromItsImage()
{
    // M23 (the full review): the pages listed again (one deleted, sorted
    // again), another page at the same place shown at the same size: the
    // band asked for of the page before was kept, and arrived for this one.
    const QSize size(60, 1400);
    QImage other(30, 700, QImage::Format_RGB32);
    other.fill(Qt::red);
    ReadingLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(Interpolation::Bicubic);
    QSignalSpy scaled(&pages, &ReadingLoader::BandScaled);
    {
        LaneGate decoding(*scheduler_, TaskScheduler::Lane::Decode);
        pages.ScaleBands({ReadingLoader::BandRequest{
            .page = 0, .band = 0, .image = Pattern(30, 700), .size = size, .in_view = true}});
        pages.ScaleBands({ReadingLoader::BandRequest{
            .page = 0, .band = 0, .image = other, .size = size, .in_view = true}});
    }
    QVERIFY(Settle());
    QCOMPARE(scaled.count(), 1);
    const auto band = scaled.first().at(3).value<QImage>();
    const QImage whole = Resampler::Scale(other, size, Interpolation::Bicubic);
    QVERIFY(LargestDifference(band, whole.copy(0, 0, 60, 1024)) <= 1);
}

void TestReadingLoader::scaleBand_notEnlargedBeforehand_null()
{
    const QImage strip = Pattern(30, 700);
    QVERIFY(
        ReadingLoader::ScaleBand(strip, QSize(60, 1400), 0, Interpolation::Bilinear, 1).isNull());
    QVERIFY(
        ReadingLoader::ScaleBand(strip, QSize(60, 1400), 2, Interpolation::Bicubic, 1).isNull());
    QVERIFY(!ReadingLoader::ScaleBand(strip, QSize(60, 1400), 0, Interpolation::Auto, 1).isNull());
}

void TestReadingLoader::cancel_workAskedFor_nothingArrives()
{
    ReadingLoader pages(*loader_, *scheduler_);
    pages.SetInterpolation(Interpolation::Lanczos);
    QSignalSpy loaded(&pages, &ReadingLoader::PageLoaded);
    QSignalSpy scaled(&pages, &ReadingLoader::BandScaled);
    pages.LoadPages({Page(0, QStringLiteral("001.jpg"), 32)});
    pages.ScaleBands({ReadingLoader::BandRequest{
        .page = 1, .band = 0, .image = Pattern(30, 70), .size = QSize(60, 140)}});
    pages.Cancel();
    QVERIFY(!pages.IsLoading(0));
    QVERIFY(!pages.IsScaling(1, 0));
    QVERIFY(Settle());
    QCOMPARE(loaded.count(), 0);
    QCOMPARE(scaled.count(), 0);
}

void TestReadingLoader::destructor_workRunning_dropsTheResults()
{
    QSignalSpy* loaded = nullptr;
    {
        auto pages = std::make_unique<ReadingLoader>(*loader_, *scheduler_);
        loaded = new QSignalSpy(pages.get(), &ReadingLoader::PageLoaded);
        pages->LoadPages({Page(0, QStringLiteral("001.jpg"), 32)});
    }
    QVERIFY(Settle());  // nothing posted to a loader gone
    delete loaded;
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestReadingLoader)
#include "test_ReadingLoader.moc"
