#include "core/PagePairing.h"

#include <algorithm>
#include <iterator>

namespace tsuzuku {

namespace {

// In the order of a book with its blank pages: the place of a blank page.
constexpr int kBlankPage = -1;

// Width more than percent of the height (M27, 設計重點 4). In whole numbers:
// a page as wide as the threshold is not wide, whatever the threshold.
bool IsWide(QSize size, int percent)
{
    return size.isValid() && qint64{size.width()} * 100 > qint64{size.height()} * percent;
}

// Alone by the shape of the page: a wide page, an animation (not the cover's
// rule).
bool IsAloneByItsShape(const PageShape& shape, const PairingOptions& options)
{
    return (options.wide_page_single && IsWide(shape.size, options.wide_page_percent)) ||
           (options.animation_single && shape.animated);
}

}  // namespace

int Spread::GetSlotCount() const
{
    return page_count + (blank_slot >= 0 ? 1 : 0);
}

int Spread::GetPageAt(int slot) const
{
    if (slot == blank_slot) {
        return -1;
    }
    // With a blank page there is one page, in the other slot.
    return blank_slot >= 0 ? first_page : first_page + slot;
}

bool PagePairing::IsAlone(int page, const PageShape& shape, const PairingOptions& options)
{
    return (page == 0 && options.first_page_single) || IsAloneByItsShape(shape, options);
}

QList<Spread> PagePairing::Pair(const QList<PageShape>& pages, const PairingOptions& options,
                                const QSet<int>& shifted_pages, const QSet<int>& blank_after)
{
    const int page_count = static_cast<int>(pages.size());
    // The book in order: the pages, a blank page before or after each one
    // shifted.
    QList<int> order;
    order.reserve(page_count + shifted_pages.size() + blank_after.size());
    for (int page = 0; page < page_count; ++page) {
        if (shifted_pages.contains(page)) {
            order.append(kBlankPage);
        }
        order.append(page);
        if (blank_after.contains(page)) {
            order.append(kBlankPage);
        }
    }
    const auto alone = [&](int page) {
        return IsAlone(page, pages[page], options);
    };
    // The cover alone by its rule only: beside a blank page (M30-16). Not
    // the only page (code review): with nothing after it, as a blank page
    // with nothing to pair with is left out, it is alone in the middle.
    const bool cover_beside_blank = page_count > 1 && options.first_page_single &&
                                    options.blank_before_cover &&
                                    !IsAloneByItsShape(pages[0], options);

    QList<Spread> spreads;
    qsizetype at = 0;
    while (at < order.size()) {
        const int item = order[at];
        if (item == kBlankPage) {
            // Beginning a spread, it pairs with the page after it; with none,
            // another blank page or a page alone, it is left out.
            const qsizetype next = at + 1;
            if (next == order.size() || order[next] == kBlankPage || alone(order[next])) {
                ++at;
            } else {
                spreads.append({.first_page = order[next], .page_count = 1, .blank_slot = 0});
                at += 2;
            }
            continue;
        }
        if (item == 0 && cover_beside_blank) {
            spreads.append({.first_page = 0, .page_count = 1, .blank_slot = 0});
            ++at;
            continue;
        }
        if (alone(item) || at + 1 == order.size()) {
            spreads.append({.first_page = item, .page_count = 1});
            ++at;
            continue;
        }
        const int next = order[at + 1];
        if (next == kBlankPage) {
            spreads.append({.first_page = item, .page_count = 1, .blank_slot = 1});
            at += 2;
        } else if (alone(next)) {
            spreads.append({.first_page = item, .page_count = 1});
            ++at;
        } else {
            spreads.append({.first_page = item, .page_count = 2});
            at += 2;
        }
    }
    return spreads;
}

int PagePairing::FindSpread(const QList<Spread>& spreads, int page)
{
    // The spreads are in the order of their first pages: the last one that
    // begins at or before page holds it, if any does.
    const auto after =
        std::upper_bound(spreads.cbegin(), spreads.cend(), page,
                         [](int value, const Spread& spread) { return value < spread.first_page; });
    if (after == spreads.cbegin()) {
        return -1;
    }
    const auto found = std::prev(after);
    return found->Contains(page) ? static_cast<int>(found - spreads.cbegin()) : -1;
}

}  // namespace tsuzuku
