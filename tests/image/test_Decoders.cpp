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

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestDecoders)
#include "test_Decoders.moc"
