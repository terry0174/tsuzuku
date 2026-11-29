#include <QByteArray>
#include <QFile>
#include <QImage>
#include <QList>
#include <QTest>

#include <algorithm>
#include <cstdlib>
#include <iterator>

#include "MakeIcons.h"

namespace tsuzuku {

namespace {

// A blue square with a white hole and a half-transparent red band across its
// bottom: opaque, half-transparent and transparent pixels.
const QByteArray kSvg = QByteArrayLiteral(
    "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 16 16\">"
    "<rect x=\"1\" y=\"1\" width=\"14\" height=\"14\" fill=\"#3366CC\"/>"
    "<rect x=\"5\" y=\"5\" width=\"6\" height=\"6\" fill=\"#FFFFFF\"/>"
    "<rect x=\"0\" y=\"14\" width=\"16\" height=\"2\" fill=\"#FF0000\" fill-opacity=\"0.5\"/>"
    "</svg>");

constexpr int kDirectorySize = 6;
constexpr int kEntrySize = 16;

quint16 Word(const QByteArray& bytes, qsizetype at)
{
    return static_cast<quint16>(static_cast<quint8>(bytes[at]) |
                                (static_cast<quint8>(bytes[at + 1]) << 8));
}

quint32 Dword(const QByteArray& bytes, qsizetype at)
{
    return Word(bytes, at) | (static_cast<quint32>(Word(bytes, at + 2)) << 16);
}

QList<QImage> RenderEach(const QByteArray& svg)
{
    QList<QImage> images;
    for (const int side : kIcoSizes) {
        images.append(RenderIcon(svg, side));
    }
    return images;
}

// The largest difference of a channel between two images of the same size,
// premultiplied: half-transparent pixels count as much as they show.
int LargestDifference(const QImage& a, const QImage& b)
{
    const QImage first = a.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const QImage second = b.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    int largest = 0;
    for (int y = 0; y < first.height(); ++y) {
        for (int x = 0; x < first.width(); ++x) {
            const QRgb p = first.pixel(x, y);
            const QRgb q = second.pixel(x, y);
            largest =
                std::max({largest, std::abs(qRed(p) - qRed(q)), std::abs(qGreen(p) - qGreen(q)),
                          std::abs(qBlue(p) - qBlue(q)), std::abs(qAlpha(p) - qAlpha(q))});
        }
    }
    return largest;
}

QByteArray ReadSourceFile(const QString& relative)
{
    QFile file(QStringLiteral(TSUZUKU_SOURCE_DIR "/") + relative);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

}  // namespace

class TestMakeIcons : public QObject {
    Q_OBJECT

private slots:
    void renderIcon_svg_isDrawnAtTheSize();
    void renderIcon_notSvg_isNull();
    void makeIco_images_areReadBackAsTheyWere();
    void makeIco_directory_describesEachImage();
    void makeIco_bitmap_masksTheTransparentPixels();
    void makeIco_notSquareOrTooLarge_isRefused();
    void readIco_notAnIcon_isEmpty();
    void programIcon_ico_isMadeFromTheSvg();
};

void TestMakeIcons::renderIcon_svg_isDrawnAtTheSize()
{
    for (const int side : {16, 256}) {
        const QImage image = RenderIcon(kSvg, side);
        QCOMPARE(image.size(), QSize(side, side));
        QCOMPARE(image.format(), QImage::Format_ARGB32);
        QCOMPARE(image.pixel(side / 2, side / 2), qRgba(0xFF, 0xFF, 0xFF, 0xFF));  // the hole
        QCOMPARE(qAlpha(image.pixel(0, 0)), 0);                                    // outside
    }
}

void TestMakeIcons::renderIcon_notSvg_isNull()
{
    QVERIFY(RenderIcon(QByteArrayLiteral("not an svg"), 16).isNull());
}

void TestMakeIcons::makeIco_images_areReadBackAsTheyWere()
{
    const QList<QImage> images = RenderEach(kSvg);
    const QList<QImage> read = ReadIco(MakeIco(images));
    QCOMPARE(read.size(), images.size());
    for (qsizetype i = 0; i < images.size(); ++i) {
        QCOMPARE(read[i].convertToFormat(QImage::Format_ARGB32), images[i]);
    }
}

void TestMakeIcons::makeIco_directory_describesEachImage()
{
    const QList<QImage> images = RenderEach(kSvg);
    const QByteArray ico = MakeIco(images);
    QCOMPARE(Word(ico, 0), quint16{0});  // reserved
    QCOMPARE(Word(ico, 2), quint16{1});  // an icon, not a cursor
    QCOMPARE(Word(ico, 4), static_cast<quint16>(images.size()));
    quint32 next = kDirectorySize + kEntrySize * static_cast<quint32>(images.size());
    for (qsizetype i = 0; i < images.size(); ++i) {
        const qsizetype entry = kDirectorySize + kEntrySize * i;
        const int side = images[i].width();
        // 256 is written as 0: the field is a byte.
        QCOMPARE(static_cast<quint8>(ico[entry]), static_cast<quint8>(side % 256));
        QCOMPARE(static_cast<quint8>(ico[entry + 1]), static_cast<quint8>(side % 256));
        QCOMPARE(static_cast<quint8>(ico[entry + 2]), quint8{0});  // no palette
        QCOMPARE(Word(ico, entry + 4), quint16{1});                // planes
        QCOMPARE(Word(ico, entry + 6), quint16{32});               // bits per pixel
        const quint32 bytes = Dword(ico, entry + 8);
        const quint32 offset = Dword(ico, entry + 12);
        QCOMPARE(offset, next);  // one after the other, no gaps
        next += bytes;
        const QByteArray data = ico.mid(offset, bytes);
        if (side == 256) {
            QVERIFY(data.startsWith(QByteArrayLiteral("\x89PNG\r\n\x1a\n")));
        } else {
            QCOMPARE(Dword(data, 0), quint32{40});                     // BITMAPINFOHEADER
            QCOMPARE(Dword(data, 8), static_cast<quint32>(side * 2));  // colours and mask
        }
    }
    QCOMPARE(static_cast<qsizetype>(next), ico.size());
}

void TestMakeIcons::makeIco_bitmap_masksTheTransparentPixels()
{
    const QImage image = RenderIcon(kSvg, 16);
    const QByteArray ico = MakeIco({image});
    const quint32 offset = Dword(ico, kDirectorySize + 12);
    // After the header and the colours; each row of the mask is 4 bytes,
    // bottom-up; the leftmost pixel is the highest bit.
    const qsizetype mask = offset + 40 + 16 * 16 * 4;
    const auto bit = [&](int x, int y) {
        const auto byte = static_cast<quint8>(ico[mask + (15 - y) * 4 + x / 8]);
        return (byte & (0x80 >> (x % 8))) != 0;
    };
    QVERIFY(bit(0, 0));   // transparent: outside the square
    QVERIFY(!bit(8, 8));  // the white hole
    QVERIFY(!bit(3, 3));  // the blue square
}

void TestMakeIcons::makeIco_notSquareOrTooLarge_isRefused()
{
    QImage wide(16, 8, QImage::Format_ARGB32);
    wide.fill(Qt::red);
    QVERIFY(MakeIco({wide}).isEmpty());
    QImage large(512, 512, QImage::Format_ARGB32);
    large.fill(Qt::red);
    QVERIFY(MakeIco({large}).isEmpty());
    QVERIFY(MakeIco({}).isEmpty());
}

void TestMakeIcons::readIco_notAnIcon_isEmpty()
{
    QVERIFY(ReadIco(QByteArrayLiteral("not an icon")).isEmpty());
    // Cut short: the directory says more than there is.
    const QByteArray ico = MakeIco(RenderEach(kSvg));
    QVERIFY(ReadIco(ico.left(ico.size() / 2)).isEmpty());
}

void TestMakeIcons::programIcon_ico_isMadeFromTheSvg()
{
    // The .ico in the Windows executable is made from the SVG of the window's
    // icon by tsuzuku-make-icons; after the SVG changes, it is run again
    // (docs/BUILD.md). Rendering on another platform may differ in the last
    // bit of an edge, never by much.
    constexpr int kTolerance = 4;
    const QByteArray svg = ReadSourceFile(QStringLiteral("resources/icons/tsuzuku.svg"));
    const QList<QImage> read =
        ReadIco(ReadSourceFile(QStringLiteral("resources/windows/tsuzuku.ico")));
    QCOMPARE(read.size(), static_cast<qsizetype>(std::size(kIcoSizes)));
    for (qsizetype i = 0; i < read.size(); ++i) {
        const QImage expected = RenderIcon(svg, kIcoSizes[i]);
        QCOMPARE(read[i].size(), expected.size());
        QVERIFY2(LargestDifference(read[i], expected) <= kTolerance,
                 "resources/windows/tsuzuku.ico is not made from resources/icons/tsuzuku.svg: "
                 "run tsuzuku-make-icons (docs/BUILD.md)");
    }
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestMakeIcons)
#include "test_MakeIcons.moc"
