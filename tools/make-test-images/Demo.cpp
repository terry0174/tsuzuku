// The pages of the README's screenshots (scripts/make-screenshots.sh;
// docs/milestones/M20-packaging-release.md): fifteen volumes of a manga
// that does not exist, written by main() (--demo). Drawn with shapes only, no
// fonts, so that they have no third-party content and come out the same on
// every machine: a cover in colour, then pages of panels in greys, with
// speech bubbles whose lines stand upright, as Japanese is written.

#include <QColor>
#include <QDir>
#include <QImage>
#include <QLinearGradient>
#include <QList>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <numbers>

#include "Cases.h"
#include "Pattern.h"

namespace tsuzuku::test_images {

namespace {

constexpr QSize kPageSize(1050, 1500);
constexpr int kVolumeCount = 15;
constexpr QRgb kInk = 0xFF1E1E1E;
constexpr QRgb kPaper = 0xFFFAFAF7;
constexpr QRgb kPageNumber = 0xFF8C8C8C;
constexpr double kFrame = 6.0;    // the panels' borders
constexpr double kGutter = 24.0;  // between the panels

// The covers' hues, in degrees: neighbours far apart.
constexpr std::array<int, kVolumeCount> kHues{350, 200, 40, 265, 160, 15,  220, 320,
                                              95,  185, 55, 290, 130, 240, 330};

// A number that looks random but is the same for the same values.
unsigned Hash(int a, int b, int c = 0, int d = 0)
{
    unsigned hash = 2166136261U;
    for (const int value : {a, b, c, d}) {
        hash = (hash ^ static_cast<unsigned>(value)) * 16777619U;
        hash ^= hash >> 13;
    }
    return hash;
}

// From 0 to 1, from Hash().
double Fraction(unsigned hash)
{
    return static_cast<double>(hash % 1000) / 999.0;
}

int PageCount(int volume)
{
    return 20 + static_cast<int>(Hash(volume, 0) % 9);  // 20 to 28
}

// Someone standing, seen from afar: feet at the bottom middle.
void DrawFigure(QPainter& painter, QPointF feet, double height, const QColor& colour)
{
    painter.setPen(Qt::NoPen);
    painter.setBrush(colour);
    const double x = feet.x();
    const double y = feet.y();
    QPolygonF coat;
    coat << QPointF(x - height * 0.13, y - height * 0.74)
         << QPointF(x + height * 0.13, y - height * 0.74)
         << QPointF(x + height * 0.2, y - height * 0.12)
         << QPointF(x - height * 0.2, y - height * 0.12);
    painter.drawPolygon(coat);
    painter.drawEllipse(QPointF(x, y - height * 0.72), height * 0.15, height * 0.06);
    painter.drawRect(QRectF(x - height * 0.11, y - height * 0.14, height * 0.08, height * 0.14));
    painter.drawRect(QRectF(x + height * 0.03, y - height * 0.14, height * 0.08, height * 0.14));
    painter.drawEllipse(QPointF(x, y - height * 0.87), height * 0.11, height * 0.12);
}

// Hills along the bottom of rect, their tops about at level (of its height).
void DrawHills(QPainter& painter, const QRectF& rect, unsigned seed, double level,
               const QColor& colour)
{
    const double base = rect.top() + rect.height() * level;
    QPainterPath hills;
    hills.moveTo(rect.left(), rect.bottom());
    hills.lineTo(rect.left(), base);
    const int bumps = 2 + static_cast<int>(seed % 3);
    for (int i = 0; i < bumps; ++i) {
        const double x0 = rect.left() + rect.width() * i / bumps;
        const double x1 = rect.left() + rect.width() * (i + 1) / bumps;
        const double rise =
            rect.height() * (0.05 + 0.12 * Fraction(Hash(static_cast<int>(seed), i)));
        hills.cubicTo(x0 + (x1 - x0) * 0.3, base - rise, x0 + (x1 - x0) * 0.7, base - rise, x1,
                      base);
    }
    hills.lineTo(rect.right(), rect.bottom());
    hills.closeSubpath();
    painter.setPen(Qt::NoPen);
    painter.setBrush(colour);
    painter.drawPath(hills);
}

// A screentone: dots on a grid, their radius going from top to bottom (of
// the spacing) down rect.
void DrawTone(QPainter& painter, const QRectF& rect, double top, double bottom)
{
    constexpr double kSpacing = 9.0;
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor::fromRgb(kInk));
    for (double y = rect.top() + kSpacing / 2; y < rect.bottom(); y += kSpacing) {
        const double along = (y - rect.top()) / rect.height();
        const double radius = kSpacing * (top + (bottom - top) * along);
        if (radius < 0.4) {
            continue;
        }
        for (double x = rect.left() + kSpacing / 2; x < rect.right(); x += kSpacing) {
            painter.drawEllipse(QPointF(x, y), radius, radius);
        }
    }
}

// A speech bubble in box, with its lines of text upright, from right to
// left, and a tail towards the speaker below.
void DrawBubble(QPainter& painter, const QRectF& box, int lines, bool tail_left)
{
    painter.setPen(QPen(QColor::fromRgb(kInk), 4));
    painter.setBrush(Qt::white);
    const double side = tail_left ? -1.0 : 1.0;
    const QPointF base = box.center() + QPointF(side * box.width() * 0.15, box.height() * 0.4);
    QPolygonF tail;
    tail << base + QPointF(-box.width() * 0.1, 0) << base + QPointF(box.width() * 0.1, 0)
         << base + QPointF(side * box.width() * 0.25, box.height() * 0.3);
    painter.drawPolygon(tail);
    painter.drawEllipse(box);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0x5A, 0x5A, 0x5A));
    const double line_width = box.width() * 0.085;
    const double gap = line_width * 0.9;
    const double total = lines * line_width + (lines - 1) * gap;
    double x = box.center().x() + total / 2 - line_width;
    for (int i = 0; i < lines; ++i) {
        const double length = box.height() * (i == lines - 1 ? 0.3 : 0.52);
        painter.drawRoundedRect(
            QRectF(x, box.center().y() - box.height() * 0.27, line_width, length), line_width / 2,
            line_width / 2);
        x -= line_width + gap;
    }
}

// The scenes of the panels.

void DrawSky(QPainter& painter, const QRectF& rect, unsigned seed)
{
    painter.fillRect(rect, QColor::fromRgb(kPaper));
    DrawTone(painter, rect, 0.42, 0.0);
    const double radius = std::min(rect.width(), rect.height()) * 0.17;
    const QPointF centre(rect.left() + rect.width() * (0.2 + 0.6 * Fraction(seed)),
                         rect.top() + rect.height() * 0.38);
    painter.setPen(QPen(QColor::fromRgb(kInk), 3));
    painter.setBrush(QColor::fromRgb(kPaper));
    painter.drawEllipse(centre, radius, radius);
    DrawHills(painter, rect, seed >> 4, 0.66, QColor(0xA0, 0xA0, 0xA0));
    DrawHills(painter, rect, seed >> 8, 0.8, QColor::fromRgb(kInk));
    if (seed % 2 == 0) {
        DrawFigure(painter,
                   QPointF(rect.left() + rect.width() * (0.25 + 0.5 * Fraction(seed >> 12)),
                           rect.bottom() - rect.height() * 0.1),
                   rect.height() * 0.3, QColor::fromRgb(kInk));
    }
}

void DrawFocusLines(QPainter& painter, const QRectF& rect, unsigned seed)
{
    painter.fillRect(rect, QColor::fromRgb(kPaper));
    const QPointF centre = rect.center() + QPointF(rect.width() * (Fraction(seed) - 0.5) * 0.3, 0);
    const double inner = std::min(rect.width(), rect.height()) * 0.24;
    const double outer = std::hypot(rect.width(), rect.height());
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor::fromRgb(kInk));
    constexpr int kLines = 96;
    for (int i = 0; i < kLines; ++i) {
        const unsigned hash = Hash(static_cast<int>(seed), i);
        const double angle = 2.0 * std::numbers::pi * (i + 0.5 * Fraction(hash)) / kLines;
        const double half = 0.006 + 0.012 * Fraction(hash >> 10);
        const double start = inner * (1.0 + 0.6 * Fraction(hash >> 20));
        QPolygonF wedge;
        wedge << centre + QPointF(std::cos(angle) * start, std::sin(angle) * start)
              << centre + QPointF(std::cos(angle - half) * outer, std::sin(angle - half) * outer)
              << centre + QPointF(std::cos(angle + half) * outer, std::sin(angle + half) * outer);
        painter.drawPolygon(wedge);
    }
}

void DrawFace(QPainter& painter, const QRectF& rect, unsigned seed)
{
    painter.fillRect(rect, QColor::fromRgb(kPaper));
    DrawTone(painter, rect, 0.2, 0.2);
    const double size = std::min(rect.width(), rect.height() * 1.1);
    const QPointF neck(rect.left() + rect.width() * (0.3 + 0.4 * Fraction(seed)),
                       rect.bottom() - size * 0.3);
    const QPen outline(QColor::fromRgb(kInk), 4);
    painter.setPen(outline);
    painter.setBrush(Qt::white);
    painter.drawRoundedRect(
        QRectF(neck.x() - size * 0.4, neck.y() + size * 0.12, size * 0.8, size * 0.7), size * 0.18,
        size * 0.18);
    painter.drawRect(
        QRectF(neck.x() - size * 0.065, neck.y() - size * 0.02, size * 0.13, size * 0.16));
    const double head = size * 0.21;
    const QRectF face(neck.x() - head * 0.85, neck.y() - head * 1.9, head * 1.7, head * 2.0);
    painter.drawEllipse(face);
    // The hair: over the top of the head, down to fringe_top, and a fringe
    // of points below it.
    painter.setBrush(QColor::fromRgb(kInk));
    painter.drawChord(face.adjusted(-head * 0.12, -head * 0.15, head * 0.12, -head * 0.45), 0,
                      180 * 16);
    QPolygonF fringe;
    const double fringe_top = face.top() + head * 0.68;
    for (int i = 0; i <= 8; ++i) {
        const double x = face.left() + face.width() * (0.04 + 0.92 * i / 8.0);
        fringe << QPointF(x, fringe_top + (i % 2 == 1 ? head * 0.4 : 0.0));
    }
    painter.setPen(Qt::NoPen);
    painter.drawPolygon(fringe);
    // The eyes.
    const double eye_y = face.top() + face.height() * 0.62;
    for (const double side : {-1.0, 1.0}) {
        painter.drawEllipse(QPointF(face.center().x() + side * head * 0.4, eye_y), head * 0.12,
                            head * 0.19);
    }
}

void DrawCity(QPainter& painter, const QRectF& rect, unsigned seed)
{
    painter.fillRect(rect, QColor::fromRgb(kPaper));
    const std::array<QColor, 3> greys{QColor(0xC8, 0xC8, 0xC8), QColor(0x8C, 0x8C, 0x8C),
                                      QColor::fromRgb(kInk)};
    for (int row = 0; row < 3; ++row) {
        double x = rect.left() - 8;
        for (int i = 0; x < rect.right(); ++i) {
            const unsigned hash = Hash(static_cast<int>(seed), row, i);
            const double width = rect.width() * (0.09 + 0.1 * Fraction(hash));
            const double height =
                rect.height() * (0.3 + 0.4 * Fraction(hash >> 10)) * (1.0 - 0.2 * row);
            const QRectF building(x, rect.bottom() - height, width - 5, height);
            painter.fillRect(building, greys.at(static_cast<size_t>(row)));
            if (row == 2) {
                // Lit windows.
                for (double wy = building.top() + 12; wy < building.bottom() - 20; wy += 22) {
                    for (double wx = building.left() + 8; wx < building.right() - 12; wx += 18) {
                        painter.fillRect(QRectF(wx, wy, 8, 11), QColor::fromRgb(kPaper));
                    }
                }
            }
            x += width;
        }
    }
}

void DrawSpeedLines(QPainter& painter, const QRectF& rect, unsigned seed)
{
    painter.fillRect(rect, QColor::fromRgb(kPaper));
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor::fromRgb(kInk));
    double y = rect.top();
    for (int i = 0; y < rect.bottom(); ++i) {
        const unsigned hash = Hash(static_cast<int>(seed), i);
        const double thick = 1.5 + 3.5 * Fraction(hash);
        const double start = rect.left() + rect.width() * 0.4 * Fraction(hash >> 10);
        const double length = rect.width() * (0.3 + 0.7 * Fraction(hash >> 20));
        QPolygonF line;
        line << QPointF(start, y) << QPointF(start + length, y - thick / 2)
             << QPointF(start + length, y + thick / 2);
        painter.drawPolygon(line);
        y += thick + 5 + static_cast<double>(hash % 9);
    }
    painter.setBrush(Qt::white);
    painter.setPen(QPen(QColor::fromRgb(kInk), 4));
    const double radius = std::min(rect.width(), rect.height()) * 0.18;
    painter.drawEllipse(
        QPointF(rect.left() + rect.width() * (0.55 + 0.3 * Fraction(seed)), rect.center().y()),
        radius, radius);
}

// The panels of an inside page: rows from the top, each of one or more
// panels (fractions of the row's width), the first on the right, as the
// pages are read from right to left.
struct Row {
    double height;
    QList<double> widths;
};

const QList<QList<Row>>& Layouts()
{
    static const QList<QList<Row>> layouts{
        {{0.3, {0.55, 0.45}}, {0.38, {1.0}}, {0.32, {0.4, 0.6}}},
        {{0.55, {1.0}}, {0.45, {0.5, 0.5}}},
        {{0.24, {0.6, 0.4}}, {0.26, {1.0}}, {0.24, {0.35, 0.65}}, {0.26, {0.5, 0.5}}},
        {{0.36, {0.45, 0.55}}, {0.64, {1.0}}},
    };
    return layouts;
}

QImage InsidePage(int volume, int page)
{
    QImage image(kPageSize, QImage::Format_RGB32);
    image.fill(kPaper);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF content(70, 80, image.width() - 140, image.height() - 80 - 130);
    const QList<Row>& layout = Layouts().at(
        static_cast<qsizetype>(Hash(volume, page) % static_cast<unsigned>(Layouts().size())));
    const auto rows = static_cast<double>(layout.size());
    double y = content.top();
    int panel = 0;
    for (const Row& row : layout) {
        const double row_height = (content.height() - kGutter * (rows - 1)) * row.height;
        const auto columns = static_cast<double>(row.widths.size());
        double right = content.right();
        for (const double width_fraction : row.widths) {
            const double width = (content.width() - kGutter * (columns - 1)) * width_fraction;
            const QRectF rect(right - width, y, width, row_height);
            const unsigned seed = Hash(volume, page, panel);
            painter.save();
            painter.setClipRect(rect);
            using Scene = void (*)(QPainter&, const QRectF&, unsigned);
            constexpr std::array<Scene, 5> kScenes{DrawSky, DrawFocusLines, DrawFace, DrawCity,
                                                   DrawSpeedLines};
            kScenes.at((seed >> 3) % kScenes.size())(painter, rect, seed);
            if ((seed >> 7) % 10 < 6) {
                const double bubble_width = std::min(rect.width() * 0.32, 190.0);
                const double bubble_height = std::min(bubble_width * 1.35, rect.height() * 0.6);
                const bool left = (seed >> 11) % 2 == 0;
                const double x = left ? rect.left() + 24 : rect.right() - 24 - bubble_width;
                DrawBubble(painter, QRectF(x, rect.top() + 20, bubble_width, bubble_height),
                           2 + static_cast<int>((seed >> 13) % 3), !left);
            }
            painter.restore();
            painter.setPen(
                QPen(QColor::fromRgb(kInk), kFrame, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(rect);
            right -= width + kGutter;
            ++panel;
        }
        y += row_height + kGutter;
    }
    painter.end();
    DrawNumber(image, QRect(image.width() / 2 - 40, image.height() - 95, 80, 40), page,
               kPageNumber);
    return image;
}

QImage Cover(int volume)
{
    QImage image(kPageSize, QImage::Format_RGB32);
    const int hue = kHues.at(static_cast<size_t>(volume - 1));
    const QRectF page(image.rect());
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    QLinearGradient sky(0, 0, 0, page.height());
    sky.setColorAt(0.0, QColor::fromHsv(hue, 150, 205));
    sky.setColorAt(0.75, QColor::fromHsv((hue + 25) % 360, 60, 250));
    painter.fillRect(page, sky);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor::fromHsv((hue + 40) % 360, 30, 255));
    const double radius = page.width() * 0.2;
    painter.drawEllipse(
        QPointF(page.width() * (0.25 + 0.5 * Fraction(Hash(volume, 1))), page.height() * 0.4),
        radius, radius);
    for (int layer = 0; layer < 3; ++layer) {
        DrawHills(painter, page, Hash(volume, 2, layer), 0.6 + 0.1 * layer,
                  QColor::fromHsv(hue, 110 + 45 * layer, 175 - 50 * layer));
    }
    DrawFigure(painter,
               QPointF(page.width() * (0.3 + 0.4 * Fraction(Hash(volume, 3))), page.height() * 0.9),
               page.height() * 0.24, QColor::fromHsv(hue, 120, 40));
    // A frame, and the volume's number in two digits in a circle at the top
    // left (the thumbnail of the book read last has its label at the right).
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(255, 255, 255, 230), 14));
    painter.drawRect(page.adjusted(30, 30, -30, -30));
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor::fromRgb(kPaper));
    const QRect badge(80, 80, 220, 220);
    painter.drawEllipse(badge);
    painter.end();
    const QRect digits = badge.adjusted(45, 60, -45, -60);
    const int half = digits.width() / 2;
    DrawNumber(image, QRect(digits.left(), digits.top(), half, digits.height()), volume / 10, kInk);
    DrawNumber(image, QRect(digits.left() + half, digits.top(), half, digits.height()), volume % 10,
               kInk);
    return image;
}

}  // namespace

bool WriteDemo(const QString& folder, QString* error)
{
    for (int volume = 1; volume <= kVolumeCount; ++volume) {
        const QString name = QStringLiteral("%1").arg(volume, 2, 10, QLatin1Char('0'));
        QDir dir(folder);
        if (!dir.mkpath(name) || !dir.cd(name)) {
            *error = QStringLiteral("cannot create %1").arg(dir.filePath(name));
            return false;
        }
        const int count = PageCount(volume);
        for (int page = 1; page <= count; ++page) {
            const QImage image = page == 1 ? Cover(volume) : InsidePage(volume, page);
            const QByteArray bytes = JpegOf(image, 1);
            const QString file = QStringLiteral("%1.jpg").arg(page, 3, 10, QLatin1Char('0'));
            if (bytes.isEmpty()) {
                *error = QStringLiteral("cannot encode %1").arg(dir.filePath(file));
                return false;
            }
            if (!WriteFileTo(dir.filePath(file), bytes, error)) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace tsuzuku::test_images
