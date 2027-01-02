#include <QColorSpace>
#include <QFile>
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

// The table of times of Sequence(): how many of the first frames have an
// entry of their own (more than 0; -1: all), and entries of no frames, of 7
// units each, before and after those.
struct TimeTable {
    int timed = -1;
    int empty_before = 0;
    int empty_after = 0;
};

// How long each frame of Sequence(count, table) is shown, in units: 1, 2 or
// 3 by its entry; past the entries, the last entry's.
QList<int> FrameUnits(int count, const TimeTable& table)
{
    const int timed = table.timed < 0 ? count : table.timed;
    QList<int> units;
    for (int i = 0; i < count; ++i) {
        if (i < timed) {
            units << 1 + i % 3;
        } else {
            units << (table.empty_after > 0 ? 7 : 1 + (timed - 1) % 3);
        }
    }
    return units;
}

// avif/sequence.avif with count frames, each its first (a key frame), shown
// for 1, 2 or 3 units of time (thirtieths of a second), each with an entry of
// its own in the table of times (or as table says); the track as long as
// they are together. The track goes to the end of the file, a free box in its
// place, so that the offsets of the data stay.
QByteArray Sequence(int count, const TimeTable& table = {})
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
    const int timed = table.timed < 0 ? count : table.timed;
    QByteArray entries;
    const auto add_entry = [&entries](quint32 frames, quint32 units) {
        entries += BigEndian(frames) + BigEndian(units);
    };
    for (int i = 0; i < table.empty_before; ++i) {
        add_entry(0, 7);
    }
    for (int i = 0; i < timed; ++i) {
        add_entry(1, quint32(1 + i % 3));
    }
    for (int i = 0; i < table.empty_after; ++i) {
        add_entry(0, 7);
    }
    const QByteArray times = BigEndian(0) + BigEndian(quint32(entries.size() / 8)) + entries;
    QByteArray sizes = BigEndian(0) + BigEndian(0) + BigEndian(quint32(count));
    QByteArray offsets = BigEndian(0) + BigEndian(quint32(count));
    for (int i = 0; i < count; ++i) {
        sizes += BigEndian(size);
        offsets += BigEndian(offset);
    }
    quint64 length = 0;
    for (const int units : FrameUnits(count, table)) {
        length += units;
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

QByteArray BigEndian16(quint16 value)
{
    const auto big = qToBigEndian(value);
    return QByteArray(reinterpret_cast<const char*>(&big), 2);
}

// An AVIF of nothing but the property associations of items 1 to count,
// none associated with any property: ftyp, and a meta of hdlr, an empty ipco
// and the ipma.
QByteArray ItemsOnly(int count)
{
    const QByteArray ftyp = Box("ftyp", QByteArray("avif") + BigEndian(0) + "avifmif1");
    const QByteArray hdlr =
        Box("hdlr", BigEndian(0) + BigEndian(0) + "pict" + QByteArray(12, '\0') + '\0');
    QByteArray ipma = BigEndian(0x01000000) + BigEndian(quint32(count));  // version 1: 32-bit IDs
    for (int id = 1; id <= count; ++id) {
        ipma += BigEndian(quint32(id)) + '\0';
    }
    const QByteArray iprp = Box("iprp", Box("ipco", QByteArray()) + Box("ipma", ipma));
    return ftyp + Box("meta", BigEndian(0) + hdlr + iprp);
}

// A grid of two tiles, columns x rows (2 x 1 or 1 x 2), each the image of
// tests/avif/tile-128x96.avif said to be tile_width x tile_height (ispe), the
// grid width x height. A grid's tiles are at least 64 x 64 (MIAF): the test
// set's images (64 x 48) cannot be tiles.
QByteArray GridOf(int columns, int rows, quint32 tile_width, quint32 tile_height, quint32 width,
                  quint32 height)
{
    QFile source(QStringLiteral(TSUZUKU_SOURCE_DIR "/tests/avif/tile-128x96.avif"));
    if (!source.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QByteArray file = source.readAll();
    const auto top = BoxesIn("________" + file);
    const auto meta = BoxesIn(top.value("meta").mid(4));  // after its version and flags
    const auto ipco = BoxesIn(BoxesIn(meta.value("iprp")).value("ipco"));
    const QByteArray image = top.value("mdat").mid(8);  // the image's only data
    // version, flags, rows - 1, columns - 1, width, height
    const QByteArray grid = QByteArray("\x00\x00", 2) + char(rows - 1) + char(columns - 1) +
                            BigEndian16(quint16(width)) + BigEndian16(quint16(height));
    // Properties: 1 av1C, 2 a tile's size, 3 the grid's.
    const QByteArray properties =
        Box("ipco", ipco.value("av1C") +
                        Box("ispe", BigEndian(0) + BigEndian(tile_width) + BigEndian(tile_height)) +
                        Box("ispe", BigEndian(0) + BigEndian(width) + BigEndian(height)));
    // Each item's associations, the top bit marking the essential ones.
    const QByteArray ipma =
        Box("ipma", BigEndian(0) + BigEndian(3) + BigEndian16(1) + QByteArray("\x02\x81\x02", 3) +
                        BigEndian16(2) + QByteArray("\x02\x81\x02", 3) + BigEndian16(3) +
                        QByteArray("\x01\x03", 2));
    const auto infe = [](quint16 id, const char* type) {
        return Box("infe", BigEndian(0x02000000) + BigEndian16(id) + BigEndian16(0) +
                               QByteArray(type, 4) + QByteArray(1, '\0'));
    };
    const QByteArray iinf = Box("iinf", BigEndian(0) + BigEndian16(3) + infe(1, "av01") +
                                            infe(2, "av01") + infe(3, "grid"));
    const QByteArray iref = Box(
        "iref", BigEndian(0) +
                    Box("dimg", BigEndian16(3) + BigEndian16(2) + BigEndian16(1) + BigEndian16(2)));
    // Both tiles the same data; the grid's after it. 32-bit offsets and lengths.
    const auto iloc = [&](quint32 data_at) {
        QByteArray items = BigEndian16(3);
        for (const quint16 id : {quint16(1), quint16(2)}) {
            items += BigEndian16(id) + BigEndian16(0) + BigEndian16(1) + BigEndian(data_at) +
                     BigEndian(quint32(image.size()));
        }
        items += BigEndian16(3) + BigEndian16(0) + BigEndian16(1) +
                 BigEndian(data_at + quint32(image.size())) + BigEndian(quint32(grid.size()));
        return Box("iloc", BigEndian(0) + QByteArray("\x44\x00", 2) + items);
    };
    const auto meta_box = [&](quint32 data_at) {
        return Box("meta", BigEndian(0) + meta.value("hdlr") +
                               Box("pitm", BigEndian(0) + BigEndian16(3)) + iloc(data_at) + iinf +
                               iref + Box("iprp", properties + ipma));
    };
    const QByteArray ftyp = top.value("ftyp");
    const auto data_at = quint32(ftyp.size() + meta_box(0).size() + 8);
    return ftyp + meta_box(data_at) + Box("mdat", image + grid);
}

// A grid of 2 x 1 tiles (above), twice as wide as a tile.
QByteArray Grid(quint32 tile_width, quint32 tile_height)
{
    return GridOf(2, 1, tile_width, tile_height, 2 * tile_width, tile_height);
}

// An AVIF of nothing but the locations of items, each with as many extents
// as counts says; length_size 0 or 4 (bytes), offsets of no bytes.
QByteArray ExtentsOnly(const QList<int>& counts, int length_size)
{
    const QByteArray ftyp = Box("ftyp", QByteArray("avif") + BigEndian(0) + "avifmif1");
    const QByteArray hdlr =
        Box("hdlr", BigEndian(0) + BigEndian(0) + "pict" + QByteArray(12, '\0') + '\0');
    // version 0; offset_size 0, length_size; base_offset_size 0, reserved
    QByteArray iloc = BigEndian(0) + char(length_size) + '\0' + BigEndian16(quint16(counts.size()));
    for (qsizetype item = 0; item < counts.size(); ++item) {
        iloc +=
            BigEndian16(quint16(item + 1)) + BigEndian16(0) + BigEndian16(quint16(counts[item]));
        iloc += QByteArray(qsizetype(counts[item]) * length_size, '\0');
    }
    return ftyp + Box("meta", BigEndian(0) + hdlr + Box("iloc", iloc));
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
    void openFrames_tableOfTimes_givesEachFramesTime_data();
    void openFrames_tableOfTimes_givesEachFramesTime();
    void decode_moreThanThePixelLimit_isRefused();
    void readInfo_moreItemsThanTheLimit_isUnsupported_data();
    void readInfo_moreItemsThanTheLimit_isUnsupported();
    void decode_gridOfTiles_isDecoded();
    void decode_gridTileLargerThanDeclared_isRefused();
    void decode_gridTileLargerThanTheGrid_isRefused();
    void decode_dataLargerThanDeclared_isRefused();
    void readInfo_extentsOverTheLimit_isUnsupported_data();
    void readInfo_extentsOverTheLimit_isUnsupported();
    void readInfo_edgeLongerThan32768_isRead();
    void readInfo_morePixelsThanLibavifDecodes_isUnsupported();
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

void TestAvifDecoder::openFrames_tableOfTimes_givesEachFramesTime_data()
{
    // Each frame's time as the table of times says, frame after frame and
    // again after going back to the first, also with entries of no frames and
    // frames past the entries: libavif finds them from where the last one was
    // (vcpkg-ports/libavif, docs/milestones/M24-core-fixes.md).
    QTest::addColumn<int>("timed");
    QTest::addColumn<int>("empty_before");
    QTest::addColumn<int>("empty_after");
    QTest::newRow("an entry a frame") << -1 << 0 << 0;
    QTest::newRow("entries of no frames before and after") << -1 << 1000 << 3;
    QTest::newRow("frames past the entries") << 4 << 0 << 0;
    QTest::newRow("past them, an entry of no frames last") << 4 << 2 << 2;
}

void TestAvifDecoder::openFrames_tableOfTimes_givesEachFramesTime()
{
    QFETCH(int, timed);
    QFETCH(int, empty_before);
    QFETCH(int, empty_after);
    const TimeTable table{timed, empty_before, empty_after};
    constexpr int kFrames = 6;
    QList<int> expected;
    for (const int units : FrameUnits(kFrames, table)) {
        expected << qRound(units * 1000.0 / 30.0);
    }
    // The frames read from the file as they go: it stays.
    const QByteArray file = Sequence(kFrames, table);
    DecodeError error;
    const std::unique_ptr<FrameReader> frames = AvifDecoder().OpenFrames(file, Options(), &error);
    QVERIFY2(frames, qPrintable(error.message));
    for (int pass = 0; pass < 2; ++pass) {
        QList<int> delays;
        while (const std::optional<DecodedFrame> frame = frames->Next(&error)) {
            delays << frame->delay_ms;
        }
        QVERIFY2(error.message.isEmpty(),
                 qPrintable(QStringLiteral("pass %1, frame %2: %3")
                                .arg(QString::number(pass), QString::number(delays.size()),
                                     error.message)));
        QCOMPARE(delays, expected);
        QVERIFY2(frames->Rewind(&error), qPrintable(error.message));
    }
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

void TestAvifDecoder::readInfo_moreItemsThanTheLimit_isUnsupported_data()
{
    // Finding an item goes through all those before it: the time to read the
    // boxes grew with the square of their count (docs/milestones/
    // M31-bug-fixes.md, vcpkg-ports/libavif).
    QTest::addColumn<int>("count");
    QTest::addColumn<bool>("unsupported");
    QTest::newRow("at the limit") << 8192 << false;  // no image: corrupt
    QTest::newRow("one more") << 8193 << true;
}

void TestAvifDecoder::readInfo_moreItemsThanTheLimit_isUnsupported()
{
    QFETCH(int, count);
    QFETCH(bool, unsupported);
    DecodeError error;
    QVERIFY(!AvifDecoder().ReadInfo(ItemsOnly(count), &error).has_value());
    QCOMPARE(error.reason == LoadError::Reason::UnsupportedFormat, unsupported);
}

void TestAvifDecoder::decode_gridOfTiles_isDecoded()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        AvifDecoder().Decode(Grid(128, 96), Options(), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), QSize(256, 96));
}

void TestAvifDecoder::decode_gridTileLargerThanDeclared_isRefused()
{
    // Each tile decoded at most as large as it says, instead of whatever its
    // data is (then scaled to it) (docs/milestones/M31-bug-fixes.md,
    // vcpkg-ports/libavif).
    DecodeError error;
    QVERIFY(!AvifDecoder().Decode(Grid(64, 64), Options(), &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
}

void TestAvifDecoder::decode_gridTileLargerThanTheGrid_isRefused()
{
    // A grid's tile no larger than the grid, its edges rounded up to a
    // multiple of 64 (docs/milestones/M33.5-bug-fixes.md,
    // vcpkg-ports/libavif): one column of 128 x 96 tiles, the grid 64 wide.
    DecodeError error;
    QVERIFY(!AvifDecoder().Decode(GridOf(1, 2, 128, 96, 64, 160), Options(), &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
    // As wide as the tiles: decoded.
    const std::optional<DecodedImage> decoded =
        AvifDecoder().Decode(GridOf(1, 2, 128, 96, 128, 160), Options(), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), QSize(128, 160));
}

void TestAvifDecoder::decode_dataLargerThanDeclared_isRefused()
{
    // An image decoded at most as large as the size the file says, which it
    // would be scaled to (docs/milestones/M33.5-bug-fixes.md; in M31 only
    // over the pixel limit): avif/8bit.avif (64 x 48) said to be 32 x 24.
    QByteArray file = ReadTestImage(QStringLiteral("avif/8bit.avif"));
    const qsizetype ispe = file.indexOf("ispe");
    QVERIFY(ispe > 0);
    file.replace(ispe + 8, 8, BigEndian(32) + BigEndian(24));  // after its version and flags
    DecodeError error;
    QVERIFY(!AvifDecoder().Decode(file, DecodeOptions{32 * 24, std::nullopt, 1}, &error));
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
    // Under a limit as large as the data, too.
    QVERIFY(!AvifDecoder().Decode(file, DecodeOptions{64 * 48, std::nullopt, 1}, &error));
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
}

void TestAvifDecoder::readInfo_extentsOverTheLimit_isUnsupported_data()
{
    // At most one extent of no bytes for an item, and at most 65536 extents
    // in all (docs/milestones/M33.5-bug-fixes.md, vcpkg-ports/libavif).
    QTest::addColumn<QList<int>>("counts");
    QTest::addColumn<int>("length_size");
    QTest::addColumn<bool>("unsupported");
    QTest::newRow("one of no bytes") << QList<int>{1} << 0 << false;  // no image: corrupt
    QTest::newRow("two of no bytes") << QList<int>{2} << 0 << true;
    QTest::newRow("65535 of no bytes") << QList<int>{65535} << 0 << true;
    QTest::newRow("65536 in all") << QList<int>{32768, 32768} << 4 << false;
    QTest::newRow("65537 in all") << QList<int>{32768, 32769} << 4 << true;
}

void TestAvifDecoder::readInfo_extentsOverTheLimit_isUnsupported()
{
    QFETCH(QList<int>, counts);
    QFETCH(int, length_size);
    QFETCH(bool, unsupported);
    DecodeError error;
    QVERIFY(!AvifDecoder().ReadInfo(ExtentsOnly(counts, length_size), &error).has_value());
    QCOMPARE(error.reason == LoadError::Reason::UnsupportedFormat, unsupported);
}

void TestAvifDecoder::readInfo_edgeLongerThan32768_isRead()
{
    // A long strip (avif/8bit.avif said to be 64 x 40000): libavif's limit
    // of the edges is not applied, only that of the pixels (M31.5, IMD-06:
    // said to be damaged).
    QByteArray file = ReadTestImage(QStringLiteral("avif/8bit.avif"));
    const qsizetype ispe = file.indexOf("ispe");
    QVERIFY(ispe > 0);
    file.replace(ispe + 8, 8, BigEndian(64) + BigEndian(40000));  // after its version and flags
    DecodeError error;
    const std::optional<ImageInfo> info = AvifDecoder().ReadInfo(file, &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(info->size, QSize(64, 40000));
}

void TestAvifDecoder::readInfo_morePixelsThanLibavifDecodes_isUnsupported()
{
    // More pixels than libavif decodes (16384 x 16384), whatever the pixel
    // limit: not supported, saying how many it decodes (M31.5, IMD-06,
    // 待確認問題 9 的 (4)).
    QByteArray file = ReadTestImage(QStringLiteral("avif/8bit.avif"));
    const qsizetype ispe = file.indexOf("ispe");
    QVERIFY(ispe > 0);
    file.replace(ispe + 8, 8, BigEndian(20000) + BigEndian(20000));
    DecodeError error;
    QVERIFY(!AvifDecoder().ReadInfo(file, &error));
    QCOMPARE(error.reason, LoadError::Reason::UnsupportedFormat);
    QVERIFY2(error.message.contains(QStringLiteral("268435456")), qPrintable(error.message));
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
