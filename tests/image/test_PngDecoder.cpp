#include <QColorSpace>
#include <QImageReader>
#include <QTest>

#include "DecoderTestSupport.h"
#include "image/decoders/PngDecoder.h"

namespace tsuzuku {

namespace {

DecodeOptions Options()
{
    return DecodeOptions{100'000'000, std::nullopt};
}

}  // namespace

class TestPngDecoder : public QObject {
    Q_OBJECT

private slots:
    void decode_testImages_matchTheManifest_data();
    void decode_testImages_matchTheManifest();
    void testImages_qtReader_agreesWithTheReferences_data();
    void testImages_qtReader_agreesWithTheReferences();
    void readInfo_png_reportsTheSize();
    void readInfo_notPng_failsAsCorrupt();
    void decode_16bitFile_reportsTheBitDepth();
    void decode_moreThanThePixelLimit_isRefused();
};

void TestPngDecoder::decode_testImages_matchTheManifest_data()
{
    QTest::addColumn<TestImage>("test");
    const QList<TestImage> images =
        LoadTestImages(QStringLiteral("png/")) + LoadTestImages(QStringLiteral("broken/png-"));
    QVERIFY(images.size() >= 12);
    for (const TestImage& image : images) {
        QTest::newRow(qPrintable(image.file)) << image;
    }
}

void TestPngDecoder::decode_testImages_matchTheManifest()
{
    QFETCH(TestImage, test);
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        PngDecoder().Decode(ReadTestImage(test.file), Options(), &error);
    QString message;
    QVERIFY2(MatchesManifest(test, decoded, error, &message), qPrintable(message));
}

void TestPngDecoder::testImages_qtReader_agreesWithTheReferences_data()
{
    // Qt's PNG reader as a second opinion on the generated images.
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("reference");
    for (const TestImage& image : LoadTestImages(QStringLiteral("png/"))) {
        QTest::newRow(qPrintable(image.file)) << image.file << image.reference;
    }
}

void TestPngDecoder::testImages_qtReader_agreesWithTheReferences()
{
    QFETCH(QString, file);
    QFETCH(QString, reference);
    QImage image(TestImagePath(file));
    QVERIFY(!image.isNull());
    if (image.colorSpace().isValid()) {
        image.convertToColorSpace(QColorSpace::SRgb);
    }
    const ImageDifference difference = CompareImages(image, LoadReference(reference));
    QVERIFY(difference.same_size);
    QVERIFY2(difference.max <= kExactTolerance, qPrintable(QString::number(difference.max)));
}

void TestPngDecoder::readInfo_png_reportsTheSize()
{
    DecodeError error;
    const std::optional<ImageInfo> info =
        PngDecoder().ReadInfo(ReadTestImage(QStringLiteral("png/rgb.png")), &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(info->size, QSize(64, 48));
    QCOMPARE(info->orientation, Orientation::Normal);
}

void TestPngDecoder::readInfo_notPng_failsAsCorrupt()
{
    DecodeError error;
    QVERIFY(!PngDecoder().ReadInfo(QByteArrayView("not a png at all"), &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
    QVERIFY(!error.message.isEmpty());
}

void TestPngDecoder::decode_16bitFile_reportsTheBitDepth()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        PngDecoder().Decode(ReadTestImage(QStringLiteral("png/16bit.png")), Options(), &error);
    QVERIFY(decoded.has_value());
    QCOMPARE(decoded->bit_depth, 16);
    QCOMPARE(decoded->image.format(), QImage::Format_RGB32);
}

void TestPngDecoder::decode_moreThanThePixelLimit_isRefused()
{
    DecodeError error;
    const DecodeOptions options{64 * 48 - 1, std::nullopt};
    QVERIFY(!PngDecoder()
                 .Decode(ReadTestImage(QStringLiteral("png/rgb.png")), options, &error)
                 .has_value());
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

}  // namespace tsuzuku

Q_DECLARE_METATYPE(tsuzuku::TestImage)

QTEST_MAIN(tsuzuku::TestPngDecoder)
#include "test_PngDecoder.moc"
