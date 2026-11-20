#include <QColorSpace>
#include <QImage>
#include <QTest>

#include <algorithm>
#include <cstdlib>

#include "image/Resampler.h"

namespace tsuzuku {

namespace {

constexpr Interpolation kAll[] = {Interpolation::Auto, Interpolation::NearestNeighbor,
                                  Interpolation::Bilinear, Interpolation::Bicubic,
                                  Interpolation::Lanczos};

const char* NameOf(Interpolation interpolation)
{
    switch (interpolation) {
        case Interpolation::Auto:
            return "auto";
        case Interpolation::NearestNeighbor:
            return "nearest";
        case Interpolation::Bilinear:
            return "bilinear";
        case Interpolation::Bicubic:
            return "bicubic";
        case Interpolation::Lanczos:
            return "lanczos";
    }
    return "?";
}

// An image of size in format, tagged sRGB as decoded pages are, filled with
// colour.
QImage Uniform(QSize size, QRgb colour, QImage::Format format = QImage::Format_RGB32)
{
    QImage image(size, format);
    image.fill(colour);
    image.setColorSpace(QColorSpace::SRgb);
    return image;
}

// An image of size whose pixels all differ from their neighbours, the same
// on every run: for comparing parts with the whole.
QImage Noise(QSize size, QImage::Format format = QImage::Format_RGB32)
{
    QImage image(size, format);
    quint32 state = 12345;
    for (int y = 0; y < size.height(); ++y) {
        for (int x = 0; x < size.width(); ++x) {
            state = state * 1664525u + 1013904223u;  // a linear congruential generator
            const int alpha = format == QImage::Format_RGB32 ? 255 : static_cast<int>(state >> 24);
            image.setPixel(x, y,
                           qPremultiply(qRgba(static_cast<int>(state >> 16) & 0xff,
                                              static_cast<int>(state >> 8) & 0xff,
                                              static_cast<int>(state) & 0xff, alpha)));
        }
    }
    image.setColorSpace(QColorSpace::SRgb);
    return image;
}

// The greys of a row of image, from its red channel.
QList<int> Row(const QImage& image, int y)
{
    QList<int> row;
    for (int x = 0; x < image.width(); ++x) {
        row << qRed(image.pixel(x, y));
    }
    return row;
}

// The largest step between neighbours of row.
int LargestStep(const QList<int>& row)
{
    int largest = 0;
    for (qsizetype i = 1; i < row.size(); ++i) {
        largest = std::max(largest, std::abs(row.at(i) - row.at(i - 1)));
    }
    return largest;
}

// The largest difference of a channel between two images of the same size.
int LargestDifference(const QImage& a, const QImage& b)
{
    int largest = 0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const QRgb p = a.pixel(x, y);
            const QRgb q = b.pixel(x, y);
            largest =
                std::max({largest, std::abs(qRed(p) - qRed(q)), std::abs(qGreen(p) - qGreen(q)),
                          std::abs(qBlue(p) - qBlue(q)), std::abs(qAlpha(p) - qAlpha(q))});
        }
    }
    return largest;
}

}  // namespace

class TestResampler : public QObject {
    Q_OBJECT

private slots:
    void resolve_auto_shrinksAsBilinearAndEnlargesAsBicubic();
    void enlargesBeforehand_onlyWhatStbComputes();
    void scale_eachInterpolation_givesTheSizeAndFormat_data();
    void scale_eachInterpolation_givesTheSizeAndFormat();
    void scale_sameSize_returnsTheImage();
    void scale_emptySizeOrImage_returnsNull();
    void scale_otherFormat_givesADisplayFormat();
    void scale_nearestDoubling_repeatsEachPixel();
    void scale_bilinearAndAutoShrinking_areQtsSmoothScaling();
    void scale_uniformImage_staysUniform_data();
    void scale_uniformImage_staysUniform();
    void scale_opaqueImage_staysOpaque();
    void scale_premultiplied_keepsColoursWithinAlpha_data();
    void scale_premultiplied_keepsColoursWithinAlpha();
    void scale_bicubicAndLanczos_areSharperThanBilinear();
    void scale_hugeSize_returnsNull();
    void scalePart_matchesThatPartOfTheWhole_data();
    void scalePart_matchesThatPartOfTheWhole();
    void scalePart_qtsInterpolations_returnNull();
    void scalePart_notWithinTheSize_returnsNull();
    void scale_severalThreads_givesWhatOneGives_data();
    void scale_severalThreads_givesWhatOneGives();
    void scale_smallImage_isNotSplit();
    void scale_premultipliedSeveralThreads_keepsColoursWithinAlphaAsOneDoes();
};

void TestResampler::resolve_auto_shrinksAsBilinearAndEnlargesAsBicubic()
{
    QCOMPARE(Resampler::Resolve(Interpolation::Auto, true), Interpolation::Bilinear);
    QCOMPARE(Resampler::Resolve(Interpolation::Auto, false), Interpolation::Bicubic);
    for (const Interpolation interpolation :
         {Interpolation::NearestNeighbor, Interpolation::Bilinear, Interpolation::Bicubic,
          Interpolation::Lanczos}) {
        QCOMPARE(Resampler::Resolve(interpolation, true), interpolation);
        QCOMPARE(Resampler::Resolve(interpolation, false), interpolation);
    }
}

void TestResampler::enlargesBeforehand_onlyWhatStbComputes()
{
    // docs/milestones/M11-interpolation.md, 放大時的繪製: nearest neighbour and
    // bilinear enlarge as the page is drawn.
    QVERIFY(Resampler::EnlargesBeforehand(Interpolation::Auto));
    QVERIFY(Resampler::EnlargesBeforehand(Interpolation::Bicubic));
    QVERIFY(Resampler::EnlargesBeforehand(Interpolation::Lanczos));
    QVERIFY(!Resampler::EnlargesBeforehand(Interpolation::NearestNeighbor));
    QVERIFY(!Resampler::EnlargesBeforehand(Interpolation::Bilinear));
}

void TestResampler::scale_eachInterpolation_givesTheSizeAndFormat_data()
{
    QTest::addColumn<int>("interpolation");
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("format");
    for (const Interpolation interpolation : kAll) {
        for (const auto& [direction, size] :
             {std::pair{"shrinking", QSize(37, 23)}, std::pair{"enlarging", QSize(181, 117)}}) {
            for (const auto& [format_name, format] :
                 {std::pair{"RGB32", QImage::Format_RGB32},
                  std::pair{"ARGB32 premultiplied", QImage::Format_ARGB32_Premultiplied}}) {
                QTest::addRow("%s, %s, %s", NameOf(interpolation), direction, format_name)
                    << int(interpolation) << size << int(format);
            }
        }
    }
}

void TestResampler::scale_eachInterpolation_givesTheSizeAndFormat()
{
    QFETCH(int, interpolation);
    QFETCH(QSize, size);
    QFETCH(int, format);
    const QImage image = Noise(QSize(64, 40), static_cast<QImage::Format>(format));

    const QImage scaled = Resampler::Scale(image, size, static_cast<Interpolation>(interpolation));

    QCOMPARE(scaled.size(), size);
    QCOMPARE(scaled.format(), image.format());
    QCOMPARE(scaled.colorSpace(), image.colorSpace());
}

void TestResampler::scale_sameSize_returnsTheImage()
{
    // Not scaled at 100% (docs/milestones/M11-interpolation.md, 五種選項).
    const QImage image = Noise(QSize(30, 20));
    for (const Interpolation interpolation : kAll) {
        const QImage scaled = Resampler::Scale(image, image.size(), interpolation);
        QVERIFY2(scaled.cacheKey() == image.cacheKey(), NameOf(interpolation));
    }
}

void TestResampler::scale_emptySizeOrImage_returnsNull()
{
    const QImage image = Noise(QSize(30, 20));
    for (const Interpolation interpolation : kAll) {
        QVERIFY(Resampler::Scale(image, QSize(0, 10), interpolation).isNull());
        QVERIFY(Resampler::Scale(image, QSize(10, -1), interpolation).isNull());
        QVERIFY(Resampler::Scale(QImage(), QSize(10, 10), interpolation).isNull());
    }
}

void TestResampler::scale_otherFormat_givesADisplayFormat()
{
    // The display formats of the decoded images (ColorManagement): others
    // are converted to them first.
    for (const Interpolation interpolation : kAll) {
        const QImage rgb = Uniform(QSize(20, 20), qRgb(10, 20, 30), QImage::Format_RGB888);
        QCOMPARE(Resampler::Scale(rgb, QSize(50, 50), interpolation).format(),
                 QImage::Format_RGB32);
        const QImage argb = Uniform(QSize(20, 20), qRgba(10, 20, 30, 40), QImage::Format_ARGB32);
        QCOMPARE(Resampler::Scale(argb, QSize(50, 50), interpolation).format(),
                 QImage::Format_ARGB32_Premultiplied);
    }
}

void TestResampler::scale_nearestDoubling_repeatsEachPixel()
{
    const QImage image = Noise(QSize(13, 9));
    const QImage scaled = Resampler::Scale(image, QSize(26, 18), Interpolation::NearestNeighbor);
    for (int y = 0; y < scaled.height(); ++y) {
        for (int x = 0; x < scaled.width(); ++x) {
            QCOMPARE(scaled.pixel(x, y), image.pixel(x / 2, y / 2));
        }
    }
}

void TestResampler::scale_bilinearAndAutoShrinking_areQtsSmoothScaling()
{
    // Qt's smooth scaling averages the area when shrinking, as before M11.
    const QImage image = Noise(QSize(160, 240));
    const QImage qt = image.scaled(QSize(67, 101), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QCOMPARE(Resampler::Scale(image, QSize(67, 101), Interpolation::Bilinear), qt);
    QCOMPARE(Resampler::Scale(image, QSize(67, 101), Interpolation::Auto), qt);
}

void TestResampler::scale_uniformImage_staysUniform_data()
{
    QTest::addColumn<int>("interpolation");
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("format");
    QTest::addColumn<uint>("colour");
    for (const Interpolation interpolation : kAll) {
        for (const auto& [direction, size] :
             {std::pair{"shrinking", QSize(23, 17)}, std::pair{"enlarging", QSize(137, 91)}}) {
            QTest::addRow("%s, %s, opaque", NameOf(interpolation), direction)
                << int(interpolation) << size << int(QImage::Format_RGB32)
                << uint(qRgb(0x33, 0x66, 0xcc));
            QTest::addRow("%s, %s, translucent", NameOf(interpolation), direction)
                << int(interpolation) << size << int(QImage::Format_ARGB32_Premultiplied)
                << uint(qPremultiply(qRgba(0x33, 0x66, 0xcc, 0x80)));
        }
    }
}

void TestResampler::scale_uniformImage_staysUniform()
{
    QFETCH(int, interpolation);
    QFETCH(QSize, size);
    QFETCH(int, format);
    QFETCH(uint, colour);
    const QImage image = Uniform(QSize(50, 40), colour, static_cast<QImage::Format>(format));

    const QImage scaled = Resampler::Scale(image, size, static_cast<Interpolation>(interpolation));

    QCOMPARE(scaled, Uniform(size, colour, static_cast<QImage::Format>(format)));
}

void TestResampler::scale_opaqueImage_staysOpaque()
{
    // Format_RGB32 keeps 0xff in its fourth byte, which stb_image_resize2
    // filters with the colours.
    const QImage image = Noise(QSize(40, 30));
    for (const Interpolation interpolation : {Interpolation::Bicubic, Interpolation::Lanczos}) {
        for (const QSize size : {QSize(17, 13), QSize(121, 97)}) {
            const QImage scaled = Resampler::Scale(image, size, interpolation);
            for (int y = 0; y < scaled.height(); ++y) {
                const auto* line = reinterpret_cast<const QRgb*>(scaled.constScanLine(y));
                for (int x = 0; x < scaled.width(); ++x) {
                    QCOMPARE(qAlpha(line[x]), 255);
                }
            }
        }
    }
}

void TestResampler::scale_premultiplied_keepsColoursWithinAlpha_data()
{
    QTest::addColumn<int>("interpolation");
    QTest::newRow("bicubic") << int(Interpolation::Bicubic);
    QTest::newRow("lanczos") << int(Interpolation::Lanczos);
}

void TestResampler::scale_premultiplied_keepsColoursWithinAlpha()
{
    // Opaque black, an opaque white line one pixel wide, then transparency:
    // by the transparency, a negative lobe over the black takes from the
    // alpha and not from the colours, which come out above it (246 over 234
    // without the fix), and premultiplied images cannot have that (docs/
    // milestones/M11-interpolation.md, 五種選項).
    QFETCH(int, interpolation);
    QImage image(16, 4, QImage::Format_ARGB32_Premultiplied);
    for (int x = 0; x < image.width(); ++x) {
        const QRgb colour = x < 7 ? qRgb(0, 0, 0) : x < 8 ? qRgb(255, 255, 255) : qRgba(0, 0, 0, 0);
        for (int y = 0; y < image.height(); ++y) {
            image.setPixel(x, y, colour);
        }
    }
    image.setColorSpace(QColorSpace::SRgb);

    const QImage scaled =
        Resampler::Scale(image, QSize(64, 16), static_cast<Interpolation>(interpolation));

    for (int x = 0; x < scaled.width(); ++x) {
        const QRgb pixel = scaled.pixel(x, 8);
        QVERIFY2(qRed(pixel) <= qAlpha(pixel) && qGreen(pixel) <= qAlpha(pixel) &&
                     qBlue(pixel) <= qAlpha(pixel),
                 qPrintable(QStringLiteral("x %1: %2").arg(x).arg(pixel, 8, 16)));
    }
}

void TestResampler::scale_bicubicAndLanczos_areSharperThanBilinear()
{
    // A step from grey 64 to grey 192, enlarged 4 times: bilinear ramps it
    // within the two greys; bicubic and Lanczos make it steeper, with some
    // overshoot on both sides (docs/milestones/M11-interpolation.md, 五種選項).
    QImage image(16, 4, QImage::Format_RGB32);
    for (int x = 0; x < image.width(); ++x) {
        for (int y = 0; y < image.height(); ++y) {
            image.setPixel(x, y, x < 8 ? qRgb(64, 64, 64) : qRgb(192, 192, 192));
        }
    }
    image.setColorSpace(QColorSpace::SRgb);
    const QSize size(64, 16);
    const QList<int> bilinear = Row(Resampler::Scale(image, size, Interpolation::Bilinear), 8);
    const QList<int> bicubic = Row(Resampler::Scale(image, size, Interpolation::Bicubic), 8);
    const QList<int> lanczos = Row(Resampler::Scale(image, size, Interpolation::Lanczos), 8);

    QCOMPARE(*std::min_element(bilinear.begin(), bilinear.end()), 64);
    QCOMPARE(*std::max_element(bilinear.begin(), bilinear.end()), 192);
    for (const QList<int>& sharp : {bicubic, lanczos}) {
        QVERIFY(LargestStep(sharp) > LargestStep(bilinear));
        QVERIFY(*std::min_element(sharp.begin(), sharp.end()) < 64);
        QVERIFY(*std::max_element(sharp.begin(), sharp.end()) > 192);
    }
}

void TestResampler::scale_hugeSize_returnsNull()
{
    // Memory runs out for the result: no image, no crash.
    const QImage image = Noise(QSize(16, 16));
    for (const Interpolation interpolation : {Interpolation::Bicubic, Interpolation::Lanczos}) {
        QVERIFY(Resampler::Scale(image, QSize(1 << 30, 1 << 30), interpolation).isNull());
    }
}

void TestResampler::scalePart_matchesThatPartOfTheWhole_data()
{
    QTest::addColumn<int>("interpolation");
    QTest::addColumn<QSize>("size");
    QTest::addColumn<QRect>("part");
    const QSize larger(173, 129);  // 50 x 37 enlarged about 3.5 times
    for (const Interpolation interpolation :
         {Interpolation::Auto, Interpolation::Bicubic, Interpolation::Lanczos}) {
        const char* name = NameOf(interpolation);
        QTest::addRow("%s, top left", name) << int(interpolation) << larger << QRect(0, 0, 60, 41);
        QTest::addRow("%s, middle", name) << int(interpolation) << larger << QRect(51, 33, 77, 58);
        QTest::addRow("%s, bottom right", name)
            << int(interpolation) << larger << QRect(100, 70, 73, 59);
        QTest::addRow("%s, a row", name) << int(interpolation) << larger << QRect(0, 64, 173, 1);
        QTest::addRow("%s, all", name) << int(interpolation) << larger << QRect(0, 0, 173, 129);
    }
    // Shrinking with stb_image_resize2 too, though only enlarged pages are
    // scaled in parts.
    QTest::addRow("lanczos, shrinking")
        << int(Interpolation::Lanczos) << QSize(31, 23) << QRect(7, 5, 13, 11);
}

void TestResampler::scalePart_matchesThatPartOfTheWhole()
{
    // docs/milestones/M11-interpolation.md, 放大時的繪製: the part in view is
    // as the whole page scaled would have it there, so that it does not
    // move or change as the view moves. The order of the computation may
    // differ: a value may be 1 apart.
    QFETCH(int, interpolation);
    QFETCH(QSize, size);
    QFETCH(QRect, part);
    for (const QImage::Format format :
         {QImage::Format_RGB32, QImage::Format_ARGB32_Premultiplied}) {
        const QImage image = Noise(QSize(50, 37), format);
        const QImage whole =
            Resampler::Scale(image, size, static_cast<Interpolation>(interpolation));

        const QImage scaled =
            Resampler::ScalePart(image, size, part, static_cast<Interpolation>(interpolation));

        QCOMPARE(scaled.size(), part.size());
        QCOMPARE(scaled.format(), format);
        QVERIFY(LargestDifference(scaled, whole.copy(part)) <= 1);
    }
}

void TestResampler::scalePart_qtsInterpolations_returnNull()
{
    // Nearest neighbour and bilinear enlarge as the page is drawn, and the
    // pages shrink whole.
    const QImage image = Noise(QSize(50, 37));
    const QRect part(10, 10, 20, 20);
    QVERIFY(Resampler::ScalePart(image, QSize(173, 129), part, Interpolation::NearestNeighbor)
                .isNull());
    QVERIFY(Resampler::ScalePart(image, QSize(173, 129), part, Interpolation::Bilinear).isNull());
    QVERIFY(Resampler::ScalePart(image, QSize(31, 23), QRect(0, 0, 10, 10), Interpolation::Auto)
                .isNull());
}

void TestResampler::scalePart_notWithinTheSize_returnsNull()
{
    const QImage image = Noise(QSize(50, 37));
    const QSize size(173, 129);
    for (const QRect& part : {QRect(160, 0, 20, 20), QRect(-1, 0, 20, 20), QRect(0, 120, 20, 10),
                              QRect(10, 10, 0, 10), QRect()}) {
        QVERIFY(Resampler::ScalePart(image, size, part, Interpolation::Bicubic).isNull());
    }
}

void TestResampler::scale_severalThreads_givesWhatOneGives_data()
{
    QTest::addColumn<int>("interpolation");
    QTest::addColumn<QSize>("size");
    QTest::addColumn<QRect>("part");
    QTest::newRow("bicubic, enlarging")
        << int(Interpolation::Bicubic) << QSize(1500, 2250) << QRect();
    QTest::newRow("lanczos, enlarging")
        << int(Interpolation::Lanczos) << QSize(1500, 2250) << QRect();
    QTest::newRow("lanczos, shrinking")
        << int(Interpolation::Lanczos) << QSize(400, 600) << QRect();
    QTest::newRow("lanczos, a part")
        << int(Interpolation::Lanczos) << QSize(3000, 4500) << QRect(700, 900, 1400, 1300);
}

void TestResampler::scale_severalThreads_givesWhatOneGives()
{
    // docs/milestones/M11-interpolation.md, 效能: stb_image_resize2 splits a
    // large scaling between threads, which compute the same pixels.
    QFETCH(int, interpolation);
    QFETCH(QSize, size);
    QFETCH(QRect, part);
    const QImage image = Noise(QSize(1000, 1500));
    const auto scale = [&](int threads, int* splits) {
        return part.isNull()
                   ? Resampler::Scale(image, size, static_cast<Interpolation>(interpolation),
                                      threads, splits)
                   : Resampler::ScalePart(image, size, part,
                                          static_cast<Interpolation>(interpolation), threads,
                                          splits);
    };

    int one_split = 0;
    const QImage one = scale(1, &one_split);
    int splits = 0;
    const QImage several = scale(Resampler::kMaxThreads, &splits);

    QCOMPARE(one_split, 1);
    QVERIFY2(splits > 1, qPrintable(QString::number(splits)));
    QVERIFY(splits <= Resampler::kMaxThreads);
    QCOMPARE(several, one);
}

void TestResampler::scale_smallImage_isNotSplit()
{
    // stb_image_resize2 estimates when threads would not make it faster.
    const QImage image = Noise(QSize(20, 30));
    int splits = 0;
    const QImage scaled = Resampler::Scale(image, QSize(30, 45), Interpolation::Lanczos,
                                           Resampler::kMaxThreads, &splits);
    QCOMPARE(scaled.size(), QSize(30, 45));
    QCOMPARE(splits, 1);
    // Qt's interpolations are not split here: Qt has its own threads.
    Resampler::Scale(image, QSize(30, 45), Interpolation::Bilinear, Resampler::kMaxThreads,
                     &splits);
    QCOMPARE(splits, 1);
}

void TestResampler::scale_premultipliedSeveralThreads_keepsColoursWithinAlphaAsOneDoes()
{
    // Large enough to be split, and its colours brought down to their alpha
    // in bands of rows by the threads too: black, a white line one pixel
    // wide and transparency, over and over.
    QImage image(400, 300, QImage::Format_ARGB32_Premultiplied);
    for (int x = 0; x < image.width(); ++x) {
        const int column = x % 10;
        const QRgb colour = column < 5    ? qRgb(0, 0, 0)
                            : column == 5 ? qRgb(255, 255, 255)
                                          : qRgba(0, 0, 0, 0);
        for (int y = 0; y < image.height(); ++y) {
            image.setPixel(x, y, colour);
        }
    }
    image.setColorSpace(QColorSpace::SRgb);
    int splits = 0;
    const QImage several = Resampler::Scale(image, QSize(1600, 1200), Interpolation::Lanczos,
                                            Resampler::kMaxThreads, &splits);
    QVERIFY(splits > 1);
    QCOMPARE(several, Resampler::Scale(image, QSize(1600, 1200), Interpolation::Lanczos));
    for (int y = 0; y < several.height(); y += 37) {
        for (int x = 0; x < several.width(); ++x) {
            const QRgb pixel = several.pixel(x, y);
            QVERIFY(qRed(pixel) <= qAlpha(pixel) && qGreen(pixel) <= qAlpha(pixel) &&
                    qBlue(pixel) <= qAlpha(pixel));
        }
    }
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestResampler)
#include "test_Resampler.moc"
