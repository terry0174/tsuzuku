// The double page's acceptance data (docs/milestones/M13-double-page.md,
// 驗收清單): 21 pages as a comic would have them, written by main()
// (--double-page).

#include <QColor>
#include <QDir>
#include <QImage>
#include <QList>
#include <QPainter>

#include <algorithm>
#include <array>

#include "Cases.h"
#include "Pattern.h"

namespace tsuzuku::test_images {

namespace {

constexpr QSize kPageSize(1200, 1800);
constexpr QSize kAnimationSize(600, 900);
constexpr QRgb kInk = 0xFF282828;

// The pages that face each other in the book as it was made, the first of
// each pair on the right (right to left). Page 13 was put in later (an
// advertisement): from it on the pages pair otherwise, until a blank page
// goes before it (Shift+D). Each pair has a circle across the middle, half on
// the first page's left edge and half on the second's right edge: whole only
// when they are side by side as they face each other.
constexpr std::array<std::array<int, 2>, 9> kFacing{
    {{2, 3}, {4, 5}, {7, 8}, {9, 10}, {11, 12}, {14, 15}, {16, 17}, {18, 19}, {20, 21}}};

constexpr int kCover = 1;
constexpr int kSpread = 6;  // a spread: wider than high
constexpr int kNarrow = 9;  // narrower than the others
constexpr int kAdvertisement = 13;
constexpr int kTurned = 17;  // stored turned, upright by its EXIF orientation
constexpr int kGif = 18;
constexpr int kWebp = 19;
constexpr int kPageCount = 21;

// The pair of page number (from 0), and whether it is the pair's first page;
// -1 when it faces no other.
int PairOf(int number, bool* first)
{
    for (std::size_t pair = 0; pair < kFacing.size(); ++pair) {
        if (kFacing[pair][0] == number || kFacing[pair][1] == number) {
            *first = kFacing[pair][0] == number;
            return static_cast<int>(pair);
        }
    }
    return -1;
}

// A circle of colour centred at x across the page, low in it, as large as
// the page is high: the same on two pages of the same height.
void DrawCircle(QImage& image, double x, const QColor& colour)
{
    QPainter painter(&image);  // without antialiasing: GIF holds four colours
    painter.setPen(Qt::NoPen);
    painter.setBrush(colour);
    const double radius = image.height() * 0.22;
    painter.drawEllipse(QPointF(x, image.height() * 0.68), radius, radius);
}

// The page's half of its pair's circle: on the first page's left edge, the
// second's right edge.
void DrawHalfCircle(QImage& image, int number, const QColor& colour)
{
    bool first = false;
    if (PairOf(number, &first) >= 0) {
        DrawCircle(image, first ? 0.0 : image.width(), colour);
    }
}

QColor CircleColour(int number)
{
    bool first = false;
    const int pair = PairOf(number, &first);
    return QColor::fromHsv((pair * 83 + 20) % 360, 210, 190);
}

// A still page: its number at the top on a colour of its own; the cover
// framed, the advertisement striped in red; the spread's circle whole in its
// middle.
QImage StillPage(int number)
{
    const QSize size = number == kSpread   ? QSize(2 * kPageSize.width(), kPageSize.height())
                       : number == kNarrow ? QSize(kPageSize.width() * 5 / 6, kPageSize.height())
                                           : kPageSize;
    QImage page(size, QImage::Format_RGB32);
    const bool advertisement = number == kAdvertisement;
    page.fill(advertisement ? QColor(250, 250, 250)
                            : QColor::fromHsv((number * 37) % 360, 45, 240));
    {
        QPainter painter(&page);
        if (number == kCover) {
            painter.fillRect(page.rect(), QColor(40, 60, 110));
            painter.fillRect(page.rect().adjusted(60, 60, -60, -60), QColor(235, 225, 200));
        }
        if (advertisement) {
            for (int y = 0; y < size.height(); y += 300) {
                painter.fillRect(QRect(0, y, size.width(), 120), QColor(220, 50, 50));
            }
        }
    }
    if (number == kSpread) {
        DrawCircle(page, size.width() / 2.0, QColor(60, 120, 200));
    } else {
        DrawHalfCircle(page, number, CircleColour(number));
    }
    DrawNumber(page, QRect(0, size.height() / 12, size.width(), size.height() / 3), number, kInk);
    return page;
}

// A frame of the animations (18 and 19): the page at the top, the frame in
// the middle, how far along the bottom, and the pair's circle; in the colours
// of the counters (CounterFrame()), so that GIF can hold it.
QImage AnimationFrame(int number, int frame, int count)
{
    QImage image(kAnimationSize, QImage::Format_RGB32);
    image.fill(kCounterBackground);
    DrawHalfCircle(image, number, QColor::fromRgba(kCounterBar));
    const int width = image.width();
    const int height = image.height();
    DrawNumber(image, QRect(0, height / 20, width, height / 6), number, kCounterDigits);
    DrawNumber(image, QRect(width / 4, height / 4, width / 2, height / 5), frame, kCounterDigits);
    QPainter painter(&image);
    const int bar = std::max(1, height / 30);
    painter.fillRect(QRect(0, height - bar, width * frame / count, bar),
                     QColor::fromRgba(kCounterBar));
    painter.end();
    return image;
}

}  // namespace

bool WriteDoublePage(const QString& folder, QString* error)
{
    const QDir dir(folder);
    for (int number = 1; number <= kPageCount; ++number) {
        const QString name = QStringLiteral("%1").arg(number, 3, 10, QLatin1Char('0'));
        QByteArray bytes;
        if (number == kGif || number == kWebp) {
            // 18: 20 frames, 19: 30 frames, 0.1 s each: taking turns, the
            // rounds are told apart.
            const int count = number == kGif ? 20 : 30;
            QList<QImage> frames;
            for (int frame = 1; frame <= count; ++frame) {
                frames.append(AnimationFrame(number, frame, count));
            }
            const std::array<QColor, 4> palette{QColor::fromRgba(kCounterBackground),
                                                QColor::fromRgba(kCounterDigits),
                                                QColor::fromRgba(kCounterBar), QColor(0, 0, 0, 0)};
            bytes = number == kGif ? LoopingGif(kAnimationSize, frames, palette, 10)
                                   : LoopingWebp(kAnimationSize, frames, 100);
            if (!WriteFileTo(dir.filePath(name + (number == kGif ? QStringLiteral(".gif")
                                                                 : QStringLiteral(".webp"))),
                             bytes, error)) {
                return false;
            }
            continue;
        }
        // 17: stored lying on its side, as a camera would store a page held
        // upright (EXIF orientation 6): upright once turned, no spread.
        bytes = JpegOf(StillPage(number), number == kTurned ? 6 : 1);
        if (bytes.isEmpty()) {
            *error = QStringLiteral("cannot encode page %1").arg(number);
            return false;
        }
        if (!WriteFileTo(dir.filePath(name + QStringLiteral(".jpg")), bytes, error)) {
            return false;
        }
    }
    return true;
}

}  // namespace tsuzuku::test_images
