#pragma once

#include <QList>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <optional>

namespace tsuzuku {

// The debug overlay of the preview mode (F12, docs/milestones/
// M8-cache-and-timing.md, 圖 1): in the top left corner of the page, the page
// shown and what loading and showing it took, the pages preloaded around it
// and the caches. Light text on a translucent dark box, as the notices on the
// page; the clicks go through to the page.
class DebugOverlay : public QWidget {
    Q_OBJECT

public:
    // Where the page shown came from: read for it, or the cache.
    enum class Source { Read, Cache };
    // A page around the one shown: in the cache, still to come, or failed.
    enum class PreloadState { Cached, Loading, Failed };
    struct PreloadSlot {
        int offset = 0;  // from the page shown: -1 the one before, 1 the next
        PreloadState state = PreloadState::Loading;
    };
    struct CacheUsage {
        qint64 bytes = 0;
        qint64 max_bytes = 0;
        int count = -1;  // the pages in it; less than 0 when not shown
    };
    // The animation of the page (docs/milestones/M12-animation.md, 效能).
    struct Animation {
        int frame = 0;  // shown, from 0
        int frame_count = 0;
        bool keep_all = true;     // all its frames kept, or decoded while it plays
        qint64 bytes = 0;         // what its frames take
        bool from_cache = false;  // its frames came from the page cache
        int decoded = 0;          // frames decoded since it was shown
        double decode_ms = 0.0;   // the last frame's
        double scale_ms = 0.0;
        int frames_at_once = 1;  // decoded at once, each on its own (同時解碼)
        int waits = 0;           // times it waited for frames
        double waited_ms = 0.0;
    };
    // A page shown, and what loading it took: the double page shows two
    // (docs/milestones/M13-double-page.md).
    struct Page {
        QString name;      // of the file
        QSize image_size;  // upright; empty when it failed
        QString format;    // e.g. "JPEG"
        QString decoder;   // e.g. "libjpeg-turbo 3.2.1"
        QString error;     // why it failed, in words; empty when it did not
        // Decoded smaller than the image (縮小解碼): that size; empty otherwise.
        QSize decoded_size;
        double read_ms = 0.0;
        double decode_ms = 0.0;
        double scale_ms = 0.0;
        // Scaled for the screen beforehand (shrunk, or enlarged by bicubic or
        // Lanczos), not drawn from the whole image.
        bool scaled = false;
        // With what it is scaled (docs/milestones/M11-interpolation.md, 效能),
        // as the panel names it, e.g. "Lanczos", "Auto: Bicubic": beforehand,
        // or as it is drawn unless scaled; empty when not said (100%).
        QString interpolation;
        // Of a page enlarged beyond the view, the size of its part scaled
        // (the part in view); empty when the whole page was.
        QSize scaled_part;
        std::optional<Animation> animation;  // none for other pages
    };
    // The double page reads the sizes of all the pages: how many are known.
    struct SizesRead {
        int read = 0;
        int total = 0;
    };
    // What it shows: the page, the first of the double page's two. Nothing
    // without a name.
    struct Info : Page {
        std::optional<Page> second;  // the double page's other page
        // From turning to the page (the pages) to drawing it; unknown until it
        // is drawn. Where it came from; the other page's too.
        std::optional<double> turn_ms;
        Source source = Source::Read;
        std::optional<Source> second_source;
        std::optional<SizesRead> sizes_read;  // in the double page
        int preload_pages = 0;                // on each side; 0 when the pages are not preloaded
        QList<PreloadSlot> preload;
        std::optional<CacheUsage> page_cache;
        std::optional<CacheUsage> thumbnail_cache;
    };

    // A page in view of the reading mode (docs/milestones/M14-reading-mode.md,
    // 測試的做法), and what loading it took.
    struct ReadingPage {
        int index = 0;  // from 0
        bool loading = false;
        bool failed = false;
        Source source = Source::Read;  // read for the view, or the cache
        double read_ms = 0.0;
        double decode_ms = 0.0;
        double scale_ms = 0.0;
        bool scaled = false;  // shrunk to the column beforehand, not drawn from the image
        int bands = 0;        // of a page enlarged in bands: those scaled now
        int band_count = 0;   // and all its bands; 0 for the others
    };
    // What the reading mode's shows: nothing without a page at the middle.
    struct ReadingInfo {
        int current = -1;  // the page at the middle of the view, from 0
        int page_count = 0;
        int width_percent = 100;
        bool original_size = false;  // M14-01: column_width the widest page then
        int column_width = 0;        // in physical pixels
        qint64 scroll = 0;           // the top of the view, in physical pixels
        qint64 max_scroll = 0;
        // Drawn while the view moved, in the last second; 0 when it did not.
        int frames_per_second = 0;
        QList<ReadingPage> pages;  // in view, from the top
        SizesRead sizes_read;
        int preload_pages = 0;  // on each side; 0 when none are
        std::optional<CacheUsage> page_cache;
        std::optional<CacheUsage> thumbnail_cache;
    };

    explicit DebugOverlay(QWidget* parent = nullptr);

    // Shows info: its lines, at the size that fits them.
    void SetInfo(const Info& info);
    void SetReadingInfo(const ReadingInfo& info);
    // The lines shown (tests).
    const QStringList& GetLines() const { return lines_; }

    QSize sizeHint() const override;

protected:
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    // The lines of page: its name, size and format; what loading it took, or
    // why it failed.
    void AddPageLines(const Page& page);
    void AddAnimationLine(const Animation& animation);
    // The caches' use of their limits, on a line.
    void AddCacheLine(const std::optional<CacheUsage>& page_cache,
                      const std::optional<CacheUsage>& thumbnail_cache);
    // Lays out and draws the lines set.
    void ShowLines();
    // Of fixed width, so that the numbers stay in place as they change; as
    // large as the interface's.
    QFont TextFont() const;
    int Padding() const;

    QStringList lines_;
};

}  // namespace tsuzuku
