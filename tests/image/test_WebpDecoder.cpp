#include <QColorSpace>
#include <QImageReader>
#include <QTest>

#include "DecoderTestSupport.h"
#include "image/decoders/WebpDecoder.h"

namespace tsuzuku {

namespace {

DecodeOptions Options()
{
    return DecodeOptions{100'000'000, std::nullopt};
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
    void decode_moreThanThePixelLimit_isRefused();
    void decode_truncatedOpaqueFile_fillsTheRestOpaque();
    void decode_animationOfOneFrame_hasNoWarning();
    void decode_truncatedFileWithProfile_keepsTheProfile();
    void decode_animationOverThePixelLimit_isRefused();
    void decode_animationOfFourGigabytes_isRefused();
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

void TestWebpDecoder::readInfo_notWebp_failsAsCorrupt()
{
    DecodeError error;
    QVERIFY(!WebpDecoder().ReadInfo(QByteArrayView("not a webp file"), &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
}

void TestWebpDecoder::decode_moreThanThePixelLimit_isRefused()
{
    DecodeError error;
    const DecodeOptions options{64 * 48 - 1, std::nullopt};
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
    QVERIFY(!WebpDecoder().Decode(data, DecodeOptions{1'000'000, std::nullopt}, &error));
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
    QVERIFY(!WebpDecoder().Decode(data, DecodeOptions{4'000'000, std::nullopt}, &error));
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestWebpDecoder)
#include "test_WebpDecoder.moc"
