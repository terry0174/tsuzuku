#include <QColorSpace>
#include <QTest>

#include "DecoderTestSupport.h"
#include "image/decoders/JpegXlDecoder.h"

namespace tsuzuku {

namespace {

DecodeOptions Options()
{
    return DecodeOptions{100'000'000, std::nullopt, 1};
}

std::optional<DecodedImage> Decode(const QString& file, DecodeError* error)
{
    return JpegXlDecoder().Decode(ReadTestImage(file), Options(), error);
}

}  // namespace

class TestJpegXlDecoder : public QObject {
    Q_OBJECT

private slots:
    void decode_testImages_matchTheManifest_data();
    void decode_testImages_matchTheManifest();
    void readInfo_turnedImage_reportsStoredSizeAndOrientation();
    void decode_turnedImage_isTurnedByLibjxl();
    void readInfo_animation_reportsTheFrameCount();
    void decode_animation_reportsTheFrameCount();
    void decode_16bitFile_reportsTheBitDepth();
    void decode_lossyImage_isSrgbFromLibjxl();
    void decode_losslessDisplayP3_givesItsProfile();
    void readInfo_notJpegXl_failsAsCorrupt();
    void decode_emptyData_failsAsCorrupt();
    void decode_moreThanThePixelLimit_isRefused();
    void decode_severalThreads_givesTheSameImage_data();
    void decode_severalThreads_givesTheSameImage();
};

void TestJpegXlDecoder::decode_testImages_matchTheManifest_data()
{
    QTest::addColumn<TestImage>("test");
    const QList<TestImage> images =
        LoadTestImages(QStringLiteral("jxl/")) + LoadTestImages(QStringLiteral("broken/jxl-"));
    QVERIFY(images.size() >= 13);
    for (const TestImage& image : images) {
        QTest::newRow(qPrintable(image.file)) << image;
    }
}

void TestJpegXlDecoder::decode_testImages_matchTheManifest()
{
    QFETCH(TestImage, test);
    DecodeError error;
    const std::optional<DecodedImage> decoded = Decode(test.file, &error);
    QString message;
    QVERIFY2(MatchesManifest(test, decoded, error, &message), qPrintable(message));
}

void TestJpegXlDecoder::readInfo_turnedImage_reportsStoredSizeAndOrientation()
{
    DecodeError error;
    const std::optional<ImageInfo> info =
        JpegXlDecoder().ReadInfo(ReadTestImage(QStringLiteral("jxl/orientation-6.jxl")), &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(info->size, QSize(48, 64));  // stored turned
    QCOMPARE(info->orientation, Orientation::Rotate90);
}

void TestJpegXlDecoder::decode_turnedImage_isTurnedByLibjxl()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        Decode(QStringLiteral("jxl/orientation-5.jxl"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->orientation, Orientation::Normal);  // nothing left to apply
    QCOMPARE(decoded->image.size(), QSize(64, 48));
}

void TestJpegXlDecoder::readInfo_animation_reportsTheFrameCount()
{
    DecodeError error;
    const std::optional<ImageInfo> info =
        JpegXlDecoder().ReadInfo(ReadTestImage(QStringLiteral("jxl/animated.jxl")), &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(info->size, QSize(64, 48));
    QCOMPARE(info->frame_count, 2);
}

void TestJpegXlDecoder::decode_animation_reportsTheFrameCount()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded = Decode(QStringLiteral("jxl/animated.jxl"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->frame_count, 2);
}

void TestJpegXlDecoder::decode_16bitFile_reportsTheBitDepth()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded = Decode(QStringLiteral("jxl/16bit.jxl"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->bit_depth, 16);
    QCOMPARE(decoded->image.format(), QImage::Format_RGB32);
}

void TestJpegXlDecoder::decode_lossyImage_isSrgbFromLibjxl()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        Decode(QStringLiteral("jxl/icc-display-p3-lossy.jxl"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QVERIFY(decoded->srgb);
    QVERIFY(decoded->icc_profile.isEmpty());
}

void TestJpegXlDecoder::decode_losslessDisplayP3_givesItsProfile()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        Decode(QStringLiteral("jxl/icc-display-p3.jxl"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QVERIFY(!decoded->srgb);
    const QColorSpace space = QColorSpace::fromIccProfile(decoded->icc_profile);
    QVERIFY(space.isValid());
    QCOMPARE(space.primaries(), QColorSpace::Primaries::DciP3D65);
}

void TestJpegXlDecoder::readInfo_notJpegXl_failsAsCorrupt()
{
    DecodeError error;
    QVERIFY(!JpegXlDecoder().ReadInfo(QByteArrayView("not a jpeg xl file"), &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
}

void TestJpegXlDecoder::decode_emptyData_failsAsCorrupt()
{
    DecodeError error;
    QVERIFY(!JpegXlDecoder().Decode(QByteArrayView(), Options(), &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
}

void TestJpegXlDecoder::decode_moreThanThePixelLimit_isRefused()
{
    DecodeError error;
    const DecodeOptions options{64 * 48 - 1, std::nullopt, 1};
    QVERIFY(!JpegXlDecoder()
                 .Decode(ReadTestImage(QStringLiteral("jxl/lossless.jxl")), options, &error)
                 .has_value());
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

void TestJpegXlDecoder::decode_severalThreads_givesTheSameImage_data()
{
    QTest::addColumn<QString>("file");
    QTest::newRow("jxl/lossy.jxl") << QStringLiteral("jxl/lossy.jxl");
    QTest::newRow("jxl/lossless.jxl") << QStringLiteral("jxl/lossless.jxl");
    QTest::newRow("jxl/alpha.jxl") << QStringLiteral("jxl/alpha.jxl");
}

void TestJpegXlDecoder::decode_severalThreads_givesTheSameImage()
{
    // A page of the preview mode decodes with several threads
    // (docs/milestones/M8-cache-and-timing.md, 解碼器的執行緒): the same image.
    QFETCH(QString, file);
    const QByteArray data = ReadTestImage(file);
    DecodeOptions threaded = Options();
    threaded.threads = 4;
    DecodeError error;
    const std::optional<DecodedImage> one = JpegXlDecoder().Decode(data, Options(), &error);
    QVERIFY(one.has_value());
    const std::optional<DecodedImage> four = JpegXlDecoder().Decode(data, threaded, &error);
    QVERIFY(four.has_value());
    QCOMPARE(four->image, one->image);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestJpegXlDecoder)
#include "test_JpegXlDecoder.moc"
