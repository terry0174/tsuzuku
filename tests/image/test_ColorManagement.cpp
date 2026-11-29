#include <QColorSpace>
#include <QImage>
#include <QTest>

#include "ImageCompare.h"
#include "TestImages.h"
#include "image/ColorManagement.h"

namespace tsuzuku {

namespace {

QImage Reference(const char* name)
{
    return LoadReference(QStringLiteral("reference/%1").arg(QLatin1String(name)))
        .convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

// The reference pattern with its colours stored in another colour space, as
// an encoder would write them.
QImage StoredIn(const QImage& srgb, const QColorSpace& space)
{
    QImage image = srgb;
    image.setColorSpace(QColorSpace::SRgb);
    image.convertToColorSpace(space);
    image.setColorSpace(QColorSpace());  // decoders return plain pixels
    return image;
}

}  // namespace

class TestColorManagement : public QObject {
    Q_OBJECT

private slots:
    void convertToSrgb_noProfile_keepsThePixels();
    void convertToSrgb_srgbProfile_keepsThePixels();
    void convertToSrgb_displayP3Profile_convertsToSrgb();
    void convertToSrgb_resolvedOnce_sameAsInOneStep();
    void convertToSrgb_declaredColorSpace_convertsLikeAProfile();
    void convertToSrgb_transparentImage_keepsAlpha();
    void convertToSrgb_profileQtCannotRead_keepsThePixelsWithAWarning();
    void convertToSrgb_cmykWithoutProfile_usesTheSimpleFormula();
    void convertToSrgb_rgbProfileOnCmykImage_usesTheSimpleFormulaWithAWarning();
    void convertToSrgb_imageGivenAway_isNotCopied();
    void convertToSrgb_greyProfileWithAlpha_keepsTheAlpha();
};

void TestColorManagement::convertToSrgb_noProfile_keepsThePixels()
{
    const QImage image = Reference("pattern-rgb.png");
    const ColorConversion result = ConvertToSrgb(image, QByteArray(), QColorSpace());
    QCOMPARE(CompareImages(result.image, image).max, 0);
    QVERIFY(!result.converted);
    QCOMPARE(result.description, QStringLiteral("sRGB"));
    QVERIFY(result.warning.isEmpty());
    QCOMPARE(result.image.colorSpace(), QColorSpace(QColorSpace::SRgb));
}

void TestColorManagement::convertToSrgb_srgbProfile_keepsThePixels()
{
    const QImage image = Reference("pattern-rgb.png");
    const QByteArray srgb = QColorSpace(QColorSpace::SRgb).iccProfile();
    const ColorConversion result = ConvertToSrgb(image, srgb, QColorSpace());
    QCOMPARE(CompareImages(result.image, image).max, 0);
    QVERIFY(!result.converted);
}

void TestColorManagement::convertToSrgb_displayP3Profile_convertsToSrgb()
{
    const QImage expected = Reference("pattern-rgb.png");
    const QColorSpace p3(QColorSpace::DisplayP3);
    const QImage stored = StoredIn(expected, p3);
    QVERIFY(CompareImages(stored, expected).max > 10);  // the conversion matters

    const ColorConversion result = ConvertToSrgb(stored, p3.iccProfile(), QColorSpace());

    QVERIFY(result.converted);
    QVERIFY2(result.description.contains(QLatin1String("P3")), qPrintable(result.description));
    const ImageDifference difference = CompareImages(result.image, expected);
    QVERIFY2(difference.max <= 2, qPrintable(QString::number(difference.max)));
    QCOMPARE(result.image.format(), QImage::Format_ARGB32_Premultiplied);
    QCOMPARE(result.image.colorSpace(), QColorSpace(QColorSpace::SRgb));
}

void TestColorManagement::convertToSrgb_resolvedOnce_sameAsInOneStep()
{
    // An animation's frames share the colour space resolved from their
    // file's profile (docs/milestones/M17-rar-7z.md, M12-R5): as each
    // converted on its own, frame after frame.
    const QImage expected = Reference("pattern-rgb.png");
    const QColorSpace p3(QColorSpace::DisplayP3);
    const QImage stored = StoredIn(expected, p3);
    const SourceColorSpace source = ResolveColorSpace(p3.iccProfile(), QColorSpace());
    QVERIFY(source.space.isValid());
    QVERIFY(source.has_profile);
    QVERIFY(source.warning.isEmpty());
    const ColorConversion each = ConvertToSrgb(stored, p3.iccProfile(), QColorSpace());
    for (int frame = 0; frame < 2; ++frame) {
        const ColorConversion shared = ConvertToSrgb(stored, source);
        QVERIFY(shared.converted);
        QCOMPARE(shared.description, each.description);
        QCOMPARE(shared.image, each.image);
    }
    // A profile Qt cannot use: as before, the pixels kept with a warning.
    const SourceColorSpace unusable = ResolveColorSpace(QByteArray("not a profile"), QColorSpace());
    QVERIFY(!unusable.space.isValid());
    QVERIFY(!unusable.warning.isEmpty());
    QCOMPARE(ConvertToSrgb(stored, unusable).description,
             QStringLiteral("unsupported ICC profile"));
}

void TestColorManagement::convertToSrgb_declaredColorSpace_convertsLikeAProfile()
{
    // AVIF declares its colour space with CICP codes instead of a profile.
    const QImage expected = Reference("pattern-rgb.png");
    const QImage stored = StoredIn(expected, QColorSpace(QColorSpace::DisplayP3));
    const ColorConversion result =
        ConvertToSrgb(stored, QByteArray(), QColorSpace(QColorSpace::DisplayP3));
    QVERIFY(result.converted);
    QVERIFY(CompareImages(result.image, expected).max <= 2);
}

void TestColorManagement::convertToSrgb_transparentImage_keepsAlpha()
{
    const QImage expected = Reference("pattern-rgba.png");
    const QColorSpace p3(QColorSpace::DisplayP3);
    const ColorConversion result =
        ConvertToSrgb(StoredIn(expected, p3), p3.iccProfile(), QColorSpace());
    const ImageDifference difference = CompareImages(result.image, expected);
    QVERIFY2(difference.max <= 2, qPrintable(QString::number(difference.max)));
}

void TestColorManagement::convertToSrgb_profileQtCannotRead_keepsThePixelsWithAWarning()
{
    const QImage image = Reference("pattern-rgb.png");
    const QByteArray garbage(200, '\x42');
    const ColorConversion result = ConvertToSrgb(image, garbage, QColorSpace());
    QCOMPARE(CompareImages(result.image, image).max, 0);
    QVERIFY(!result.converted);
    QVERIFY(!result.warning.isEmpty());
}

void TestColorManagement::convertToSrgb_cmykWithoutProfile_usesTheSimpleFormula()
{
    // Pure cyan, magenta, yellow and black, without a profile.
    QImage cmyk(4, 1, QImage::Format_CMYK8888);
    const quint32 inks[4] = {0xFF000000u, 0x00FF0000u, 0x0000FF00u, 0x000000FFu};
    for (int x = 0; x < 4; ++x) {
        // Format_CMYK8888 stores C, M, Y, K in this byte order.
        auto* pixel = cmyk.scanLine(0) + 4 * x;
        pixel[0] = static_cast<uchar>(inks[x] >> 24);
        pixel[1] = static_cast<uchar>(inks[x] >> 16);
        pixel[2] = static_cast<uchar>(inks[x] >> 8);
        pixel[3] = static_cast<uchar>(inks[x]);
    }
    const ColorConversion result = ConvertToSrgb(cmyk, QByteArray(), QColorSpace());
    QCOMPARE(result.image.format(), QImage::Format_RGB32);
    QCOMPARE(QColor(result.image.pixel(0, 0)), QColor(0, 255, 255));
    QCOMPARE(QColor(result.image.pixel(1, 0)), QColor(255, 0, 255));
    QCOMPARE(QColor(result.image.pixel(2, 0)), QColor(255, 255, 0));
    QCOMPARE(QColor(result.image.pixel(3, 0)), QColor(0, 0, 0));
}

void TestColorManagement::convertToSrgb_rgbProfileOnCmykImage_usesTheSimpleFormulaWithAWarning()
{
    // A CMYK image whose file carries an RGB profile (Display P3): the
    // profile does not fit its pixels. As without a profile, with the reason.
    QImage cmyk(1, 1, QImage::Format_CMYK8888);
    uchar* pixel = cmyk.scanLine(0);
    pixel[0] = 0xFF;  // cyan
    pixel[1] = 0;
    pixel[2] = 0;
    pixel[3] = 0;
    const QByteArray p3 = QColorSpace(QColorSpace::DisplayP3).iccProfile();
    QVERIFY(!p3.isEmpty());
    const ColorConversion result = ConvertToSrgb(cmyk, p3, QColorSpace());
    QVERIFY(!result.converted);
    QCOMPARE(result.image.format(), QImage::Format_RGB32);
    QCOMPARE(QColor(result.image.pixel(0, 0)), QColor(0, 255, 255));
    QCOMPARE(result.warning,
             QStringLiteral("the colour space Display P3 does not fit the image; colours not "
                            "converted"));
}

void TestColorManagement::convertToSrgb_imageGivenAway_isNotCopied()
{
    // The usual case, an image without a profile, as decoders give it (no
    // colour space): ImageLoader gives it away, and tagging it as sRGB must
    // not copy all its pixels.
    QImage image(64, 48, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(!image.colorSpace().isValid());
    const uchar* pixels = image.constBits();
    const ColorConversion result = ConvertToSrgb(std::move(image), QByteArray(), QColorSpace());
    QCOMPARE(result.image.colorSpace(), QColorSpace(QColorSpace::SRgb));
    QCOMPARE(result.image.constBits(), pixels);
}

void TestColorManagement::convertToSrgb_greyProfileWithAlpha_keepsTheAlpha()
{
    // A grey profile with a linear curve: grey 128 is about 188 in sRGB. A
    // grey profile converts grey pixels, but the alpha must come through.
    const QColorSpace linear_grey(QPointF(0.3127, 0.3290), QColorSpace::TransferFunction::Linear);
    QCOMPARE(linear_grey.colorModel(), QColorSpace::ColorModel::Gray);
    QImage image(2, 1, QImage::Format_ARGB32);
    image.setPixel(0, 0, qRgba(128, 128, 128, 255));
    image.setPixel(1, 0, qRgba(128, 128, 128, 64));
    const ColorConversion result =
        ConvertToSrgb(image.convertToFormat(QImage::Format_ARGB32_Premultiplied),
                      linear_grey.iccProfile(), QColorSpace());
    QVERIFY(result.converted);
    QCOMPARE(result.image.format(), QImage::Format_ARGB32_Premultiplied);
    const QColor opaque = result.image.pixelColor(0, 0);
    const QColor translucent = result.image.pixelColor(1, 0);
    QCOMPARE(opaque.alpha(), 255);
    QCOMPARE(translucent.alpha(), 64);
    QVERIFY2(std::abs(opaque.red() - 188) <= 2, qPrintable(QString::number(opaque.red())));
    QVERIFY2(std::abs(translucent.red() - 188) <= 4,
             qPrintable(QString::number(translucent.red())));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestColorManagement)
#include "test_ColorManagement.moc"
