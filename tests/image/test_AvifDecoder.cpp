#include <QColorSpace>
#include <QImageReader>
#include <QTest>

#include "DecoderTestSupport.h"
#include "image/decoders/AvifDecoder.h"

namespace tsuzuku {

namespace {

DecodeOptions Options()
{
    return DecodeOptions{100'000'000, std::nullopt, 1};
}

}  // namespace

class TestAvifDecoder : public QObject {
    Q_OBJECT

private slots:
    void decode_testImages_matchTheManifest_data();
    void decode_testImages_matchTheManifest();
    void readInfo_animation_reportsTheFrameCount();
    void readInfo_turnedImage_reportsStoredSizeAndOrientation();
    void decode_10bitFile_reportsTheBitDepth();
    void decode_cicpDisplayP3_declaresTheColorSpace();
    void decode_declaredColorSpaces_areConvertedOrWarnedAbout_data();
    void decode_declaredColorSpaces_areConvertedOrWarnedAbout();
    void readInfo_notAvif_failsAsCorrupt();
    void decode_moreThanThePixelLimit_isRefused();
    void decode_severalThreads_givesTheSameImage_data();
    void decode_severalThreads_givesTheSameImage();
};

void TestAvifDecoder::decode_testImages_matchTheManifest_data()
{
    QTest::addColumn<TestImage>("test");
    const QList<TestImage> images =
        LoadTestImages(QStringLiteral("avif/")) + LoadTestImages(QStringLiteral("broken/avif-"));
    QVERIFY(images.size() >= 17);
    for (const TestImage& image : images) {
        QTest::newRow(qPrintable(image.file)) << image;
    }
}

void TestAvifDecoder::decode_testImages_matchTheManifest()
{
    QFETCH(TestImage, test);
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        AvifDecoder().Decode(ReadTestImage(test.file), Options(), &error);
    QString message;
    QVERIFY2(MatchesManifest(test, decoded, error, &message), qPrintable(message));
}

void TestAvifDecoder::readInfo_turnedImage_reportsStoredSizeAndOrientation()
{
    DecodeError error;
    const std::optional<ImageInfo> info =
        AvifDecoder().ReadInfo(ReadTestImage(QStringLiteral("avif/irot-1.avif")), &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(info->size, QSize(48, 64));  // stored turned
    QCOMPARE(info->orientation, Orientation::Rotate270);
}

void TestAvifDecoder::decode_10bitFile_reportsTheBitDepth()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        AvifDecoder().Decode(ReadTestImage(QStringLiteral("avif/10bit.avif")),
                             DecodeOptions{100'000'000, std::nullopt, 1}, &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->bit_depth, 10);
    QCOMPARE(decoded->image.format(), QImage::Format_RGB32);
}

void TestAvifDecoder::decode_cicpDisplayP3_declaresTheColorSpace()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        AvifDecoder().Decode(ReadTestImage(QStringLiteral("avif/cicp-display-p3.avif")),
                             DecodeOptions{100'000'000, std::nullopt, 1}, &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QVERIFY(decoded->icc_profile.isEmpty());
    QCOMPARE(decoded->declared_color_space, QColorSpace(QColorSpace::DisplayP3));
}

void TestAvifDecoder::decode_declaredColorSpaces_areConvertedOrWarnedAbout_data()
{
    // The colour primaries and the transfer characteristics of the image's
    // colr box (nclx), as numbered in ITU-T H.273.
    QTest::addColumn<int>("primaries");
    QTest::addColumn<int>("transfer");
    QTest::addColumn<QColorSpace>("declared");
    QTest::addColumn<QString>("warning");
    const QString hdr = QStringLiteral("HDR image shown without tone mapping");
    QTest::newRow("BT.709 primaries, sRGB: nothing to convert")
        << 1 << 13 << QColorSpace() << QString();
    QTest::newRow("BT.2020") << 9 << 14
                             << QColorSpace(QColorSpace::Primaries::Bt2020,
                                            QColorSpace::TransferFunction::Bt2020)
                             << QString();
    QTest::newRow("BT.709 primaries, BT.709 curve")
        << 1 << 1
        << QColorSpace(QColorSpace::Primaries::SRgb, QColorSpace::TransferFunction::Bt2020)
        << QString();
    QTest::newRow("linear") << 1 << 8
                            << QColorSpace(QColorSpace::Primaries::SRgb,
                                           QColorSpace::TransferFunction::Linear)
                            << QString();
    QTest::newRow("HDR, PQ") << 9 << 16 << QColorSpace() << hdr;
    QTest::newRow("HDR, HLG") << 9 << 18 << QColorSpace() << hdr;
    QTest::newRow("EBU 3213 primaries")
        << 22 << 13 << QColorSpace() << QStringLiteral("colour primaries 22 are not converted");
    QTest::newRow("BT.470 BG curve")
        << 1 << 5 << QColorSpace()
        << QStringLiteral("transfer characteristics 5 are not converted");
}

void TestAvifDecoder::decode_declaredColorSpaces_areConvertedOrWarnedAbout()
{
    // What the file declares is taken as is: converted from when Qt knows
    // it, else shown unconverted with a warning (the image information).
    QFETCH(int, primaries);
    QFETCH(int, transfer);
    QFETCH(QColorSpace, declared);
    QFETCH(QString, warning);
    QByteArray avif = ReadTestImage(QStringLiteral("avif/cicp-display-p3.avif"));
    const qsizetype nclx = avif.indexOf("nclx");
    QVERIFY(nclx > 0);
    avif[nclx + 4] = static_cast<char>(primaries >> 8);
    avif[nclx + 5] = static_cast<char>(primaries & 0xFF);
    avif[nclx + 6] = static_cast<char>(transfer >> 8);
    avif[nclx + 7] = static_cast<char>(transfer & 0xFF);
    DecodeError error;
    const std::optional<DecodedImage> decoded = AvifDecoder().Decode(avif, Options(), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->declared_color_space, declared);
    QCOMPARE(decoded->warnings, warning.isEmpty() ? QStringList() : QStringList{warning});
}

void TestAvifDecoder::readInfo_animation_reportsTheFrameCount()
{
    DecodeError error;
    const std::optional<ImageInfo> info =
        AvifDecoder().ReadInfo(ReadTestImage(QStringLiteral("avif/sequence.avif")), &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(info->size, QSize(64, 48));
    QCOMPARE(info->frame_count, 2);
}

void TestAvifDecoder::readInfo_notAvif_failsAsCorrupt()
{
    DecodeError error;
    QVERIFY(!AvifDecoder().ReadInfo(QByteArrayView("not an avif file"), &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
}

void TestAvifDecoder::decode_moreThanThePixelLimit_isRefused()
{
    DecodeError error;
    const DecodeOptions options{64 * 48 - 1, std::nullopt, 1};
    QVERIFY(!AvifDecoder()
                 .Decode(ReadTestImage(QStringLiteral("avif/lossless.avif")), options, &error)
                 .has_value());
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

void TestAvifDecoder::decode_severalThreads_givesTheSameImage_data()
{
    QTest::addColumn<QString>("file");
    QTest::newRow("avif/8bit-420.avif") << QStringLiteral("avif/8bit-420.avif");
    QTest::newRow("avif/10bit.avif") << QStringLiteral("avif/10bit.avif");
    QTest::newRow("avif/alpha.avif") << QStringLiteral("avif/alpha.avif");
}

void TestAvifDecoder::decode_severalThreads_givesTheSameImage()
{
    // A page of the preview mode decodes with several threads
    // (docs/milestones/M8-cache-and-timing.md, 解碼器的執行緒): the same image.
    QFETCH(QString, file);
    const QByteArray data = ReadTestImage(file);
    DecodeOptions threaded = Options();
    threaded.threads = 4;
    DecodeError error;
    const std::optional<DecodedImage> one = AvifDecoder().Decode(data, Options(), &error);
    QVERIFY(one.has_value());
    const std::optional<DecodedImage> four = AvifDecoder().Decode(data, threaded, &error);
    QVERIFY(four.has_value());
    QCOMPARE(four->image, one->image);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestAvifDecoder)
#include "test_AvifDecoder.moc"
