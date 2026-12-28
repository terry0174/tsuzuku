#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <vector>

#include "DecoderTestSupport.h"
#include "image/ImageLoader.h"
#include "vfs/FileSystemBackend.h"
#include "vfs/Vfs.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
// Not the RPC headers: their small, a macro, is a loader's name below.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
// windows.h first
#include <psapi.h>
#endif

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

// The file system, counting how often files are read whole and in part (M13:
// the headers of the pages).
class CountingBackend : public IVfsBackend {
public:
    VfsListing List(const VfsPath& container) override { return backend_.List(container); }

    VfsData Read(const VfsPath& path, qint64 max_size) override
    {
        ++reads;
        return backend_.Read(path, max_size);
    }

    VfsData ReadHead(const VfsPath& path, qint64 size) override
    {
        ++head_reads;
        return backend_.ReadHead(path, size);
    }

    int reads = 0;
    int head_reads = 0;

private:
    FileSystemBackend backend_;
};

// Writes bytes to a file named name in dir: its path.
VfsPath WriteFile(const QTemporaryDir& dir, const QString& name, const QByteArray& bytes)
{
    const QString path = dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
        return {};
    }
    return VfsPath{path, QString()};
}

void AppendLittleEndian32(QByteArray& bytes, quint32 value)
{
    for (int i = 0; i < 4; ++i) {
        bytes.append(static_cast<char>((value >> (8 * i)) & 0xFF));
    }
}

// Where the first image of a GIF file ends: after its descriptor, colour
// table and data; -1 when the blocks cannot be walked.
qsizetype EndOfFirstGifImage(const QByteArray& gif)
{
    const auto byte = [&gif](qsizetype at) {
        return at < gif.size() ? quint8(gif[at]) : 0;
    };
    // Skips the sub-blocks from at, up to and with their terminator.
    const auto skip_sub_blocks = [&](qsizetype at) {
        while (at < gif.size() && byte(at) != 0) {
            at += 1 + byte(at);
        }
        return at + 1;
    };
    const quint8 screen = byte(10);
    qsizetype at = 13 + ((screen & 0x80) != 0 ? 3 * (2 << (screen & 7)) : 0);
    while (at < gif.size()) {
        if (byte(at) == 0x21) {  // an extension: its label, then sub-blocks
            at = skip_sub_blocks(at + 2);
        } else if (byte(at) == 0x2C) {  // the image: its descriptor, table and data
            const quint8 image = byte(at + 9);
            at += 10 + ((image & 0x80) != 0 ? 3 * (2 << (image & 7)) : 0);
            return skip_sub_blocks(at + 1);  // after the LZW code size
        } else {
            return -1;
        }
    }
    return -1;
}

// A GIF comment extension of about size bytes.
QByteArray GifComment(int size)
{
    QByteArray comment("\x21\xFE", 2);
    for (int written = 0; written < size; written += 255) {
        comment.append(static_cast<char>(255));
        comment.append(QByteArray(255, 'c'));
    }
    comment.append('\0');
    return comment;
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
    void decode_floatTiffOverHalfThePixelLimit_isDecoded();
    void load_severalThreadsAtOnce_giveTheSameImages();
    void load_thumbnailOfEachTestImage_fitsTheBoxAndMatches_data();
    void load_thumbnailOfEachTestImage_fitsTheBoxAndMatches();
    void load_thumbnailOfTurnedJpeg_decodesSmallerInTheStoredOrientation();
    void load_thumbnailOfSmallImage_isNotEnlarged();
    void load_thumbnailOverThePixelLimit_isRefused();
    void load_shownLessThanHalf_decodesSmallerNotScaled();
    void load_shownHalfOrMore_decodesTheWholeImage();
    void load_shownWithinWideTurned_decodedForTheBoxTransposed();
    // PNG decoded smaller (docs/milestones/M18.5-memory.md, 工作項目 3).
    void load_pngThumbnail_decodesSmallerThenScales();
    void load_pngThumbnail_looksAsTheWholeImageScaled_data();
    void load_pngThumbnail_looksAsTheWholeImageScaled();
    void load_interlacedPngThumbnail_decodesTheWholeImage();
    void load_pngShownLessThanHalf_decodesSmallerNotScaled();
    void load_truncatedPngThumbnail_keepsWhatWasRead();
    void estimateMemory_pngThumbnail_isTheSmallerDecode();
    // The decoding memory budget (docs/milestones/M18.5-memory.md).
    void estimateMemory_wholeImage_isItsPixelsACopyAndTheFile();
    void estimateMemory_thumbnail_isTheDecodedTheSmallImageAndTheFile();
    void estimateMemory_shownLessThanHalf_isTheSmallerDecode();
    void estimateMemory_progressiveJpeg_addsTheWholeImagesCoefficients();
    void estimateMemory_webpThumbnail_decodesStraightToTheBox();
    void estimateMemory_overThePixelLimit_isTheFileOnly();
    void estimateMemory_notAnImage_isTheFileOnly();
    void load_shownWithin_looksAsTheWholeImageScaled_data();
    void load_shownWithin_looksAsTheWholeImageScaled();
    void read_file_givesItsContent();
    void read_missingFile_failsInTheReadStage();
    void readHeader_testImages_sizeAndAnimationAsLoaded_data();
    void readHeader_testImages_sizeAndAnimationAsLoaded();
    void readHeader_largeFile_readsOnlyTheStart();
    void readHeader_largeFileNotAnImage_readsOnlyTheStart();
    void readHeader_jpegFrameBeyondTheStart_readsTheWholeFile();
    void readHeader_gifSecondFrameBeyondTheStart_readsTheWholeFileForTheAnimation();
    void readHeader_webpAnimationBeyondTheStart_animatedFromTheStart();
    void readHeader_failure_failsWithoutAWarning();
    void decode_thumbnailOfReadData_isTheSameAsLoad();
    void unexpected_exceptions_giveTheReasonAndAreLogged();
    void decode_otherFailure_noRelief();
#ifdef Q_OS_WIN
    void decode_memoryRanOutThenRelieved_decodedOnceMore();
    void decode_memoryRanOutStill_outOfMemoryAfterOneRelief();
#endif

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
    if (animation.image.file.startsWith(QLatin1String("avif/"))) {
        // AVIF: how long it plays once, from the track, instead of each
        // frame's time (docs/milestones/M24-core-fixes.md). Rounded to the
        // millisecond once, not frame by frame: within half a millisecond a
        // frame of the frames' times added up.
        QVERIFY(loaded->delays_ms.isEmpty());
        int total = 0;
        for (const int delay : delays) {
            total += delay;
        }
        QVERIFY2(std::abs(loaded->loop_ms - total) * 2 <= delays.size(),
                 qPrintable(QStringLiteral("%1 ms, the frames %2")
                                .arg(QString::number(loaded->loop_ms), QString::number(total))));
    } else {
        QCOMPARE(loaded->delays_ms, delays);
    }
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
    // 16 bytes per pixel (a TIFF of 32-bit float samples, M24), in MiB,
    // rounded up.
    QVERIFY2(QImageReader::allocationLimit() >= 15259,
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

void TestImageLoader::decode_floatTiffOverHalfThePixelLimit_isDecoded()
{
    // Qt decodes a TIFF of 32-bit float samples to 16 bytes a pixel: the
    // limit given to Qt counts them (docs/milestones/M24-core-fixes.md),
    // or one over half the pixel limit failed as damaged. Qt's limit is
    // global and only raised: this test lowers it first, and puts it back.
    QImage image(300, 300, QImage::Format_RGBX32FPx4);
    image.fill(QColor(Qt::gray));
    QByteArray tiff;
    QBuffer buffer(&tiff);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(image.save(&buffer, "tiff"));
    const int before = QImageReader::allocationLimit();
    const auto restore = qScopeGuard([before] { QImageReader::setAllocationLimit(before); });
    ImageLoader loader(*vfs_);  // raises Qt's limit to its default's
    QImageReader::setAllocationLimit(1);
    loader.SetMaxPixels(100'000);  // 90,000 pixels, 1.44 MB as decoded
    LoadError error;
    const std::optional<LoadedImage> loaded =
        loader.Decode(VfsPath{QStringLiteral("D:/float.tif"), QString()}, tiff, &error);
    QVERIFY2(loaded, qPrintable(error.message));
    QCOMPARE(loaded->image.size(), QSize(300, 300));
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

void TestImageLoader::load_shownWithinWideTurned_decodedForTheBoxTransposed()
{
    // A page wider than high turned a quarter (auto-rotate, M27; code review)
    // is fitted, upright, in the box transposed: in 8 x 40, the image upright
    // 64 x 48 is shown as fitted in 40 x 8, 10 x 8, so 2/8 gives 16 x 12;
    // also stored turned (48 x 64, the box turned for it too). Fitted in
    // 8 x 40 as it is, it would be 8 x 6 (1/8).
    const ImageLoader loader(*vfs_);
    for (const QString& file :
         {QStringLiteral("jpeg/baseline.jpg"), QStringLiteral("jpeg/orientation-6.jpg")}) {
        LoadOptions options = ShownWithin(QSize(8, 40));
        options.wide_turned = true;
        LoadError error;
        const std::optional<LoadedImage> loaded =
            loader.Load(TestImageVfsPath(file), options, &error);
        QVERIFY2(loaded.has_value(), qPrintable(error.message));
        QCOMPARE(loaded->decoded_size, QSize(16, 12));
        options.wide_turned = false;
        const std::optional<LoadedImage> upright =
            loader.Load(TestImageVfsPath(file), options, &error);
        QVERIFY2(upright.has_value(), qPrintable(error.message));
        QCOMPARE(upright->decoded_size, QSize(8, 6));
    }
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

void TestImageLoader::load_pngThumbnail_decodesSmallerThenScales()
{
    // 64 x 48 in 8 x 8: the rows averaged 8 x 8 while libpng reads them, to
    // 8 x 6, already the thumbnail's size; the whole image is never in memory.
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> loaded = loader.Load(
        TestImageVfsPath(QStringLiteral("png/rgb.png")), Thumbnail(QSize(8, 8)), &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    QCOMPARE(loaded->stored_size, QSize(64, 48));
    QCOMPARE(loaded->decoded_size, QSize(8, 6));
    QCOMPARE(loaded->image.size(), QSize(8, 6));
}

void TestImageLoader::load_pngThumbnail_looksAsTheWholeImageScaled_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<QSize>("box");
    // Not png/icc-display-p3.png: a thumbnail's colours are converted after
    // it is scaled down, which differs from the whole image converted, then
    // scaled, where saturated colours meet (by up to 18 in 20 x 20), also
    // when decoded whole. test_PngDecoder compares it before the conversion.
    const char* const files[] = {
        "png/rgb.png",  "png/rgba.png",  "png/palette.png",   "png/palette-transparent.png",
        "png/gray.png", "png/16bit.png", "png/16bit-rgba.png"};
    for (const char* file : files) {
        // Halved; by 8; halved, then scaled to 20 x 15.
        QTest::addRow("%s in 32", file) << QString::fromLatin1(file) << QSize(32, 32);
        QTest::addRow("%s in 8", file) << QString::fromLatin1(file) << QSize(8, 8);
        QTest::addRow("%s in 20", file) << QString::fromLatin1(file) << QSize(20, 20);
    }
}

void TestImageLoader::load_pngThumbnail_looksAsTheWholeImageScaled()
{
    // Averaged while read (premultiplied, where there is transparency), then
    // scaled to the thumbnail's size: about as the whole image scaled down.
    QFETCH(QString, file);
    QFETCH(QSize, box);
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> thumbnail =
        loader.Load(TestImageVfsPath(file), Thumbnail(box), &error);
    QVERIFY2(thumbnail.has_value(), qPrintable(error.message));
    QVERIFY(thumbnail->decoded_size.width() < 64);  // decoded smaller
    const std::optional<LoadedImage> whole = loader.Load(TestImageVfsPath(file), &error);
    QVERIFY2(whole.has_value(), qPrintable(error.message));
    const QImage expected = whole->image.scaled(thumbnail->image.size(), Qt::IgnoreAspectRatio,
                                                Qt::SmoothTransformation);
    const ImageDifference difference = CompareImages(thumbnail->image, expected);
    QVERIFY(difference.same_size);
    QVERIFY2(
        difference.max <= 8 && difference.mean <= 2.0,
        qPrintable(QStringLiteral("max %1, mean %2").arg(difference.max).arg(difference.mean)));
}

void TestImageLoader::load_interlacedPngThumbnail_decodesTheWholeImage()
{
    // Adam7's passes each go over the whole image: decoded whole, then scaled.
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> loaded = loader.Load(
        TestImageVfsPath(QStringLiteral("png/interlaced.png")), Thumbnail(QSize(8, 8)), &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    QCOMPARE(loaded->decoded_size, QSize(64, 48));
    QCOMPARE(loaded->image.size(), QSize(8, 6));
}

void TestImageLoader::load_pngShownLessThanHalf_decodesSmallerNotScaled()
{
    // A page shown at a quarter: decoded at a quarter, as JPEG; its loader
    // scales it as shown.
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<LoadedImage> loaded = loader.Load(
        TestImageVfsPath(QStringLiteral("png/rgb.png")), ShownWithin(QSize(16, 16)), &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    QCOMPARE(loaded->decoded_size, QSize(16, 12));
    QCOMPARE(loaded->image.size(), QSize(16, 12));
}

void TestImageLoader::load_truncatedPngThumbnail_keepsWhatWasRead()
{
    // The rows read are kept, those missing grey, as when decoded whole: the
    // thumbnail looks as the whole truncated image scaled down.
    const ImageLoader loader(*vfs_);
    const QString file = QStringLiteral("broken/png-truncated.png");
    LoadError error;
    const std::optional<LoadedImage> thumbnail =
        loader.Load(TestImageVfsPath(file), Thumbnail(QSize(16, 16)), &error);
    QVERIFY2(thumbnail.has_value(), qPrintable(error.message));
    QVERIFY2(thumbnail->warnings.join(u' ').contains(QStringLiteral("truncated")),
             qPrintable(thumbnail->warnings.join(u' ')));
    QCOMPARE(thumbnail->decoded_size, QSize(16, 12));
    const std::optional<LoadedImage> whole = loader.Load(TestImageVfsPath(file), &error);
    QVERIFY2(whole.has_value(), qPrintable(error.message));
    const QImage expected =
        whole->image.scaled(QSize(16, 12), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    const ImageDifference difference = CompareImages(thumbnail->image, expected);
    QVERIFY2(
        difference.max <= 8 && difference.mean <= 2.0,
        qPrintable(QStringLiteral("max %1, mean %2").arg(difference.max).arg(difference.mean)));
}

void TestImageLoader::estimateMemory_pngThumbnail_isTheSmallerDecode()
{
    const ImageLoader loader(*vfs_);
    const QByteArray data = ReadTestImage(QStringLiteral("png/rgb.png"));
    const qint64 thumbnail = loader.EstimateMemory(data, Thumbnail(QSize(8, 8)));
    QVERIFY(thumbnail >= data.size() + 2 * ImageBytes(QSize(8, 6)));
    QVERIFY(thumbnail < data.size() + ImageBytes(QSize(64, 48)));
    // Interlaced: the whole image.
    const QByteArray interlaced = ReadTestImage(QStringLiteral("png/interlaced.png"));
    QVERIFY(loader.EstimateMemory(interlaced, Thumbnail(QSize(8, 8))) >=
            interlaced.size() + ImageBytes(QSize(64, 48)));
}

void TestImageLoader::estimateMemory_wholeImage_isItsPixelsACopyAndTheFile()
{
    // The decoded image, a copy while its colours are converted or it is
    // turned upright, and the file, which the decoding task holds.
    const ImageLoader loader(*vfs_);
    for (const QString& file :
         {QStringLiteral("jpeg/baseline.jpg"), QStringLiteral("png/rgb.png")}) {
        const QByteArray data = ReadTestImage(file);
        LoadError error;
        const std::optional<LoadedImage> loaded =
            loader.Decode(TestImageVfsPath(file), data, &error);
        QVERIFY2(loaded.has_value(), qPrintable(error.message));
        QCOMPARE(loader.EstimateMemory(data, LoadOptions{}),
                 data.size() + 2 * ImageBytes(loaded->stored_size));
    }
}

void TestImageLoader::estimateMemory_thumbnail_isTheDecodedTheSmallImageAndTheFile()
{
    // 64 x 48 in 8 x 8: libjpeg-turbo decodes an eighth, 8 x 6, which is
    // already the size of the thumbnail; its colours are converted after
    // it is scaled down, on the small image.
    const ImageLoader loader(*vfs_);
    const QByteArray data = ReadTestImage(QStringLiteral("jpeg/baseline.jpg"));
    LoadOptions options;
    options.fit_within = QSize(8, 8);
    QCOMPARE(loader.EstimateMemory(data, options), data.size() + 2 * ImageBytes(QSize(8, 6)));
}

void TestImageLoader::estimateMemory_shownLessThanHalf_isTheSmallerDecode()
{
    // Shown at 16 x 12, a quarter: decoded at a quarter, then converted.
    const ImageLoader loader(*vfs_);
    const QByteArray data = ReadTestImage(QStringLiteral("jpeg/baseline.jpg"));
    QCOMPARE(loader.EstimateMemory(data, ShownWithin(QSize(16, 16))),
             data.size() + 2 * ImageBytes(QSize(16, 12)));
}

void TestImageLoader::estimateMemory_progressiveJpeg_addsTheWholeImagesCoefficients()
{
    // A progressive JPEG keeps the coefficients of the whole image while it
    // decodes, a thumbnail too: more than the same image from a baseline one.
    const ImageLoader loader(*vfs_);
    const QByteArray baseline = ReadTestImage(QStringLiteral("jpeg/baseline.jpg"));
    const QByteArray progressive = ReadTestImage(QStringLiteral("jpeg/progressive.jpg"));
    LoadOptions thumbnail;
    thumbnail.fit_within = QSize(8, 8);
    for (const LoadOptions& options : {LoadOptions{}, thumbnail}) {
        const qint64 without_file =
            loader.EstimateMemory(progressive, options) - progressive.size();
        const qint64 baseline_without_file =
            loader.EstimateMemory(baseline, options) - baseline.size();
        QVERIFY(baseline_without_file > 0);
        QVERIFY(without_file > baseline_without_file);
        // 2 bytes a coefficient, at most 3 samples a pixel.
        QVERIFY(without_file - baseline_without_file <= 64 * 48 * 3 * 2);
    }
}

void TestImageLoader::estimateMemory_webpThumbnail_decodesStraightToTheBox()
{
    const ImageLoader loader(*vfs_);
    const QString file = QStringLiteral("webp/lossy.webp");
    const QByteArray data = ReadTestImage(file);
    LoadError error;
    const std::optional<LoadedImage> loaded = loader.Decode(TestImageVfsPath(file), data, &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    LoadOptions options;
    options.fit_within = QSize(8, 8);
    const QSize fitted = FitWithin(loaded->stored_size, QSize(8, 8));
    QCOMPARE(loader.EstimateMemory(data, options), data.size() + 2 * ImageBytes(fitted));
}

void TestImageLoader::estimateMemory_overThePixelLimit_isTheFileOnly()
{
    // Refused before anything is allocated.
    ImageLoader loader(*vfs_);
    loader.SetMaxPixels(100);
    const QByteArray data = ReadTestImage(QStringLiteral("jpeg/baseline.jpg"));
    QCOMPARE(loader.EstimateMemory(data, LoadOptions{}), qint64(data.size()));
}

void TestImageLoader::estimateMemory_notAnImage_isTheFileOnly()
{
    const ImageLoader loader(*vfs_);
    const QByteArray data("not an image at all");
    QCOMPARE(loader.EstimateMemory(data, LoadOptions{}), qint64(data.size()));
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

void TestImageLoader::readHeader_testImages_sizeAndAnimationAsLoaded_data()
{
    // The size shown (upright, as the reference) and whether it is an
    // animation (more than one frame), from the start of the file or from
    // the whole file when the start does not tell: whatever the size read.
    QTest::addColumn<QString>("file");
    QTest::addColumn<qint64>("read_size");
    QTest::addColumn<QSize>("size");
    QTest::addColumn<bool>("animated");
    QHash<QString, qsizetype> frames;
    for (const TestAnimation& animation : LoadTestAnimations()) {
        frames.insert(animation.image.file, animation.frames.size());
    }
    const QList<TestImage> images = LoadTestImages();
    QVERIFY(images.size() >= 88);
    for (const TestImage& image : images) {
        if (image.reference.isEmpty()) {
            continue;  // not loaded
        }
        const QSize size = LoadReference(image.reference).size();
        const qint64 file_size = QFileInfo(TestImagePath(image.file)).size();
        for (const qint64 read_size : {qint64(32), qint64(128), ImageLoader::kHeaderReadSize}) {
            bool animated = frames.value(image.file) > 1;
            // Its header says that it is an animation, of one frame: from
            // the start of the file, it counts as one.
            if (image.file == QLatin1String("webp/animated-one-frame.webp")) {
                animated = read_size <= file_size;
            }
            QTest::addRow("%s, %lld bytes", qPrintable(image.file), read_size)
                << image.file << read_size << size << animated;
        }
    }
}

void TestImageLoader::readHeader_testImages_sizeAndAnimationAsLoaded()
{
    QFETCH(QString, file);
    QFETCH(qint64, read_size);
    QFETCH(QSize, size);
    QFETCH(bool, animated);
    const ImageLoader loader(*vfs_);
    LoadError error;
    const std::optional<ImageHeader> header =
        loader.ReadHeader(TestImageVfsPath(file), true, &error, read_size);
    QVERIFY2(header.has_value(), qPrintable(error.message));
    QCOMPARE(header->size, size);
    QCOMPARE(header->animated, animated);
}

void TestImageLoader::readHeader_largeFile_readsOnlyTheStart()
{
    // A page larger than what is read: here a JPEG with data after its end.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const VfsPath path = WriteFile(
        dir, QStringLiteral("001.jpg"),
        ReadTestImage(QStringLiteral("jpeg/orientation-6.jpg")) + QByteArray(200'000, '\0'));
    QVERIFY(!path.host.isEmpty());
    CountingBackend backend;
    Vfs vfs(backend);
    const ImageLoader loader(vfs);
    LoadError error;
    const std::optional<ImageHeader> header = loader.ReadHeader(path, true, &error);
    QVERIFY2(header.has_value(), qPrintable(error.message));
    QCOMPARE(header->size, QSize(64, 48));  // turned upright
    QVERIFY(!header->animated);
    QCOMPARE(backend.head_reads, 1);
    QCOMPARE(backend.reads, 0);
}

void TestImageLoader::readHeader_largeFileNotAnImage_readsOnlyTheStart()
{
    // Named as an image, not one (a page that failed to download): its start
    // tells it is none, the rest is not read in vain (M31.5, IMD-07).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const VfsPath path = WriteFile(dir, QStringLiteral("001.jpg"),
                                   QByteArray("<!DOCTYPE html>") + QByteArray(200'000, ' '));
    QVERIFY(!path.host.isEmpty());
    CountingBackend backend;
    Vfs vfs(backend);
    const ImageLoader loader(vfs);
    LoadError error;
    QVERIFY(!loader.ReadHeader(path, true, &error));
    QCOMPARE(error.reason, LoadError::Reason::UnknownFormat);
    QCOMPARE(backend.head_reads, 1);
    QCOMPARE(backend.reads, 0);
}

void TestImageLoader::readHeader_jpegFrameBeyondTheStart_readsTheWholeFile()
{
    // Large segments before the frame header (a large profile, for example):
    // the start of the file does not tell the size.
    QByteArray jpeg = ReadTestImage(QStringLiteral("jpeg/orientation-6.jpg"));
    QVERIFY(jpeg.startsWith("\xFF\xD8"));
    QByteArray segments;
    for (int i = 0; i < 2; ++i) {
        constexpr int kPayload = 40'000;
        segments.append("\xFF\xEF", 2);  // APP15, with its length
        segments.append(static_cast<char>((kPayload + 2) >> 8));
        segments.append(static_cast<char>((kPayload + 2) & 0xFF));
        segments.append(QByteArray(kPayload, 'p'));
    }
    jpeg.insert(2, segments);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const VfsPath path = WriteFile(dir, QStringLiteral("001.jpg"), jpeg);
    QVERIFY(!path.host.isEmpty());
    CountingBackend backend;
    Vfs vfs(backend);
    const ImageLoader loader(vfs);
    LoadError error;
    const std::optional<ImageHeader> header = loader.ReadHeader(path, false, &error);
    QVERIFY2(header.has_value(), qPrintable(error.message));
    QCOMPARE(header->size, QSize(64, 48));
    QCOMPARE(backend.head_reads, 1);
    QCOMPARE(backend.reads, 1);
}

void TestImageLoader::readHeader_gifSecondFrameBeyondTheStart_readsTheWholeFileForTheAnimation()
{
    // A large comment after the first frame: the start of the file tells the
    // size, and whether a second frame follows only when it is all read.
    const QString test_file = QStringLiteral("qt/animation.gif");
    QByteArray gif = ReadTestImage(test_file);
    const qsizetype end = EndOfFirstGifImage(gif);
    QVERIFY(end > 0);
    gif.insert(end, GifComment(100'000));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const VfsPath path = WriteFile(dir, QStringLiteral("001.gif"), gif);
    QVERIFY(!path.host.isEmpty());
    LoadError error;
    const std::optional<LoadedImage> loaded =
        ImageLoader(*vfs_).Load(TestImageVfsPath(test_file), &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    CountingBackend backend;
    Vfs vfs(backend);
    const ImageLoader loader(vfs);

    std::optional<ImageHeader> header = loader.ReadHeader(path, false, &error);
    QVERIFY2(header.has_value(), qPrintable(error.message));
    QCOMPARE(header->size, loaded->image.size());
    QVERIFY(!header->animated);  // not asked for
    QCOMPARE(backend.reads, 0);

    header = loader.ReadHeader(path, true, &error);
    QVERIFY2(header.has_value(), qPrintable(error.message));
    QCOMPARE(header->size, loaded->image.size());
    QVERIFY(header->animated);
    QCOMPARE(backend.reads, 1);
}

void TestImageLoader::readHeader_webpAnimationBeyondTheStart_animatedFromTheStart()
{
    // A large chunk before the frames: the start of the file says that it is
    // an animation (its VP8X chunk), without its frames.
    const QString test_file = QStringLiteral("webp/animation.webp");
    QByteArray webp = ReadTestImage(test_file);
    QCOMPARE(webp.mid(12, 4), QByteArray("VP8X"));
    QByteArray chunk("XTRA");
    AppendLittleEndian32(chunk, 100'000);
    chunk.append(QByteArray(100'000, 'x'));
    webp.insert(30, chunk);  // after the VP8X chunk
    QByteArray riff_size;
    AppendLittleEndian32(riff_size, static_cast<quint32>(webp.size() - 8));
    webp.replace(4, 4, riff_size);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const VfsPath path = WriteFile(dir, QStringLiteral("001.webp"), webp);
    QVERIFY(!path.host.isEmpty());
    LoadError error;
    const std::optional<LoadedImage> loaded =
        ImageLoader(*vfs_).Load(TestImageVfsPath(test_file), &error);
    QVERIFY2(loaded.has_value(), qPrintable(error.message));
    CountingBackend backend;
    Vfs vfs(backend);
    const ImageLoader loader(vfs);

    const std::optional<ImageHeader> header = loader.ReadHeader(path, true, &error);
    QVERIFY2(header.has_value(), qPrintable(error.message));
    QCOMPARE(header->size, loaded->image.size());
    QVERIFY(header->animated);
    QCOMPARE(backend.head_reads, 1);
    QCOMPARE(backend.reads, 0);
}

void TestImageLoader::readHeader_failure_failsWithoutAWarning()
{
    // The headers are read in the background; a page that fails fails again
    // when it is shown, with a warning then.
    QTest::failOnWarning(QRegularExpression(QStringLiteral(".*")));
    const ImageLoader loader(*vfs_);
    LoadError error;
    const VfsPath missing = TestImageVfsPath(QStringLiteral("no such file.jpg"));
    QVERIFY(!loader.ReadHeader(missing, false, &error));
    QCOMPARE(error.stage, LoadError::Stage::Read);
    QCOMPARE(error.path, missing);
    for (const char* file : {"other/empty.jpg", "other/unknown.jpg"}) {
        const VfsPath path = TestImageVfsPath(QLatin1String(file));
        QVERIFY(!loader.ReadHeader(path, false, &error));
        QCOMPARE(error.stage, LoadError::Stage::Decode);
        QCOMPARE(error.path, path);
    }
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

namespace {

#ifdef Q_OS_WIN
// A PNG small to read, large to decode: 8000 x 8000 pixels of one colour,
// 244 MiB decoded.
QByteArray LargePng()
{
    QImage image(8000, 8000, QImage::Format_RGB32);
    image.fill(Qt::white);
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return png;
}

// This process in a job that lets it have only more bytes than it has now
// (as the memory check's --limit-mb, M18.5), until lifted: a process cannot
// leave its job.
class MemoryLimit {
public:
    explicit MemoryLimit(qint64 more)
    {
        PROCESS_MEMORY_COUNTERS_EX counters{};
        counters.cb = sizeof counters;
        job_ = CreateJobObjectW(nullptr, nullptr);
        if (job_ == nullptr ||
            !GetProcessMemoryInfo(GetCurrentProcess(),
                                  reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                                  sizeof counters)) {
            return;
        }
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        limits.ProcessMemoryLimit = SIZE_T(counters.PrivateUsage) + SIZE_T(more);
        set_ = SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits,
                                       sizeof limits) &&
               AssignProcessToJobObject(job_, GetCurrentProcess());
    }
    ~MemoryLimit()
    {
        Lift();
        if (job_ != nullptr) {
            CloseHandle(job_);
        }
    }
    MemoryLimit(const MemoryLimit&) = delete;
    MemoryLimit& operator=(const MemoryLimit&) = delete;

    bool IsSet() const { return set_; }
    void Lift()
    {
        if (job_ != nullptr) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits,
                                    sizeof limits);
        }
    }

private:
    HANDLE job_ = nullptr;
    bool set_ = false;
};
#endif

}  // namespace

void TestImageLoader::decode_otherFailure_noRelief()
{
    // Only memory running out is decoded once more (docs/milestones/
    // M19-linux-cross-platform.md, 系統記憶體不足時).
    ImageLoader loader(*vfs_);
    int relieved = 0;
    loader.SetOutOfMemoryRelief([&relieved] { ++relieved; });
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    LoadError error;
    QVERIFY(!loader.Decode(VfsPath{QStringLiteral("D:/notes.png"), QString()},
                           QByteArray("not an image at all"), &error));
    QCOMPARE(relieved, 0);
}

#ifdef Q_OS_WIN
void TestImageLoader::decode_memoryRanOutThenRelieved_decodedOnceMore()
{
    // Memory running out decoding: the caches let go (the relief, which
    // here lifts the limit), then the image is decoded once more.
    const QByteArray png = LargePng();
    ImageLoader loader(*vfs_);
    MemoryLimit limit(qint64(64) << 20);
    QVERIFY(limit.IsSet());
    int relieved = 0;
    loader.SetOutOfMemoryRelief([&limit, &relieved] {
        ++relieved;
        limit.Lift();
    });
    QTest::ignoreMessage(QtWarningMsg,
                         QRegularExpression(QStringLiteral("Decode failed \\(out of memory\\)")));
    LoadError error;
    const std::optional<LoadedImage> image =
        loader.Decode(VfsPath{QStringLiteral("D:/large.png"), QString()}, png, &error);
    QCOMPARE(relieved, 1);
    QVERIFY2(image.has_value(), qPrintable(error.ToLogString()));
    QCOMPARE(image->image.size(), QSize(8000, 8000));
}

void TestImageLoader::decode_memoryRanOutStill_outOfMemoryAfterOneRelief()
{
    const QByteArray png = LargePng();
    ImageLoader loader(*vfs_);
    MemoryLimit limit(qint64(64) << 20);
    QVERIFY(limit.IsSet());
    int relieved = 0;
    loader.SetOutOfMemoryRelief([&relieved] { ++relieved; });
    const QRegularExpression failed(QStringLiteral("Decode failed \\(out of memory\\)"));
    QTest::ignoreMessage(QtWarningMsg, failed);
    QTest::ignoreMessage(QtWarningMsg, failed);
    LoadError error;
    QVERIFY(!loader.Decode(VfsPath{QStringLiteral("D:/large.png"), QString()}, png, &error));
    QCOMPARE(relieved, 1);
    QCOMPARE(error.reason, LoadError::Reason::OutOfMemory);
}
#endif

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestImageLoader)
#include "test_ImageLoader.moc"
