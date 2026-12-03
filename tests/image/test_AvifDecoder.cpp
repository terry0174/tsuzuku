#include <QColorSpace>
#include <QImageReader>
#include <QMap>
#include <QTest>
#include <QtEndian>

#include "DecoderTestSupport.h"
#include "image/decoders/AvifDecoder.h"

namespace tsuzuku {

namespace {

DecodeOptions Options()
{
    return DecodeOptions{100'000'000, std::nullopt, 1};
}

QByteArray BigEndian(quint32 value)
{
    const auto big = qToBigEndian(value);
    return QByteArray(reinterpret_cast<const char*>(&big), 4);
}

QByteArray Box(const char* type, const QByteArray& payload)
{
    return BigEndian(quint32(8 + payload.size())) + QByteArray(type, 4) + payload;
}

// The boxes in the payload of box (from offset 8), by type.
QMap<QByteArray, QByteArray> BoxesIn(const QByteArray& box)
{
    QMap<QByteArray, QByteArray> boxes;
    for (qsizetype at = 8; at + 8 <= box.size();) {
        const auto size = qsizetype(qFromBigEndian<quint32>(box.constData() + at));
        boxes.insert(box.mid(at + 4, 4), box.mid(at, size));
        at += size;
    }
    return boxes;
}

// mdhd with the track's length set to units (of its timescale).
QByteArray WithLength(QByteArray mdhd, quint64 units)
{
    // After the size, the type, the version and the flags: version 1 has
    // 64-bit creation and modification times, a timescale and a 64-bit
    // length; version 0 has them in 32 bits.
    if (mdhd.at(8) == 1) {
        const quint64 big = qToBigEndian(units);
        mdhd.replace(32, 8, QByteArray(reinterpret_cast<const char*>(&big), 8));
    } else {
        mdhd.replace(24, 4, BigEndian(quint32(units)));
    }
    return mdhd;
}

// avif/sequence.avif with count frames, each its first (a key frame), shown
// for 1, 2 or 3 units of time (thirtieths of a second), each with an entry of
// its own in the table of times; the track as long as they are together.
// The track goes to the end of the file, a free box in its place, so that
// the offsets of the data stay.
QByteArray Sequence(int count)
{
    const QByteArray file = ReadTestImage(QStringLiteral("avif/sequence.avif"));
    const QByteArray moov = BoxesIn("________" + file).value("moov");
    const auto moov_boxes = BoxesIn(moov);
    const auto trak_boxes = BoxesIn(moov_boxes.value("trak"));
    const auto mdia_boxes = BoxesIn(trak_boxes.value("mdia"));
    const auto minf_boxes = BoxesIn(mdia_boxes.value("minf"));
    const auto stbl_boxes = BoxesIn(minf_boxes.value("stbl"));
    // The first frame's size (stsz: version and flags, the size of all if
    // they are one, the count, the sizes) and offset (stco: version and
    // flags, the count, the offsets).
    const quint32 size = qFromBigEndian<quint32>(stbl_boxes.value("stsz").constData() + 20);
    const quint32 offset = qFromBigEndian<quint32>(stbl_boxes.value("stco").constData() + 16);
    QByteArray times = BigEndian(0) + BigEndian(quint32(count));
    QByteArray sizes = BigEndian(0) + BigEndian(0) + BigEndian(quint32(count));
    QByteArray offsets = BigEndian(0) + BigEndian(quint32(count));
    quint64 length = 0;
    for (int i = 0; i < count; ++i) {
        times += BigEndian(1) + BigEndian(quint32(1 + i % 3));
        sizes += BigEndian(size);
        offsets += BigEndian(offset);
        length += 1 + i % 3;
    }
    // Each frame a chunk of its own: one entry, first chunk 1, 1 sample, description 1.
    const QByteArray chunks =
        BigEndian(0) + BigEndian(1) + BigEndian(1) + BigEndian(1) + BigEndian(1);
    const QByteArray stbl =
        Box("stbl", stbl_boxes.value("stsd") + Box("stts", times) + Box("stsc", chunks) +
                        Box("stsz", sizes) + Box("stco", offsets));
    const QByteArray minf = Box("minf", minf_boxes.value("vmhd") + minf_boxes.value("dinf") + stbl);
    const QByteArray mdia =
        Box("mdia", WithLength(mdia_boxes.value("mdhd"), length) + mdia_boxes.value("hdlr") + minf);
    const QByteArray track =
        Box("moov", moov_boxes.value("mvhd") + Box("trak", trak_boxes.value("tkhd") + mdia));
    const qsizetype at = file.indexOf(moov);
    return file.left(at) + Box("free", QByteArray(moov.size() - 8, '\0')) +
           file.mid(at + moov.size()) + track;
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
    void decode_sequence_givesTheLoopLengthNotTheFrameTimes_data();
    void decode_sequence_givesTheLoopLengthNotTheFrameTimes();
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

void TestAvifDecoder::decode_sequence_givesTheLoopLengthNotTheFrameTimes_data()
{
    // libavif works a frame's time out from the table of times, adding up
    // those before it: Decode() leaves the times to the frames (OpenFrames())
    // and gives the track's length (docs/milestones/M24-core-fixes.md).
    QTest::addColumn<int>("frames");
    QTest::addColumn<int>("loop_ms");
    QTest::newRow("3 frames") << 3 << 200;         // 6 thirtieths of a second
    QTest::newRow("513 frames") << 513 << 34'200;  // 1,026
}

void TestAvifDecoder::decode_sequence_givesTheLoopLengthNotTheFrameTimes()
{
    QFETCH(int, frames);
    QFETCH(int, loop_ms);
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        AvifDecoder().Decode(Sequence(frames), Options(), &error);
    QVERIFY2(decoded, qPrintable(error.message));
    QCOMPARE(decoded->frame_count, frames);
    QVERIFY(decoded->delays_ms.isEmpty());
    QCOMPARE(decoded->loop_ms, loop_ms);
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
