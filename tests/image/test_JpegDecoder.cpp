#include <QColorSpace>
#include <QImageReader>
#include <QTest>

#include "DecoderTestSupport.h"
#include "image/decoders/JpegDecoder.h"

namespace tsuzuku {

namespace {

DecodeOptions Options()
{
    return DecodeOptions{100'000'000, std::nullopt};
}

QList<TestImage> JpegTestImages()
{
    return LoadTestImages(QStringLiteral("jpeg/")) + LoadTestImages(QStringLiteral("broken/jpeg-"));
}

}  // namespace

class TestJpegDecoder : public QObject {
    Q_OBJECT

private slots:
    void decode_testImages_matchTheManifest_data();
    void decode_testImages_matchTheManifest();
    void testImages_qtReader_agreesWithTheReferences_data();
    void testImages_qtReader_agreesWithTheReferences();
    void readInfo_turnedImage_reportsStoredSizeAndOrientation();
    void readInfo_notJpeg_failsAsCorrupt();
    void decode_moreThanThePixelLimit_isRefused();
    void decode_name_hasTheLibraryVersion();
    void scanJpegMetadata_malformedSegments_findsNothing_data();
    void scanJpegMetadata_malformedSegments_findsNothing();
};

void TestJpegDecoder::decode_testImages_matchTheManifest_data()
{
    QTest::addColumn<TestImage>("test");
    const QList<TestImage> images = JpegTestImages();
    QVERIFY(images.size() >= 17);
    for (const TestImage& image : images) {
        QTest::newRow(qPrintable(image.file)) << image;
    }
}

void TestJpegDecoder::decode_testImages_matchTheManifest()
{
    QFETCH(TestImage, test);
    const JpegDecoder decoder;
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        decoder.Decode(ReadTestImage(test.file), Options(), &error);
    QString message;
    QVERIFY2(MatchesManifest(test, decoded, error, &message), qPrintable(message));
}

void TestJpegDecoder::testImages_qtReader_agreesWithTheReferences_data()
{
    // Qt's own JPEG reader is a second opinion on the generated images: if it
    // also shows them upright and in the right colours, the generator wrote
    // what the manifest says.
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("reference");
    for (const TestImage& image : LoadTestImages(QStringLiteral("jpeg/"))) {
        QTest::newRow(qPrintable(image.file)) << image.file << image.reference;
    }
}

void TestJpegDecoder::testImages_qtReader_agreesWithTheReferences()
{
    QFETCH(QString, file);
    QFETCH(QString, reference);
    QImageReader reader(TestImagePath(file));
    reader.setAutoTransform(true);
    QImage image = reader.read();
    QVERIFY2(!image.isNull(), qPrintable(reader.errorString()));
    if (image.colorSpace().isValid()) {
        image.convertToColorSpace(QColorSpace::SRgb);
    }
    QString why;
    QVERIFY2(QuadrantsMatch(image, LoadReference(reference), kLossyQuadrantTolerance, &why),
             qPrintable(why));
}

void TestJpegDecoder::readInfo_turnedImage_reportsStoredSizeAndOrientation()
{
    const JpegDecoder decoder;
    DecodeError error;
    const std::optional<ImageInfo> info =
        decoder.ReadInfo(ReadTestImage(QStringLiteral("jpeg/orientation-6.jpg")), &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(info->size, QSize(48, 64));  // stored turned
    QCOMPARE(info->orientation, Orientation::Rotate90);
    QCOMPARE(info->frame_count, 1);
}

void TestJpegDecoder::readInfo_notJpeg_failsAsCorrupt()
{
    const JpegDecoder decoder;
    DecodeError error;
    QVERIFY(!decoder.ReadInfo(QByteArrayView("not a jpeg"), &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
    QVERIFY(!error.message.isEmpty());
}

void TestJpegDecoder::decode_moreThanThePixelLimit_isRefused()
{
    const JpegDecoder decoder;
    DecodeError error;
    const DecodeOptions options{64 * 48 - 1, std::nullopt};
    QVERIFY(!decoder.Decode(ReadTestImage(QStringLiteral("jpeg/baseline.jpg")), options, &error)
                 .has_value());
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

void TestJpegDecoder::decode_name_hasTheLibraryVersion()
{
    QVERIFY(JpegDecoder().GetName().startsWith(QLatin1String("libjpeg-turbo 3.")));
}

void TestJpegDecoder::scanJpegMetadata_malformedSegments_findsNothing_data()
{
    QTest::addColumn<QByteArray>("jpeg");
    QTest::newRow("empty") << QByteArray();
    QTest::newRow("not a jpeg") << QByteArray("hello there");
    // The literals are split before "Exif": E would continue a hex escape.
    QTest::newRow("length past the end") << QByteArray(
        "\xFF\xD8\xFF\xE1\x7F\xFF"
        "Exif",
        10);
    QTest::newRow("length too small") << QByteArray(
        "\xFF\xD8\xFF\xE1\x00\x01"
        "Exif\x00\x00",
        12);
    QTest::newRow("no marker") << QByteArray(
        "\xFF\xD8\x00\xE1\x00\x08"
        "Exif\x00\x00",
        12);
    QTest::newRow("exif after the scan") << QByteArray(
        "\xFF\xD8\xFF\xDA\x00\x02\xFF\xE1\x00\x08"
        "Exif\x00\x00",
        16);
}

void TestJpegDecoder::scanJpegMetadata_malformedSegments_findsNothing()
{
    QFETCH(QByteArray, jpeg);
    const JpegMetadata metadata = ScanJpegMetadata(jpeg);
    QVERIFY(metadata.exif.isEmpty());
    QVERIFY(!metadata.adobe);
}

}  // namespace tsuzuku

Q_DECLARE_METATYPE(tsuzuku::TestImage)

QTEST_MAIN(tsuzuku::TestJpegDecoder)
#include "test_JpegDecoder.moc"
