#include <QTest>

#include "TestImages.h"
#include "image/decoders/FileStructure.h"

namespace tsuzuku {

namespace {

// A classic TIFF header and directories without entries: each directory is
// its entry count (0) and the offset of the next one.
QByteArray TiffWithLinks(const QByteArray& order, const QList<qint64>& next_offsets)
{
    const bool little = order == "II";
    const auto put32 = [little](QByteArray& bytes, qint64 value) {
        for (int i = 0; i < 4; ++i) {
            const int shift = little ? 8 * i : 8 * (3 - i);
            bytes.append(static_cast<char>((value >> shift) & 0xFF));
        }
    };
    QByteArray tiff = order + (little ? QByteArray("\x2A\x00", 2) : QByteArray("\x00\x2A", 2));
    put32(tiff, 8);  // the first directory follows the header
    for (const qint64 next : next_offsets) {
        tiff.append(QByteArray(2, '\0'));  // no entries
        put32(tiff, next);
    }
    return tiff;
}

}  // namespace

class TestFileStructure : public QObject {
    Q_OBJECT

private slots:
    void scanGif_stillImage_hasOneFrameAndIsComplete();
    void scanGif_animation_countsItsFrames();
    void scanGif_cutInsideABlock_isTruncated();
    void scanGif_endingBetweenBlocksWithoutTrailer_isComplete();
    void scanGif_shorterThanTheHeader_isTruncated();
    void scanGif_truncatedAnimation_countsTheWholeFrames();
    void scanGif_loopExtension_givesItsCount_data();
    void scanGif_loopExtension_givesItsCount();
    void scanGif_animation_givesTheDelaysOfItsWholeFrames();
    void bmpPixelsEnd_uncompressedFiles_isTheirSize_data();
    void bmpPixelsEnd_uncompressedFiles_isTheirSize();
    void bmpPixelsEnd_truncatedFile_isBeyondTheData();
    void bmpPixelsEnd_absurdWidth_isUnknown();
    void bmpPixelsEnd_notBmp_isUnknown();
    void countTiffPages_testImages_countTheirDirectories();
    void countTiffPages_bigEndian_followsTheChain();
    void countTiffPages_linkBackToADirectory_stops();
    void countTiffPages_linkOutsideTheData_stops();
    void countTiffPages_notTiff_isOne();
};

void TestFileStructure::scanGif_stillImage_hasOneFrameAndIsComplete()
{
    const GifStructure gif = ScanGif(ReadTestImage(QStringLiteral("qt/still.gif")));
    QCOMPARE(gif.frames, 1);
    QVERIFY(!gif.truncated);
}

void TestFileStructure::scanGif_animation_countsItsFrames()
{
    const GifStructure gif = ScanGif(ReadTestImage(QStringLiteral("qt/animated.gif")));
    QCOMPARE(gif.frames, 2);
    QVERIFY(!gif.truncated);
}

void TestFileStructure::scanGif_cutInsideABlock_isTruncated()
{
    const QByteArray gif = ReadTestImage(QStringLiteral("qt/still.gif"));
    for (const qsizetype length : {gif.size() - 2, gif.size() / 2, qsizetype(30)}) {
        QVERIFY2(ScanGif(gif.left(length)).truncated, qPrintable(QString::number(length)));
    }
}

void TestFileStructure::scanGif_endingBetweenBlocksWithoutTrailer_isComplete()
{
    const QByteArray gif = ReadTestImage(QStringLiteral("qt/still.gif"));
    QCOMPARE(gif.back(), ';');
    QVERIFY(!ScanGif(gif.chopped(1)).truncated);
}

void TestFileStructure::scanGif_shorterThanTheHeader_isTruncated()
{
    QVERIFY(ScanGif(QByteArrayView("GIF89a")).truncated);
}

void TestFileStructure::scanGif_truncatedAnimation_countsTheWholeFrames()
{
    // Cut in the fourth frame: four image blocks begin, three are whole, the
    // frames an animation can play (M12).
    const GifStructure gif =
        ScanGif(ReadTestImage(QStringLiteral("broken/gif-animation-truncated.gif")));
    QVERIFY(gif.truncated);
    QCOMPARE(gif.frames, 4);
    QCOMPARE(gif.whole_frames, 3);
}

void TestFileStructure::scanGif_loopExtension_givesItsCount_data()
{
    // The NETSCAPE2.0 extension's count of the repeats after the first time,
    // 0 for forever; none without the extension.
    QTest::addColumn<QString>("file");
    QTest::addColumn<int>("loops");
    QTest::addColumn<bool>("has_loops");
    QTest::newRow("forever") << QStringLiteral("qt/animation.gif") << 0 << true;
    QTest::newRow("twice") << QStringLiteral("qt/animation-loops.gif") << 2 << true;
    QTest::newRow("no extension") << QStringLiteral("qt/animation-once.gif") << 0 << false;
    QTest::newRow("still") << QStringLiteral("qt/still.gif") << 0 << false;
}

void TestFileStructure::scanGif_loopExtension_givesItsCount()
{
    QFETCH(QString, file);
    QFETCH(int, loops);
    QFETCH(bool, has_loops);
    const GifStructure gif = ScanGif(ReadTestImage(file));
    QCOMPARE(gif.loops.has_value(), has_loops);
    if (has_loops) {
        QCOMPARE(*gif.loops, loops);
    }
    QCOMPARE(gif.whole_frames, gif.frames);
}

void TestFileStructure::scanGif_animation_givesTheDelaysOfItsWholeFrames()
{
    // As the graphic control extensions say, 0 included (Qt's reader gives
    // 100 ms for it); of a GIF cut short, the whole frames only.
    QCOMPARE(ScanGif(ReadTestImage(QStringLiteral("qt/animation.gif"))).delays,
             (QList<int>{100, 0, 20, 50, 1000}));
    QCOMPARE(ScanGif(ReadTestImage(QStringLiteral("broken/gif-animation-truncated.gif"))).delays,
             (QList<int>{100, 0, 20}));
    QCOMPARE(ScanGif(ReadTestImage(QStringLiteral("qt/still.gif"))).delays, QList<int>{0});
}

void TestFileStructure::bmpPixelsEnd_uncompressedFiles_isTheirSize_data()
{
    QTest::addColumn<QString>("file");
    QTest::newRow("24-bit") << QStringLiteral("qt/24bit.bmp");
    QTest::newRow("32-bit, V5 header") << QStringLiteral("qt/32bit-alpha.bmp");
    QTest::newRow("4-bit palette") << QStringLiteral("qt/palette.bmp");
}

void TestFileStructure::bmpPixelsEnd_uncompressedFiles_isTheirSize()
{
    QFETCH(QString, file);
    const QByteArray bmp = ReadTestImage(file);
    QCOMPARE(BmpPixelsEnd(bmp), std::optional<qint64>(bmp.size()));
}

void TestFileStructure::bmpPixelsEnd_truncatedFile_isBeyondTheData()
{
    const QByteArray bmp = ReadTestImage(QStringLiteral("broken/bmp-truncated.bmp"));
    const std::optional<qint64> end = BmpPixelsEnd(bmp);
    QVERIFY(end.has_value());
    QVERIFY(*end > bmp.size());
}

void TestFileStructure::bmpPixelsEnd_absurdWidth_isUnknown()
{
    QByteArray bmp = ReadTestImage(QStringLiteral("qt/24bit.bmp"));
    bmp.replace(18, 4, QByteArray("\xFF\xFF\xFF\x7F", 4));  // 2147483647 pixels wide
    QCOMPARE(BmpPixelsEnd(bmp), std::nullopt);
}

void TestFileStructure::bmpPixelsEnd_notBmp_isUnknown()
{
    QCOMPARE(BmpPixelsEnd(ReadTestImage(QStringLiteral("qt/still.gif"))), std::nullopt);
}

void TestFileStructure::countTiffPages_testImages_countTheirDirectories()
{
    QCOMPARE(CountTiffPages(ReadTestImage(QStringLiteral("qt/rgb.tif"))), 1);
    QCOMPARE(CountTiffPages(ReadTestImage(QStringLiteral("qt/two-pages.tif"))), 2);
}

void TestFileStructure::countTiffPages_bigEndian_followsTheChain()
{
    // Directories at 8, 14 and 20 (each 6 bytes), the last one ending the chain.
    QCOMPARE(CountTiffPages(TiffWithLinks("MM", {14, 20, 0})), 3);
    QCOMPARE(CountTiffPages(TiffWithLinks("II", {14, 20, 0})), 3);
}

void TestFileStructure::countTiffPages_linkBackToADirectory_stops()
{
    QCOMPARE(CountTiffPages(TiffWithLinks("II", {14, 8})), 2);  // the second links to the first
    QCOMPARE(CountTiffPages(TiffWithLinks("II", {8})), 1);      // links to itself
}

void TestFileStructure::countTiffPages_linkOutsideTheData_stops()
{
    QCOMPARE(CountTiffPages(TiffWithLinks("II", {0x7FFFFFFF})), 1);
}

void TestFileStructure::countTiffPages_notTiff_isOne()
{
    QCOMPARE(CountTiffPages(QByteArrayView("not a tiff file")), 1);
    QCOMPARE(CountTiffPages(QByteArrayView()), 1);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestFileStructure)
#include "test_FileStructure.moc"
