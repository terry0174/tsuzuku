#include "Pattern.h"

#include <QColorSpace>

namespace tsuzuku::test_images {

std::array<QColor, 4> QuadrantColors(PatternKind kind)
{
    switch (kind) {
        case PatternKind::Rgb:
            return {QColor(230, 30, 30), QColor(30, 200, 60), QColor(40, 70, 230),
                    QColor(250, 220, 30)};
        case PatternKind::Rgba:
            return {QColor(230, 30, 30, 255), QColor(30, 200, 60, 192), QColor(40, 70, 230, 128),
                    QColor(250, 220, 30, 64)};
        case PatternKind::Cutout:
            return {QColor(230, 30, 30), QColor(30, 200, 60), QColor(40, 70, 230),
                    QColor(250, 220, 30, 0)};
        case PatternKind::Gray:
            break;
    }
    return {QColor(30, 30, 30), QColor(100, 100, 100), QColor(170, 170, 170),
            QColor(240, 240, 240)};
}

QImage MakePattern(PatternKind kind)
{
    const std::array<QColor, 4> colors = QuadrantColors(kind);
    const bool alpha = kind == PatternKind::Rgba || kind == PatternKind::Cutout;
    QImage image(kPatternWidth, kPatternHeight,
                 alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    image.fill(Qt::transparent);
    const int half_width = kPatternWidth / 2;
    const int half_height = kPatternHeight / 2;
    for (int y = 0; y < kPatternHeight; ++y) {
        for (int x = 0; x < kPatternWidth; ++x) {
            const int quadrant = (y < half_height ? 0 : 2) + (x < half_width ? 0 : 1);
            image.setPixelColor(x, y, colors[quadrant]);
        }
    }
    if (kind == PatternKind::Gray) {
        // Without a colour space: Qt would write the RGB sRGB profile into
        // the grey reference PNG, which a grey PNG may not have (libpng warns).
        return image.convertToFormat(QImage::Format_Grayscale8);
    }
    image.setColorSpace(QColorSpace::SRgb);
    return image;
}

QImage MakeSquare(int size, const QColor& color, int hole)
{
    QImage square(size, size, QImage::Format_ARGB32);
    square.fill(color);
    const int from = (size - hole) / 2;
    for (int y = from; y < from + hole; ++y) {
        for (int x = from; x < from + hole; ++x) {
            square.setPixel(x, y, qRgba(0, 0, 0, 0));
        }
    }
    return square;
}

}  // namespace tsuzuku::test_images
