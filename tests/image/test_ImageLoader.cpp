#include <QImageReader>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <limits>
#include <memory>
#include <vector>

#include "DecoderTestSupport.h"
#include "image/ImageLoader.h"
#include "vfs/FileSystemBackend.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

VfsPath TestImageVfsPath(const QString& file)
{
    return VfsPath{TestImagePath(file), QString()};
}

}  // namespace

class TestImageLoader : public QObject {
    Q_OBJECT

private slots:
    void init();
    void load_testImages_matchTheManifest_data();
    void load_testImages_matchTheManifest();
    void load_turnedJpeg_reportsTheFileOrientationAndStoredSize();
    void load_turnedJpegXl_reportsTheOrientationLibjxlApplied();
    void load_profile_reportsTheConversion();
    void load_withoutProfile_isSrgb();
    void load_anyImage_reportsHowLongItTook();
    void load_heic_saysThatItIsNotSupported();
    void load_missingFile_failsInTheReadStage();
    void load_folder_failsInTheReadStage();
    void load_failure_isLogged();
    void setMaxPixels_belowTheImage_refusesItBeforeDecoding();
    void setMaxPixels_largeLimit_raisesQtsAllocationLimit();
    void setMaxPixels_anotherLoader_doesNotLowerQtsLimit();
    void setMaxPixels_huge_isLimitedWithoutOverflow();
    void load_severalThreadsAtOnce_giveTheSameImages();

private:
    FileSystemBackend backend_;
    std::unique_ptr<Vfs> vfs_;
};

void TestImageLoader::init()
{
    vfs_ = std::make_unique<Vfs>(backend_);
}

void TestImageLoader::load_testImages_matchTheManifest_data()
{
    QTest::addColumn<TestImage>("test");
    const QList<TestImage> images = LoadTestImages();
    QVERIFY(images.size() >= 88);
    for (const TestImage& image : images) {
        QTest::newRow(qPrintable(image.file)) << image;
    }
}

void TestImageLoader::load_testImages_matchTheManifest()
{
    QFETCH(TestImage, test);
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> loaded = loader.Load(TestImageVfsPath(test.file), &error);
    QString message;
    if (loaded) {
        QCOMPARE(loaded->image.format(), loaded->image.hasAlphaChannel()
                                             ? QImage::Format_ARGB32_Premultiplied
                                             : QImage::Format_RGB32);
        QVERIFY2(ResultMatches(test, loaded->image, loaded->warnings, &message),
                 qPrintable(message));
        if (test.warning.isEmpty()) {  // and no other warning, e.g. about the extension
            QVERIFY2(loaded->warnings.isEmpty(), qPrintable(loaded->warnings.join(u'\n')));
        }
    } else {
        QVERIFY2(FailureMatches(test, error.reason, error.message, &message), qPrintable(message));
        QCOMPARE(error.stage, LoadError::Stage::Decode);
        QCOMPARE(error.path, TestImageVfsPath(test.file));
    }
}

void TestImageLoader::load_turnedJpeg_reportsTheFileOrientationAndStoredSize()
{
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> loaded =
        loader.Load(TestImageVfsPath(QStringLiteral("jpeg/orientation-6.jpg")), &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    QCOMPARE(loaded->format, ImageFormat::Jpeg);
    QVERIFY(loaded->decoder.startsWith(QLatin1String("libjpeg-turbo ")));
    QCOMPARE(loaded->stored_size, QSize(48, 64));
    QCOMPARE(loaded->orientation, Orientation::Rotate90);
    QCOMPARE(loaded->image.size(), QSize(64, 48));
}

void TestImageLoader::load_turnedJpegXl_reportsTheOrientationLibjxlApplied()
{
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> loaded =
        loader.Load(TestImageVfsPath(QStringLiteral("jxl/orientation-6.jxl")), &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    QCOMPARE(loaded->stored_size, QSize(48, 64));
    QCOMPARE(loaded->orientation, Orientation::Rotate90);
    QCOMPARE(loaded->image.size(), QSize(64, 48));  // turned once, not twice
}

void TestImageLoader::load_profile_reportsTheConversion()
{
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> loaded =
        loader.Load(TestImageVfsPath(QStringLiteral("png/icc-display-p3.png")), &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    QVERIFY(loaded->color_converted);
    QVERIFY2(!loaded->color_space.isEmpty() && loaded->color_space != QLatin1String("sRGB"),
             qPrintable(loaded->color_space));
    QCOMPARE(loaded->image.colorSpace(), QColorSpace(QColorSpace::SRgb));
}

void TestImageLoader::load_withoutProfile_isSrgb()
{
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> loaded =
        loader.Load(TestImageVfsPath(QStringLiteral("jpeg/baseline.jpg")), &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    QVERIFY(!loaded->color_converted);
    QCOMPARE(loaded->color_space, QStringLiteral("sRGB"));
    QCOMPARE(loaded->bit_depth, 8);
    QCOMPARE(loaded->frame_count, 1);
    QVERIFY(loaded->warnings.isEmpty());
}

void TestImageLoader::load_anyImage_reportsHowLongItTook()
{
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> loaded =
        loader.Load(TestImageVfsPath(QStringLiteral("png/rgb.png")), &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    QVERIFY(loaded->read_ms > 0.0);
    QVERIFY(loaded->decode_ms > 0.0);
}

void TestImageLoader::load_heic_saysThatItIsNotSupported()
{
    const ImageLoader loader(*vfs_);
    LoadError error;
    QVERIFY(!loader.Load(TestImageVfsPath(QStringLiteral("other/heic-header.heic")), &error));
    QCOMPARE(error.reason, LoadError::Reason::UnsupportedFormat);
    QCOMPARE(error.detected_format, QStringLiteral("HEIC"));
    QVERIFY2(error.message.contains(QLatin1String("HEIC is not supported")),
             qPrintable(error.message));
}

void TestImageLoader::load_missingFile_failsInTheReadStage()
{
    const ImageLoader loader(*vfs_);
    LoadError error;
    QVERIFY(!loader.Load(TestImageVfsPath(QStringLiteral("no such file.png")), &error));
    QCOMPARE(error.stage, LoadError::Stage::Read);
    QCOMPARE(error.reason, LoadError::Reason::ReadFailed);
    QVERIFY(error.read_error.has_value());
    QCOMPARE(error.read_error->kind, VfsError::Kind::NotFound);
    QVERIFY(error.time.isValid());
}

void TestImageLoader::load_folder_failsInTheReadStage()
{
    const ImageLoader loader(*vfs_);
    LoadError error;
    QVERIFY(!loader.Load(VfsPath{TestImagesDir(), QString()}, &error));
    QCOMPARE(error.stage, LoadError::Stage::Read);
    QCOMPARE(error.read_error->kind, VfsError::Kind::NotAFile);
}

void TestImageLoader::load_failure_isLogged()
{
    const ImageLoader loader(*vfs_);
    QTest::ignoreMessage(
        QtWarningMsg,
        QRegularExpression(QStringLiteral(
            R"(^Decode failed \(corrupt\): .*jpeg-corrupt\.jpg \[JPEG, libjpeg-turbo )")));
    LoadError error;
    QVERIFY(!loader.Load(TestImageVfsPath(QStringLiteral("broken/jpeg-corrupt.jpg")), &error));
}

void TestImageLoader::setMaxPixels_belowTheImage_refusesItBeforeDecoding()
{
    ImageLoader loader(*vfs_);
    loader.SetMaxPixels(64 * 48 - 1);
    for (const char* file : {"jpeg/baseline.jpg", "png/rgb.png", "qt/24bit.bmp"}) {
        LoadError error;
        QVERIFY(!loader.Load(TestImageVfsPath(QLatin1String(file)), &error));
        QCOMPARE(error.reason, LoadError::Reason::TooLarge);
        QVERIFY2(error.message.contains(QLatin1String("64 x 48")), qPrintable(error.message));
    }
    loader.SetMaxPixels(64 * 48);
    LoadError error;
    QVERIFY(loader.Load(TestImageVfsPath(QStringLiteral("png/rgb.png")), &error));
}

void TestImageLoader::setMaxPixels_largeLimit_raisesQtsAllocationLimit()
{
    ImageLoader loader(*vfs_);
    loader.SetMaxPixels(1'000'000'000);
    // 8 bytes per pixel (16-bit TIFF), in MiB, rounded up.
    QVERIFY2(QImageReader::allocationLimit() >= 7630,
             qPrintable(QString::number(QImageReader::allocationLimit())));
}

void TestImageLoader::setMaxPixels_anotherLoader_doesNotLowerQtsLimit()
{
    // Qt's limit is global: a loader made later, with a smaller pixel limit,
    // must not take away what another loader needs.
    ImageLoader large(*vfs_);
    large.SetMaxPixels(2'000'000'000);
    const int limit = QImageReader::allocationLimit();
    QVERIFY(limit >= 15259);
    ImageLoader small(*vfs_);
    small.SetMaxPixels(10'000'000);
    QCOMPARE(QImageReader::allocationLimit(), limit);
}

void TestImageLoader::setMaxPixels_huge_isLimitedWithoutOverflow()
{
    ImageLoader loader(*vfs_);
    loader.SetMaxPixels(std::numeric_limits<qint64>::max());
    QCOMPARE(loader.GetMaxPixels(), ImageLoader::kLargestMaxPixels);
    QVERIFY(QImageReader::allocationLimit() > 0);
    loader.SetMaxPixels(-5);
    QCOMPARE(loader.GetMaxPixels(), qint64(1));
}

void TestImageLoader::load_severalThreadsAtOnce_giveTheSameImages()
{
    const ImageLoader loader(*vfs_);
    const QStringList files{
        QStringLiteral("jpeg/progressive.jpg"), QStringLiteral("png/rgba.png"),
        QStringLiteral("webp/lossy.webp"),      QStringLiteral("avif/8bit.avif"),
        QStringLiteral("jxl/lossy.jxl"),        QStringLiteral("qt/still.gif")};
    QList<QImage> expected;
    for (const QString& file : files) {
        LoadError error;
        const std::optional<LoadedImage> loaded = loader.Load(TestImageVfsPath(file), &error);
        QVERIFY2(loaded.has_value(), qPrintable(error.message));
        expected << loaded->image;
    }
    constexpr int kThreads = 4;
    constexpr int kRounds = 5;
    std::vector<QList<QImage>> results(kThreads);
    std::vector<std::unique_ptr<QThread>> threads;
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back(QThread::create([&loader, &files, &results, t] {
            for (int round = 0; round < kRounds; ++round) {
                for (const QString& file : files) {
                    LoadError error;
                    const std::optional<LoadedImage> loaded =
                        loader.Load(TestImageVfsPath(file), &error);
                    results[static_cast<size_t>(t)] << (loaded ? loaded->image : QImage());
                }
            }
        }));
        threads.back()->start();
    }
    for (const auto& thread : threads) {
        QVERIFY(thread->wait(60'000));
    }
    for (const QList<QImage>& images : results) {
        QCOMPARE(images.size(), files.size() * kRounds);
        for (qsizetype i = 0; i < images.size(); ++i) {
            QCOMPARE(images[i], expected[i % files.size()]);
        }
    }
}

}  // namespace tsuzuku

Q_DECLARE_METATYPE(tsuzuku::TestImage)

QTEST_MAIN(tsuzuku::TestImageLoader)
#include "test_ImageLoader.moc"
