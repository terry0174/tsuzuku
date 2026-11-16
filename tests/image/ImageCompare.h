#pragma once

#include <QImage>
#include <QString>

#include <algorithm>
#include <array>
#include <cstdlib>

namespace tsuzuku {

// How two images differ, compared as premultiplied ARGB, so that the colour of
// fully transparent pixels does not matter.
struct ImageDifference {
    bool same_size = false;
    int max = 0;        // the largest difference of one channel of one pixel
    double mean = 0.0;  // the mean difference over all channels of all pixels
};

inline ImageDifference CompareImages(const QImage& actual, const QImage& expected)
{
    ImageDifference difference;
    difference.same_size = !actual.isNull() && actual.size() == expected.size();
    if (!difference.same_size) {
        return difference;
    }
    const QImage a = actual.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const QImage b = expected.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    qint64 total = 0;
    for (int y = 0; y < a.height(); ++y) {
        const auto* row_a = reinterpret_cast<const QRgb*>(a.constScanLine(y));
        const auto* row_b = reinterpret_cast<const QRgb*>(b.constScanLine(y));
        for (int x = 0; x < a.width(); ++x) {
            const QRgb pa = row_a[x];
            const QRgb pb = row_b[x];
            for (const int d :
                 {std::abs(qAlpha(pa) - qAlpha(pb)), std::abs(qRed(pa) - qRed(pb)),
                  std::abs(qGreen(pa) - qGreen(pb)), std::abs(qBlue(pa) - qBlue(pb))}) {
                difference.max = std::max(difference.max, d);
                total += d;
            }
        }
    }
    difference.mean = static_cast<double>(total) / (4.0 * a.width() * a.height());
    return difference;
}

// The average colour (premultiplied) of an 8 x 8 block at the centre of each
// quadrant: top left, top right, bottom left, bottom right. The test pattern
// has a different colour in each, so these show the orientation.
inline std::array<QRgb, 4> QuadrantColors(const QImage& image)
{
    const QImage argb = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    std::array<QRgb, 4> colors{};
    for (int quadrant = 0; quadrant < 4; ++quadrant) {
        const int cx = argb.width() / 4 + (quadrant % 2) * argb.width() / 2;
        const int cy = argb.height() / 4 + (quadrant / 2) * argb.height() / 2;
        int sum[4] = {0, 0, 0, 0};
        for (int y = cy - 4; y < cy + 4; ++y) {
            for (int x = cx - 4; x < cx + 4; ++x) {
                const QRgb pixel = argb.pixel(x, y);
                sum[0] += qAlpha(pixel);
                sum[1] += qRed(pixel);
                sum[2] += qGreen(pixel);
                sum[3] += qBlue(pixel);
            }
        }
        colors[quadrant] = qRgba(sum[1] / 64, sum[2] / 64, sum[3] / 64, sum[0] / 64);
    }
    return colors;
}

// Whether every channel of the quadrant colours of actual is within tolerance
// of expected's; why says what differs.
inline bool QuadrantsMatch(const QImage& actual, const QImage& expected, int tolerance,
                           QString* why = nullptr)
{
    if (actual.isNull() || actual.size() != expected.size()) {
        if (why != nullptr) {
            *why = QStringLiteral("size %1x%2, expected %3x%4")
                       .arg(actual.width())
                       .arg(actual.height())
                       .arg(expected.width())
                       .arg(expected.height());
        }
        return false;
    }
    const std::array<QRgb, 4> a = QuadrantColors(actual);
    const std::array<QRgb, 4> b = QuadrantColors(expected);
    for (int quadrant = 0; quadrant < 4; ++quadrant) {
        const QRgb pa = a[quadrant];
        const QRgb pb = b[quadrant];
        const int d =
            std::max({std::abs(qAlpha(pa) - qAlpha(pb)), std::abs(qRed(pa) - qRed(pb)),
                      std::abs(qGreen(pa) - qGreen(pb)), std::abs(qBlue(pa) - qBlue(pb))});
        if (d > tolerance) {
            if (why != nullptr) {
                *why = QStringLiteral("quadrant %1 is #%2, expected #%3")
                           .arg(quadrant)
                           .arg(pa, 8, 16, QLatin1Char('0'))
                           .arg(pb, 8, 16, QLatin1Char('0'));
            }
            return false;
        }
    }
    return true;
}

}  // namespace tsuzuku
