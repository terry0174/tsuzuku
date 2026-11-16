#include <QTest>

#include "image/FormatSniffer.h"

namespace tsuzuku {

namespace {

// An ISO base media file (AVIF, HEIC, MP4) starting with an ftyp box.
QByteArray Ftyp(const char* major, const QList<const char*>& compatible)
{
    const int size = 16 + 4 * static_cast<int>(compatible.size());
    QByteArray box;
    box.append(char(0)).append(char(0)).append(char(0)).append(char(size));
    box.append("ftyp").append(major, 4).append(QByteArray(4, '\0'));
    for (const char* brand : compatible) {
        box.append(brand, 4);
    }
    return box + QByteArray(32, '\x11');  // the next box
}

// A BMP file header followed by the size of the DIB header.
QByteArray Bmp(quint32 dib_size)
{
    QByteArray bytes("BM");
    bytes.append(QByteArray(12, '\0'));
    for (int i = 0; i < 4; ++i) {
        bytes.append(char((dib_size >> (8 * i)) & 0xFF));
    }
    return bytes + QByteArray(40, '\0');
}

}  // namespace

class TestFormatSniffer : public QObject {
    Q_OBJECT

private slots:
    void sniffFormat_header_findsTheFormat_data();
    void sniffFormat_header_findsTheFormat();
    void formatName_everyFormat_isReadable();
    void matchesExtension_formatAndExtension_followsTheUsualNames_data();
    void matchesExtension_formatAndExtension_followsTheUsualNames();
};

void TestFormatSniffer::sniffFormat_header_findsTheFormat_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<ImageFormat>("format");

    QTest::newRow("jpeg") << QByteArray("\xFF\xD8\xFF\xE0\x00\x10JFIF", 10) << ImageFormat::Jpeg;
    QTest::newRow("png") << QByteArray("\x89PNG\r\n\x1A\n\x00\x00\x00\x0DIHDR", 16)
                         << ImageFormat::Png;
    QTest::newRow("gif87a") << QByteArray("GIF87a\x10\x00") << ImageFormat::Gif;
    QTest::newRow("gif89a") << QByteArray("GIF89a\x10\x00") << ImageFormat::Gif;
    QTest::newRow("webp") << QByteArray("RIFF\x24\x00\x00\x00WEBPVP8 ", 16) << ImageFormat::WebP;
    QTest::newRow("avif") << Ftyp("avif", {"mif1", "miaf"}) << ImageFormat::Avif;
    QTest::newRow("avif sequence") << Ftyp("avis", {"msf1"}) << ImageFormat::Avif;
    QTest::newRow("avif in compatible brands")
        << Ftyp("mif1", {"avif", "miaf"}) << ImageFormat::Avif;
    QTest::newRow("jxl codestream") << QByteArray("\xFF\x0A\x00\x00", 4) << ImageFormat::JpegXl;
    QTest::newRow("jxl container")
        << QByteArray("\x00\x00\x00\x0CJXL \x0D\x0A\x87\x0A\x00\x00", 14) << ImageFormat::JpegXl;
    QTest::newRow("tiff little endian")
        << QByteArray("II*\x00\x08\x00\x00\x00", 8) << ImageFormat::Tiff;
    QTest::newRow("tiff big endian")
        << QByteArray("MM\x00*\x00\x00\x00\x08", 8) << ImageFormat::Tiff;
    QTest::newRow("bigtiff") << QByteArray("II+\x00\x08\x00\x00\x00", 8) << ImageFormat::Tiff;
    QTest::newRow("bmp") << Bmp(40) << ImageFormat::Bmp;
    QTest::newRow("bmp v5") << Bmp(124) << ImageFormat::Bmp;
    QTest::newRow("heic") << Ftyp("heic", {"mif1", "heic"}) << ImageFormat::Heif;
    QTest::newRow("heif") << Ftyp("mif1", {"heic"}) << ImageFormat::Heif;
    // Box size 0: the box runs to the end of the file; 1: a 64-bit size follows.
    QTest::newRow("avif, ftyp to the end of the file") << QByteArray(
                                                              "\x00\x00\x00\x00"
                                                              "ftypmif1\x00\x00\x00\x00"
                                                              "mif1avif",
                                                              24)
                                                       << ImageFormat::Avif;
    QTest::newRow("avif, ftyp with a 64-bit size") << QByteArray(
                                                          "\x00\x00\x00\x01"
                                                          "ftyp\x00\x00\x00\x00\x00\x00\x00\x20"
                                                          "mif1\x00\x00\x00\x00"
                                                          "mif1avif",
                                                          32) +
                                                          QByteArray(32, '\x11')
                                                   << ImageFormat::Avif;
    QTest::newRow("heic, ftyp to the end of the file")
        << QByteArray(
               "\x00\x00\x00\x00"
               "ftypmif1\x00\x00\x00\x00"
               "mif1heic",
               24) +
               QByteArray(1 << 20, '\x11')  // a long file: only the first brands are read
        << ImageFormat::Heif;

    // Not images, or not enough of one.
    QTest::newRow("empty") << QByteArray() << ImageFormat::Unknown;
    QTest::newRow("jpeg cut short") << QByteArray("\xFF\xD8", 2) << ImageFormat::Unknown;
    QTest::newRow("png cut short") << QByteArray("\x89PNG", 4) << ImageFormat::Unknown;
    QTest::newRow("text") << QByteArray("Hello, world!") << ImageFormat::Unknown;
    QTest::newRow("text starting with BM")
        << QByteArray("BMW sold more cars this year") << ImageFormat::Unknown;
    QTest::newRow("riff wave") << QByteArray("RIFF\x24\x00\x00\x00WAVEfmt ", 16)
                               << ImageFormat::Unknown;
    QTest::newRow("mp4 video") << Ftyp("isom", {"isom", "mp41"}) << ImageFormat::Unknown;
    QTest::newRow("ftyp cut short") << QByteArray(
                                           "\x00\x00\x00\x18"
                                           "ftypav",
                                           10)
                                    << ImageFormat::Unknown;
    QTest::newRow("zip") << QByteArray("PK\x03\x04\x14\x00", 6) << ImageFormat::Unknown;
}

void TestFormatSniffer::sniffFormat_header_findsTheFormat()
{
    QFETCH(QByteArray, bytes);
    QFETCH(ImageFormat, format);
    QCOMPARE(SniffFormat(bytes), format);
}

void TestFormatSniffer::formatName_everyFormat_isReadable()
{
    QCOMPARE(FormatName(ImageFormat::Jpeg), QStringLiteral("JPEG"));
    QCOMPARE(FormatName(ImageFormat::JpegXl), QStringLiteral("JPEG XL"));
    QCOMPARE(FormatName(ImageFormat::WebP), QStringLiteral("WebP"));
    QCOMPARE(FormatName(ImageFormat::Heif), QStringLiteral("HEIC"));
    QCOMPARE(FormatName(ImageFormat::Unknown), QString());
}

void TestFormatSniffer::matchesExtension_formatAndExtension_followsTheUsualNames_data()
{
    QTest::addColumn<ImageFormat>("format");
    QTest::addColumn<QString>("extension");
    QTest::addColumn<bool>("matches");
    QTest::newRow("jpg") << ImageFormat::Jpeg << QStringLiteral("jpg") << true;
    QTest::newRow("JPEG upper case") << ImageFormat::Jpeg << QStringLiteral("JPEG") << true;
    QTest::newRow("jfif") << ImageFormat::Jpeg << QStringLiteral("jfif") << true;
    QTest::newRow("png named jpg") << ImageFormat::Png << QStringLiteral("jpg") << false;
    QTest::newRow("webp named jpg") << ImageFormat::WebP << QStringLiteral("jpg") << false;
    QTest::newRow("tif") << ImageFormat::Tiff << QStringLiteral("tif") << true;
    QTest::newRow("heif") << ImageFormat::Heif << QStringLiteral("heif") << true;
    QTest::newRow("no extension") << ImageFormat::Png << QString() << false;
}

void TestFormatSniffer::matchesExtension_formatAndExtension_followsTheUsualNames()
{
    QFETCH(ImageFormat, format);
    QFETCH(QString, extension);
    QFETCH(bool, matches);
    QCOMPARE(MatchesExtension(format, extension), matches);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestFormatSniffer)
#include "test_FormatSniffer.moc"
