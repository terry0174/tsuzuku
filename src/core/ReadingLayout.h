#pragma once

#include <QHash>
#include <QList>
#include <QSize>
#include <QtGlobal>

#include <utility>

namespace tsuzuku {

// The pages of the reading mode one under another in a column
// (docs/milestones/M14-reading-mode.md, 版面): every page as wide as the
// column, narrower ones enlarged; only shrinking, narrower ones as large as
// they are (docs/milestones/M27-display-and-switching.md, 設計重點 1); or, in
// the original size, each as large as it is (M14-01). Each page in the
// middle of the content, the content in the middle of the view; wider than
// the view, it scrolls across.
// Where each page is, which ones are in view, which one is current, and
// where to scroll to keep the view still when the layout changes. Pure
// computation, for the reading panel, in pixels of the screen (physical),
// so that the pages join without a gap or an overlap.
//
// y is from the column's top; the scroll position is the column's y at the
// top of the view. A block before the first page (一本的開頭, docs/milestones/
// M27-display-and-switching.md, M27-02) is above it, scrolled to only: from
// y 0 up, the scroll positions below 0.
class ReadingLayout {
public:
    // The least and most of Options::width_percent (M14-01: 100 before),
    // and the width that fits.
    static constexpr int kMinWidthPercent = 20;
    static constexpr int kMaxWidthPercent = 400;
    static constexpr int kFitWidthPercent = 100;

    struct Options {
        int width_percent = 100;     // the column: this much of the width that fits (20-400)
        int max_width = 0;           // the width that fits no wider than this; 0: no limit
        bool original_size = false;  // each page as large as it is (M14-01)
        bool shrink_only = false;    // a page narrower than the column as large as it is (M27)
        int gap = 0;                 // between two pages
        int end_height = 0;          // the block after the last page (一本的結尾)
        int start_height = 0;        // the block before the first page, above it (M27-02)

        friend bool operator==(const Options&, const Options&) = default;
    };

    // A point of the column held still across a change: in page, how far
    // down it (0 its top, 1 its bottom; below 0 in the gap before it, past 1
    // below the last page). Above the first page, in the block before it:
    // below 0, as a part of that block's height (M27-02).
    struct Anchor {
        int page = -1;
        double fraction = 0;
    };

    // An upright A4 page, for the sizes when none is known.
    static constexpr QSize kAssumedPageSize{1000, 1414};

    // The pages' sizes as shown (turned upright by their orientation). An
    // empty size is not known yet: the page is estimated as the nearest
    // page before it that is known (after it, for the first ones), else as
    // kAssumedPageSize.
    void SetPages(const QList<QSize>& sizes);
    // Pages shown as blocks of a height of their own (at least 1), whatever
    // the column's width, in place of their sizes: those that failed, as
    // high as their error (M14-02). Not estimated.
    void SetBlocks(const QHash<int, qint64>& heights);
    // Whether page is laid out as a block (SetBlocks()).
    bool IsBlock(int page) const { return blocks_.contains(page); }
    void SetViewSize(QSize size);
    void SetOptions(const Options& options);
    const Options& GetOptions() const { return options_; }

    int GetPageCount() const { return static_cast<int>(sizes_.size()); }
    bool IsEstimated(int page) const;
    // The width that fits: the view's, no wider than max_width (at least 1).
    int GetFitWidth() const { return fit_width_; }
    // The column: width_percent of the width that fits (at least 1); also in
    // the original size, to go back to.
    int GetColumnWidth() const { return width_; }
    // The pages' widest: the column; in the original size or only
    // shrinking, the widest page (or block), without pages the width a block
    // has.
    int GetContentWidth() const { return content_width_; }
    // The width of a block (SetBlocks()): the column's; in the original size
    // the width that fits, only shrinking no wider than it.
    int GetBlockWidth() const { return block_width_; }
    // A page's width, and its left in the content (in its middle, rounded
    // down); 0 outside. In the original size or only shrinking, a page not
    // known yet is as large as the nearest known one before it.
    int GetPageWidth(int page) const;
    int GetPageLeft(int page) const;
    // The content's left in the view, scrolled across by scroll_x: in the
    // middle (rounded down) when no wider than the view.
    int GetContentLeft(qint64 scroll_x) const;
    int GetColumnLeft() const { return GetContentLeft(0); }
    // How far the content scrolls across: as much as it is wider than the
    // view.
    qint64 GetMaxScrollX() const;
    qint64 ClampScrollX(qint64 scroll_x) const;
    // The page's top and height in the column; 0 outside.
    qint64 GetPageTop(int page) const;
    qint64 GetPageHeight(int page) const;
    // The pages, the gaps between them and the end block; the end block
    // begins at the last page's bottom.
    qint64 GetHeight() const;
    qint64 GetEndTop() const;
    // The scroll position at the end, with the end block at the bottom of
    // the view; 0 when the column is no higher than the view.
    qint64 GetMaxScroll() const;
    // At the start, with the block before the first page at the top of the
    // view: -start_height; 0 without pages.
    qint64 GetMinScroll() const;
    qint64 ClampScroll(qint64 scroll) const;

    // The first and last pages that meet [top, bottom); {-1, -1} for none.
    std::pair<int, int> GetPagesBetween(qint64 top, qint64 bottom) const;
    // The last page whose top is at or above y: in a gap the page above it,
    // above the column the first page; -1 without pages.
    int GetPageAt(qint64 y) const;
    // The page at the middle of the view (project_plan.md 3, 目前的頁).
    int GetCurrentPage(qint64 scroll) const;
    // → and ←: the scroll position of the next page's top (the last page's:
    // the end; above the first page, its top), and of the top of the page at
    // the top of the view, or of the page before when the view's top is
    // there already (the first page's: the start).
    qint64 GetNextPageScroll(qint64 scroll) const;
    qint64 GetPreviousPageScroll(qint64 scroll) const;

    // Where the top of the view is, and where it is after a change; the
    // point of the column there, not clamped.
    Anchor GetAnchor(qint64 scroll) const;
    qint64 GetScrollOf(const Anchor& anchor) const;
    qint64 GetYOf(const Anchor& anchor) const;

private:
    void Update();

    QList<QSize> sizes_;
    QHash<int, qint64> blocks_;
    QList<bool> estimated_;
    QList<qint64> tops_;
    QList<qint64> heights_;
    QSize view_;
    Options options_;
    QList<int> widths_;
    int fit_width_ = 1;
    int width_ = 1;
    int block_width_ = 1;
    int content_width_ = 1;
};

}  // namespace tsuzuku
