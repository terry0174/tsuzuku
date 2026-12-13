#include "core/ReadingLayout.h"

#include <algorithm>
#include <cmath>

namespace tsuzuku {

void ReadingLayout::SetPages(const QList<QSize>& sizes)
{
    sizes_ = sizes;
    Update();
}

void ReadingLayout::SetBlocks(const QHash<int, qint64>& heights)
{
    blocks_ = heights;
    Update();
}

void ReadingLayout::SetViewSize(QSize size)
{
    view_ = size;
    Update();
}

void ReadingLayout::SetOptions(const Options& options)
{
    options_ = options;
    Update();
}

bool ReadingLayout::IsEstimated(int page) const
{
    return page >= 0 && page < estimated_.size() && estimated_.at(page);
}

int ReadingLayout::GetPageWidth(int page) const
{
    return page >= 0 && page < widths_.size() ? widths_.at(page) : 0;
}

int ReadingLayout::GetPageLeft(int page) const
{
    return page >= 0 && page < widths_.size() ? (content_width_ - widths_.at(page)) / 2 : 0;
}

int ReadingLayout::GetContentLeft(qint64 scroll_x) const
{
    if (GetContentWidth() <= view_.width()) {
        return (view_.width() - GetContentWidth()) / 2;
    }
    return static_cast<int>(-ClampScrollX(scroll_x));
}

qint64 ReadingLayout::GetMaxScrollX() const
{
    return std::max<qint64>(0, GetContentWidth() - view_.width());
}

qint64 ReadingLayout::ClampScrollX(qint64 scroll_x) const
{
    return std::clamp<qint64>(scroll_x, 0, GetMaxScrollX());
}

qint64 ReadingLayout::GetPageTop(int page) const
{
    return page >= 0 && page < tops_.size() ? tops_.at(page) : 0;
}

qint64 ReadingLayout::GetPageHeight(int page) const
{
    return page >= 0 && page < heights_.size() ? heights_.at(page) : 0;
}

qint64 ReadingLayout::GetHeight() const
{
    return tops_.isEmpty() ? 0 : GetEndTop() + options_.end_height;
}

qint64 ReadingLayout::GetEndTop() const
{
    return tops_.isEmpty() ? 0 : tops_.last() + heights_.last();
}

qint64 ReadingLayout::GetMaxScroll() const
{
    return std::max<qint64>(0, GetHeight() - view_.height());
}

qint64 ReadingLayout::GetMinScroll() const
{
    return tops_.isEmpty() ? 0 : -static_cast<qint64>(std::max(options_.start_height, 0));
}

qint64 ReadingLayout::ClampScroll(qint64 scroll) const
{
    return std::clamp<qint64>(scroll, GetMinScroll(), GetMaxScroll());
}

std::pair<int, int> ReadingLayout::GetPagesBetween(qint64 top, qint64 bottom) const
{
    if (tops_.isEmpty() || bottom <= top) {
        return {-1, -1};
    }
    // The first page whose bottom is below top, the last whose top is above
    // bottom.
    int first = std::max(GetPageAt(top), 0);
    if (tops_.at(first) + heights_.at(first) <= top) {
        ++first;  // top is in the gap after it, or below the last page
    }
    const auto after = std::lower_bound(tops_.cbegin(), tops_.cend(), bottom);
    const int last = static_cast<int>(after - tops_.cbegin()) - 1;
    if (first >= tops_.size() || last < first) {
        return {-1, -1};
    }
    return {first, last};
}

int ReadingLayout::GetPageAt(qint64 y) const
{
    if (tops_.isEmpty()) {
        return -1;
    }
    const auto after = std::upper_bound(tops_.cbegin(), tops_.cend(), y);
    return std::max(0, static_cast<int>(after - tops_.cbegin()) - 1);
}

int ReadingLayout::GetCurrentPage(qint64 scroll) const
{
    return GetPageAt(scroll + view_.height() / 2);
}

qint64 ReadingLayout::GetNextPageScroll(qint64 scroll) const
{
    if (!tops_.isEmpty() && scroll < tops_.first()) {
        return ClampScroll(tops_.first());  // above the first page: its top
    }
    const int next = GetPageAt(scroll) + 1;
    if (next <= 0) {
        return 0;
    }
    return next < tops_.size() ? ClampScroll(tops_.at(next)) : GetMaxScroll();
}

qint64 ReadingLayout::GetPreviousPageScroll(qint64 scroll) const
{
    const int page = GetPageAt(scroll);
    if (page < 0) {
        return 0;
    }
    if (scroll > tops_.at(page)) {
        return ClampScroll(tops_.at(page));
    }
    return page > 0 ? ClampScroll(tops_.at(page - 1)) : GetMinScroll();
}

ReadingLayout::Anchor ReadingLayout::GetAnchor(qint64 scroll) const
{
    int page = GetPageAt(scroll);
    if (page < 0) {
        return {};
    }
    // Above the first page, in the block before it: a part of its height,
    // the same however high the first page becomes.
    if (scroll < tops_.first() && options_.start_height > 0) {
        return {.page = 0,
                .fraction = static_cast<double>(scroll - tops_.first()) /
                            static_cast<double>(options_.start_height)};
    }
    // In the gap after a page: the page below it, a little above its top.
    if (scroll >= tops_.at(page) + heights_.at(page) && page + 1 < tops_.size()) {
        ++page;
    }
    return {.page = page,
            .fraction = static_cast<double>(scroll - tops_.at(page)) /
                        static_cast<double>(heights_.at(page))};
}

qint64 ReadingLayout::GetScrollOf(const Anchor& anchor) const
{
    return ClampScroll(GetYOf(anchor));
}

qint64 ReadingLayout::GetYOf(const Anchor& anchor) const
{
    if (anchor.page < 0 || anchor.page >= tops_.size()) {
        return 0;
    }
    if (anchor.page == 0 && anchor.fraction < 0 && options_.start_height > 0) {
        return tops_.first() + std::llround(anchor.fraction * options_.start_height);
    }
    const double y = static_cast<double>(tops_.at(anchor.page)) +
                     anchor.fraction * static_cast<double>(heights_.at(anchor.page));
    return std::llround(y);
}

void ReadingLayout::Update()
{
    // 100% is the width that fits (M14-01: the view's, no wider than the
    // limit; before, the narrowest of the view, the percent and the limit).
    const int percent = std::clamp(options_.width_percent, kMinWidthPercent, kMaxWidthPercent);
    int fit = view_.width();
    if (options_.max_width > 0) {
        fit = std::min(fit, options_.max_width);
    }
    fit_width_ = std::max(fit, 1);
    width_ =
        std::max(1, static_cast<int>(static_cast<qint64>(fit_width_) * percent / kFitWidthPercent));

    // The estimates: the nearest known page before (the first known one for
    // those before it).
    const qsizetype count = sizes_.size();
    estimated_.resize(count);
    QList<QSize> shown(count);
    const auto first_known =
        std::find_if(sizes_.cbegin(), sizes_.cend(), [](QSize size) { return !size.isEmpty(); });
    QSize known = first_known != sizes_.cend() ? *first_known : kAssumedPageSize;
    for (qsizetype page = 0; page < count; ++page) {
        const bool unknown = sizes_.at(page).isEmpty();
        estimated_[page] = unknown && !blocks_.contains(page);
        if (!unknown) {
            known = sizes_.at(page);
        }
        shown[page] = known;
    }

    tops_.resize(count);
    heights_.resize(count);
    widths_.resize(count);
    // Pages as large as they are: the content as wide as the widest, a block
    // no wider than the width that fits, so that neither scrolls across for
    // nothing.
    const bool own_widths = options_.original_size || options_.shrink_only;
    block_width_ = options_.original_size ? fit_width_
                   : options_.shrink_only ? std::min(width_, fit_width_)
                                          : width_;
    if (!own_widths) {
        content_width_ = width_;
    } else {
        content_width_ = count > 0 ? 1 : block_width_;
    }
    qint64 top = 0;
    for (qsizetype page = 0; page < count; ++page) {
        const QSize size = shown.at(page);
        const auto block = blocks_.constFind(static_cast<int>(page));
        int width = width_;
        qint64 height = 0;
        if (block != blocks_.cend()) {
            width = block_width_;
            height = std::max<qint64>(1, *block);
        } else if (options_.original_size) {
            width = std::max(1, size.width());  // a pixel of the image for each of the screen
            height = std::max(1, size.height());
        } else {
            if (options_.shrink_only) {
                width = std::min(width_, std::max(1, size.width()));  // not enlarged
            }
            height = std::max<qint64>(1, std::llround(static_cast<double>(width) * size.height() /
                                                      static_cast<double>(size.width())));
        }
        tops_[page] = top;
        heights_[page] = height;
        widths_[page] = width;
        content_width_ = std::max(content_width_, width);
        top += height + options_.gap;
    }
}

}  // namespace tsuzuku
