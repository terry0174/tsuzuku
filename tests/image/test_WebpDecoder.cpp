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

}  // namespace tsuzuku

Q_DECLARE_METATYPE(tsuzuku::TestImage)

QTEST_MAIN(tsuzuku::TestWebpDecoder)
#include "test_WebpDecoder.moc"
