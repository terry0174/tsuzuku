#include <QColor>
#include <QImage>
#include <QTest>
#include <QTransform>

#include "ImageCompare.h"
#include "TestImages.h"

namespace tsuzuku {

// The helpers that compare decoded images with the references, and the
// references themselves.
class TestImageCompare : public QObject {
    Q_OBJECT

private slots:
    void compareImages_identical_hasNoDifference();
    void compareImages_onePixelDiffers_reportsMaxAndSmallMean();
    void compareImages_differentSize_isNotSameSize();
    void compareImages_transparentPixels_ignoreTheirColour();
    void referencePatterns_quadrants_areDistinctColours_data();
    void referencePatterns_quadrants_areDistinctColours();
    void quadrantsMatch_turnedPattern_doesNotMatch();
    void loadTestImages_manifest_isReadable();
};

void TestImageCompare::compareImages_identical_hasNoDifference()
{
    const QImage image = LoadReference(QStringLiteral("reference/pattern-rgb.png"));
    const ImageDifference difference = CompareImages(image, image);
    QVERIFY(difference.same_size);
    QCOMPARE(difference.max, 0);
    QCOMPARE(difference.mean, 0.0);
}

void TestImageCompare::compareImages_onePixelDiffers_reportsMaxAndSmallMean()
{
    const QImage expected = LoadReference(QStringLiteral("reference/pattern-rgb.png"));
    QImage actual = expected.convertToFormat(QImage::Format_RGB32);
    const QColor original = actual.pixelColor(10, 10);
    actual.setPixelColor(10, 10, QColor(original.red() - 20, original.green(), original.blue()));

    const ImageDifference difference = CompareImages(actual, expected);

    QCOMPARE(difference.max, 20);
    QVERIFY(difference.mean > 0.0 && difference.mean < 0.01);
}

void TestImageCompare::compareImages_differentSize_isNotSameSize()
{
    const QImage image = LoadReference(QStringLiteral("reference/pattern-rgb.png"));
    QVERIFY(!CompareImages(image.copy(0, 0, 32, 32), image).same_size);
    QVERIFY(!CompareImages(QImage(), image).same_size);
}

void TestImageCompare::compareImages_transparentPixels_ignoreTheirColour()
{
    QImage a(4, 4, QImage::Format_ARGB32);
    a.fill(qRgba(255, 0, 0, 0));
    QImage b(4, 4, QImage::Format_ARGB32);
    b.fill(qRgba(0, 0, 255, 0));
    QCOMPARE(CompareImages(a, b).max, 0);
}

void TestImageCompare::referencePatterns_quadrants_areDistinctColours_data()
{
    QTest::addColumn<QString>("reference");
    QTest::addColumn<QList<QColor>>("colors");
    QTest::newRow("rgb") << QStringLiteral("reference/pattern-rgb.png")
                         << QList<QColor>{QColor(230, 30, 30), QColor(30, 200, 60),
                                          QColor(40, 70, 230), QColor(250, 220, 30)};
    QTest::newRow("rgba") << QStringLiteral("reference/pattern-rgba.png")
                          << QList<QColor>{QColor(230, 30, 30, 255), QColor(30, 200, 60, 192),
                                           QColor(40, 70, 230, 128), QColor(250, 220, 30, 64)};
    QTest::newRow("gray") << QStringLiteral("reference/pattern-gray.png")
                          << QList<QColor>{QColor(30, 30, 30), QColor(100, 100, 100),
                                           QColor(170, 170, 170), QColor(240, 240, 240)};
}

void TestImageCompare::referencePatterns_quadrants_areDistinctColours()
{
    // Distinct quadrants are enough for the eight orientations to give eight
    // different pictures.
    QFETCH(QString, reference);
    QFETCH(QList<QColor>, colors);
    const QImage image = LoadReference(reference);
    QCOMPARE(image.size(), QSize(64, 48));
    const std::array<QRgb, 4> quadrants = QuadrantColors(image);
    for (int i = 0; i < 4; ++i) {
        QImage drawn(1, 1, QImage::Format_ARGB32);
        drawn.setPixelColor(0, 0, colors[i]);
        const QRgb expected =
            drawn.convertToFormat(QImage::Format_ARGB32_Premultiplied).pixel(0, 0);
        QCOMPARE(quadrants[i], expected);
        for (int j = i + 1; j < 4; ++j) {
            QVERIFY(quadrants[i] != quadrants[j]);
        }
    }
}

void TestImageCompare::quadrantsMatch_turnedPattern_doesNotMatch()
{
    const QImage pattern = LoadReference(QStringLiteral("reference/pattern-rgb.png"));
    QVERIFY(QuadrantsMatch(pattern, pattern, 0));
    QString why;
    QVERIFY(!QuadrantsMatch(pattern.transformed(QTransform().rotate(180)), pattern, 16, &why));
    QVERIFY(!why.isEmpty());
    QVERIFY(!QuadrantsMatch(pattern.flipped(Qt::Horizontal), pattern, 16));
    QVERIFY(!QuadrantsMatch(pattern.transformed(QTransform().rotate(90)), pattern, 16));
}

void TestImageCompare::loadTestImages_manifest_isReadable()
{
    QFile file(TestImagePath(QStringLiteral("manifest.json")));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonObject manifest = QJsonDocument::fromJson(file.readAll()).object();
    QCOMPARE(manifest.value(QStringLiteral("version")).toInt(), 1);
    QVERIFY(manifest.value(QStringLiteral("images")).isArray());
    for (const TestImage& image : LoadTestImages()) {
        QVERIFY2(QFile::exists(TestImagePath(image.file)), qPrintable(image.file));
    }
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestImageCompare)
#include "test_ImageCompare.moc"
