#include "Pattern.h"

#include <QColorSpace>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <numbers>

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

void DrawNumber(QImage& image, const QRect& box, int number, QRgb colour)
{
    // The segments of each digit: bits 0 to 6 are a (top), b (top right),
    // c (bottom right), d (bottom), e (bottom left), f (top left), g (middle).
    constexpr std::array<int, 10> kSegments{0x3F, 0x06, 0x5B, 0x4F, 0x66,
                                            0x6D, 0x7D, 0x07, 0x7F, 0x6F};
    const QString digits = QString::number(number);
    const auto count = static_cast<int>(digits.size());
    // Twice as high as wide, a fifth of their width apart.
    const int width = std::min(box.width() * 5 / (count * 6), box.height() / 2);
    const int height = 2 * width;
    const int thick = std::max(1, width / 5);
    const int half = height / 2;
    const int gap = width / 5;
    int x = box.left() + (box.width() - (count * width + (count - 1) * gap)) / 2;
    const int y = box.top() + (box.height() - height) / 2;
    QPainter painter(&image);
    for (const QChar digit : digits) {
        const std::array<QRect, 7> segments{
            QRect(x, y, width, thick),
            QRect(x + width - thick, y, thick, half),
            QRect(x + width - thick, y + half, thick, height - half),
            QRect(x, y + height - thick, width, thick),
            QRect(x, y + half, thick, height - half),
            QRect(x, y, thick, half),
            QRect(x, y + half - thick / 2, width, thick),
        };
        const int lit = kSegments.at(static_cast<size_t>(digit.digitValue()));
        for (size_t i = 0; i < segments.size(); ++i) {
            if ((lit & (1 << i)) != 0) {
                painter.fillRect(segments.at(i), QColor::fromRgba(colour));
            }
        }
        x += width + gap;
    }
}

QImage CounterFrame(QSize size, int number, int position, int count)
{
    QImage frame(size, QImage::Format_RGB32);
    frame.fill(kCounterBackground);
    const int bar = std::max(1, size.height() / 16);
    DrawNumber(frame, QRect(0, 0, size.width(), size.height() - bar).adjusted(40, 40, -40, -40),
               number, kCounterDigits);
    QPainter painter(&frame);
    painter.fillRect(QRect(0, size.height() - bar, size.width() * position / count, bar),
                     QColor::fromRgba(kCounterBar));
    painter.end();
    frame.setColorSpace(QColorSpace::SRgb);
    return frame;
}

QImage LargeFrame(QSize size, int number, int position, int count)
{
    QImage frame(size, QImage::Format_RGB32);
    QPainter painter(&frame);
    // A gradient across, moving on by a whole turn of colours in a round.
    const double turn = static_cast<double>(position) / count;
    QLinearGradient gradient(0, 0, size.width(), size.height());
    for (int stop = 0; stop <= 6; ++stop) {
        const double hue = std::fmod(turn + stop / 6.0, 1.0);
        gradient.setColorAt(stop / 6.0, QColor::fromHsvF(static_cast<float>(hue), 0.6f, 0.9f));
    }
    painter.fillRect(frame.rect(), gradient);
    // A circle going round the middle.
    painter.setRenderHint(QPainter::Antialiasing);
    const double angle = 2.0 * std::numbers::pi * turn;
    const double radius = std::min(size.width(), size.height()) / 3.0;
    const QPointF centre(size.width() / 2.0 + radius * std::cos(angle),
                         size.height() / 2.0 + radius * std::sin(angle));
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(250, 250, 250));
    painter.drawEllipse(centre, radius / 4.0, radius / 4.0);
    painter.end();
    DrawNumber(frame, QRect(0, 0, size.width(), size.height() / 3), number, kCounterDigits);
    frame.setColorSpace(QColorSpace::SRgb);
    return frame;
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
