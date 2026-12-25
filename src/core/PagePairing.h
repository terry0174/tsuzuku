#pragma once

#include <QList>
#include <QSet>
#include <QSize>

namespace tsuzuku {

// The rules of the double page that can be turned off (viewer.double_page,
// viewer.preview_mode.animation_double_page).
struct PairingOptions {
    bool first_page_single = true;  // the first page alone: the cover
    bool wide_page_single = true;   // a wide page alone: a spread
    // Wide: width more than this percent of the height (M27:
    // viewer.double_page.wide_page_ratio in hundredths, 100-200). 100 is
    // wider than high, as before.
    int wide_page_percent = 100;
    bool animation_single = false;  // an animation alone ("single")
    // The cover alone (first_page_single) beside a blank page before it,
    // when no other rule shows it alone: on the side the reading goes
    // towards, as in a book (docs/milestones/M30-startup-history.md,
    // M30-16). Not a setting: the preview panel's, on unless taken away with
    // Shift+D on the cover; off here, as before.
    bool blank_before_cover = false;
};

// What the pairing needs of a page, from its header: its size as shown,
// turned upright by its orientation, and whether it is an animation (more
// than one frame). An empty size is not known yet: the page counts as
// upright.
struct PageShape {
    QSize size;
    bool animated = false;
};

// What the double page shows at once: a page alone, or two side by side. One
// of two may be the blank page of a shift (Shift+D). The slots are in the
// reading order: slot 0 goes on the right when reading right to left.
struct Spread {
    int first_page = 0;
    int page_count = 1;   // 1 or 2; the blank page does not count
    int blank_slot = -1;  // the blank page's slot, 0 or 1; -1 when there is none

    // 1 or 2.
    int GetSlotCount() const;
    // The page in slot (from 0, below GetSlotCount()); -1 for the blank page.
    int GetPageAt(int slot) const;
    int GetLastPage() const { return first_page + page_count - 1; }
    bool Contains(int page) const { return page >= first_page && page <= GetLastPage(); }

    friend bool operator==(const Spread&, const Spread&) = default;
};

// Which pages the double page shows together (project_plan.md 5.4,
// docs/milestones/M13-double-page.md, 配對的規則). Pure computation, for the
// preview panel:
// 1. the pages go in order;
// 2. a page that is alone (IsAlone()) is a spread by itself;
// 3. a shifted page has a blank page before it, or after it (M13-01), which
//    pairs as a page does;
// 4. any other page pairs with the next one, unless that one is alone;
// 5. a blank page with nothing to pair with is left out;
// 6. the cover alone by its rule only has a blank page before it, with
//    blank_before_cover (M30-16), unless it is the only page.
class PagePairing {
public:
    // Whether page is shown alone whatever comes next: the first page with
    // first_page_single, a wide page (its width more than wide_page_percent
    // of its height) with wide_page_single, an animation with
    // animation_single.
    static bool IsAlone(int page, const PageShape& shape, const PairingOptions& options);

    // The spreads of pages, in order; every page is in exactly one.
    // shifted_pages: the pages that have a blank page before them;
    // blank_after: those that have one after them (M13-01). Those out of
    // range are ignored.
    static QList<Spread> Pair(const QList<PageShape>& pages, const PairingOptions& options,
                              const QSet<int>& shifted_pages, const QSet<int>& blank_after = {});

    // The index of the spread that holds page; -1 when none does (page out of
    // range).
    static int FindSpread(const QList<Spread>& spreads, int page);
};

}  // namespace tsuzuku
