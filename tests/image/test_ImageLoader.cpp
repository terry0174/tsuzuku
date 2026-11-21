#include <QImageReader>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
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

// Loading a thumbnail that fits in box.
LoadOptions Thumbnail(QSize box)
{
    LoadOptions options;
    options.fit_within = box;
    return options;
}

// Loading a page of the preview shown within box (M8).
LoadOptions ShownWithin(QSize box)
{
    LoadOptions options;
    options.shown_within = box;
    return options;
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
    void load_animation_saysHowItPlays_data();
    void load_animation_saysHowItPlays();
    void load_colourSpace_saysWhereItComesFrom_data();
    void load_colourSpace_saysWhereItComesFrom();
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
    void load_thumbnailOfEachTestImage_fitsTheBoxAndMatches_data();
    void load_thumbnailOfEachTestImage_fitsTheBoxAndMatches();
    void load_thumbnailOfTurnedJpeg_decodesSmallerInTheStoredOrientation();
    void load_thumbnailOfSmallImage_isNotEnlarged();
    void load_thumbnailOverThePixelLimit_isRefused();
    void load_shownLessThanHalf_decodesSmallerNotScaled();
    void load_shownHalfOrMore_decodesTheWholeImage();
    void load_shownWithin_looksAsTheWholeImageScaled_data();
    void load_shownWithin_looksAsTheWholeImageScaled();
    void read_file_givesItsContent();
    void read_missingFile_failsInTheReadStage();
    void decode_thumbnailOfReadData_isTheSameAsLoad();
    void unexpected_exceptions_giveTheReasonAndAreLogged();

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

void TestImageLoader::load_animation_saysHowItPlays_data()
{
    QTest::addColumn<TestAnimation>("animation");
    const QList<TestAnimation> animations = LoadTestAnimations();
    QVERIFY(animations.size() >= 10);
    for (const TestAnimation& animation : animations) {
        QTest::newRow(qPrintable(animation.image.file)) << animation;
    }
    // Not animations: none.
    TestAnimation still;
    still.image.file = QStringLiteral("jpeg/baseline.jpg");
    QTest::newRow("still") << still;
    TestAnimation one_frame;
    one_frame.image.file = QStringLiteral("webp/animated-one-frame.webp");
    QTest::newRow("animation of one frame") << one_frame;
}

void TestImageLoader::load_animation_saysHowItPlays()
{
    // With the first frame, its frames, how many times it plays and how long
    // each frame is shown as the file says, for the image information
    // (docs/milestones/M12-animation.md).
    QFETCH(TestAnimation, animation);
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> loaded =
        loader.Load(TestImageVfsPath(animation.image.file), &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    QList<int> delays;
    for (const TestFrame& frame : animation.frames) {
        delays << frame.delay_ms;
    }
    // The frames it plays: of a GIF cut short, the whole ones.
    QCOMPARE(loaded->frame_count, std::max(static_cast<int>(delays.size()), 1));
    QCOMPARE(loaded->plays, animation.plays);
    QCOMPARE(loaded->delays_ms, delays);
}

void TestImageLoader::load_colourSpace_saysWhereItComesFrom_data()
{
    // For the image information (docs/milestones/M10-progress-diagnostics.md).
    QTest::addColumn<QString>("file");
    QTest::addColumn<int>("source");
    QTest::addColumn<bool>("converted");

    using Source = LoadedImage::ColorSource;
    QTest::newRow("ICC profile") << QStringLiteral("jpeg/icc-display-p3.jpg")
                                 << int(Source::IccProfile) << true;
    QTest::newRow("AVIF's CICP") << QStringLiteral("avif/cicp-display-p3.avif")
                                 << int(Source::Declared) << true;
    QTest::newRow("libjxl's own") << QStringLiteral("jxl/icc-display-p3-lossy.jxl")
                                  << int(Source::Decoder) << false;
    QTest::newRow("none") << QStringLiteral("png/rgb.png") << int(Source::None) << false;
}

void TestImageLoader::load_colourSpace_saysWhereItComesFrom()
{
    QFETCH(QString, file);
    QFETCH(int, source);
    QFETCH(bool, converted);
    const ImageLoader loader(*vfs_);
    LoadError error;

    const std::optional<LoadedImage> loaded = loader.Load(TestImageVfsPath(file), &error);

    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    QCOMPARE(int(loaded->color_source), source);
    QCOMPARE(loaded->color_converted, converted);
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

void TestImageLoader::load_thumbnailOfEachTestImage_fitsTheBoxAndMatches_data()
{
    QTest::addColumn<TestImage>("test");
    for (const TestImage& image : LoadTestImages()) {
        QTest::newRow(qPrintable(image.file)) << image;
    }
}

void TestImageLoader::load_thumbnailOfEachTestImage_fitsTheBoxAndMatches()
{
    // Every format as a thumbnail: upright, in sRGB and scaled down to fit.
    QFETCH(TestImage, test);
    const QSize box(32, 32);
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> loaded =
        loader.Load(TestImageVfsPath(test.file), Thumbnail(box), &error);
    QString message;
    if (!loaded) {
        QVERIFY2(FailureMatches(test, error.reason, error.message, &message), qPrintable(message));
        return;
    }
    QVERIFY2(test.error.isEmpty(), qPrintable(QStringLiteral("expected ") + test.error));
    const QImage reference = LoadReference(test.reference);
    const QSize expected = FitWithin(reference.size(), box);
    QCOMPARE(loaded->image.size(), expected);
    QCOMPARE(loaded->image.format(), loaded->image.hasAlphaChannel()
                                         ? QImage::Format_ARGB32_Premultiplied
                                         : QImage::Format_RGB32);
    QCOMPARE(OrientedSize(loaded->stored_size, loaded->orientation), reference.size());
    if (!test.warning.isEmpty()) {
        QVERIFY2(loaded->warnings.join(u' ').contains(test.warning, Qt::CaseInsensitive),
                 qPrintable(loaded->warnings.join(u' ')));
    }
    if (test.compare != QLatin1String("partial")) {
        const QImage scaled =
            reference.scaled(expected, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        QVERIFY2(QuadrantsMatch(loaded->image, scaled, kLossyQuadrantTolerance, &message),
                 qPrintable(message));
    }
}

void TestImageLoader::load_thumbnailOfTurnedJpeg_decodesSmallerInTheStoredOrientation()
{
    // Upright 64 x 48 in a 64 x 16 box is 21 x 16. The decoder gets the box
    // turned (16 x 64 for the stored 48 x 64): 3/8 gives 18 x 24, which turned
    // covers 21 x 16. Without turning the box it would pick 1/4 (12 x 16,
    // 16 x 12 upright) and the thumbnail would be enlarged from that.
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> loaded =
        loader.Load(TestImageVfsPath(QStringLiteral("jpeg/orientation-6.jpg")),
                    Thumbnail(QSize(64, 16)), &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    QCOMPARE(loaded->decoded_size, QSize(24, 18));
    QCOMPARE(loaded->image.size(), QSize(21, 16));
    QCOMPARE(loaded->stored_size, QSize(48, 64));
    QCOMPARE(loaded->orientation, Orientation::Rotate90);
    QVERIFY(loaded->scale_ms >= 0.0);
}

void TestImageLoader::load_shownLessThanHalf_decodesSmallerNotScaled()
{
    // docs/milestones/M8-cache-and-timing.md, 縮小解碼: a page shown less than
    // half as large as the image decodes smaller, never below the size it is
    // shown at, and is not scaled further (its loader scales it). Fitted in
    // 20 x 20 the 64 x 48 image is 20 x 15: 3/8 gives 24 x 18.
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> loaded = loader.Load(
        TestImageVfsPath(QStringLiteral("jpeg/baseline.jpg")), ShownWithin(QSize(20, 20)), &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    QCOMPARE(loaded->decoded_size, QSize(24, 18));
    QCOMPARE(loaded->image.size(), QSize(24, 18));
    QCOMPARE(loaded->stored_size, QSize(64, 48));
    QCOMPARE(loaded->scale_ms, 0.0);
}

void TestImageLoader::load_shownHalfOrMore_decodesTheWholeImage()
{
    // Fitted in 40 x 40 the image is 40 x 30, more than half of it; in
    // 32 x 32, 32 x 24, half of it.
    const ImageLoader loader(*vfs_);
    for (const QSize box : {QSize(40, 40), QSize(32, 32)}) {
        LoadError error;
        const std::optional<LoadedImage> loaded = loader.Load(
            TestImageVfsPath(QStringLiteral("jpeg/baseline.jpg")), ShownWithin(box), &error);
        QVERIFY2(loaded.has_value(), qPrintable(error.message));
        QCOMPARE(loaded->decoded_size, QSize(64, 48));
        QCOMPARE(loaded->image.size(), QSize(64, 48));
    }
}

void TestImageLoader::load_shownWithin_looksAsTheWholeImageScaled_data()
{
    QTest::addColumn<QString>("file");
    QTest::newRow("JPEG") << QStringLiteral("jpeg/baseline.jpg");
    QTest::newRow("turned JPEG") << QStringLiteral("jpeg/orientation-6.jpg");
    QTest::newRow("WebP") << QStringLiteral("webp/lossy.webp");
}

void TestImageLoader::load_shownWithin_looksAsTheWholeImageScaled()
{
    // Decoded smaller, then scaled to the size shown: about as the whole image
    // scaled down to it.
    QFETCH(QString, file);
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> smaller =
        loader.Load(TestImageVfsPath(file), ShownWithin(QSize(16, 16)), &error);
    const std::optional<LoadedImage> whole = loader.Load(TestImageVfsPath(file), &error);
    QVERIFY2(smaller.has_value() && whole.has_value(), qPrintable(error.message));
    QVERIFY(smaller->image.width() < whole->image.width());
    const QSize shown = whole->image.size().scaled(QSize(16, 16), Qt::KeepAspectRatio);
    const QImage expected =
        whole->image.scaled(shown, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const QImage actual =
        smaller->image.scaled(shown, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QString message;
    QVERIFY2(QuadrantsMatch(actual, expected, 16, &message), qPrintable(message));
}

void TestImageLoader::load_thumbnailOfSmallImage_isNotEnlarged()
{
    const ImageLoader loader(*vfs_);
    LoadError error;
    const VfsPath path = TestImageVfsPath(QStringLiteral("png/rgb.png"));
    const std::optional<LoadedImage> thumbnail =
        loader.Load(path, Thumbnail(QSize(200, 200)), &error);
    const std::optional<LoadedImage> full = loader.Load(path, &error);
    QVERIFY2(thumbnail.has_value() && full.has_value(), qPrintable(error.message));
    QCOMPARE(thumbnail->image.size(), QSize(64, 48));
    QCOMPARE(thumbnail->decoded_size, QSize(64, 48));
    QCOMPARE(thumbnail->scale_ms, 0.0);
    QCOMPARE(thumbnail->image, full->image);
}

void TestImageLoader::load_thumbnailOverThePixelLimit_isRefused()
{
    // Decoding smaller does not get around the limit: it is on the stored size.
    ImageLoader loader(*vfs_);
    loader.SetMaxPixels(64 * 48 - 1);
    LoadError error;
    QVERIFY(!loader.Load(TestImageVfsPath(QStringLiteral("jpeg/baseline.jpg")),
                         Thumbnail(QSize(8, 8)), &error));
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

void TestImageLoader::read_file_givesItsContent()
{
    // For callers that read and decode on different threads.
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<QByteArray> data =
        loader.Read(TestImageVfsPath(QStringLiteral("png/rgb.png")), &error);
    QVERIFY(data.has_value());
    QCOMPARE(*data, ReadTestImage(QStringLiteral("png/rgb.png")));
}

void TestImageLoader::read_missingFile_failsInTheReadStage()
{
    const ImageLoader loader(*vfs_);
    LoadError error;
    const VfsPath path = TestImageVfsPath(QStringLiteral("no such file.jpg"));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Read failed")));
    QVERIFY(!loader.Read(path, &error).has_value());
    QCOMPARE(error.stage, LoadError::Stage::Read);
    QCOMPARE(error.reason, LoadError::Reason::ReadFailed);
    QCOMPARE(error.path, path);
    QVERIFY(error.read_error.has_value());
}

void TestImageLoader::decode_thumbnailOfReadData_isTheSameAsLoad()
{
    const ImageLoader loader(*vfs_);
    LoadError error;
    const VfsPath path = TestImageVfsPath(QStringLiteral("webp/lossy-alpha.webp"));
    const std::optional<QByteArray> data = loader.Read(path, &error);
    QVERIFY(data.has_value());
    const std::optional<LoadedImage> decoded =
        loader.Decode(path, *data, Thumbnail(QSize(32, 32)), &error);
    const std::optional<LoadedImage> loaded = loader.Load(path, Thumbnail(QSize(32, 32)), &error);
    QVERIFY2(decoded.has_value() && loaded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), QSize(32, 24));
    QCOMPARE(decoded->image, loaded->image);
}

void TestImageLoader::unexpected_exceptions_giveTheReasonAndAreLogged()
{
    const VfsPath path = TestImageVfsPath(QStringLiteral("page.jpg"));

    const std::bad_alloc out_of_memory;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    LoadError error = ImageLoader::Unexpected(path, LoadError::Stage::Decode, &out_of_memory);
    QCOMPARE(error.reason, LoadError::Reason::OutOfMemory);
    QCOMPARE(error.stage, LoadError::Stage::Decode);
    QCOMPARE(error.path, path);
    QVERIFY(error.time.isValid());

    const std::runtime_error other("broken pipe");
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("broken pipe")));
    error = ImageLoader::Unexpected(path, LoadError::Stage::Read, &other);
    QCOMPARE(error.reason, LoadError::Reason::Other);
    QCOMPARE(error.message, QStringLiteral("broken pipe"));

    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("unknown exception")));
    error = ImageLoader::Unexpected(path, LoadError::Stage::Scale, nullptr);
    QCOMPARE(error.reason, LoadError::Reason::Other);
    QCOMPARE(error.stage, LoadError::Stage::Scale);
    QCOMPARE(error.message, QStringLiteral("unknown exception"));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestImageLoader)
#include "test_ImageLoader.moc"
