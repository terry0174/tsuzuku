#include "ui/DebugOverlay.h"

#include <QEvent>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace tsuzuku {

namespace {

// Between the parts of a line.
const QString kGap = QStringLiteral("  ");

QString Milliseconds(double ms, int decimals)
{
    return QString::number(ms, 'f', decimals);
}

qint64 Megabytes(qint64 bytes)
{
    return std::llround(static_cast<double>(bytes) / static_cast<double>(qint64(1) << 20));
}

}  // namespace

DebugOverlay::DebugOverlay(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("debugOverlay"));
    setAttribute(Qt::WA_TransparentForMouseEvents);
    // Only the box is painted: the page shows around its rounded corners.
    setAttribute(Qt::WA_TranslucentBackground);
}

void DebugOverlay::AddPageLines(const Page& page)
{
    // 1. The page.
    QString name = page.name;
    if (!page.image_size.isEmpty()) {
        name += kGap + tr("%1 × %2").arg(page.image_size.width()).arg(page.image_size.height());
    }
    if (!page.format.isEmpty()) {
        name += kGap + page.format;
        if (!page.decoder.isEmpty()) {
            name += QStringLiteral(" · ") + page.decoder;
        }
    }
    lines_ << name;

    // 2. What loading it took, or why it failed.
    if (!page.error.isEmpty()) {
        lines_ << tr("Failed: %1").arg(page.error);
        return;
    }
    const QString decode = page.decoded_size.isEmpty()
                               ? tr("Decode %1 ms").arg(Milliseconds(page.decode_ms, 1))
                               : tr("Decode at %1 × %2 %3 ms")
                                     .arg(page.decoded_size.width())
                                     .arg(page.decoded_size.height())
                                     .arg(Milliseconds(page.decode_ms, 1));
    QString scale = tr("Not scaled");
    if (page.scaled && page.interpolation.isEmpty()) {
        scale = tr("Scale %1 ms").arg(Milliseconds(page.scale_ms, 1));
    } else if (page.scaled && page.scaled_part.isEmpty()) {
        scale = tr("Scale (%1) %2 ms").arg(page.interpolation, Milliseconds(page.scale_ms, 1));
    } else if (page.scaled) {
        scale = tr("Scale (%1, %2 × %3) %4 ms")
                    .arg(page.interpolation)
                    .arg(page.scaled_part.width())
                    .arg(page.scaled_part.height())
                    .arg(Milliseconds(page.scale_ms, 1));
    } else if (!page.interpolation.isEmpty()) {
        scale = tr("Scaled as drawn (%1)").arg(page.interpolation);
    }
    lines_ << tr("Read %1 ms").arg(Milliseconds(page.read_ms, 1)) + kGap + decode + kGap + scale;
}

void DebugOverlay::AddAnimationLine(const Animation& animation)
{
    // The frame shown, how its frames are kept, the last frame's times, the
    // waits for frames (docs/milestones/M12-animation.md, 效能).
    const QString megabytes = QString::number(
        static_cast<double>(animation.bytes) / static_cast<double>(qint64(1) << 20), 'f', 1);
    QString line = tr("Animation %1 / %2").arg(animation.frame + 1).arg(animation.frame_count);
    line += kGap + (animation.keep_all ? tr("All kept %1 MB").arg(megabytes)
                                       : tr("Decoded while playing %1 MB").arg(megabytes));
    if (animation.from_cache) {
        line += kGap + tr("From the cache");
    }
    if (animation.decoded > 0) {
        const QString decode = Milliseconds(animation.decode_ms, 1);
        line += kGap +
                (animation.frames_at_once > 1
                     ? tr("Decode %1 ms (%2 at once)").arg(decode).arg(animation.frames_at_once)
                     : tr("Decode %1 ms").arg(decode)) +
                kGap + tr("Scale %1 ms").arg(Milliseconds(animation.scale_ms, 1));
    }
    line += kGap +
            tr("Waits %1 (%2 ms)").arg(animation.waits).arg(Milliseconds(animation.waited_ms, 0));
    lines_ << line;
}

void DebugOverlay::SetInfo(const Info& info)
{
    lines_.clear();
    if (!info.name.isEmpty()) {
        // 1, 2. The page, or the double page's two in their order.
        AddPageLines(info);
        if (info.second) {
            AddPageLines(*info.second);
        }

        // 3. The turn to it, and where each page came from.
        const auto from = [](Source source) {
            return source == Source::Cache ? tr("cache", "where a page came from")
                                           : tr("read", "where a page came from");
        };
        if (!info.turn_ms) {
            lines_ << tr("Turn —");
        } else if (info.second && info.second_source) {
            lines_ << tr("Turn %1 ms (%2, %3)", "the turn, and where each of two pages came from")
                          .arg(Milliseconds(*info.turn_ms, 0), from(info.source),
                               from(*info.second_source));
        } else if (info.source == Source::Cache) {
            lines_ << tr("Turn %1 ms (cache)").arg(Milliseconds(*info.turn_ms, 0));
        } else {
            lines_ << tr("Turn %1 ms (read)").arg(Milliseconds(*info.turn_ms, 0));
        }
        // Their animations.
        if (info.animation) {
            AddAnimationLine(*info.animation);
        }
        if (info.second && info.second->animation) {
            AddAnimationLine(*info.second->animation);
        }
        // The double page: the sizes known of all the pages (3.3-2).
        if (info.sizes_read) {
            lines_
                << tr("Sizes read %1 / %2").arg(info.sizes_read->read).arg(info.sizes_read->total);
        }

        // 4. The pages around it: those before the bar, the nearest last,
        // then those after it.
        if (info.preload_pages <= 0) {
            lines_ << tr("Preload off");
        } else {
            QList<PreloadSlot> pages = info.preload;
            std::sort(pages.begin(), pages.end(), [](const PreloadSlot& a, const PreloadSlot& b) {
                return a.offset < b.offset;
            });
            QString line = tr("Preload");
            bool bar = false;
            for (const PreloadSlot& around : pages) {
                if (around.offset > 0 && !bar) {
                    line += kGap + u'|';
                    bar = true;
                }
                QString state;
                switch (around.state) {
                    case PreloadState::Cached:
                        state = QStringLiteral("✓");
                        break;
                    case PreloadState::Loading:
                        state = QStringLiteral("…");
                        break;
                    case PreloadState::Failed:
                        state = QStringLiteral("✗");
                        break;
                }
                // A minus sign, not a hyphen.
                const QString offset = around.offset < 0 ? QStringLiteral("−%1").arg(-around.offset)
                                                         : QStringLiteral("+%1").arg(around.offset);
                line += kGap + offset + u' ' + state;
            }
            if (!bar) {
                line += kGap + u'|';
            }
            lines_ << line;
        }

        // 5. The caches.
        AddCacheLine(info.page_cache, info.thumbnail_cache);
    }
    ShowLines();
}

void DebugOverlay::SetReadingInfo(const ReadingInfo& info)
{
    lines_.clear();
    if (info.current >= 0) {
        // 1. The page at the middle, the column and where the view is.
        lines_
            << tr("Page %1 / %2").arg(info.current + 1).arg(info.page_count) + kGap +
                   (info.original_size
                        ? tr("Original size (%1 px)").arg(info.column_width)
                        : tr("Width %1% (%2 px)").arg(info.width_percent).arg(info.column_width)) +
                   kGap + tr("Scroll %1 / %2").arg(info.scroll).arg(info.max_scroll);
        // 2. How fast it is drawn while it moves.
        lines_ << (info.frames_per_second > 0 ? tr("Frames %1 / s").arg(info.frames_per_second)
                                              : tr("Frames —"));
        // 3. Each page in view: where it came from, what it took.
        for (const ReadingPage& page : info.pages) {
            QString line = QString::number(page.index + 1) + kGap;
            if (page.loading) {
                line += QStringLiteral("…");
            } else if (page.failed) {
                line += tr("Failed");
            } else {
                line += page.source == Source::Cache
                            ? tr("cache", "where a page came from")
                            : tr("Read %1 ms").arg(Milliseconds(page.read_ms, 1)) + kGap +
                                  tr("Decode %1 ms").arg(Milliseconds(page.decode_ms, 1));
                if (page.scaled) {
                    line += kGap + tr("Scale %1 ms").arg(Milliseconds(page.scale_ms, 1));
                } else if (page.band_count > 0) {
                    line += kGap + tr("Bands %1 / %2").arg(page.bands).arg(page.band_count);
                } else {
                    line += kGap + tr("Not scaled");
                }
            }
            lines_ << line;
        }
        // 4. The sizes read, the pages preloaded, the caches.
        lines_ << tr("Sizes read %1 / %2").arg(info.sizes_read.read).arg(info.sizes_read.total);
        lines_ << (info.preload_pages > 0 ? tr("Preload %1").arg(info.preload_pages)
                                          : tr("Preload off"));
        AddCacheLine(info.page_cache, info.thumbnail_cache);
    }
    ShowLines();
}

void DebugOverlay::AddCacheLine(const std::optional<CacheUsage>& page_cache,
                                const std::optional<CacheUsage>& thumbnail_cache)
{
    QStringList caches;
    if (page_cache) {
        const CacheUsage& cache = *page_cache;
        caches << (cache.count == 1 ? tr("Page cache %1 / %2 MB (1 page)")
                                          .arg(Megabytes(cache.bytes))
                                          .arg(Megabytes(cache.max_bytes))
                                    : tr("Page cache %1 / %2 MB (%3 pages)")
                                          .arg(Megabytes(cache.bytes))
                                          .arg(Megabytes(cache.max_bytes))
                                          .arg(cache.count));
    }
    if (thumbnail_cache) {
        caches << tr("Thumbnail cache %1 / %2 MB")
                      .arg(Megabytes(thumbnail_cache->bytes))
                      .arg(Megabytes(thumbnail_cache->max_bytes));
    }
    if (!caches.isEmpty()) {
        lines_ << caches.join(kGap);
    }
}

void DebugOverlay::ShowLines()
{
    resize(sizeHint());
    update();
}

QSize DebugOverlay::sizeHint() const
{
    if (lines_.isEmpty()) {
        return QSize(0, 0);
    }
    const QFontMetrics metrics(TextFont());
    int width = 0;
    for (const QString& line : lines_) {
        width = std::max(width, metrics.horizontalAdvance(line));
    }
    const int padding = Padding();
    return QSize(width + 2 * padding,
                 metrics.lineSpacing() * static_cast<int>(lines_.size()) + 2 * padding);
}

void DebugOverlay::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        resize(sizeHint());
    }
}

void DebugOverlay::paintEvent(QPaintEvent* /*event*/)
{
    if (lines_.isEmpty()) {
        return;
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const int padding = Padding();
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 160));  // as the notices on the page
    painter.drawRoundedRect(rect(), padding, padding);
    painter.setFont(TextFont());
    painter.setPen(Qt::white);
    const QFontMetrics metrics(painter.font());
    int y = padding + metrics.ascent();
    for (const QString& line : lines_) {
        painter.drawText(padding, y, line);
        y += metrics.lineSpacing();
    }
}

QFont DebugOverlay::TextFont() const
{
    QFont text = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    if (font().pointSizeF() > 0) {
        text.setPointSizeF(font().pointSizeF());
    } else {
        text.setPixelSize(font().pixelSize());
    }
    return text;
}

int DebugOverlay::Padding() const
{
    return QFontMetrics(TextFont()).height() / 2;
}

}  // namespace tsuzuku
