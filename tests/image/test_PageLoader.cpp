#include <QCoreApplication>
#include <QImage>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTest>
#include <QThread>
#include <QTransform>

#include <memory>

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

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestPageLoader)
#include "test_PageLoader.moc"
