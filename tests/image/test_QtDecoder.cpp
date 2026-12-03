#include <QBuffer>
#include <QColorSpace>
#include <QFileInfo>
#include <QTest>

#include "DecoderTestSupport.h"
#include "image/decoders/QtDecoder.h"

namespace tsuzuku {

namespace {

DecodeOptions Options()
{
    return DecodeOptions{100'000'000, std::nullopt, 1};
}

// The decoder of a test image, by its extension: .gif, .bmp or .tif.
QtDecoder DecoderFor(const QString& file)
{
    const QString suffix = QFileInfo(file).suffix();
    return QtDecoder(suffix == QLatin1String("tif") ? QByteArray("tiff") : suffix.toLatin1());
}

std::optional<DecodedImage> Decode(const QString& file, DecodeError* error)
{
    return DecoderFor(file).Decode(ReadTestImage(file), Options(), error);
}

}  // namespace

class TestQtDecoder : public QObject {
    Q_OBJECT

private slots:
    void decode_testImages_matchTheManifest_data();
    void decode_testImages_matchTheManifest();
    void getName_anyFormat_isQtWithItsVersion();
    void readInfo_turnedTiff_reportsStoredSizeAndOrientation();
    void decode_turnedTiff_isTurnedByQt();
    void readInfo_animatedGif_reportsTheFrameCount();
    void decode_animatedGif_reportsTheFrameCount();
    void decode_twoPageTiff_isOneFrame();
    void decode_tiffWithProfile_declaresItsColorSpace();
    void readInfo_otherFormat_failsAsCorrupt();
    void decode_moreThanThePixelLimit_isRefused();
    void decodeMemory_deepTiff_countsItsFormat_data();
    void decodeMemory_deepTiff_countsItsFormat();
};

void TestQtDecoder::decode_testImages_matchTheManifest_data()
{
    QTest::addColumn<TestImage>("test");
    const QList<TestImage> images = LoadTestImages(QStringLiteral("qt/")) +
                                    LoadTestImages(QStringLiteral("broken/gif-")) +
                                    LoadTestImages(QStringLiteral("broken/bmp-")) +
                                    LoadTestImages(QStringLiteral("broken/tiff-"));
    QVERIFY(images.size() >= 17);
    for (const TestImage& image : images) {
        QTest::newRow(qPrintable(image.file)) << image;
    }
}

void TestQtDecoder::decode_testImages_matchTheManifest()
{
    QFETCH(TestImage, test);
    DecodeError error;
    const std::optional<DecodedImage> decoded = Decode(test.file, &error);
    QString message;
    QVERIFY2(MatchesManifest(test, decoded, error, &message), qPrintable(message));
}

void TestQtDecoder::getName_anyFormat_isQtWithItsVersion()
{
    QCOMPARE(QtDecoder("gif").GetName(), QStringLiteral("Qt ") + QString::fromLatin1(qVersion()));
}

void TestQtDecoder::readInfo_turnedTiff_reportsStoredSizeAndOrientation()
{
    DecodeError error;
    const std::optional<ImageInfo> info =
        QtDecoder("tiff").ReadInfo(ReadTestImage(QStringLiteral("qt/orientation-6.tif")), &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(info->size, QSize(48, 64));  // stored turned
    QCOMPARE(info->orientation, Orientation::Rotate90);
}

void TestQtDecoder::decode_turnedTiff_isTurnedByQt()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        Decode(QStringLiteral("qt/orientation-5.tif"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->orientation, Orientation::Normal);  // nothing left to apply
    QCOMPARE(decoded->image.size(), QSize(64, 48));
}

void TestQtDecoder::readInfo_animatedGif_reportsTheFrameCount()
{
    DecodeError error;
    const std::optional<ImageInfo> info =
        QtDecoder("gif").ReadInfo(ReadTestImage(QStringLiteral("qt/animated.gif")), &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(info->size, QSize(64, 48));
    QCOMPARE(info->frame_count, 2);
}

void TestQtDecoder::decode_animatedGif_reportsTheFrameCount()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded = Decode(QStringLiteral("qt/animated.gif"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->frame_count, 2);
}

void TestQtDecoder::decode_twoPageTiff_isOneFrame()
{
    // Pages are not an animation: the warning says that only the first is shown.
    DecodeError error;
    const std::optional<DecodedImage> decoded = Decode(QStringLiteral("qt/two-pages.tif"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->frame_count, 1);
    QVERIFY(decoded->warnings.join(QLatin1Char(' ')).contains(QLatin1String("2 pages")));
}

void TestQtDecoder::decode_tiffWithProfile_declaresItsColorSpace()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        Decode(QStringLiteral("qt/icc-display-p3.tif"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->declared_color_space.primaries(), QColorSpace::Primaries::DciP3D65);
}

void TestQtDecoder::readInfo_otherFormat_failsAsCorrupt()
{
    DecodeError error;
    QVERIFY(!QtDecoder("gif")
                 .ReadInfo(ReadTestImage(QStringLiteral("qt/24bit.bmp")), &error)
                 .has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
}

void TestQtDecoder::decode_moreThanThePixelLimit_isRefused()
{
    DecodeError error;
    const DecodeOptions options{64 * 48 - 1, std::nullopt, 1};
    QVERIFY(!QtDecoder("bmp")
                 .Decode(ReadTestImage(QStringLiteral("qt/24bit.bmp")), options, &error)
                 .has_value());
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

void TestQtDecoder::decodeMemory_deepTiff_countsItsFormat_data()
{
    // Qt decodes these TIFFs to 8 and 16 bytes a pixel, then they become 4
    // (docs/milestones/M24-core-fixes.md): both count, at once.
    QTest::addColumn<int>("format");
    QTest::addColumn<int>("bytes_per_pixel");
    QTest::newRow("16-bit samples") << int(QImage::Format_RGBA64) << 12;
    QTest::newRow("32-bit float samples") << int(QImage::Format_RGBX32FPx4) << 20;
}

void TestQtDecoder::decodeMemory_deepTiff_countsItsFormat()
{
    QFETCH(int, format);
    QFETCH(int, bytes_per_pixel);
    QImage image(100, 50, static_cast<QImage::Format>(format));
    image.fill(QColor(Qt::gray));
    QByteArray tiff;
    QBuffer buffer(&tiff);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(image.save(&buffer, "tiff"));
    const QtDecoder decoder("tiff");
    DecodeError error;
    const std::optional<ImageInfo> info = decoder.ReadInfo(tiff, &error);
    QVERIFY2(info, qPrintable(error.message));
    QVERIFY(decoder.DecodeMemory(tiff, *info, DecodeOptions{}) >=
            qint64(100) * 50 * bytes_per_pixel);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestQtDecoder)
#include "test_QtDecoder.moc"
