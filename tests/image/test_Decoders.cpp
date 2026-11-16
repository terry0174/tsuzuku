#include <QTest>

#include "image/Decoders.h"

// Before its first use (QTest::addColumn): GCC and Clang refuse it later.
Q_DECLARE_METATYPE(tsuzuku::ImageFormat)

namespace tsuzuku {

class TestDecoders : public QObject {
    Q_OBJECT

private slots:
    void findDecoder_decodedFormat_givesItsLibrary_data();
    void findDecoder_decodedFormat_givesItsLibrary();
    void findDecoder_sameFormatTwice_givesTheSameDecoder();
    void findDecoder_heif_isUnsupportedAndSaysSo();
    void findDecoder_unknown_isUnknownFormat();
    void fitWithin_sizes_scaleDownKeepingTheProportions_data();
    void fitWithin_sizes_scaleDownKeepingTheProportions();
};

void TestDecoders::findDecoder_decodedFormat_givesItsLibrary_data()
{
    QTest::addColumn<ImageFormat>("format");
    QTest::addColumn<QString>("library");
    QTest::newRow("JPEG") << ImageFormat::Jpeg << QStringLiteral("libjpeg-turbo ");
    QTest::newRow("PNG") << ImageFormat::Png << QStringLiteral("libpng ");
    QTest::newRow("WebP") << ImageFormat::WebP << QStringLiteral("libwebp ");
    QTest::newRow("AVIF") << ImageFormat::Avif << QStringLiteral("libavif ");
    QTest::newRow("JPEG XL") << ImageFormat::JpegXl << QStringLiteral("libjxl ");
    QTest::newRow("GIF") << ImageFormat::Gif << QStringLiteral("Qt ");
    QTest::newRow("TIFF") << ImageFormat::Tiff << QStringLiteral("Qt ");
    QTest::newRow("BMP") << ImageFormat::Bmp << QStringLiteral("Qt ");
}

void TestDecoders::findDecoder_decodedFormat_givesItsLibrary()
{
    QFETCH(ImageFormat, format);
    QFETCH(QString, library);
    DecodeError error;
    const ImageDecoder* decoder = FindDecoder(format, &error);
    QVERIFY(decoder != nullptr);
    QVERIFY2(decoder->GetName().startsWith(library), qPrintable(decoder->GetName()));
}

void TestDecoders::findDecoder_sameFormatTwice_givesTheSameDecoder()
{
    QCOMPARE(FindDecoder(ImageFormat::Png, nullptr), FindDecoder(ImageFormat::Png, nullptr));
}

void TestDecoders::findDecoder_heif_isUnsupportedAndSaysSo()
{
    DecodeError error;
    QCOMPARE(FindDecoder(ImageFormat::Heif, &error), nullptr);
    QCOMPARE(error.reason, LoadError::Reason::UnsupportedFormat);
    QVERIFY2(error.message.contains(QLatin1String("HEIC is not supported")),
             qPrintable(error.message));
}

void TestDecoders::findDecoder_unknown_isUnknownFormat()
{
    DecodeError error;
    QCOMPARE(FindDecoder(ImageFormat::Unknown, &error), nullptr);
    QCOMPARE(error.reason, LoadError::Reason::UnknownFormat);
}

void TestDecoders::fitWithin_sizes_scaleDownKeepingTheProportions_data()
{
    QTest::addColumn<QSize>("image");
    QTest::addColumn<QSize>("box");
    QTest::addColumn<QSize>("expected");
    QTest::newRow("landscape in a square") << QSize(64, 48) << QSize(32, 32) << QSize(32, 24);
    QTest::newRow("portrait in a square") << QSize(48, 64) << QSize(32, 32) << QSize(24, 32);
    QTest::newRow("page") << QSize(1600, 2400) << QSize(300, 300) << QSize(200, 300);
    QTest::newRow("fractions are dropped") << QSize(64, 48) << QSize(33, 33) << QSize(33, 24);
    QTest::newRow("wide box") << QSize(64, 48) << QSize(64, 8) << QSize(10, 8);
    QTest::newRow("same size") << QSize(64, 48) << QSize(64, 48) << QSize(64, 48);
    QTest::newRow("never enlarged") << QSize(64, 48) << QSize(200, 200) << QSize(64, 48);
    QTest::newRow("very wide") << QSize(10000, 10) << QSize(200, 200) << QSize(200, 1);
    QTest::newRow("very tall") << QSize(10, 10000) << QSize(200, 200) << QSize(1, 200);
    QTest::newRow("empty box") << QSize(64, 48) << QSize() << QSize(64, 48);
    QTest::newRow("empty image") << QSize() << QSize(32, 32) << QSize();
}

void TestDecoders::fitWithin_sizes_scaleDownKeepingTheProportions()
{
    QFETCH(QSize, image);
    QFETCH(QSize, box);
    QFETCH(QSize, expected);
    QCOMPARE(FitWithin(image, box), expected);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestDecoders)
#include "test_Decoders.moc"
