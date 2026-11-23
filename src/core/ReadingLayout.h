#pragma once

#include <QHash>
#include <QList>
#include <QSize>
#include <QtGlobal>

#include <utility>

namespace tsuzuku {

// The pages of the reading mode one under another in a column
// (docs/milestones/M14-reading-mode.md, 版面): every page as wide as the
// column, narrower ones enlarged, the column in the middle of the view.
// Where each page is, which ones are in view, which one is current, and
// where to scroll to keep the view still when the layout changes. Pure
// computation, for the reading panel, in pixels of the screen (physical),
// so that the pages join without a gap or an overlap.
//
// y is from the column's top; the scroll position is the column's y at the
// top of the view.
class ReadingLayout {
public:
    // The least and most of Options::width_percent.
    static constexpr int kMinWidthPercent = 20;
    static constexpr int kMaxWidthPercent = 100;

    struct Options {
        int width_percent = 100;  // the column: this much of the view's width (20-100)
        int max_width = 0;        // and no wider than this; 0: no limit
        int gap = 0;              // between two pages
        int end_height = 0;       // the block after the last page (一本的結尾)

        friend bool operator==(const Options&, const Options&) = default;
    };

    // A point of the column held still across a change: in page, how far
    // down it (0 its top, 1 its bottom; below 0 in the gap before it, past 1
    // below the last page).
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
    void SetViewSize(QSize size);
    void SetOptions(const Options& options);
    const Options& GetOptions() const { return options_; }

    int GetPageCount() const { return static_cast<int>(sizes_.size()); }
    bool IsEstimated(int page) const;
    // The column: as wide as the view, width_percent of it and max_width
    // allow (at least 1), in the middle (the left edge rounded down).
    int GetColumnWidth() const { return width_; }
    int GetColumnLeft() const;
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
    qint64 ClampScroll(qint64 scroll) const;

    // The first and last pages that meet [top, bottom); {-1, -1} for none.
    std::pair<int, int> GetPagesBetween(qint64 top, qint64 bottom) const;
    // The last page whose top is at or above y: in a gap the page above it,
    // above the column the first page; -1 without pages.
    int GetPageAt(qint64 y) const;
    // The page at the middle of the view (project_plan.md 3, 目前的頁).
    int GetCurrentPage(qint64 scroll) const;
    // → and ←: the scroll position of the next page's top (the last page's:
    // the end), and of the top of the page at the top of the view, or of the
    // page before when the view's top is there already.
    qint64 GetNextPageScroll(qint64 scroll) const;
    qint64 GetPreviousPageScroll(qint64 scroll) const;

    // Where the top of the view is, and where it is after a change.
    Anchor GetAnchor(qint64 scroll) const;
    qint64 GetScrollOf(const Anchor& anchor) const;

private:
    void Update();

    QList<QSize> sizes_;
    QHash<int, qint64> blocks_;
    QList<bool> estimated_;
    QList<qint64> tops_;
    QList<qint64> heights_;
    QSize view_;
    Options options_;
    int width_ = 1;
};

}  // namespace tsuzuku
