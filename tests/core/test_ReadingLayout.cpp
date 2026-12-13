#include <QList>
#include <QSize>
#include <QTest>

#include <utility>

#include "core/ReadingLayout.h"

namespace tsuzuku {

namespace {

// A layout of pages in a view of size, with options.
ReadingLayout Layout(const QList<QSize>& pages, QSize view,
                     const ReadingLayout::Options& options = {})
{
    ReadingLayout layout;
    layout.SetOptions(options);
    layout.SetViewSize(view);
    layout.SetPages(pages);
    return layout;
}

}  // namespace

class TestReadingLayout : public QObject {
    Q_OBJECT

private slots:
    void columnWidth_options_theWidthThatFitsTimesThePercent_data();
    void columnWidth_options_theWidthThatFitsTimesThePercent();
    void columnWidth_above100Percent_widerThanTheViewScrollsAcross();
    void originalSize_pages_asLargeAsTheyAreEachInTheMiddle();
    void yOf_anchor_thePointNotClamped();
    void columnLeft_narrowerColumn_inTheMiddle();
    void pageHeight_anyWidth_asWideAsTheColumnSmallerPagesEnlarged();
    void pageTop_gap_betweenPagesNotAfterTheLast();
    void height_endBlock_afterTheLastPage();
    void estimated_unknownSizes_asTheNearestKnownPage();
    void estimated_noneKnown_anUprightA4Page();
    void pagesBetween_range_thePagesItMeets();
    void pageAt_y_theLastPageWhoseTopIsAtOrAbove();
    void currentPage_scroll_thePageAtTheMiddleOfTheView();
    void maxScroll_column_theEndAtTheBottomOfTheView();
    void nextPageScroll_scroll_theNextPagesTopOrTheEnd();
    void previousPageScroll_scroll_thisPagesTopOrThePreviousOne();
    void minScroll_startBlock_scrolledToAboveTheFirstPage();
    void pageScroll_startBlock_theFirstPagesTopAndTheStart();
    void anchor_inTheStartBlock_keptAsAPartOfIt();
    void anchor_sizesReadAbove_theViewStaysOnTheSamePoint();
    void anchor_widthChanged_theSamePointOfThePage();
    void anchor_inTheGapAndPastTheEnd_keptThere();
    void noPages_nothingToShow();
    void blocks_anyWidth_theirOwnHeightNotEstimated();

    // Only shrinking (docs/milestones/M27-display-and-switching.md, 設計重點 1)
    void shrinkOnly_narrowerPages_asLargeAsTheyAreInTheMiddle();
    void shrinkOnly_widerColumn_pagesNoLargerThanTheyAre();
    void shrinkOnly_allNarrowerThanTheColumn_contentAsWideAsTheWidest();
    void shrinkOnly_originalSize_unchanged();
};

void TestReadingLayout::columnWidth_options_theWidthThatFitsTimesThePercent_data()
{
    // The width that fits is the view's, no wider than the maximum; 100% is
    // it (M14-01: before, the narrowest of the view, the percent of it and
    // the maximum, 20%-100%).
    QTest::addColumn<int>("view_width");
    QTest::addColumn<int>("percent");
    QTest::addColumn<int>("max_width");
    QTest::addColumn<int>("expected");

    QTest::newRow("the view") << 1000 << 100 << 0 << 1000;
    QTest::newRow("a percent") << 1000 << 80 << 0 << 800;
    QTest::newRow("a maximum") << 1000 << 100 << 600 << 600;
    QTest::newRow("a percent of the maximum") << 1000 << 80 << 700 << 560;
    QTest::newRow("half the maximum") << 1000 << 50 << 700 << 350;
    QTest::newRow("the view narrower than the maximum") << 500 << 100 << 700 << 500;
    QTest::newRow("rounded down") << 999 << 50 << 0 << 499;
    QTest::newRow("above 100%") << 1000 << 150 << 0 << 1500;
    QTest::newRow("above 100% of the maximum") << 1000 << 200 << 600 << 1200;
    QTest::newRow("the percent at its least") << 1000 << 5 << 0 << 200;
    QTest::newRow("the percent at its most") << 1000 << 500 << 0 << 4000;
    QTest::newRow("no view yet") << 0 << 100 << 0 << 1;
}

void TestReadingLayout::columnWidth_options_theWidthThatFitsTimesThePercent()
{
    QFETCH(int, view_width);
    QFETCH(int, percent);
    QFETCH(int, max_width);
    QFETCH(int, expected);

    const ReadingLayout layout = Layout({QSize(800, 1200)}, QSize(view_width, 700),
                                        {.width_percent = percent, .max_width = max_width});
    QCOMPARE(layout.GetColumnWidth(), expected);
}

void TestReadingLayout::columnWidth_above100Percent_widerThanTheViewScrollsAcross()
{
    // 150% of a view 1000 wide: the content 1500, scrolled across 0-500; its
    // left in the view follows the scroll, within that (M14-01).
    const ReadingLayout layout =
        Layout({QSize(800, 1200)}, QSize(1000, 700), {.width_percent = 150});
    QCOMPARE(layout.GetFitWidth(), 1000);
    QCOMPARE(layout.GetColumnWidth(), 1500);
    QCOMPARE(layout.GetContentWidth(), 1500);
    QCOMPARE(layout.GetPageWidth(0), 1500);
    QCOMPARE(layout.GetPageLeft(0), 0);
    QCOMPARE(layout.GetPageWidth(1), 0);  // none
    QCOMPARE(layout.GetPageHeight(0), 2250);
    QCOMPARE(layout.GetMaxScrollX(), 500);
    QCOMPARE(layout.ClampScrollX(-5), 0);
    QCOMPARE(layout.ClampScrollX(900), 500);
    QCOMPARE(layout.GetContentLeft(0), 0);
    QCOMPARE(layout.GetContentLeft(200), -200);
    QCOMPARE(layout.GetContentLeft(900), -500);
    // Narrower than the view: in the middle, not scrolled.
    const ReadingLayout narrower =
        Layout({QSize(800, 1200)}, QSize(1000, 700), {.width_percent = 80});
    QCOMPARE(narrower.GetMaxScrollX(), 0);
    QCOMPARE(narrower.GetContentLeft(300), 100);
}

void TestReadingLayout::originalSize_pages_asLargeAsTheyAreEachInTheMiddle()
{
    // M14-01: each page as large as it is; one not known yet as the nearest
    // known page before it; a block (a page that failed) as wide as the width
    // that fits. The content is the widest, each page in its middle.
    ReadingLayout layout =
        Layout({QSize(800, 1200), QSize(600, 900), QSize(1200, 1600), QSize(), QSize()},
               QSize(1000, 700), {.width_percent = 150, .original_size = true});
    layout.SetBlocks({{4, 300}});
    const QList<int> widths{800, 600, 1200, 1200, 1000};
    const QList<qint64> heights{1200, 900, 1600, 1600, 300};
    for (int page = 0; page < 5; ++page) {
        QCOMPARE(layout.GetPageWidth(page), widths.at(page));
        QCOMPARE(layout.GetPageHeight(page), heights.at(page));
        QCOMPARE(layout.GetPageLeft(page), (1200 - widths.at(page)) / 2);
    }
    QVERIFY(layout.IsEstimated(3));
    QCOMPARE(layout.GetContentWidth(), 1200);
    QCOMPARE(layout.GetMaxScrollX(), 200);
    QCOMPARE(layout.GetPageTop(4), 1200 + 900 + 1600 + 1600);
    QCOMPARE(layout.GetColumnWidth(), 1500);  // the percent's, kept for later
    // Narrower than the view: in its middle.
    layout.SetPages({QSize(800, 1200)});
    QCOMPARE(layout.GetContentWidth(), 800);
    QCOMPARE(layout.GetContentLeft(0), 100);
}

void TestReadingLayout::yOf_anchor_thePointNotClamped()
{
    // The point of an anchor, as GetScrollOf() before it is kept within the
    // column.
    const ReadingLayout layout =
        Layout({QSize(400, 800), QSize(400, 800)}, QSize(400, 500), {.end_height = 100});
    QCOMPARE(layout.GetYOf({.page = 1, .fraction = 0.5}), 1200);
    QCOMPARE(layout.GetYOf({.page = 1, .fraction = 1.1}), 1680);
    QCOMPARE(layout.GetScrollOf({.page = 1, .fraction = 1.1}), 1200);  // the most: 1700 - 500
    QCOMPARE(layout.GetYOf({}), 0);
}

void TestReadingLayout::columnLeft_narrowerColumn_inTheMiddle()
{
    QCOMPARE(Layout({QSize(800, 1200)}, QSize(1000, 700)).GetColumnLeft(), 0);
    QCOMPARE(Layout({QSize(800, 1200)}, QSize(1000, 700), {.width_percent = 80}).GetColumnLeft(),
             100);
    QCOMPARE(Layout({QSize(800, 1200)}, QSize(1001, 700), {.max_width = 600}).GetColumnLeft(),
             200);  // 401 / 2, rounded down
}

void TestReadingLayout::pageHeight_anyWidth_asWideAsTheColumnSmallerPagesEnlarged()
{
    // An upright page, a spread, a page narrower than the column (enlarged,
    // 2.1), and a strip with a height to round (800 / 3 x 1000).
    const ReadingLayout layout = Layout(
        {QSize(500, 1000), QSize(1000, 500), QSize(100, 200), QSize(300, 1001)}, QSize(800, 600));
    QCOMPARE(layout.GetColumnWidth(), 800);
    QCOMPARE(layout.GetPageHeight(0), 1600);
    QCOMPARE(layout.GetPageHeight(1), 400);
    QCOMPARE(layout.GetPageHeight(2), 1600);
    QCOMPARE(layout.GetPageHeight(3), 2669);  // 800 x 1001 / 300 = 2669.3
    QCOMPARE(layout.GetPageHeight(4), 0);     // none
    QCOMPARE(layout.GetPageHeight(-1), 0);
    for (int page = 0; page < 4; ++page) {
        QVERIFY(!layout.IsEstimated(page));
    }
}

void TestReadingLayout::pageTop_gap_betweenPagesNotAfterTheLast()
{
    const QList<QSize> pages{QSize(400, 800), QSize(400, 600), QSize(400, 400)};
    const ReadingLayout joined = Layout(pages, QSize(400, 500));
    QCOMPARE(joined.GetPageTop(0), 0);
    QCOMPARE(joined.GetPageTop(1), 800);  // right after the first: no gap, no overlap
    QCOMPARE(joined.GetPageTop(2), 1400);
    QCOMPARE(joined.GetHeight(), 1800);

    const ReadingLayout apart = Layout(pages, QSize(400, 500), {.gap = 10});
    QCOMPARE(apart.GetPageTop(1), 810);
    QCOMPARE(apart.GetPageTop(2), 1420);
    QCOMPARE(apart.GetHeight(), 1820);
    QCOMPARE(apart.GetEndTop(), 1820);
}

void TestReadingLayout::height_endBlock_afterTheLastPage()
{
    const ReadingLayout layout =
        Layout({QSize(400, 800), QSize(400, 600)}, QSize(400, 500), {.end_height = 250});
    QCOMPARE(layout.GetEndTop(), 1400);
    QCOMPARE(layout.GetHeight(), 1650);
}

void TestReadingLayout::estimated_unknownSizes_asTheNearestKnownPage()
{
    // ? ? 400x800 ? 400x400 ?: the first two as the first known page, the
    // others as the known page before them.
    const ReadingLayout layout = Layout(
        {QSize(), QSize(), QSize(400, 800), QSize(), QSize(400, 400), QSize()}, QSize(400, 500));
    const QList<qint64> heights{800, 800, 800, 800, 400, 400};
    for (int page = 0; page < heights.size(); ++page) {
        QCOMPARE(layout.GetPageHeight(page), heights.at(page));
    }
    QVERIFY(layout.IsEstimated(0));
    QVERIFY(layout.IsEstimated(1));
    QVERIFY(!layout.IsEstimated(2));
    QVERIFY(layout.IsEstimated(3));
    QVERIFY(!layout.IsEstimated(4));
    QVERIFY(layout.IsEstimated(5));
    QVERIFY(!layout.IsEstimated(6));  // none
}

void TestReadingLayout::estimated_noneKnown_anUprightA4Page()
{
    const ReadingLayout layout = Layout({QSize(), QSize()}, QSize(1000, 700));
    QCOMPARE(layout.GetPageHeight(0), 1414);
    QCOMPARE(layout.GetPageTop(1), 1414);
    QVERIFY(layout.IsEstimated(1));
}

void TestReadingLayout::pagesBetween_range_thePagesItMeets()
{
    // Pages at 0-800, 810-1410, 1420-1820.
    const ReadingLayout layout =
        Layout({QSize(400, 800), QSize(400, 600), QSize(400, 400)}, QSize(400, 500), {.gap = 10});
    using Range = std::pair<int, int>;
    QCOMPARE(layout.GetPagesBetween(0, 500), Range(0, 0));
    QCOMPARE(layout.GetPagesBetween(500, 1000), Range(0, 1));
    QCOMPARE(layout.GetPagesBetween(800, 810), Range(-1, -1));  // the gap only
    QCOMPARE(layout.GetPagesBetween(799, 810), Range(0, 0));
    QCOMPARE(layout.GetPagesBetween(805, 811), Range(1, 1));
    QCOMPARE(layout.GetPagesBetween(0, 5000), Range(0, 2));
    QCOMPARE(layout.GetPagesBetween(1820, 2000), Range(-1, -1));  // below the last
    QCOMPARE(layout.GetPagesBetween(-100, 0), Range(-1, -1));
    QCOMPARE(layout.GetPagesBetween(100, 100), Range(-1, -1));  // empty
}

void TestReadingLayout::pageAt_y_theLastPageWhoseTopIsAtOrAbove()
{
    const ReadingLayout layout =
        Layout({QSize(400, 800), QSize(400, 600), QSize(400, 400)}, QSize(400, 500), {.gap = 10});
    QCOMPARE(layout.GetPageAt(0), 0);
    QCOMPARE(layout.GetPageAt(799), 0);
    QCOMPARE(layout.GetPageAt(805), 0);  // the gap: the page above
    QCOMPARE(layout.GetPageAt(810), 1);
    QCOMPARE(layout.GetPageAt(1500), 2);
    QCOMPARE(layout.GetPageAt(100000), 2);
    QCOMPARE(layout.GetPageAt(-50), 0);
}

void TestReadingLayout::currentPage_scroll_thePageAtTheMiddleOfTheView()
{
    // Pages at 0-800, 800-1400, 1400-1800; a view 500 high: its middle is
    // 250 below the scroll position.
    const ReadingLayout layout =
        Layout({QSize(400, 800), QSize(400, 600), QSize(400, 400)}, QSize(400, 500));
    QCOMPARE(layout.GetCurrentPage(0), 0);
    QCOMPARE(layout.GetCurrentPage(549), 0);  // the middle at 799
    QCOMPARE(layout.GetCurrentPage(550), 1);  // at 800
    QCOMPARE(layout.GetCurrentPage(1300), 2);
}

void TestReadingLayout::maxScroll_column_theEndAtTheBottomOfTheView()
{
    const ReadingLayout layout =
        Layout({QSize(400, 800), QSize(400, 600)}, QSize(400, 500), {.end_height = 100});
    QCOMPARE(layout.GetMaxScroll(), 1000);  // 1500 high, a view of 500
    QCOMPARE(layout.ClampScroll(-20), 0);
    QCOMPARE(layout.ClampScroll(700), 700);
    QCOMPARE(layout.ClampScroll(5000), 1000);

    // No higher than the view: no scrolling.
    QCOMPARE(Layout({QSize(400, 300)}, QSize(400, 500)).GetMaxScroll(), 0);
}

void TestReadingLayout::nextPageScroll_scroll_theNextPagesTopOrTheEnd()
{
    // Pages at 0-800, 800-1400, 1400-1800, 1800-2600; a view of 500: the
    // end at 2100.
    const ReadingLayout layout = Layout(
        {QSize(400, 800), QSize(400, 600), QSize(400, 400), QSize(400, 800)}, QSize(400, 500));
    QCOMPARE(layout.GetNextPageScroll(0), 800);
    QCOMPARE(layout.GetNextPageScroll(300), 800);
    QCOMPARE(layout.GetNextPageScroll(800), 1400);
    QCOMPARE(layout.GetNextPageScroll(1400), 1800);
    QCOMPARE(layout.GetNextPageScroll(1800), 2100);  // the last page: the end
    QCOMPARE(layout.GetNextPageScroll(2100), 2100);
}

void TestReadingLayout::previousPageScroll_scroll_thisPagesTopOrThePreviousOne()
{
    const ReadingLayout layout = Layout(
        {QSize(400, 800), QSize(400, 600), QSize(400, 400), QSize(400, 800)}, QSize(400, 500));
    QCOMPARE(layout.GetPreviousPageScroll(1000), 800);  // inside page 2: its top
    QCOMPARE(layout.GetPreviousPageScroll(800), 0);     // at its top: page 1's
    QCOMPARE(layout.GetPreviousPageScroll(300), 0);
    QCOMPARE(layout.GetPreviousPageScroll(0), 0);
    QCOMPARE(layout.GetPreviousPageScroll(2100), 1800);  // the end: the last page's top
}

void TestReadingLayout::minScroll_startBlock_scrolledToAboveTheFirstPage()
{
    // The block before the first page (docs/milestones/
    // M27-display-and-switching.md, M27-02): above it, scrolled to below 0,
    // down to its height; the pages where they were.
    const ReadingLayout layout = Layout({QSize(400, 800), QSize(400, 600)}, QSize(400, 500),
                                        {.end_height = 100, .start_height = 150});
    QCOMPARE(layout.GetPageTop(0), 0);
    QCOMPARE(layout.GetHeight(), 1500);
    QCOMPARE(layout.GetMaxScroll(), 1000);
    QCOMPARE(layout.GetMinScroll(), -150);
    QCOMPARE(layout.ClampScroll(-500), -150);
    QCOMPARE(layout.ClampScroll(-20), -20);
    QCOMPARE(layout.GetPageAt(-100), 0);
    QCOMPARE(layout.GetCurrentPage(-150), 0);
    QCOMPARE(layout.GetPagesBetween(-150, 350), (std::pair<int, int>(0, 0)));

    // No higher than the view: from the block down to the first page's top.
    const ReadingLayout low =
        Layout({QSize(400, 300)}, QSize(400, 500), {.end_height = 100, .start_height = 150});
    QCOMPARE(low.GetMinScroll(), -150);
    QCOMPARE(low.GetMaxScroll(), 0);
    // Without pages, nothing to scroll to.
    QCOMPARE(Layout({}, QSize(400, 500), {.start_height = 150}).GetMinScroll(), 0);
}

void TestReadingLayout::pageScroll_startBlock_theFirstPagesTopAndTheStart()
{
    // Pages at 0-800 and 800-1400, the block before them 150 high: → from
    // the block goes to the first page's top; ← from there, to the start.
    const ReadingLayout layout =
        Layout({QSize(400, 800), QSize(400, 600)}, QSize(400, 500), {.start_height = 150});
    QCOMPARE(layout.GetNextPageScroll(-150), 0);
    QCOMPARE(layout.GetNextPageScroll(-1), 0);
    QCOMPARE(layout.GetNextPageScroll(0), 800);
    QCOMPARE(layout.GetPreviousPageScroll(300), 0);  // inside the first page: its top
    QCOMPARE(layout.GetPreviousPageScroll(0), -150);
    QCOMPARE(layout.GetPreviousPageScroll(-60), -150);
    QCOMPARE(layout.GetPreviousPageScroll(-150), -150);
}

void TestReadingLayout::anchor_inTheStartBlock_keptAsAPartOfIt()
{
    // The top of the view halfway into the block before the first page:
    // there however high the first page becomes (its size read); the block
    // twice as high, halfway into it still.
    ReadingLayout layout =
        Layout({QSize(), QSize(400, 600)}, QSize(400, 500), {.start_height = 100});
    QCOMPARE(layout.GetPageHeight(0), 600);  // estimated
    const ReadingLayout::Anchor anchor = layout.GetAnchor(-50);
    QCOMPARE(anchor.page, 0);
    QCOMPARE(anchor.fraction, -0.5);
    layout.SetPages({QSize(400, 1200), QSize(400, 600)});
    QCOMPARE(layout.GetScrollOf(anchor), -50);
    layout.SetOptions({.start_height = 200});
    QCOMPARE(layout.GetScrollOf(anchor), -100);
    QCOMPARE(layout.GetScrollOf(layout.GetAnchor(-200)), -200);
}

void TestReadingLayout::anchor_sizesReadAbove_theViewStaysOnTheSamePoint()
{
    // The view a quarter down page 3 (estimated as page 1), then the sizes
    // of pages 1 and 2 are read: still a quarter down page 3.
    ReadingLayout layout = Layout({QSize(400, 800), QSize(), QSize()}, QSize(400, 500));
    QCOMPARE(layout.GetPageTop(2), 1600);
    const qint64 scroll = 1800;  // 200 into page 3 (800 high)
    const ReadingLayout::Anchor anchor = layout.GetAnchor(scroll);
    QCOMPARE(anchor.page, 2);
    QCOMPARE(anchor.fraction, 0.25);

    layout.SetPages({QSize(400, 800), QSize(400, 400), QSize(400, 1200)});
    QCOMPARE(layout.GetPageTop(2), 1200);
    QCOMPARE(layout.GetScrollOf(anchor), 1500);  // 1200 + 1200 / 4
}

void TestReadingLayout::anchor_widthChanged_theSamePointOfThePage()
{
    ReadingLayout layout =
        Layout({QSize(400, 800), QSize(400, 800), QSize(400, 800)}, QSize(400, 500));
    const ReadingLayout::Anchor anchor = layout.GetAnchor(1000);  // 200 into page 2
    QCOMPARE(anchor.page, 1);

    layout.SetOptions({.width_percent = 50});  // pages 400 high
    QCOMPARE(layout.GetColumnWidth(), 200);
    QCOMPARE(layout.GetScrollOf(anchor), 500);  // 400 + 400 / 4

    layout.SetViewSize(QSize(800, 500));  // 400 wide again
    QCOMPARE(layout.GetScrollOf(anchor), 1000);
}

void TestReadingLayout::anchor_inTheGapAndPastTheEnd_keptThere()
{
    // Pages at 0-800 and 810-1610, the end block to 2110, a view of 300 (the
    // end at 1810): the top of the view in the gap is just above page 2;
    // past the last page, in the end block.
    ReadingLayout layout =
        Layout({QSize(400, 800), QSize(400, 800)}, QSize(400, 300), {.gap = 10, .end_height = 500});
    const ReadingLayout::Anchor in_gap = layout.GetAnchor(805);
    QCOMPARE(in_gap.page, 1);
    QVERIFY(in_gap.fraction < 0);
    QCOMPARE(layout.GetScrollOf(in_gap), 805);
    const ReadingLayout::Anchor past_end = layout.GetAnchor(1700);
    QCOMPARE(past_end.page, 1);
    QVERIFY(past_end.fraction > 1);
    QCOMPARE(layout.GetScrollOf(past_end), 1700);

    // Clamped to the column; an anchor of no page is the top.
    QCOMPARE(layout.GetScrollOf({.page = 1, .fraction = 5}), layout.GetMaxScroll());
    QCOMPARE(layout.GetScrollOf({.page = -1, .fraction = 0}), 0);
    QCOMPARE(layout.GetScrollOf({.page = 7, .fraction = 0.5}), 0);
}

void TestReadingLayout::noPages_nothingToShow()
{
    const ReadingLayout layout = Layout({}, QSize(400, 500), {.end_height = 100});
    QCOMPARE(layout.GetPageCount(), 0);
    QCOMPARE(layout.GetHeight(), 0);
    QCOMPARE(layout.GetMaxScroll(), 0);
    QCOMPARE(layout.GetPageAt(0), -1);
    QCOMPARE(layout.GetCurrentPage(0), -1);
    QCOMPARE(layout.GetPagesBetween(0, 500), (std::pair<int, int>(-1, -1)));
    QCOMPARE(layout.GetNextPageScroll(0), 0);
    QCOMPARE(layout.GetPreviousPageScroll(0), 0);
    QCOMPARE(layout.GetAnchor(0).page, -1);
}

void TestReadingLayout::blocks_anyWidth_theirOwnHeightNotEstimated()
{
    // A page that failed (M14-02): a block of its own height whatever the
    // column's width, in place of the height estimated from the page before;
    // the pages after it below it.
    ReadingLayout layout = Layout({QSize(500, 1000), QSize(), QSize(500, 1000)}, QSize(1000, 800));
    QVERIFY(layout.IsEstimated(1));
    QCOMPARE(layout.GetPageHeight(1), 2000);  // as the page before
    layout.SetBlocks({{1, 300}});
    QVERIFY(!layout.IsEstimated(1));
    QCOMPARE(layout.GetPageHeight(1), 300);
    QCOMPARE(layout.GetPageTop(2), 2300);
    ReadingLayout::Options options;
    options.width_percent = 50;
    layout.SetOptions(options);
    QCOMPARE(layout.GetPageHeight(0), 1000);
    QCOMPARE(layout.GetPageHeight(1), 300);
    layout.SetBlocks({});
    QCOMPARE(layout.GetPageHeight(1), 1000);
}

void TestReadingLayout::shrinkOnly_narrowerPages_asLargeAsTheyAreInTheMiddle()
{
    // In the percent, a page narrower than the column as large as it is, in
    // the column's middle; a wider one as wide as the column. One not known
    // yet as the nearest known page before it; a block as wide as the column.
    ReadingLayout layout =
        Layout({QSize(500, 1000), QSize(1000, 500), QSize(100, 200), QSize(), QSize()},
               QSize(800, 600), {.shrink_only = true});
    layout.SetBlocks({{4, 300}});
    QCOMPARE(layout.GetColumnWidth(), 800);
    QCOMPARE(layout.GetContentWidth(), 800);
    QCOMPARE(layout.GetMaxScrollX(), 0);
    const QList<int> widths{500, 800, 100, 100, 800};
    const QList<qint64> heights{1000, 400, 200, 200, 300};
    for (int page = 0; page < 5; ++page) {
        QCOMPARE(layout.GetPageWidth(page), widths.at(page));
        QCOMPARE(layout.GetPageHeight(page), heights.at(page));
        QCOMPARE(layout.GetPageLeft(page), (800 - widths.at(page)) / 2);
    }
    QVERIFY(layout.IsEstimated(3));
}

void TestReadingLayout::shrinkOnly_widerColumn_pagesNoLargerThanTheyAre()
{
    // At 150% the column is 1200 wide: a page 1000 wide stays so, one 1600
    // wide is 1200; the content scrolls across.
    const ReadingLayout layout = Layout({QSize(1000, 1500), QSize(1600, 800)}, QSize(800, 600),
                                        {.width_percent = 150, .shrink_only = true});
    QCOMPARE(layout.GetColumnWidth(), 1200);
    QCOMPARE(layout.GetPageWidth(0), 1000);
    QCOMPARE(layout.GetPageHeight(0), 1500);
    QCOMPARE(layout.GetPageWidth(1), 1200);
    QCOMPARE(layout.GetPageHeight(1), 600);
    QCOMPARE(layout.GetContentWidth(), 1200);
    QCOMPARE(layout.GetMaxScrollX(), 400);
}

void TestReadingLayout::shrinkOnly_allNarrowerThanTheColumn_contentAsWideAsTheWidest()
{
    // At 150% the column is 1200 wide, wider than the view, the pages
    // narrower: the content as wide as the widest, not scrolled across for
    // nothing. A block no wider than the view; without pages, the content
    // as wide as a block.
    ReadingLayout layout = Layout({QSize(500, 700), QSize(600, 800), QSize()}, QSize(800, 600),
                                  {.width_percent = 150, .shrink_only = true});
    QCOMPARE(layout.GetColumnWidth(), 1200);
    QCOMPARE(layout.GetContentWidth(), 600);
    QCOMPARE(layout.GetMaxScrollX(), 0);
    QCOMPARE(layout.GetContentLeft(0), 100);
    QCOMPARE(layout.GetPageLeft(0), 50);
    QCOMPARE(layout.GetPageWidth(2), 600);  // estimated as the page before
    layout.SetBlocks({{2, 300}});
    QCOMPARE(layout.GetBlockWidth(), 800);
    QCOMPARE(layout.GetPageWidth(2), 800);
    QCOMPARE(layout.GetPageHeight(2), 300);
    QCOMPARE(layout.GetContentWidth(), 800);
    QCOMPARE(layout.GetMaxScrollX(), 0);
    const ReadingLayout empty =
        Layout({}, QSize(800, 600), {.width_percent = 150, .shrink_only = true});
    QCOMPARE(empty.GetContentWidth(), 800);
    QCOMPARE(empty.GetMaxScrollX(), 0);
}

void TestReadingLayout::shrinkOnly_originalSize_unchanged()
{
    // The original size shows each page as large as it is anyway, a wider
    // one too.
    const ReadingLayout layout = Layout({QSize(1600, 800), QSize(400, 600)}, QSize(800, 600),
                                        {.original_size = true, .shrink_only = true});
    QCOMPARE(layout.GetPageWidth(0), 1600);
    QCOMPARE(layout.GetPageWidth(1), 400);
    QCOMPARE(layout.GetContentWidth(), 1600);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestReadingLayout)
#include "test_ReadingLayout.moc"
