#include <QList>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTest>

#include "core/PagePairing.h"

namespace tsuzuku {

namespace {

// The pages from one letter each: p upright, W wide (a spread), S square,
// A an upright animation, ? not known yet (no size). For the threshold
// (M27), width ÷ height: w 1.10, E 1.30, X 1.40, M 2.00, L 3.00.
QList<PageShape> Pages(const QString& kinds)
{
    QList<PageShape> pages;
    for (const QChar kind : kinds) {
        switch (kind.unicode()) {
            case 'p':
                pages.append(PageShape{QSize(1000, 1500)});
                break;
            case 'W':
                pages.append(PageShape{QSize(2000, 1500)});
                break;
            case 'w':
                pages.append(PageShape{QSize(1100, 1000)});
                break;
            case 'E':
                pages.append(PageShape{QSize(1300, 1000)});
                break;
            case 'X':
                pages.append(PageShape{QSize(1400, 1000)});
                break;
            case 'M':
                pages.append(PageShape{QSize(2000, 1000)});
                break;
            case 'L':
                pages.append(PageShape{QSize(3000, 1000)});
                break;
            case 'S':
                pages.append(PageShape{QSize(1500, 1500)});
                break;
            case 'A':
                pages.append(PageShape{QSize(1000, 1500), true});
                break;
            case '?':
                pages.append(PageShape{});
                break;
            default:
                qFatal("unknown page kind %c", kind.toLatin1());
        }
    }
    return pages;
}

// The pages shifted, counted from 1 as the plan does.
QSet<int> Shifted(const QList<int>& pages_from_one)
{
    QSet<int> pages;
    for (const int page : pages_from_one) {
        pages.insert(page - 1);
    }
    return pages;
}

// The spreads as the plan writes them: "[1] [2 3] [_ 13]", the pages counted
// from 1 in the reading order, _ for the blank page.
QString Describe(const QList<Spread>& spreads)
{
    QStringList parts;
    for (const Spread& spread : spreads) {
        QStringList places;  // not "slots": a Qt macro
        for (int slot = 0; slot < spread.GetSlotCount(); ++slot) {
            const int page = spread.GetPageAt(slot);
            places.append(page < 0 ? QStringLiteral("_") : QString::number(page + 1));
        }
        parts.append(QStringLiteral("[%1]").arg(places.join(QLatin1Char(' '))));
    }
    return parts.join(QLatin1Char(' '));
}

QString Pair(const QString& kinds, const PairingOptions& options = {},
             const QList<int>& shifted = {}, const QList<int>& after = {})
{
    return Describe(PagePairing::Pair(Pages(kinds), options, Shifted(shifted), Shifted(after)));
}

// What is wrong with the spreads of pages; nothing when they keep the rules
// that hold for every book. shifted: the pages with a blank page before
// them; after: those with one after them (M13-01).
const char* FindFault(const QList<PageShape>& pages, const PairingOptions& options,
                      const QSet<int>& shifted, const QSet<int>& after,
                      const QList<Spread>& spreads)
{
    int next_page = 0;
    for (qsizetype s = 0; s < spreads.size(); ++s) {
        const Spread& spread = spreads[s];
        if (spread.page_count != 1 && spread.page_count != 2) {
            return "a spread of neither 1 nor 2 pages";
        }
        if (spread.blank_slot < -1 || spread.blank_slot > 1 ||
            (spread.blank_slot >= 0 && spread.page_count != 1)) {
            return "a blank page in a wrong slot";
        }
        if (spread.first_page != next_page) {
            return "a page missing, repeated or out of order";
        }
        next_page += spread.page_count;

        // [_ q]: q is shifted, or the page before it has a blank page after
        // it. [p _]: p has a blank page after it, or the next spread begins
        // with a shifted page, without a blank page of its own.
        if (spread.blank_slot == 0 && !shifted.contains(spread.first_page) &&
            !after.contains(spread.first_page - 1)) {
            return "a blank page before a page not shifted";
        }
        if (spread.blank_slot == 1 && !after.contains(spread.first_page) &&
            (s + 1 == spreads.size() || !shifted.contains(spreads[s + 1].first_page) ||
             spreads[s + 1].blank_slot == 0)) {
            return "a blank page after a page not before a shifted one";
        }
        for (int page = spread.first_page; page <= spread.GetLastPage(); ++page) {
            if (PagePairing::IsAlone(page, pages[page], options) && spread.GetSlotCount() != 1) {
                return "a page that is alone shown with another";
            }
        }
    }
    if (next_page != pages.size()) {
        return "pages missing at the end";
    }
    // A shifted page shown with a partner has the blank page right before it.
    for (const int page : shifted) {
        if (page < 0 || page >= pages.size() || PagePairing::IsAlone(page, pages[page], options)) {
            continue;
        }
        const int s = PagePairing::FindSpread(spreads, page);
        const bool blank_before =
            spreads[s].blank_slot == 0 ||
            (s > 0 && spreads[s - 1].blank_slot == 1 && spreads[s].first_page == page);
        if (!blank_before) {
            return "a shifted page without a blank page before it";
        }
    }
    // A page with a blank page after it, before a page that can take a
    // partner: the blank page right after it, in its spread or the next.
    for (const int page : after) {
        if (page < 0 || page + 1 >= pages.size() ||
            PagePairing::IsAlone(page + 1, pages[page + 1], options)) {
            continue;
        }
        const int s = PagePairing::FindSpread(spreads, page);
        const int next = PagePairing::FindSpread(spreads, page + 1);
        const bool blank_after =
            (spreads[s].blank_slot == 1 && spreads[s].first_page == page) ||
            (spreads[next].blank_slot == 0 && spreads[next].first_page == page + 1);
        if (!blank_after) {
            return "a page without the blank page after it";
        }
    }
    return nullptr;
}

}  // namespace

class TestPagePairing : public QObject {
    Q_OBJECT

private slots:
    void pair_noPages_noSpreads();
    void pair_uprightPages_pairedInOrder_data();
    void pair_uprightPages_pairedInOrder();
    void pair_widePage_alone_data();
    void pair_widePage_alone();
    void pair_squarePage_notWide();
    void pair_sizeNotKnown_countsAsUpright();
    void pair_shiftedPage_blankPageGoesBeforeIt_data();
    void pair_shiftedPage_blankPageGoesBeforeIt();
    void pair_blankPageLeftAlone_leftOut_data();
    void pair_blankPageLeftAlone_leftOut();
    void pair_shiftedOutOfRange_ignored();
    void pair_blankPageAfter_goesRightAfterThePage_data();
    void pair_blankPageAfter_goesRightAfterThePage();
    void pair_anyBook_blankPagesAfter_everyPageOnceInOrder();
    void pair_animation_aloneOnlyWhenSet_data();
    void pair_animation_aloneOnlyWhenSet();
    void pair_anyBook_everyPageOnceInOrder();
    void pair_widePageRatio_eachThreshold_widerPagesAlone_data();
    void pair_widePageRatio_eachThreshold_widerPagesAlone();
    void pair_coverBesideABlankPage_whenAloneByItsRuleOnly_data();
    void pair_coverBesideABlankPage_whenAloneByItsRuleOnly();
    void pair_coverBesideABlankPage_withoutTheCoverAlone_nothing();

    void isAlone_options_coverWidePageAndAnimation_data();
    void isAlone_options_coverWidePageAndAnimation();
    void isAlone_defaultThreshold_wideAsIn1_2_0();
    void isAlone_widePageRatio_onlyAboveTheThreshold_data();
    void isAlone_widePageRatio_onlyAboveTheThreshold();

    void spread_slots_pagesInReadingOrderWithTheBlankPage();

    void findSpread_page_theSpreadHoldingIt_data();
    void findSpread_page_theSpreadHoldingIt();
    void findSpread_outOfRange_none();
};

void TestPagePairing::pair_noPages_noSpreads()
{
    QVERIFY(PagePairing::Pair({}, {}, {}).isEmpty());
    QVERIFY(PagePairing::Pair({}, {}, {0, 3}).isEmpty());
}

void TestPagePairing::pair_uprightPages_pairedInOrder_data()
{
    QTest::addColumn<QString>("kinds");
    QTest::addColumn<bool>("first_page_single");
    QTest::addColumn<QString>("expected");

    QTest::newRow("one page, cover") << "p" << true << "[1]";
    QTest::newRow("one page") << "p" << false << "[1]";
    QTest::newRow("even, cover") << "pppppp" << true << "[1] [2 3] [4 5] [6]";
    QTest::newRow("odd, cover") << "ppppp" << true << "[1] [2 3] [4 5]";
    QTest::newRow("even") << "pppppp" << false << "[1 2] [3 4] [5 6]";
    QTest::newRow("odd") << "ppppp" << false << "[1 2] [3 4] [5]";
}

void TestPagePairing::pair_uprightPages_pairedInOrder()
{
    QFETCH(QString, kinds);
    QFETCH(bool, first_page_single);
    QFETCH(QString, expected);

    QCOMPARE(Pair(kinds, {.first_page_single = first_page_single}), expected);
}

void TestPagePairing::pair_widePage_alone_data()
{
    QTest::addColumn<QString>("kinds");
    QTest::addColumn<bool>("wide_page_single");
    QTest::addColumn<QString>("expected");

    // The plan's example: page 6 is a spread.
    QTest::newRow("spread after a pair")
        << "pppppWppppp" << true << "[1] [2 3] [4 5] [6] [7 8] [9 10] [11]";
    QTest::newRow("spread after a page left alone")
        << "ppppWpp" << true << "[1] [2 3] [4] [5] [6 7]";
    QTest::newRow("two spreads") << "pWWpp" << true << "[1] [2] [3] [4 5]";
    QTest::newRow("spread as the cover") << "Wppp" << true << "[1] [2 3] [4]";
    QTest::newRow("spread last") << "pppW" << true << "[1] [2 3] [4]";
    QTest::newRow("spreads paired when the setting is off")
        << "pppWppp" << false << "[1] [2 3] [4 5] [6 7]";
}

void TestPagePairing::pair_widePage_alone()
{
    QFETCH(QString, kinds);
    QFETCH(bool, wide_page_single);
    QFETCH(QString, expected);

    QCOMPARE(Pair(kinds, {.wide_page_single = wide_page_single}), expected);
}

void TestPagePairing::pair_squarePage_notWide()
{
    // Wide is wider than high: a square page is paired.
    QCOMPARE(Pair(QStringLiteral("pSpp")), QStringLiteral("[1] [2 3] [4]"));
}

void TestPagePairing::pair_sizeNotKnown_countsAsUpright()
{
    // Until the header is read the page counts as upright: paired, also when
    // it turns out to be a spread.
    QCOMPARE(Pair(QStringLiteral("p??p?")), QStringLiteral("[1] [2 3] [4 5]"));
}

void TestPagePairing::pair_shiftedPage_blankPageGoesBeforeIt_data()
{
    QTest::addColumn<QString>("kinds");
    QTest::addColumn<bool>("first_page_single");
    QTest::addColumn<QList<int>>("shifted");
    QTest::addColumn<QString>("expected");

    // The plan's example: page 13 is an advert put in; shifting it puts the
    // pages after it back in their pairs.
    const QString book = QStringLiteral("pppppWppppppppppppppp");
    QTest::newRow("not shifted") << book << true << QList<int>{}
                                 << "[1] [2 3] [4 5] [6] [7 8] [9 10] [11 12] [13 14] [15 16] "
                                    "[17 18] [19 20] [21]";
    QTest::newRow("shifted at the first page of a pair")
        << book << true << QList<int>{13}
        << "[1] [2 3] [4 5] [6] [7 8] [9 10] [11 12] [_ 13] [14 15] [16 17] [18 19] [20 21]";
    // A blank page is paired as a page: after a page left without a partner,
    // it is that page's partner, and the shifted page begins the next pair.
    QTest::newRow("shifted at the second page of a pair")
        << "pppppp" << true << QList<int>{3} << "[1] [2 _] [3 4] [5 6]";
    QTest::newRow("two pages in a row")
        << "pppppp" << true << QList<int>{2, 3} << "[1] [_ 2] [_ 3] [4 5] [6]";
    QTest::newRow("two places") << "pppppppp" << true << QList<int>{2, 6}
                                << "[1] [_ 2] [3 4] [5 _] [6 7] [8]";
    QTest::newRow("the first page, not alone")
        << "pppp" << false << QList<int>{1} << "[_ 1] [2 3] [4]";
    QTest::newRow("the last page, alone") << "pppp" << true << QList<int>{4} << "[1] [2 3] [_ 4]";
    QTest::newRow("the last page of a pair")
        << "ppppp" << true << QList<int>{5} << "[1] [2 3] [4 _] [5]";
    // Shifted while not known yet, found to be a spread later: a page without
    // a partner before it takes the blank page as one.
    QTest::newRow("before a spread after a page left alone")
        << "ppppWp" << true << QList<int>{5} << "[1] [2 3] [4 _] [5] [6]";
}

void TestPagePairing::pair_shiftedPage_blankPageGoesBeforeIt()
{
    QFETCH(QString, kinds);
    QFETCH(bool, first_page_single);
    QFETCH(QList<int>, shifted);
    QFETCH(QString, expected);

    QCOMPARE(Pair(kinds, {.first_page_single = first_page_single}, shifted), expected);
}

void TestPagePairing::pair_blankPageLeftAlone_leftOut_data()
{
    QTest::addColumn<QString>("kinds");
    QTest::addColumn<QList<int>>("shifted");
    QTest::addColumn<QString>("expected");

    // A blank page is never alone in a spread: one with nothing to go with is
    // left out.
    QTest::newRow("before the cover") << "pppp" << QList<int>{1} << "[1] [2 3] [4]";
    // Shifted while not known yet, found to be a spread later.
    QTest::newRow("before a spread after a pair")
        << "pppWpp" << QList<int>{4} << "[1] [2 3] [4] [5 6]";
}

void TestPagePairing::pair_blankPageLeftAlone_leftOut()
{
    QFETCH(QString, kinds);
    QFETCH(QList<int>, shifted);
    QFETCH(QString, expected);

    QCOMPARE(Pair(kinds, {}, shifted), expected);
}

void TestPagePairing::pair_shiftedOutOfRange_ignored()
{
    const QList<Spread> spreads = PagePairing::Pair(Pages(QStringLiteral("ppppp")), {}, {-1, 5, 9});

    QCOMPARE(Describe(spreads), QStringLiteral("[1] [2 3] [4 5]"));
}

void TestPagePairing::pair_blankPageAfter_goesRightAfterThePage_data()
{
    // M13-01: a blank page after the page (插入下一頁) instead of before it.
    QTest::addColumn<QString>("kinds");
    QTest::addColumn<QList<int>>("before");
    QTest::addColumn<QList<int>>("after");
    QTest::addColumn<QString>("expected");

    // The plan's example: the advert 13 on the right, the blank page beside
    // it, the pages after it back in their pairs.
    const QString book = QStringLiteral("pppppWppppppppppppppp");
    QTest::newRow("after the first page of a pair")
        << book << QList<int>{} << QList<int>{13}
        << "[1] [2 3] [4 5] [6] [7 8] [9 10] [11 12] [13 _] [14 15] [16 17] [18 19] [20 21]";
    QTest::newRow("after the second page of a pair")
        << "pppppp" << QList<int>{} << QList<int>{3} << "[1] [2 3] [_ 4] [5 6]";
    // A page alone has the blank page with the next one.
    QTest::newRow("after the cover")
        << "pppppp" << QList<int>{} << QList<int>{1} << "[1] [_ 2] [3 4] [5 6]";
    QTest::newRow("after a spread")
        << "ppppWpp" << QList<int>{} << QList<int>{5} << "[1] [2 3] [4] [5] [_ 6] [7]";
    QTest::newRow("after the last page")
        << "pppp" << QList<int>{} << QList<int>{4} << "[1] [2 3] [4 _]";
    // Nothing to pair with: left out.
    QTest::newRow("after a spread before a spread")
        << "pWWpp" << QList<int>{} << QList<int>{2} << "[1] [2] [3] [4 5]";
    QTest::newRow("after the last page, a spread")
        << "pppW" << QList<int>{} << QList<int>{4} << "[1] [2 3] [4]";
    // Before one page and after another.
    QTest::newRow("before and after")
        << "pppppppp" << QList<int>{6} << QList<int>{2} << "[1] [2 _] [3 4] [5 _] [6 7] [8]";
}

void TestPagePairing::pair_blankPageAfter_goesRightAfterThePage()
{
    QFETCH(QString, kinds);
    QFETCH(QList<int>, before);
    QFETCH(QList<int>, after);
    QFETCH(QString, expected);

    QCOMPARE(Pair(kinds, {}, before, after), expected);
}

void TestPagePairing::pair_anyBook_blankPagesAfter_everyPageOnceInOrder()
{
    // Every book of up to 4 pages, each page upright, wide or an animation,
    // each page with no blank page, one before or one after it, under every
    // option that changes the pairing.
    const QString kinds = QStringLiteral("pWA");
    for (int count = 0; count <= 4; ++count) {
        int books = 1;
        for (int i = 0; i < count; ++i) {
            books *= 3;
        }
        for (int book = 0; book < books; ++book) {
            QString letters;
            for (int i = 0, rest = book; i < count; ++i, rest /= 3) {
                letters.append(kinds[rest % 3]);
            }
            const QList<PageShape> pages = Pages(letters);
            for (int marks = 0; marks < books; ++marks) {
                QSet<int> before;
                QSet<int> after;
                for (int page = 0, rest = marks; page < count; ++page, rest /= 3) {
                    if (rest % 3 == 1) {
                        before.insert(page);
                    } else if (rest % 3 == 2) {
                        after.insert(page);
                    }
                }
                for (int flags = 0; flags < 4; ++flags) {
                    const PairingOptions options{.first_page_single = (flags & 1) != 0,
                                                 .animation_single = (flags & 2) != 0};
                    const QList<Spread> spreads = PagePairing::Pair(pages, options, before, after);
                    if (const char* fault = FindFault(pages, options, before, after, spreads)) {
                        QFAIL(qPrintable(QStringLiteral("%1 (%2), marks %3, options %4: %5")
                                             .arg(QString::fromLatin1(fault), letters)
                                             .arg(marks)
                                             .arg(flags)
                                             .arg(Describe(spreads))));
                    }
                }
            }
        }
    }
}

void TestPagePairing::pair_animation_aloneOnlyWhenSet_data()
{
    QTest::addColumn<QString>("kinds");
    QTest::addColumn<bool>("animation_single");
    QTest::addColumn<QString>("expected");

    QTest::newRow("played together") << "ppAApp" << false << "[1] [2 3] [4 5] [6]";
    QTest::newRow("shown alone") << "ppAApp" << true << "[1] [2] [3] [4] [5 6]";
    QTest::newRow("one shown alone") << "pppApp" << true << "[1] [2 3] [4] [5 6]";
}

void TestPagePairing::pair_animation_aloneOnlyWhenSet()
{
    QFETCH(QString, kinds);
    QFETCH(bool, animation_single);
    QFETCH(QString, expected);

    QCOMPARE(Pair(kinds, {.animation_single = animation_single}), expected);
}

void TestPagePairing::pair_anyBook_everyPageOnceInOrder()
{
    // Every book of up to 5 pages, each page upright, wide or an animation,
    // with every set of shifted pages, under every option that changes the
    // pairing.
    const QString kinds = QStringLiteral("pWA");
    for (int count = 0; count <= 5; ++count) {
        int books = 1;
        for (int i = 0; i < count; ++i) {
            books *= 3;
        }
        for (int book = 0; book < books; ++book) {
            QString letters;
            for (int i = 0, rest = book; i < count; ++i, rest /= 3) {
                letters.append(kinds[rest % 3]);
            }
            const QList<PageShape> pages = Pages(letters);
            for (int marks = 0; marks < (1 << count); ++marks) {
                QSet<int> shifted;
                for (int page = 0; page < count; ++page) {
                    if (marks & (1 << page)) {
                        shifted.insert(page);
                    }
                }
                for (int flags = 0; flags < 4; ++flags) {
                    const PairingOptions options{.first_page_single = (flags & 1) != 0,
                                                 .animation_single = (flags & 2) != 0};
                    const QList<Spread> spreads = PagePairing::Pair(pages, options, shifted);
                    if (const char* fault = FindFault(pages, options, shifted, {}, spreads)) {
                        QFAIL(qPrintable(QStringLiteral("%1 (%2), shifted %3, options %4: %5")
                                             .arg(QString::fromLatin1(fault), letters)
                                             .arg(marks)
                                             .arg(flags)
                                             .arg(Describe(spreads))));
                    }
                }
            }
        }
    }
}

void TestPagePairing::pair_widePageRatio_eachThreshold_widerPagesAlone_data()
{
    QTest::addColumn<QString>("kinds");
    QTest::addColumn<int>("percent");
    QTest::addColumn<QString>("expected");

    // M27 (設計重點 4): the same book at each threshold, paired again by it;
    // a page as wide as the threshold is paired.
    QTest::newRow("1.00: wider than high") << "ppwpXpp" << 100 << "[1] [2] [3] [4] [5] [6 7]";
    QTest::newRow("1.30") << "ppwpXpp" << 130 << "[1] [2 3] [4] [5] [6 7]";
    QTest::newRow("1.50") << "ppwpXpp" << 150 << "[1] [2 3] [4 5] [6 7]";
    QTest::newRow("as wide as 1.30") << "ppEpp" << 130 << "[1] [2 3] [4 5]";
    QTest::newRow("wider than 1.29") << "ppEpp" << 129 << "[1] [2] [3] [4 5]";
    QTest::newRow("as wide as 2.00") << "ppMpp" << 200 << "[1] [2 3] [4 5]";
    QTest::newRow("wider than 2.00") << "ppLpp" << 200 << "[1] [2] [3] [4 5]";
    QTest::newRow("a spread at 1.30") << "pppWppp" << 130 << "[1] [2 3] [4] [5 6] [7]";
    QTest::newRow("a spread at 1.40") << "pppWppp" << 140 << "[1] [2 3] [4 5] [6 7]";
}

void TestPagePairing::pair_widePageRatio_eachThreshold_widerPagesAlone()
{
    QFETCH(QString, kinds);
    QFETCH(int, percent);
    QFETCH(QString, expected);

    QCOMPARE(Pair(kinds, {.wide_page_percent = percent}), expected);
}

void TestPagePairing::pair_coverBesideABlankPage_whenAloneByItsRuleOnly_data()
{
    QTest::addColumn<QString>("kinds");
    QTest::addColumn<bool>("wide_page_single");
    QTest::addColumn<bool>("animation_single");
    QTest::addColumn<QString>("expected");

    QTest::newRow("upright cover") << "ppppp" << true << false << "[_ 1] [2 3] [4 5]";
    QTest::newRow("upright cover, even") << "pppppp" << true << false << "[_ 1] [2 3] [4 5] [6]";
    // Nothing after it: no blank page (code review; as a blank page with
    // nothing to pair with is left out).
    QTest::newRow("one page") << "p" << true << false << "[1]";
    // Alone by another rule: alone as before.
    QTest::newRow("wide cover, wide pages alone") << "Wppp" << true << false << "[1] [2 3] [4]";
    QTest::newRow("wide cover, wide pages paired") << "Wppp" << false << false << "[_ 1] [2 3] [4]";
    QTest::newRow("animated cover, animations alone") << "Appp" << true << true << "[1] [2 3] [4]";
    QTest::newRow("animated cover, animations paired")
        << "Appp" << true << false << "[_ 1] [2 3] [4]";
}

void TestPagePairing::pair_coverBesideABlankPage_whenAloneByItsRuleOnly()
{
    // docs/milestones/M30-startup-history.md, M30-16: the cover alone by its
    // rule only, beside a blank page before it (the preview panel's, unless
    // taken away with Shift+D); a cover alone by another rule, alone.
    QFETCH(QString, kinds);
    QFETCH(bool, wide_page_single);
    QFETCH(bool, animation_single);
    QFETCH(QString, expected);

    QCOMPARE(Pair(kinds, {.first_page_single = true,
                          .wide_page_single = wide_page_single,
                          .animation_single = animation_single,
                          .blank_before_cover = true}),
             expected);
}

void TestPagePairing::pair_coverBesideABlankPage_withoutTheCoverAlone_nothing()
{
    // M30-16: without the cover alone, no blank page before it.
    QCOMPARE(Pair(QStringLiteral("pppp"), {.first_page_single = false, .blank_before_cover = true}),
             QStringLiteral("[1 2] [3 4]"));
    // Off (taken away with Shift+D, or the default here): the cover alone.
    QCOMPARE(Pair(QStringLiteral("ppp"), {.first_page_single = true}), QStringLiteral("[1] [2 3]"));
}

void TestPagePairing::isAlone_options_coverWidePageAndAnimation_data()
{
    QTest::addColumn<int>("page");
    QTest::addColumn<QString>("kind");
    QTest::addColumn<bool>("first_page_single");
    QTest::addColumn<bool>("wide_page_single");
    QTest::addColumn<bool>("animation_single");
    QTest::addColumn<bool>("expected");

    QTest::newRow("cover") << 0 << "p" << true << false << false << true;
    QTest::newRow("cover, off") << 0 << "p" << false << false << false << false;
    QTest::newRow("upright") << 3 << "p" << true << true << true << false;
    QTest::newRow("wide") << 3 << "W" << false << true << false << true;
    QTest::newRow("wide, off") << 3 << "W" << true << false << true << false;
    QTest::newRow("square") << 3 << "S" << true << true << true << false;
    QTest::newRow("not known yet") << 3 << "?" << true << true << true << false;
    QTest::newRow("animation") << 3 << "A" << false << false << true << true;
    QTest::newRow("animation, off") << 3 << "A" << true << true << false << false;
}

void TestPagePairing::isAlone_options_coverWidePageAndAnimation()
{
    QFETCH(int, page);
    QFETCH(QString, kind);
    QFETCH(bool, first_page_single);
    QFETCH(bool, wide_page_single);
    QFETCH(bool, animation_single);
    QFETCH(bool, expected);

    const PairingOptions options{.first_page_single = first_page_single,
                                 .wide_page_single = wide_page_single,
                                 .animation_single = animation_single};
    QCOMPARE(PagePairing::IsAlone(page, Pages(kind).first(), options), expected);
}

void TestPagePairing::isAlone_defaultThreshold_wideAsIn1_2_0()
{
    // M27 (設計重點 4): the threshold 1.00 by default, wide as 1.2.0 had it
    // (a valid size, wider than high), whatever the sizes.
    QCOMPARE(PairingOptions{}.wide_page_percent, 100);
    const QList<int> lengths{-1,  0,    1,    2,    3,    99,    100,       101,
                             999, 1000, 1001, 1500, 3000, 65535, 2147483647};
    for (const int width : lengths) {
        for (const int height : lengths) {
            const QSize size(width, height);
            const bool wide = size.isValid() && width > height;  // 1.2.0's
            QVERIFY2(PagePairing::IsAlone(3, PageShape{size}, {}) == wide,
                     qPrintable(QStringLiteral("%1 x %2").arg(width).arg(height)));
        }
    }
}

void TestPagePairing::isAlone_widePageRatio_onlyAboveTheThreshold_data()
{
    QTest::addColumn<QSize>("size");
    QTest::addColumn<int>("percent");
    QTest::addColumn<bool>("wide_page_single");
    QTest::addColumn<bool>("expected");

    // Width ÷ height above the threshold, not at it: compared in whole
    // numbers, not rounded.
    QTest::newRow("1.30 at 1.30") << QSize(1300, 1000) << 130 << true << false;
    QTest::newRow("1.301 at 1.30") << QSize(1301, 1000) << 130 << true << true;
    QTest::newRow("1.299 at 1.30") << QSize(1299, 1000) << 130 << true << false;
    QTest::newRow("23 x 20 at 1.15") << QSize(23, 20) << 115 << true << false;
    QTest::newRow("24 x 20 at 1.15") << QSize(24, 20) << 115 << true << true;
    QTest::newRow("1.10 at 1.05") << QSize(1100, 1000) << 105 << true << true;
    QTest::newRow("2.00 at 2.00") << QSize(2000, 1000) << 200 << true << false;
    QTest::newRow("2.001 at 2.00") << QSize(2001, 1000) << 200 << true << true;
    QTest::newRow("upright at 1.00") << QSize(1000, 1500) << 100 << true << false;
    // As large as a size can be: not overflowing.
    QTest::newRow("largest, 2.00 at 2.00") << QSize(2000000000, 1000000000) << 200 << true << false;
    QTest::newRow("largest, above 2.00") << QSize(2000000001, 1000000000) << 200 << true << true;
    QTest::newRow("largest at 1.00") << QSize(2147483647, 2147483646) << 100 << true << true;
    // Wide pages paired: the threshold does nothing.
    QTest::newRow("3.00, off") << QSize(3000, 1000) << 100 << false << false;
    QTest::newRow("3.00 at 2.00, off") << QSize(3000, 1000) << 200 << false << false;
    // Not known yet: upright, at any threshold.
    QTest::newRow("not known") << QSize() << 100 << true << false;
}

void TestPagePairing::isAlone_widePageRatio_onlyAboveTheThreshold()
{
    QFETCH(QSize, size);
    QFETCH(int, percent);
    QFETCH(bool, wide_page_single);
    QFETCH(bool, expected);

    const PairingOptions options{.first_page_single = false,
                                 .wide_page_single = wide_page_single,
                                 .wide_page_percent = percent};
    QCOMPARE(PagePairing::IsAlone(3, PageShape{size}, options), expected);
}

void TestPagePairing::spread_slots_pagesInReadingOrderWithTheBlankPage()
{
    const Spread alone{.first_page = 5, .page_count = 1};
    QCOMPARE(alone.GetSlotCount(), 1);
    QCOMPARE(alone.GetPageAt(0), 5);
    QCOMPARE(alone.GetLastPage(), 5);

    const Spread pair{.first_page = 6, .page_count = 2};
    QCOMPARE(pair.GetSlotCount(), 2);
    QCOMPARE(pair.GetPageAt(0), 6);
    QCOMPARE(pair.GetPageAt(1), 7);
    QCOMPARE(pair.GetLastPage(), 7);
    QVERIFY(pair.Contains(6));
    QVERIFY(pair.Contains(7));
    QVERIFY(!pair.Contains(5));
    QVERIFY(!pair.Contains(8));

    const Spread blank_first{.first_page = 12, .page_count = 1, .blank_slot = 0};
    QCOMPARE(blank_first.GetSlotCount(), 2);
    QCOMPARE(blank_first.GetPageAt(0), -1);
    QCOMPARE(blank_first.GetPageAt(1), 12);
    QCOMPARE(blank_first.GetLastPage(), 12);

    const Spread blank_second{.first_page = 1, .page_count = 1, .blank_slot = 1};
    QCOMPARE(blank_second.GetSlotCount(), 2);
    QCOMPARE(blank_second.GetPageAt(0), 1);
    QCOMPARE(blank_second.GetPageAt(1), -1);
}

void TestPagePairing::findSpread_page_theSpreadHoldingIt_data()
{
    QTest::addColumn<int>("page");
    QTest::addColumn<int>("expected");

    // [1] [2 _] [3 4] [5] [6 7]: page 5 is a spread
    QTest::newRow("cover") << 0 << 0;
    QTest::newRow("before a blank page") << 1 << 1;
    QTest::newRow("first of a pair") << 2 << 2;
    QTest::newRow("second of a pair") << 3 << 2;
    QTest::newRow("spread") << 4 << 3;
    QTest::newRow("last") << 6 << 4;
}

void TestPagePairing::findSpread_page_theSpreadHoldingIt()
{
    QFETCH(int, page);
    QFETCH(int, expected);

    const QList<Spread> spreads =
        PagePairing::Pair(Pages(QStringLiteral("ppppWpp")), {}, Shifted({3}));
    QCOMPARE(Describe(spreads), QStringLiteral("[1] [2 _] [3 4] [5] [6 7]"));
    QCOMPARE(PagePairing::FindSpread(spreads, page), expected);
}

void TestPagePairing::findSpread_outOfRange_none()
{
    const QList<Spread> spreads = PagePairing::Pair(Pages(QStringLiteral("ppp")), {}, {});

    QCOMPARE(PagePairing::FindSpread(spreads, -1), -1);
    QCOMPARE(PagePairing::FindSpread(spreads, 3), -1);
    QCOMPARE(PagePairing::FindSpread({}, 0), -1);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestPagePairing)
#include "test_PagePairing.moc"
