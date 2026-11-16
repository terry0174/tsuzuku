#include <QImage>
#include <QTest>

#include "image/Orientation.h"

namespace tsuzuku {

namespace {

// A 3 x 2 image whose pixels are the letters A to F:
//   A B C
//   D E F
QImage Letters()
{
    QImage image(3, 2, QImage::Format_RGB32);
    for (int i = 0; i < 6; ++i) {
        image.setPixel(i % 3, i / 3, qRgb('A' + i, 0, 0));
    }
    return image;
}

// The image as rows of letters, e.g. "DA/EB/FC".
QString Rows(const QImage& image)
{
    QStringList rows;
    for (int y = 0; y < image.height(); ++y) {
        QString row;
        for (int x = 0; x < image.width(); ++x) {
            row += QChar(qRed(image.pixel(x, y)));
        }
        rows << row;
    }
    return rows.join(u'/');
}

// TIFF-structured EXIF data (as in a JPEG APP1 segment after "Exif\0\0") with
// one IFD of entries {tag, type, count, value}.
struct Entry {
    quint16 tag;
    quint16 type;
    quint32 count;
    quint32 value;
};

QByteArray Exif(bool big_endian, const QList<Entry>& entries, quint32 ifd_offset = 8)
{
    QByteArray bytes;
    const auto put16 = [&bytes, big_endian](quint16 v) {
        if (big_endian) {
            bytes.append(char(v >> 8)).append(char(v & 0xFF));
        } else {
            bytes.append(char(v & 0xFF)).append(char(v >> 8));
        }
    };
    const auto put32 = [&bytes, big_endian](quint32 v) {
        for (int i = 0; i < 4; ++i) {
            const int shift = big_endian ? 24 - 8 * i : 8 * i;
            bytes.append(char((v >> shift) & 0xFF));
        }
    };
    bytes.append(big_endian ? "MM" : "II");
    put16(42);
    put32(ifd_offset);
    put16(static_cast<quint16>(entries.size()));
    for (const Entry& entry : entries) {
        put16(entry.tag);
        put16(entry.type);
        put32(entry.count);
        if (entry.type == 3 && entry.count == 1) {
            // A SHORT sits in the first two bytes of the value field.
            put16(static_cast<quint16>(entry.value));
            put16(0);
        } else {
            put32(entry.value);
        }
    }
    put32(0);  // no next IFD
    return bytes;
}

constexpr quint16 kOrientationTag = 0x0112;
constexpr quint16 kShort = 3;

}  // namespace

class TestOrientation : public QObject {
    Q_OBJECT

private slots:
    void applyOrientation_eachExifValue_turnsTheImageUpright_data();
    void applyOrientation_eachExifValue_turnsTheImageUpright();
    void orientedSize_quarterTurns_swapWidthAndHeight();
    void readExifOrientation_validData_findsTheValue_data();
    void readExifOrientation_validData_findsTheValue();
    void readExifOrientation_badData_findsNothing_data();
    void readExifOrientation_badData_findsNothing();
};

void TestOrientation::applyOrientation_eachExifValue_turnsTheImageUpright_data()
{
    // What a viewer shows for each EXIF value (EXIF 2.3, tag 0x0112).
    QTest::addColumn<int>("value");
    QTest::addColumn<QString>("shown");
    QTest::newRow("1 normal") << 1 << QStringLiteral("ABC/DEF");
    QTest::newRow("2 mirrored") << 2 << QStringLiteral("CBA/FED");
    QTest::newRow("3 rotated 180") << 3 << QStringLiteral("FED/CBA");
    QTest::newRow("4 flipped") << 4 << QStringLiteral("DEF/ABC");
    QTest::newRow("5 transposed") << 5 << QStringLiteral("AD/BE/CF");
    QTest::newRow("6 rotated 90 clockwise") << 6 << QStringLiteral("DA/EB/FC");
    QTest::newRow("7 transversed") << 7 << QStringLiteral("FC/EB/DA");
    QTest::newRow("8 rotated 270 clockwise") << 8 << QStringLiteral("CF/BE/AD");
}

void TestOrientation::applyOrientation_eachExifValue_turnsTheImageUpright()
{
    QFETCH(int, value);
    QFETCH(QString, shown);
    const QImage result = ApplyOrientation(Letters(), static_cast<Orientation>(value));
    QCOMPARE(Rows(result), shown);
    QCOMPARE(result.format(), QImage::Format_RGB32);
}

void TestOrientation::orientedSize_quarterTurns_swapWidthAndHeight()
{
    const QSize size(30, 20);
    for (const int value : {1, 2, 3, 4}) {
        QCOMPARE(OrientedSize(size, static_cast<Orientation>(value)), size);
    }
    for (const int value : {5, 6, 7, 8}) {
        QCOMPARE(OrientedSize(size, static_cast<Orientation>(value)), QSize(20, 30));
    }
}

void TestOrientation::readExifOrientation_validData_findsTheValue_data()
{
    QTest::addColumn<QByteArray>("exif");
    QTest::addColumn<int>("value");
    for (int value = 1; value <= 8; ++value) {
        QTest::newRow(qPrintable(QStringLiteral("little endian %1").arg(value)))
            << Exif(false, {{kOrientationTag, kShort, 1, quint32(value)}}) << value;
    }
    QTest::newRow("big endian") << Exif(true, {{kOrientationTag, kShort, 1, 6}}) << 6;
    QTest::newRow("among other tags")
        << Exif(false, {{0x010F, 2, 6, 100}, {kOrientationTag, kShort, 1, 8}, {0x0131, 2, 4, 0}})
        << 8;
}

void TestOrientation::readExifOrientation_validData_findsTheValue()
{
    QFETCH(QByteArray, exif);
    QFETCH(int, value);
    const std::optional<Orientation> orientation = ReadExifOrientation(exif);
    QVERIFY(orientation.has_value());
    QCOMPARE(static_cast<int>(*orientation), value);
}

void TestOrientation::readExifOrientation_badData_findsNothing_data()
{
    // Untrusted data: anything odd is ignored, never read out of bounds.
    QTest::addColumn<QByteArray>("exif");
    QTest::newRow("empty") << QByteArray();
    QTest::newRow("no orientation tag") << Exif(false, {{0x010F, 2, 6, 100}});
    QTest::newRow("value 0") << Exif(false, {{kOrientationTag, kShort, 1, 0}});
    QTest::newRow("value 9") << Exif(false, {{kOrientationTag, kShort, 1, 9}});
    QTest::newRow("wrong type") << Exif(false, {{kOrientationTag, 4, 1, 6}});
    QTest::newRow("not tiff") << QByteArray("XX*\x00\x08\x00\x00\x00", 8);
    QTest::newRow("ifd beyond the end")
        << Exif(false, {{kOrientationTag, kShort, 1, 6}}, 0xFFFFFFF0u);
    QByteArray cut = Exif(false, {{kOrientationTag, kShort, 1, 6}});
    cut.chop(10);
    QTest::newRow("entry cut short") << cut;
    QByteArray many = Exif(false, {{kOrientationTag, kShort, 1, 6}});
    many[8] = '\xFF';  // 65535 entries in a few bytes
    many[9] = '\xFF';
    QTest::newRow("too many entries") << many;
}

void TestOrientation::readExifOrientation_badData_findsNothing()
{
    QFETCH(QByteArray, exif);
    QVERIFY(!ReadExifOrientation(exif).has_value());
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestOrientation)
#include "test_Orientation.moc"
