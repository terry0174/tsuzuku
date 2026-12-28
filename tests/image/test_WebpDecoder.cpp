#include <QColorSpace>
#include <QImageReader>
#include <QTest>
#include <QtEndian>

#include "DecoderTestSupport.h"
#include "image/decoders/WebpDecoder.h"

namespace tsuzuku {

namespace {

DecodeOptions Options()
{
    return DecodeOptions{100'000'000, std::nullopt, 1};
}

// Decoding for a thumbnail that fits in box.
DecodeOptions Sized(QSize box)
{
    return DecodeOptions{100'000'000, box, 1};
}

// webp/animated-one-frame.webp's frame (64 x 48, whole and opaque, shown
// for 500 ms), count times.
QByteArray RepeatedFrames(int count)
{
    const QByteArray webp = ReadTestImage(QStringLiteral("webp/animated-one-frame.webp"));
    QByteArray body("WEBP");
    QByteArray frame;
    for (qsizetype at = 12; at + 8 <= webp.size();) {
        const auto size = qFromLittleEndian<quint32>(webp.constData() + at + 4);
        const QByteArray chunk = webp.mid(at, 8 + size + size % 2);
        if (chunk.startsWith("ANMF")) {
            frame = chunk;
        } else {
            body += chunk;  // VP8X, ANIM
        }
        at += chunk.size();
    }
    for (int i = 0; i < count; ++i) {
        body += frame;
    }
    const auto size = qToLittleEndian<quint32>(static_cast<quint32>(body.size()));
    return "RIFF" + QByteArray(reinterpret_cast<const char*>(&size), 4) + body;
}

// The headers of an animated WebP (RIFF and VP8X, 30 bytes) whose canvas is
// width x height, without its frames.
QByteArray AnimatedCanvas(quint32 width, quint32 height)
{
    QByteArray body("WEBPVP8X\x0A\x00\x00\x00\x02\x00\x00\x00", 16);  // the animation flag
    for (const quint32 value : {width - 1, height - 1}) {
        for (int i = 0; i < 3; ++i) {
            body += char((value >> (8 * i)) & 0xFF);
        }
    }
    const auto size = qToLittleEndian<quint32>(static_cast<quint32>(body.size()));
    return "RIFF" + QByteArray(reinterpret_cast<const char*>(&size), 4) + body;
}

// The reference scaled to size, as the thumbnail is.
QImage ScaledReference(const QString& relative, QSize size)
{
    return LoadReference(relative).scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

}  // namespace

class TestWebpDecoder : public QObject {
    Q_OBJECT

private slots:
    void decode_testImages_matchTheManifest_data();
    void decode_testImages_matchTheManifest();
    void testImages_qtReader_agreesWithTheReferences_data();
    void testImages_qtReader_agreesWithTheReferences();
    void readInfo_animation_reportsTheFrameCount();
    void readInfo_notWebp_failsAsCorrupt();
    void decodeMemory_targetSize_countsWhatLibwebpKeepsWhole_data();
    void decodeMemory_targetSize_countsWhatLibwebpKeepsWhole();
    void decode_moreThanThePixelLimit_isRefused();
    void decode_truncatedOpaqueFile_fillsTheRestOpaque();
    void decode_animationOfOneFrame_hasNoWarning();
    void decode_truncatedFileWithProfile_keepsTheProfile();
    void decode_animationOverThePixelLimit_isRefused();
    void decode_animationOfFourGigabytes_isRefused();
    void decode_framesUpToTheScanLimit_lookedAtAhead_data();
    void decode_framesUpToTheScanLimit_lookedAtAhead();
    void decode_targetSize_decodesAtTheFittedSize_data();
    void decode_targetSize_decodesAtTheFittedSize();
    void decode_targetSize_keepsTheColours_data();
    void decode_targetSize_keepsTheColours();
    void decode_targetSizeAnimation_decodesTheWholeCanvas();
    void decode_targetSizeTruncatedFile_keepsTheWarning();
    void decode_targetSizeWithProfile_keepsTheProfile();
    void decode_animationCanvasOverLibwebpsLimit_isTooLarge_data();
    void decode_animationCanvasOverLibwebpsLimit_isTooLarge();
};

void TestWebpDecoder::decode_testImages_matchTheManifest_data()
{
    QTest::addColumn<TestImage>("test");
    const QList<TestImage> images =
        LoadTestImages(QStringLiteral("webp/")) + LoadTestImages(QStringLiteral("broken/webp-"));
    QVERIFY(images.size() >= 8);
    for (const TestImage& image : images) {
        QTest::newRow(qPrintable(image.file)) << image;
    }
}

void TestWebpDecoder::decode_testImages_matchTheManifest()
{
    QFETCH(TestImage, test);
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        WebpDecoder().Decode(ReadTestImage(test.file), Options(), &error);
    QString message;
    QVERIFY2(MatchesManifest(test, decoded, error, &message), qPrintable(message));
}

void TestWebpDecoder::testImages_qtReader_agreesWithTheReferences_data()
{
    // Qt's WebP plugin (Qt Image Formats) as a second opinion on the generated images.
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("reference");
    for (const TestImage& image : LoadTestImages(QStringLiteral("webp/"))) {
        QTest::newRow(qPrintable(image.file)) << image.file << image.reference;
    }
}

void TestWebpDecoder::testImages_qtReader_agreesWithTheReferences()
{
    QFETCH(QString, file);
    QFETCH(QString, reference);
    QImage image(TestImagePath(file));
    QVERIFY(!image.isNull());
    if (image.colorSpace().isValid()) {
        image.convertToColorSpace(QColorSpace::SRgb);
    }
    QString why;
    QVERIFY2(QuadrantsMatch(image, LoadReference(reference), kLossyQuadrantTolerance, &why),
             qPrintable(why));
}

void TestWebpDecoder::readInfo_animation_reportsTheFrameCount()
{
    DecodeError error;
    const std::optional<ImageInfo> info =
        WebpDecoder().ReadInfo(ReadTestImage(QStringLiteral("webp/animated.webp")), &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(info->size, QSize(64, 48));
    QCOMPARE(info->frame_count, 2);
}

void TestWebpDecoder::decodeMemory_targetSize_countsWhatLibwebpKeepsWhole_data()
{
    // Decoded smaller (a thumbnail): the smaller image, and what libwebp keeps
    // whole whatever it decodes to (M31.5, IMD-05): a lossless image's pixels
    // (VP8L), a lossy one's alpha plane.
    QTest::addColumn<QString>("file");
    QTest::addColumn<int>("whole_bytes_per_pixel");
    QTest::newRow("lossy") << QStringLiteral("webp/lossy.webp") << 0;
    QTest::newRow("lossy with alpha") << QStringLiteral("webp/lossy-alpha.webp") << 1;
    QTest::newRow("lossless") << QStringLiteral("webp/lossless.webp") << 4;
    QTest::newRow("lossless with alpha") << QStringLiteral("webp/lossless-alpha.webp") << 4;
}

void TestWebpDecoder::decodeMemory_targetSize_countsWhatLibwebpKeepsWhole()
{
    QFETCH(QString, file);
    QFETCH(int, whole_bytes_per_pixel);
    const WebpDecoder decoder;
    const QByteArray data = ReadTestImage(file);
    DecodeError error;
    const std::optional<ImageInfo> info = decoder.ReadInfo(data, &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    DecodeOptions options;
    options.target_size = QSize(8, 8);
    const qint64 pixels = qint64(info->size.width()) * info->size.height();
    QCOMPARE(decoder.DecodeMemory(data, *info, options),
             ImageBytes(FitWithin(info->size, QSize(8, 8))) + whole_bytes_per_pixel * pixels);
}

void TestWebpDecoder::readInfo_notWebp_failsAsCorrupt()
{
    DecodeError error;
    QVERIFY(!WebpDecoder().ReadInfo(QByteArrayView("not a webp file"), &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
}

void TestWebpDecoder::decode_moreThanThePixelLimit_isRefused()
{
    DecodeError error;
    const DecodeOptions options{64 * 48 - 1, std::nullopt, 1};
    QVERIFY(!WebpDecoder()
                 .Decode(ReadTestImage(QStringLiteral("webp/lossless.webp")), options, &error)
                 .has_value());
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

void TestWebpDecoder::decode_truncatedOpaqueFile_fillsTheRestOpaque()
{
    // The rows a cut file does not reach: opaque grey, as PNG fills them. In
    // a Format_RGB32 image every pixel must have 0xff in its alpha byte.
    DecodeError error;
    const std::optional<DecodedImage> decoded = WebpDecoder().Decode(
        ReadTestImage(QStringLiteral("broken/webp-truncated.webp")), Options(), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    const QImage& image = decoded->image;
    QCOMPARE(image.format(), QImage::Format_RGB32);
    const auto* last_row = reinterpret_cast<const QRgb*>(image.constScanLine(image.height() - 1));
    QCOMPARE(last_row[0], qRgb(128, 128, 128));
}

void TestWebpDecoder::decode_animationOfOneFrame_hasNoWarning()
{
    const QByteArray data = ReadTestImage(QStringLiteral("webp/animated-one-frame.webp"));
    QVERIFY(data.size() > 20 && data.mid(12, 4) == "VP8X");
    QVERIFY((static_cast<uchar>(data[20]) & 0x02) != 0);  // the animation flag
    DecodeError error;
    const std::optional<DecodedImage> decoded = WebpDecoder().Decode(data, Options(), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->frame_count, 1);
    QVERIFY2(decoded->warnings.isEmpty(), qPrintable(decoded->warnings.join(u'\n')));
}

void TestWebpDecoder::decode_truncatedFileWithProfile_keepsTheProfile()
{
    // The ICCP chunk comes before the image: a file cut in the image data
    // still has it, and its colours are still converted.
    DecodeError error;
    const std::optional<DecodedImage> decoded = WebpDecoder().Decode(
        ReadTestImage(QStringLiteral("broken/webp-icc-truncated.webp")), Options(), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QVERIFY(decoded->warnings.join(u' ').contains(QLatin1String("truncated")));
    const QColorSpace space = QColorSpace::fromIccProfile(decoded->icc_profile);
    QVERIFY(space.isValid());
    QCOMPARE(space.primaries(), QColorSpace::Primaries::DciP3D65);
}

void TestWebpDecoder::decode_animationOverThePixelLimit_isRefused()
{
    // An animation declares its canvas in the VP8X chunk, and libwebp's
    // animation decoder allocates all of it at once: the limit comes first.
    QByteArray data = ReadTestImage(QStringLiteral("webp/animated-one-frame.webp"));
    QCOMPARE(data.mid(12, 4), QByteArray("VP8X"));
    // The canvas height minus 1, 24 bits at offset 27: 99999, so 64 x 100000.
    data[27] = '\x9F';
    data[28] = '\x86';
    data[29] = '\x01';
    DecodeError error;
    QVERIFY(!WebpDecoder().Decode(data, DecodeOptions{1'000'000, std::nullopt, 1}, &error));
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

void TestWebpDecoder::decode_animationOfFourGigabytes_isRefused()
{
    // Found by fuzz_webp in CI (2026-11-16): a canvas of 64 x 16711728 pixels,
    // which libwebp tried to allocate (4 GB) before the limit was checked.
    const QByteArray data = QByteArray::fromBase64(
        "UklGRtgAAABXRUJQVlA4WAoAAAACAAAAPwAALwD/QU5JTQYAAAD/////AABBTk1GUgAAAAAAAAAAAD8AAC8AAPQB"
        "AAJWUDhMOgAAAC8/wAsAHyAQIHZ0SNMpTE3bBgy38IfSe14CAUKJLM2y5j++FWA5IBIg8aQnPWmiEyP6PwHFo2/D"
        "QU5voE1GUgAAAAAAAAAAAD8AAC8AAPQAAAAA");
    DecodeError error;
    QVERIFY(!WebpDecoder().Decode(data, DecodeOptions{4'000'000, std::nullopt, 1}, &error));
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

void TestWebpDecoder::decode_framesUpToTheScanLimit_lookedAtAhead_data()
{
    // docs/milestones/M22-critical-fixes.md: libwebp finds each frame from the
    // first, so that looking at all of them takes the square of their count.
    QTest::addColumn<int>("frames");
    QTest::addColumn<bool>("scanned");
    QTest::newRow("at the limit") << WebpDecoder::kMaxFramesScanned << true;
    QTest::newRow("beyond") << WebpDecoder::kMaxFramesScanned + 1 << false;
}

void TestWebpDecoder::decode_framesUpToTheScanLimit_lookedAtAhead()
{
    QFETCH(int, frames);
    QFETCH(bool, scanned);
    const QByteArray data = RepeatedFrames(frames);
    DecodeError error;
    const std::optional<DecodedImage> decoded = WebpDecoder().Decode(data, Options(), &error);
    QVERIFY2(decoded, qPrintable(error.message));
    QCOMPARE(decoded->frame_count, frames);
    QCOMPARE(decoded->delays_ms.size(), scanned ? frames : 0);  // their times
    if (scanned) {
        QCOMPARE(decoded->delays_ms.first(), 500);
    }
    // Whether each can be decoded on its own: taken as not beyond.
    const std::unique_ptr<FrameReader> reader = WebpDecoder().OpenFrames(data, Options(), &error);
    QVERIFY2(reader, qPrintable(error.message));
    QCOMPARE(reader->HasIndependentFrames(), scanned);
}

void TestWebpDecoder::decode_targetSize_decodesAtTheFittedSize_data()
{
    // libwebp scales while decoding, straight to the size that fits the box.
    QTest::addColumn<QSize>("box");
    QTest::addColumn<QSize>("expected");
    QTest::newRow("same size") << QSize(64, 48) << QSize(64, 48);
    QTest::newRow("larger box") << QSize(100, 100) << QSize(64, 48);
    QTest::newRow("a half") << QSize(32, 32) << QSize(32, 24);
    QTest::newRow("odd size") << QSize(33, 33) << QSize(33, 24);
    QTest::newRow("wide box") << QSize(64, 8) << QSize(10, 8);
    QTest::newRow("one pixel") << QSize(1, 1) << QSize(1, 1);
}

void TestWebpDecoder::decode_targetSize_decodesAtTheFittedSize()
{
    QFETCH(QSize, box);
    QFETCH(QSize, expected);
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        WebpDecoder().Decode(ReadTestImage(QStringLiteral("webp/lossy.webp")), Sized(box), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), expected);
    QCOMPARE(decoded->image.format(), QImage::Format_RGB32);
    QVERIFY(decoded->warnings.isEmpty());
}

void TestWebpDecoder::decode_targetSize_keepsTheColours_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("reference");
    QTest::addColumn<int>("format");
    const QString rgb = QStringLiteral("reference/pattern-rgb.png");
    const QString rgba = QStringLiteral("reference/pattern-rgba.png");
    const int opaque = QImage::Format_RGB32;
    const int alpha = QImage::Format_ARGB32_Premultiplied;
    QTest::newRow("lossy") << QStringLiteral("webp/lossy.webp") << rgb << opaque;
    QTest::newRow("lossless") << QStringLiteral("webp/lossless.webp") << rgb << opaque;
    QTest::newRow("lossy with alpha") << QStringLiteral("webp/lossy-alpha.webp") << rgba << alpha;
    QTest::newRow("lossless with alpha")
        << QStringLiteral("webp/lossless-alpha.webp") << rgba << alpha;
}

void TestWebpDecoder::decode_targetSize_keepsTheColours()
{
    QFETCH(QString, file);
    QFETCH(QString, reference);
    QFETCH(int, format);
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        WebpDecoder().Decode(ReadTestImage(file), Sized(QSize(32, 32)), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(int(decoded->image.format()), format);
    const QImage result = Finish(*decoded);
    QCOMPARE(result.size(), QSize(32, 24));
    QString why;
    QVERIFY2(QuadrantsMatch(result, ScaledReference(reference, result.size()),
                            kLossyQuadrantTolerance, &why),
             qPrintable(why));
}

void TestWebpDecoder::decode_targetSizeAnimation_decodesTheWholeCanvas()
{
    // libwebp's animation decoder cannot scale: the first frame comes whole.
    DecodeError error;
    const std::optional<DecodedImage> decoded = WebpDecoder().Decode(
        ReadTestImage(QStringLiteral("webp/animated.webp")), Sized(QSize(32, 32)), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), QSize(64, 48));
    QCOMPARE(decoded->frame_count, 2);
}

void TestWebpDecoder::decode_targetSizeTruncatedFile_keepsTheWarning()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded = WebpDecoder().Decode(
        ReadTestImage(QStringLiteral("broken/webp-truncated.webp")), Sized(QSize(32, 32)), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), QSize(32, 24));
    QVERIFY(decoded->warnings.join(u' ').contains(QLatin1String("truncated")));
    // The rows not reached are opaque, as without scaling.
    const QImage image = decoded->image.convertToFormat(QImage::Format_ARGB32);
    QCOMPARE(qAlpha(image.pixel(31, 23)), 255);
}

void TestWebpDecoder::decode_targetSizeWithProfile_keepsTheProfile()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded = WebpDecoder().Decode(
        ReadTestImage(QStringLiteral("webp/icc-display-p3.webp")), Sized(QSize(32, 32)), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), QSize(32, 24));
    QVERIFY(!decoded->icc_profile.isEmpty());
    QString why;
    QVERIFY2(
        QuadrantsMatch(Finish(*decoded),
                       ScaledReference(QStringLiteral("reference/pattern-rgb.png"), QSize(32, 24)),
                       kLossyQuadrantTolerance, &why),
        qPrintable(why));
}

void TestWebpDecoder::decode_animationCanvasOverLibwebpsLimit_isTooLarge_data()
{
    // libwebp's animation decoder works out places in the canvas in int: at
    // most 2^29 pixels, whatever the pixel limit (docs/milestones/
    // M31-bug-fixes.md). Without frames, those taken are corrupt.
    QTest::addColumn<quint32>("width");
    QTest::addColumn<quint32>("height");
    QTest::addColumn<bool>("too_large");
    QTest::newRow("at the limit") << 32768u << 16384u << false;
    QTest::newRow("over it") << 32768u << 16385u << true;
}

void TestWebpDecoder::decode_animationCanvasOverLibwebpsLimit_isTooLarge()
{
    QFETCH(quint32, width);
    QFETCH(quint32, height);
    QFETCH(bool, too_large);
    const DecodeOptions options{1'000'000'000, std::nullopt, 1};  // the highest pixel limit
    const QByteArray data = AnimatedCanvas(width, height);
    DecodeError error;
    QVERIFY(!WebpDecoder().Decode(data, options, &error).has_value());
    QCOMPARE(error.reason == LoadError::Reason::TooLarge, too_large);
    DecodeError frames_error;
    QVERIFY(!WebpDecoder().OpenFrames(data, options, &frames_error));
    QCOMPARE(frames_error.reason == LoadError::Reason::TooLarge, too_large);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestWebpDecoder)
#include "test_WebpDecoder.moc"
