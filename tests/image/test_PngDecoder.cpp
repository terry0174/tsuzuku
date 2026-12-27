#include <QBuffer>
#include <QColorSpace>
#include <QImageReader>
#include <QRegularExpression>
#include <QTest>
#include <QtEndian>

#include <algorithm>

#include "DecoderTestSupport.h"
#include "image/decoders/PngDecoder.h"

namespace tsuzuku {

namespace {

DecodeOptions Options()
{
    return DecodeOptions{100'000'000, std::nullopt, 1};
}

// Decoding for a thumbnail that fits in box, or a page shown in it.
DecodeOptions Sized(QSize box)
{
    return DecodeOptions{100'000'000, box, 1};
}

// A PNG 61 x 45 pixels, not a multiple of 8 as the test images are, so that
// the blocks at the right and bottom edges are cut short; colours that change
// from pixel to pixel, and with alpha, transparency from opaque at the left to
// fully transparent at the right.
QByteArray OddSizedPng(bool alpha)
{
    QImage image(61, 45, alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            image.setPixel(
                x, y,
                qRgba(x * 4, y * 5, (x * 37 + y * 11) % 256, alpha ? 255 - x * 255 / 60 : 255));
        }
    }
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

quint32 Crc32(QByteArrayView data)
{
    quint32 crc = 0xFFFFFFFFu;
    for (const char c : data) {
        crc ^= static_cast<uchar>(c);
        for (int k = 0; k < 8; ++k) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

QByteArray BigEndian32(quint32 value)
{
    QByteArray bytes(4, '\0');
    qToBigEndian(value, bytes.data());
    return bytes;
}

// A PNG chunk: its length, type, data, and the CRC of its type and data.
QByteArray PngChunk(const char* type, const QByteArray& data)
{
    const QByteArray body = QByteArray(type, 4) + data;
    return BigEndian32(quint32(data.size())) + body + BigEndian32(Crc32(body));
}

// A PNG of 2 x 2 white pixels with chunks right after its IHDR.
QByteArray PngWith(const QByteArray& chunks)
{
    QImage image(2, 2, QImage::Format_RGB32);
    image.fill(Qt::white);
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    const qsizetype after_ihdr = 8 + 4 + 4 + 13 + 4;  // the signature and IHDR
    return png.left(after_ihdr) + chunks + png.mid(after_ihdr);
}

// image (premultiplied, or opaque) averaged channel by channel in blocks of
// factor x factor pixels, those at the right and bottom edges cut short:
// what decoding smaller gives.
QImage BlockAverages(const QImage& image, int factor)
{
    const QSize size((image.width() + factor - 1) / factor, (image.height() + factor - 1) / factor);
    QImage result(size, image.format());
    for (int y = 0; y < size.height(); ++y) {
        for (int x = 0; x < size.width(); ++x) {
            int sums[4] = {0, 0, 0, 0};
            int count = 0;
            for (int row = y * factor; row < std::min(image.height(), (y + 1) * factor); ++row) {
                const auto* pixels = reinterpret_cast<const QRgb*>(image.constScanLine(row));
                for (int column = x * factor; column < std::min(image.width(), (x + 1) * factor);
                     ++column) {
                    sums[0] += qAlpha(pixels[column]);
                    sums[1] += qRed(pixels[column]);
                    sums[2] += qGreen(pixels[column]);
                    sums[3] += qBlue(pixels[column]);
                    ++count;
                }
            }
            const auto average = [count](int sum) {
                return (sum + count / 2) / count;
            };
            reinterpret_cast<QRgb*>(result.scanLine(y))[x] =
                qRgba(average(sums[1]), average(sums[2]), average(sums[3]), average(sums[0]));
        }
    }
    return result;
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
    void decode_targetSize_decodesSmaller_data();
    void decode_targetSize_decodesSmaller();
    void decode_targetSize_averagesTheBlocks_data();
    void decode_targetSize_averagesTheBlocks();
    void decode_targetSizeTruncatedFile_averagesWhatWasReadAndGrey();
    void decode_targetSizeWithProfile_keepsTheProfile();
    void decodeMemory_targetSize_isTheSmallerImageAndARow();
    void decode_manyBrokenChunks_keepsTheFirstWarnings();
    void decode_compressedTextChunk_isNotDecompressed();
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
    const DecodeOptions options{64 * 48 - 1, std::nullopt, 1};
    QVERIFY(!PngDecoder()
                 .Decode(ReadTestImage(QStringLiteral("png/rgb.png")), options, &error)
                 .has_value());
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

void TestPngDecoder::decode_targetSize_decodesSmaller_data()
{
    // docs/milestones/M18.5-memory.md, 工作項目 3: halved, by 4 or by 8, the
    // most that still covers the size fitted in the box (64 x 48 in 20 x 20
    // is 20 x 15: halved, not by 4, which gives 16 x 12).
    QTest::addColumn<QString>("file");
    QTest::addColumn<QSize>("box");
    QTest::addColumn<QSize>("expected");
    QTest::addColumn<int>("format");
    const QString rgb = QStringLiteral("png/rgb.png");
    const int opaque = QImage::Format_RGB32;
    QTest::newRow("halved") << rgb << QSize(32, 32) << QSize(32, 24) << opaque;
    QTest::newRow("by 4") << rgb << QSize(16, 16) << QSize(16, 12) << opaque;
    QTest::newRow("by 8") << rgb << QSize(8, 8) << QSize(8, 6) << opaque;
    QTest::newRow("by 8 at the most") << rgb << QSize(4, 4) << QSize(8, 6) << opaque;
    QTest::newRow("between two steps") << rgb << QSize(20, 20) << QSize(32, 24) << opaque;
    QTest::newRow("more than half") << rgb << QSize(40, 40) << QSize(64, 48) << opaque;
    QTest::newRow("wide box") << rgb << QSize(64, 8) << QSize(16, 12) << opaque;
    QTest::newRow("with alpha") << QStringLiteral("png/rgba.png") << QSize(8, 8) << QSize(8, 6)
                                << int(QImage::Format_ARGB32_Premultiplied);
    // Adam7's passes each go over the whole image.
    QTest::newRow("interlaced") << QStringLiteral("png/interlaced.png") << QSize(8, 8)
                                << QSize(64, 48) << opaque;
}

void TestPngDecoder::decode_targetSize_decodesSmaller()
{
    QFETCH(QString, file);
    QFETCH(QSize, box);
    QFETCH(QSize, expected);
    QFETCH(int, format);
    const QByteArray data = ReadTestImage(file);
    DecodeError error;
    const std::optional<DecodedImage> decoded = PngDecoder().Decode(data, Sized(box), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), expected);
    QCOMPARE(int(decoded->image.format()), format);
    QVERIFY(decoded->warnings.isEmpty());
    // What the decoding memory budget is told.
    const std::optional<ImageInfo> info = PngDecoder().ReadInfo(data, &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(PngDecoder().DecodedSize(data, *info, Sized(box)), expected);
}

void TestPngDecoder::decode_targetSize_averagesTheBlocks_data()
{
    // Each pixel the average of the block of the file it covers, as stored
    // (premultiplied with transparency, so that the colour of what is fully
    // transparent does not show): every colour type and bit depth, and an
    // image whose blocks at the edges are cut short.
    QTest::addColumn<QByteArray>("data");
    QTest::addColumn<QSize>("box");
    QTest::addColumn<int>("factor");
    const char* const files[] = {
        "png/rgb.png",  "png/rgba.png",  "png/palette.png",    "png/palette-transparent.png",
        "png/gray.png", "png/16bit.png", "png/16bit-rgba.png", "png/icc-display-p3.png"};
    for (const char* file : files) {
        const QByteArray data = ReadTestImage(QString::fromLatin1(file));
        QTest::addRow("%s halved", file) << data << QSize(32, 32) << 2;
        QTest::addRow("%s by 8", file) << data << QSize(8, 8) << 8;
    }
    for (const bool alpha : {false, true}) {
        const QByteArray data = OddSizedPng(alpha);
        const char* name = alpha ? "61 x 45 with alpha" : "61 x 45";
        // Fitted in 30 x 30, 15 x 15 and 8 x 8: 30 x 22, 15 x 11 and 8 x 5.
        QTest::addRow("%s halved", name) << data << QSize(30, 30) << 2;
        QTest::addRow("%s by 4", name) << data << QSize(15, 15) << 4;
        QTest::addRow("%s by 8", name) << data << QSize(8, 8) << 8;
    }
}

void TestPngDecoder::decode_targetSize_averagesTheBlocks()
{
    QFETCH(QByteArray, data);
    QFETCH(QSize, box);
    QFETCH(int, factor);
    DecodeError error;
    const std::optional<DecodedImage> smaller = PngDecoder().Decode(data, Sized(box), &error);
    QVERIFY2(smaller.has_value(), qPrintable(error.message));
    const std::optional<DecodedImage> whole = PngDecoder().Decode(data, Options(), &error);
    QVERIFY2(whole.has_value(), qPrintable(error.message));
    const QImage expected = BlockAverages(whole->image, factor);
    const ImageDifference difference = CompareImages(smaller->image, expected);
    QVERIFY2(difference.same_size, qPrintable(QStringLiteral("%1 x %2, expected %3 x %4")
                                                  .arg(smaller->image.width())
                                                  .arg(smaller->image.height())
                                                  .arg(expected.width())
                                                  .arg(expected.height())));
    QVERIFY2(difference.max <= 1, qPrintable(QString::number(difference.max)));
}

void TestPngDecoder::decode_targetSizeTruncatedFile_averagesWhatWasReadAndGrey()
{
    // The rows a file cut short does not reach are grey, as when decoded
    // whole, also in the block it ends in.
    const QByteArray data = ReadTestImage(QStringLiteral("broken/png-truncated.png"));
    DecodeError error;
    const std::optional<DecodedImage> whole = PngDecoder().Decode(data, Options(), &error);
    QVERIFY2(whole.has_value(), qPrintable(error.message));
    const QRegularExpressionMatch match =
        QRegularExpression(QStringLiteral("truncated after (\\d+) of"))
            .match(whole->warnings.join(u' '));
    QVERIFY2(match.hasMatch(), qPrintable(whole->warnings.join(u' ')));
    QVERIFY2(match.captured(1).toInt() % 4 != 0, "the file should end inside a block of 4 rows");

    const std::optional<DecodedImage> smaller =
        PngDecoder().Decode(data, Sized(QSize(16, 16)), &error);
    QVERIFY2(smaller.has_value(), qPrintable(error.message));
    QCOMPARE(smaller->warnings, whole->warnings);
    const ImageDifference difference =
        CompareImages(smaller->image, BlockAverages(whole->image, 4));
    QVERIFY(difference.same_size);
    QVERIFY2(difference.max <= 1, qPrintable(QString::number(difference.max)));
}

void TestPngDecoder::decode_targetSizeWithProfile_keepsTheProfile()
{
    // The colours are converted after, on the smaller image (ImageLoader).
    const QByteArray data = ReadTestImage(QStringLiteral("png/icc-display-p3.png"));
    DecodeError error;
    const std::optional<DecodedImage> smaller =
        PngDecoder().Decode(data, Sized(QSize(8, 8)), &error);
    const std::optional<DecodedImage> whole = PngDecoder().Decode(data, Options(), &error);
    QVERIFY2(smaller.has_value() && whole.has_value(), qPrintable(error.message));
    QCOMPARE(smaller->image.size(), QSize(8, 6));
    QVERIFY(!whole->icc_profile.isEmpty());
    QCOMPARE(smaller->icc_profile, whole->icc_profile);
}

void TestPngDecoder::decodeMemory_targetSize_isTheSmallerImageAndARow()
{
    // Decoded smaller: the smaller image, a row of the file and the sums of
    // a row of blocks, never the whole image. Whole: the image only, also
    // with transparency (premultiplied where it is).
    const PngDecoder decoder;
    for (const QString& file : {QStringLiteral("png/rgb.png"), QStringLiteral("png/rgba.png")}) {
        const QByteArray data = ReadTestImage(file);
        DecodeError error;
        const std::optional<ImageInfo> info = decoder.ReadInfo(data, &error);
        QVERIFY2(info.has_value(), qPrintable(error.message));
        const qint64 smaller = decoder.DecodeMemory(data, *info, Sized(QSize(8, 8)));
        QVERIFY(smaller >= ImageBytes(QSize(8, 6)) + 64 * 4);
        QVERIFY(smaller < ImageBytes(QSize(64, 48)) / 4);
        QCOMPARE(decoder.DecodeMemory(data, *info, Options()), ImageBytes(QSize(64, 48)));
    }
    const QByteArray interlaced = ReadTestImage(QStringLiteral("png/interlaced.png"));
    DecodeError error;
    const std::optional<ImageInfo> info = decoder.ReadInfo(interlaced, &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(decoder.DecodeMemory(interlaced, *info, Sized(QSize(8, 8))),
             ImageBytes(QSize(64, 48)));
}

void TestPngDecoder::decode_manyBrokenChunks_keepsTheFirstWarnings()
{
    // Each broken chunk gives a warning, kept with the image, written to the
    // log and listed in the tooltip: the first ten different ones kept, the
    // others counted (docs/milestones/M31-bug-fixes.md).
    QByteArray chunks;
    for (int i = 0; i < 5000; ++i) {
        chunks += PngChunk("gAMA", QByteArray());  // too short
    }
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        PngDecoder().Decode(PngWith(chunks), Options(), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QVERIFY2(decoded->warnings.size() <= 11,
             qPrintable(QStringLiteral("%1 warnings").arg(decoded->warnings.size())));
    QVERIFY2(decoded->warnings.last().endsWith(QStringLiteral("more warnings")),
             qPrintable(decoded->warnings.last()));
}

void TestPngDecoder::decode_compressedTextChunk_isNotDecompressed()
{
    // Text chunks are not used: libpng drops them unread instead of
    // decompressing and keeping them (docs/milestones/M31-bug-fixes.md). A
    // broken compressed text would give a warning.
    const QByteArray ztxt = PngChunk("zTXt", QByteArray("comment\0\0", 9) + QByteArray(16, '\xFF'));
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        PngDecoder().Decode(PngWith(ztxt), Options(), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QVERIFY2(decoded->warnings.isEmpty(), qPrintable(decoded->warnings.join(u'\n')));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestPngDecoder)
#include "test_PngDecoder.moc"
