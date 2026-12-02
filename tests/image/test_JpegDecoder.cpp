#include <QColorSpace>
#include <QImageReader>
#include <QTest>

#include <turbojpeg.h>

#include <vector>

#include "DecoderTestSupport.h"
#include "image/decoders/JpegDecoder.h"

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

// The reference scaled to size, as the thumbnail is.
QImage ScaledReference(const QString& relative, QSize size)
{
    return LoadReference(relative).scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

// image as a lossless JPEG (SOF3), which libjpeg-turbo cannot decode smaller.
QByteArray LosslessJpeg(const QImage& image)
{
    const QImage rgb = image.convertToFormat(QImage::Format_RGB888);
    tjhandle handle = tj3Init(TJINIT_COMPRESS);
    tj3Set(handle, TJPARAM_LOSSLESS, 1);
    tj3Set(handle, TJPARAM_SUBSAMP, TJSAMP_444);
    unsigned char* jpeg = nullptr;
    size_t size = 0;
    QByteArray bytes;
    if (tj3Compress8(handle, rgb.constBits(), rgb.width(), static_cast<int>(rgb.bytesPerLine()),
                     rgb.height(), TJPF_RGB, &jpeg, &size) == 0) {
        bytes = QByteArray(reinterpret_cast<const char*>(jpeg), static_cast<qsizetype>(size));
    }
    tj3Free(jpeg);
    tj3Destroy(handle);
    return bytes;
}

// A grey JPEG of 12 bits per sample (medical and scientific images).
QByteArray TwelveBitJpeg(int width, int height)
{
    const std::vector<short> samples(static_cast<size_t>(width) * height * 3, 2048);
    tjhandle handle = tj3Init(TJINIT_COMPRESS);
    tj3Set(handle, TJPARAM_SUBSAMP, TJSAMP_444);
    tj3Set(handle, TJPARAM_PRECISION, 12);
    tj3Set(handle, TJPARAM_QUALITY, 90);  // lossy: no default
    unsigned char* jpeg = nullptr;
    size_t size = 0;
    QByteArray bytes;
    if (tj3Compress12(handle, samples.data(), width, 0, height, TJPF_RGB, &jpeg, &size) == 0) {
        bytes = QByteArray(reinterpret_cast<const char*>(jpeg), static_cast<qsizetype>(size));
    }
    tj3Free(jpeg);
    tj3Destroy(handle);
    return bytes;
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
    void decode_targetSize_choosesTheSmallestScaleThatCovers_data();
    void decode_targetSize_choosesTheSmallestScaleThatCovers();
    void decode_targetSize_keepsTheColours_data();
    void decode_targetSize_keepsTheColours();
    void decode_targetSizeTurnedImage_scalesTheStoredImage();
    void decode_targetSizeCmyk_scalesAndConverts();
    void decode_targetSizeTruncatedFile_keepsTheWarning();
    void readInfo_extraneousByteBeforeAMarker_readsIt();
    void decode_extraneousByteBeforeAMarker_decodesItWithTheWarning();
    void decode_progressiveCutInItsSecondScanHeader_showsNothingUndecoded();
    void readInfo_noColorSpaceAfterAWarning_failsAsCorrupt();
    void decode_progressiveCmykCutInItsSecondScanHeader_showsNothingUndecoded();
    void decode_targetSizeOverThePixelLimit_isRefused();
    void decode_targetSizeLosslessJpeg_decodesFullSize();
    void scanJpegMetadata_malformedSegments_findsNothing_data();
    void scanJpegMetadata_malformedSegments_findsNothing();
    void scanJpegMetadata_fillBytesBeforeAMarker_areSkipped();
    void decode_12bitJpeg_isRefusedAsUnsupported();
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
    const DecodeOptions options{64 * 48 - 1, std::nullopt, 1};
    QVERIFY(!decoder.Decode(ReadTestImage(QStringLiteral("jpeg/baseline.jpg")), options, &error)
                 .has_value());
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

void TestJpegDecoder::decode_name_hasTheLibraryVersion()
{
    QVERIFY(JpegDecoder().GetName().startsWith(QLatin1String("libjpeg-turbo 3.")));
}

void TestJpegDecoder::decode_targetSize_choosesTheSmallestScaleThatCovers_data()
{
    // libjpeg-turbo scales by n/8 while decoding; the result must still cover
    // the image fitted in the box (64 x 48 in 33 x 33 is 33 x 24), so that
    // scaling it down to that size keeps the quality.
    QTest::addColumn<QSize>("box");
    QTest::addColumn<QSize>("expected");
    QTest::newRow("same size") << QSize(64, 48) << QSize(64, 48);
    QTest::newRow("larger box") << QSize(100, 100) << QSize(64, 48);
    QTest::newRow("just over a half: 5/8") << QSize(33, 33) << QSize(40, 30);
    QTest::newRow("a half") << QSize(32, 32) << QSize(32, 24);
    QTest::newRow("just under a half") << QSize(31, 31) << QSize(32, 24);
    QTest::newRow("a quarter") << QSize(16, 16) << QSize(16, 12);
    QTest::newRow("an eighth") << QSize(8, 8) << QSize(8, 6);
    QTest::newRow("smaller than an eighth") << QSize(1, 1) << QSize(8, 6);
    QTest::newRow("wide box: the height decides") << QSize(64, 8) << QSize(16, 12);
}

void TestJpegDecoder::decode_targetSize_choosesTheSmallestScaleThatCovers()
{
    QFETCH(QSize, box);
    QFETCH(QSize, expected);
    DecodeError error;
    const std::optional<DecodedImage> decoded = JpegDecoder().Decode(
        ReadTestImage(QStringLiteral("jpeg/baseline.jpg")), Sized(box), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), expected);
    QCOMPARE(decoded->image.format(), QImage::Format_RGB32);
}

void TestJpegDecoder::decode_targetSize_keepsTheColours_data()
{
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("reference");
    const QString rgb = QStringLiteral("reference/pattern-rgb.png");
    QTest::newRow("baseline") << QStringLiteral("jpeg/baseline.jpg") << rgb;
    QTest::newRow("4:4:4") << QStringLiteral("jpeg/baseline-444.jpg") << rgb;
    QTest::newRow("progressive") << QStringLiteral("jpeg/progressive.jpg") << rgb;
    QTest::newRow("Display P3") << QStringLiteral("jpeg/icc-display-p3.jpg") << rgb;
    QTest::newRow("grey") << QStringLiteral("jpeg/gray.jpg")
                          << QStringLiteral("reference/pattern-gray.png");
}

void TestJpegDecoder::decode_targetSize_keepsTheColours()
{
    QFETCH(QString, file);
    QFETCH(QString, reference);
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        JpegDecoder().Decode(ReadTestImage(file), Sized(QSize(32, 32)), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    const QImage result = Finish(*decoded);
    QCOMPARE(result.size(), QSize(32, 24));
    QString why;
    QVERIFY2(QuadrantsMatch(result, ScaledReference(reference, result.size()),
                            kLossyQuadrantTolerance, &why),
             qPrintable(why));
}

void TestJpegDecoder::decode_targetSizeTurnedImage_scalesTheStoredImage()
{
    // The box is in the stored orientation (ImageLoader turns it); the
    // orientation is still left to apply.
    DecodeError error;
    const std::optional<DecodedImage> decoded = JpegDecoder().Decode(
        ReadTestImage(QStringLiteral("jpeg/orientation-6.jpg")), Sized(QSize(24, 32)), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), QSize(24, 32));
    QCOMPARE(decoded->orientation, Orientation::Rotate90);
    QString why;
    QVERIFY2(
        QuadrantsMatch(Finish(*decoded),
                       ScaledReference(QStringLiteral("reference/pattern-rgb.png"), QSize(32, 24)),
                       kLossyQuadrantTolerance, &why),
        qPrintable(why));
}

void TestJpegDecoder::decode_targetSizeCmyk_scalesAndConverts()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded = JpegDecoder().Decode(
        ReadTestImage(QStringLiteral("jpeg/cmyk-adobe.jpg")), Sized(QSize(32, 32)), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.format(), QImage::Format_CMYK8888);
    QCOMPARE(decoded->image.size(), QSize(32, 24));
    QString why;
    QVERIFY2(
        QuadrantsMatch(Finish(*decoded),
                       ScaledReference(QStringLiteral("reference/pattern-rgb.png"), QSize(32, 24)),
                       kLossyQuadrantTolerance, &why),
        qPrintable(why));
}

void TestJpegDecoder::decode_targetSizeTruncatedFile_keepsTheWarning()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded = JpegDecoder().Decode(
        ReadTestImage(QStringLiteral("broken/jpeg-truncated.jpg")), Sized(QSize(32, 32)), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), QSize(32, 24));
    QVERIFY(decoded->warnings.join(u' ').contains(QLatin1String("Premature")));
}

namespace {

// The baseline test image with a byte too many before the marker after its
// APP0 segment (at 20: SOI, then FF E0 and its 16 bytes). libjpeg warns of
// "extraneous bytes before marker"; other viewers show such files.
QByteArray WithExtraneousByte()
{
    QByteArray data = ReadTestImage(QStringLiteral("jpeg/baseline.jpg"));
    if (data.size() > 20) {
        data.insert(20, '\0');
    }
    return data;
}

}  // namespace

void TestJpegDecoder::readInfo_extraneousByteBeforeAMarker_readsIt()
{
    // M22: any warning while the header was read made it "corrupt".
    DecodeError error;
    const std::optional<ImageInfo> info = JpegDecoder().ReadInfo(WithExtraneousByte(), &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(
        info->size,
        JpegDecoder().ReadInfo(ReadTestImage(QStringLiteral("jpeg/baseline.jpg")), &error)->size);
}

void TestJpegDecoder::decode_extraneousByteBeforeAMarker_decodesItWithTheWarning()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        JpegDecoder().Decode(WithExtraneousByte(), DecodeOptions{}, &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QVERIFY(!decoded->image.isNull());
    QVERIFY2(decoded->warnings.join(u' ').contains(QLatin1String("extraneous")),
             qPrintable(decoded->warnings.join(u' ')));
}

void TestJpegDecoder::decode_progressiveCutInItsSecondScanHeader_showsNothingUndecoded()
{
    // M22: cut in the header of its second scan (at 300; the bytes after the
    // marker and one of its length), libjpeg warns of the end, then fails on
    // what follows. libjpeg-turbo still reports a warning, and a progressive
    // image has written nothing by then: the image was memory never written,
    // shown and kept. Now gray, as the parts of other formats not decoded.
    const QByteArray data = ReadTestImage(QStringLiteral("jpeg/progressive.jpg")).left(303);
    DecodeError error;
    const std::optional<DecodedImage> decoded = JpegDecoder().Decode(data, DecodeOptions{}, &error);
    if (!decoded) {
        return;  // a failure is fine too
    }
    const QImage image = decoded->image.convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            QVERIFY2(image.pixel(x, y) == qRgb(128, 128, 128),
                     qPrintable(QStringLiteral("%1, %2: %3")
                                    .arg(x)
                                    .arg(y)
                                    .arg(image.pixel(x, y), 8, 16, QLatin1Char('0'))));
        }
    }
}

namespace {

// The baseline test image with two components in its frame and its scan
// instead of three (the last one left out): a JPEG of no color space that
// libjpeg-turbo knows. Empty when the segments are not as expected.
QByteArray TwoComponents(QByteArray data)
{
    qsizetype at = 2;  // the segments after SOI, up to the scan
    bool frame = false;
    while (at + 10 <= data.size() && uchar(data[at]) == 0xFF) {
        const uchar marker = uchar(data[at + 1]);
        const int length = uchar(data[at + 2]) << 8 | uchar(data[at + 3]);
        if (marker == 0xC0 && uchar(data[at + 9]) == 3) {
            // Length, precision, height, width, 3, then 3 bytes for each.
            data[at + 3] = char(length - 3);
            data[at + 9] = 2;
            data.remove(at + 10 + 6, 3);
            frame = true;
            at += 2 + length - 3;
        } else if (marker == 0xDA) {
            // Length, 3, then 2 bytes for each, then 3 bytes.
            if (!frame || uchar(data[at + 4]) != 3) {
                return {};
            }
            data[at + 3] = char(length - 2);
            data[at + 4] = 2;
            data.remove(at + 5 + 4, 2);
            return data;
        } else {
            at += 2 + length;
        }
    }
    return {};
}

// A progressive CMYK JPEG of size, white; libjpeg-turbo marks CMYK with the
// Adobe segment, as Photoshop does.
QByteArray ProgressiveCmykJpeg(QSize size)
{
    QImage cmyk(size, QImage::Format_CMYK8888);
    cmyk.fill(0u);  // no ink; fill() with a color cannot do CMYK
    tjhandle handle = tj3Init(TJINIT_COMPRESS);
    tj3Set(handle, TJPARAM_PROGRESSIVE, 1);
    tj3Set(handle, TJPARAM_SUBSAMP, TJSAMP_444);
    tj3Set(handle, TJPARAM_QUALITY, 90);  // lossy: no default
    unsigned char* jpeg = nullptr;
    size_t jpeg_size = 0;
    QByteArray bytes;
    if (tj3Compress8(handle, cmyk.constBits(), cmyk.width(), static_cast<int>(cmyk.bytesPerLine()),
                     cmyk.height(), TJPF_CMYK, &jpeg, &jpeg_size) == 0) {
        bytes = QByteArray(reinterpret_cast<const char*>(jpeg), static_cast<qsizetype>(jpeg_size));
    }
    tj3Free(jpeg);
    tj3Destroy(handle);
    return bytes;
}

// The first pixel of image that is not gray (128) as "x, y: color", or
// nothing.
QString FirstNotGray(const QImage& decoded)
{
    const QImage image = decoded.convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (image.pixel(x, y) != qRgb(128, 128, 128)) {
                return QStringLiteral("%1, %2: %3")
                    .arg(x)
                    .arg(y)
                    .arg(image.pixel(x, y), 8, 16, QLatin1Char('0'));
            }
        }
    }
    return {};
}

}  // namespace

void TestJpegDecoder::readInfo_noColorSpaceAfterAWarning_failsAsCorrupt()
{
    // M22's review: after a warning, libjpeg-turbo reports a failure of the
    // header as the warning too. Two components (no color space it knows)
    // were read on, and decoded as an image all gray; corrupt, as without
    // the warning.
    QByteArray data = TwoComponents(ReadTestImage(QStringLiteral("jpeg/baseline.jpg")));
    QVERIFY(!data.isEmpty());
    data.insert(20, '\0');  // a byte too many after APP0, as WithExtraneousByte()
    DecodeError error{LoadError::Reason::Other, QString()};
    QVERIFY(!JpegDecoder().ReadInfo(data, &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
    error = DecodeError{LoadError::Reason::Other, QString()};
    QVERIFY(!JpegDecoder().Decode(data, DecodeOptions{}, &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
}

void TestJpegDecoder::decode_progressiveCmykCutInItsSecondScanHeader_showsNothingUndecoded()
{
    // M22's review: gray where nothing was written in CMYK too. QImage::fill()
    // with a color left it as the memory was; and CMYK marked as Photoshop's
    // is inverted once decoded, the gray with it.
    const QByteArray full = ProgressiveCmykJpeg(QSize(64, 48));
    QVERIFY(ScanJpegMetadata(full).adobe);
    const qsizetype first = full.indexOf("\xFF\xDA");
    const qsizetype second = first < 0 ? -1 : full.indexOf("\xFF\xDA", first + 2);
    QVERIFY(second > 0);
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        JpegDecoder().Decode(full.left(second + 3), DecodeOptions{}, &error);
    if (!decoded) {
        return;  // a failure is fine too
    }
    QCOMPARE(decoded->image.format(), QImage::Format_CMYK8888);
    const QString not_gray = FirstNotGray(decoded->image);
    QVERIFY2(not_gray.isEmpty(), qPrintable(not_gray));
}

void TestJpegDecoder::decode_targetSizeOverThePixelLimit_isRefused()
{
    // The limit is on the stored size: decoding smaller still reads it all.
    DecodeError error;
    QVERIFY(!JpegDecoder()
                 .Decode(ReadTestImage(QStringLiteral("broken/jpeg-huge.jpg")),
                         Sized(QSize(64, 64)), &error)
                 .has_value());
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

void TestJpegDecoder::decode_targetSizeLosslessJpeg_decodesFullSize()
{
    // libjpeg-turbo ignores the scaling factor for lossless JPEG and writes
    // the full size: the image must be allocated for that.
    const QImage reference = LoadReference(QStringLiteral("reference/pattern-rgb.png"));
    const QByteArray jpeg = LosslessJpeg(reference);
    QVERIFY(!jpeg.isEmpty());
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        JpegDecoder().Decode(jpeg, Sized(QSize(16, 16)), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), reference.size());
    const ImageDifference difference = CompareImages(Finish(*decoded), reference);
    QVERIFY(difference.same_size);
    QCOMPARE(difference.max, 0);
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

void TestJpegDecoder::scanJpegMetadata_fillBytesBeforeAMarker_areSkipped()
{
    // A marker may come after any number of 0xFF fill bytes (ITU T.81, B.1.1.2):
    // the EXIF data after them is still found, with the orientation in it.
    const QByteArray jpeg(
        "\xFF\xD8\xFF\xFF\xFF\xE1\x00\x0C"
        "Exif\x00\x00"
        "II*\x00",
        18);
    const JpegMetadata metadata = ScanJpegMetadata(jpeg);
    QCOMPARE(metadata.exif.toByteArray(), QByteArray("II*\x00", 4));
}

void TestJpegDecoder::decode_12bitJpeg_isRefusedAsUnsupported()
{
    // Said in the error, not shown wrong (8 bits are decoded).
    const QByteArray jpeg = TwelveBitJpeg(16, 8);
    QVERIFY(!jpeg.isEmpty());
    DecodeError error;
    QVERIFY(!JpegDecoder().Decode(jpeg, Options(), &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::UnsupportedFormat);
    QCOMPARE(error.message, QStringLiteral("12-bit JPEG is not supported"));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestJpegDecoder)
#include "test_JpegDecoder.moc"
