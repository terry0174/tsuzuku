#include "vfs/ContentNavigator.h"

#include <algorithm>
#include <exception>
#include <new>
#include <utility>

#include "diagnostics/LogCategories.h"

namespace tsuzuku {

namespace {

// Listings mostly wait for disks; a few threads keep a slow network drive from
// holding up the next folder.
constexpr int kListingThreads = 4;

bool IsChildOf(const VfsPath& location, const VfsPath& folder)
{
    const std::optional<VfsPath> parent = location.GetParent();
    return parent && IsSameLocation(*parent, folder);
}

// location is in folder, at any depth; not folder itself.
bool IsInside(const VfsPath& location, const VfsPath& folder)
{
    for (std::optional<VfsPath> parent = location.GetParent(); parent;
         parent = parent->GetParent()) {
        if (IsSameLocation(*parent, folder)) {
            return true;
        }
    }
    return false;
}

VfsListing ListCaught(Vfs* vfs, const VfsPath& location, const SortOptions& sort)
{
    return Vfs::Caught(location, [&] { return vfs->List(location, sort); });
}

// The item to select when the hidden items are not shown, hidden (opened by
// its path, from File Explorer or the command line): listed with the others
// while it is selected (docs/milestones/M29-search-covers-sort.md, 設計重點
// 6), as the folder tree lists a hidden folder on the way to the location.
void AddHiddenToSelect(Vfs* vfs, const VfsPath& location, const std::optional<VfsPath>& select,
                       const SortOptions& sort, VfsListing& listing)
{
    if (!select || listing.error) {
        return;
    }
    const std::optional<VfsPath> parent = select->GetParent();
    if (!parent || !IsSameLocation(*parent, location)) {
        return;
    }
    for (const VfsNode& node : listing.nodes) {
        if (IsSameLocation(node.path, *select)) {
            return;
        }
    }
    if (std::optional<VfsNode> hidden = vfs->HiddenItem(*select)) {
        listing.nodes.append(std::move(*hidden));
        SortNodes(listing.nodes, sort);
    }
}

// The folder or archive step away from location; its parent not listed when
// listing it threw.
SiblingResult FindSiblingCaught(Vfs* vfs, const VfsPath& location, const SortOptions& sort,
                                int step)
{
    const auto not_listed = [&location](const std::exception* exception) {
        SiblingResult result;
        result.failure = SiblingFailure::ParentNotListed;
        result.error = Vfs::ThrownError(location.GetParent().value_or(location), exception);
        return result;
    };
    try {
        return step > 0 ? vfs->NextSibling(location, sort) : vfs->PreviousSibling(location, sort);
    } catch (const std::exception& exception) {
        return not_listed(&exception);
    } catch (...) {
        return not_listed(nullptr);
    }
}

}  // namespace

ContentNavigator::ContentNavigator(Vfs& vfs, QObject* parent) : QObject(parent), vfs_(vfs)
{
    pool_.setMaxThreadCount(kListingThreads);
    sort_pool_.setMaxThreadCount(1);
}

ContentNavigator::~ContentNavigator()
{
    // The tasks post their results to this object: let them finish first.
    pool_.clear();
    pool_.waitForDone();
}

void ContentNavigator::Navigate(const VfsPath& location, const std::optional<VfsPath>& select)
{
    NavigateTo(location, select, 0);
}

void ContentNavigator::NavigateTo(const VfsPath& location, const std::optional<VfsPath>& select,
                                  quint64 results)
{
    HistoryEntry entry{location, select, 0, results};
    if (history_index_ >= 0) {
        HistoryEntry& current = history_[history_index_];
        if (IsSameLocation(location, current.location)) {
            if (results != 0) {
                current.results = results;
                UpdateBrowsing();
            }
            Refresh(select);
            return;
        }
        // Coming back here from the child selects it.
        if (IsChildOf(location, current.location)) {
            current.selection = location;
        }
        // Into a folder in a result browsed, from it or from a folder in it
        // reached so: up from there browses them again (GoUp(); not from a
        // folder in it reached otherwise, code review).
        if (results_tag_ != 0) {
            if (IsBrowsingResults() && IsInside(location, current.location)) {
                entry.within = results_tag_;
                entry.within_root = current.location;
            } else if (current.within == results_tag_ && IsInside(location, current.within_root)) {
                entry.within = results_tag_;
                entry.within_root = current.within_root;
            }
        }
        history_.resize(history_index_ + 1);  // a new step drops the forward history
    }
    history_.append(entry);
    EnterHistoryEntry(history_.size() - 1, select.has_value());
}

void ContentNavigator::OpenResult(quint64 tag, const QString& text, const QList<VfsPath>& results,
                                  const VfsPath& result)
{
    results_tag_ = tag;
    results_text_ = text;
    results_ = results;
    NavigateTo(result, std::nullopt, tag);
}

void ContentNavigator::SetResults(quint64 tag, const QList<VfsPath>& results)
{
    if (tag == 0 || tag != results_tag_) {
        return;
    }
    results_ = results;
    UpdateBrowsing();
}

void ContentNavigator::StopBrowsingResults()
{
    results_tag_ = 0;
    results_text_.clear();
    results_.clear();
    UpdateBrowsing();
}

int ContentNavigator::GetResultIndex() const
{
    if (history_index_ < 0 || results_tag_ == 0 ||
        history_[history_index_].results != results_tag_) {
        return -1;
    }
    const VfsPath location = GetLocation();
    for (int index = 0; index < int(results_.size()); ++index) {
        if (IsSameLocation(results_.at(index), location)) {
            return index;
        }
    }
    return -1;
}

bool ContentNavigator::GoBackToResults()
{
    const qsizetype index = FindResultsPlace();
    if (index < 0) {
        return false;
    }
    EnterHistoryEntry(index);
    return true;
}

qsizetype ContentNavigator::FindResultsPlace() const
{
    if (!IsBrowsingResults()) {
        return -1;
    }
    for (qsizetype index = history_index_ - 1; index >= 0; --index) {
        if (history_[index].tag == results_tag_) {
            return index;
        }
    }
    return -1;
}

SiblingResult ContentNavigator::ResultBeside(int step) const
{
    SiblingResult result;
    result.in_results = true;
    const int index = GetResultIndex() + step;
    if (index >= 0 && index < int(results_.size())) {
        result.folder = results_.at(index);
    }
    return result;  // or at their end
}

void ContentNavigator::UpdateBrowsing()
{
    const std::pair<int, int> browsing{GetResultIndex(), int(results_.size())};
    if (browsing.first < 0 && browsing_.first < 0) {
        browsing_ = browsing;
        return;  // not browsing them before or now
    }
    if (browsing != browsing_) {
        browsing_ = browsing;
        emit ResultsBrowsingChanged();
    }
}

VfsPath ContentNavigator::GetLocation() const
{
    return history_index_ >= 0 ? history_[history_index_].location : VfsPath{};
}

QList<VfsNode> ContentNavigator::GetImages() const
{
    QList<VfsNode> images;
    for (const VfsNode& node : items_) {
        if (node.kind == NodeKind::Image) {
            images.append(node);
        }
    }
    return images;
}

void ContentNavigator::SetSortOptions(const SortOptions& sort, const std::optional<VfsPath>& select)
{
    sort_ = sort;
    if (history_index_ < 0) {
        return;  // no location: nothing to sort, and no folder to show
    }
    if (listing_) {
        return;  // the result is sorted with the new order when it arrives
    }
    selection_ = select;
    if (items_.size() >= kBackgroundSortItems) {
        StartSorting();
        return;
    }
    DropSorting();
    SortNodes(items_, sort_);
    UpdateBusy();
    emit ItemsReady();
}

void ContentNavigator::MoveSelection(const VfsPath& path)
{
    if (sorting_) {
        selection_ = path;
    }
}

void ContentNavigator::StartSorting()
{
    // Many items: sorting them takes a frame or more, on the main thread a
    // window stopped meanwhile (docs/milestones/M32-performance-settings.md,
    // VFS-09). A copy, shared until sorted: on the listing thread.
    const quint64 sorting = ++sorting_request_;
    sorting_ = true;
    UpdateBusy();
    sort_pool_.start([this, sorting, sort = sort_, nodes = items_]() mutable {
        if (sorting != sorting_request_) {
            return;  // sorted again, or listed, before it started
        }
        SortNodes(nodes, sort);
        QMetaObject::invokeMethod(
            this,
            [this, sorting, nodes = std::move(nodes)]() mutable {
                OnSorted(sorting, std::move(nodes));
            },
            Qt::QueuedConnection);
    });
}

void ContentNavigator::OnSorted(quint64 sorting, QList<VfsNode> nodes)
{
    if (sorting != sorting_request_) {
        return;  // sorted again, or listed, meanwhile
    }
    sorting_ = false;
    items_ = std::move(nodes);
    UpdateBusy();
    emit ItemsReady();
}

void ContentNavigator::DropSorting()
{
    ++sorting_request_;
    sorting_ = false;
}

void ContentNavigator::Refresh(const std::optional<VfsPath>& select)
{
    if (history_index_ < 0) {
        return;
    }
    // While listing, nothing is selected yet: keep what is to be selected
    // (for example the folder left by going up).
    StartListing(select || !listing_ ? select : selection_);
}

void ContentNavigator::RenamePaths(const QString& from, const QString& to)
{
    if (history_index_ < 0) {
        return;
    }
    const VfsPath before = GetLocation();
    for (HistoryEntry& entry : history_) {
        entry.location = RenamedPath(entry.location, from, to);
        if (entry.selection) {
            entry.selection = RenamedPath(*entry.selection, from, to);
        }
        entry.within_root = RenamedPath(entry.within_root, from, to);
    }
    if (selection_) {
        selection_ = RenamedPath(*selection_, from, to);
    }
    for (VfsPath& result : results_) {
        result = RenamedPath(result, from, to);
    }
    if (GetLocation() == before) {
        return;
    }
    for (VfsNode& item : items_) {
        item.path = RenamedPath(item.path, from, to);
    }
    emit LocationRenamed(GetLocation());
    Refresh(selection_);
}

bool ContentNavigator::CanGoUp() const
{
    return history_index_ >= 0 && GetLocation().GetParent().has_value();
}

bool ContentNavigator::GoUp()
{
    if (!CanGoUp()) {
        return false;
    }
    const VfsPath left = GetLocation();
    const VfsPath parent = *left.GetParent();
    // Up into one of the results browsed, from a folder in it reached from
    // there (docs/milestones/M29-search-covers-sort.md, M29-07): browsing
    // them there again, the next up back to them.
    const bool result =
        results_tag_ != 0 && history_[history_index_].within == results_tag_ &&
        std::any_of(results_.cbegin(), results_.cend(),
                    [&parent](const VfsPath& r) { return IsSameLocation(r, parent); });
    NavigateTo(parent, left, result ? results_tag_ : 0);
    return true;
}

bool ContentNavigator::GoToNextSibling()
{
    return GoToSibling(1);
}

bool ContentNavigator::GoToPreviousSibling()
{
    return GoToSibling(-1);
}

bool ContentNavigator::CanGoBack() const
{
    return history_index_ > 0;
}

bool ContentNavigator::CanGoForward() const
{
    return history_index_ >= 0 && history_index_ + 1 < history_.size();
}

void ContentNavigator::SetHistoryTag(quint64 tag)
{
    if (history_index_ >= 0) {
        history_[history_index_].tag = tag;
    }
}

quint64 ContentNavigator::GetHistoryTag() const
{
    return history_index_ >= 0 ? history_[history_index_].tag : 0;
}

bool ContentNavigator::GoBack()
{
    if (!CanGoBack()) {
        return false;
    }
    EnterHistoryEntry(history_index_ - 1);
    return true;
}

bool ContentNavigator::GoForward()
{
    if (!CanGoForward()) {
        return false;
    }
    EnterHistoryEntry(history_index_ + 1);
    return true;
}

void ContentNavigator::CancelFolderSearch()
{
    const bool dropped = DropFolderSearch();
    UpdateBusy();
    if (dropped) {
        emit FolderSearchCanceled();
    }
}

bool ContentNavigator::DropFolderSearch()
{
    if (finding_) {
        finding_ = false;
        ++search_;  // the search running is dropped
        return true;
    }
    return std::exchange(arriving_, false);
}

void ContentNavigator::UpdateBusy()
{
    if (IsBusy() != busy_) {
        busy_ = IsBusy();
        emit BusyChanged();
    }
}

void ContentNavigator::FindSibling(int step)
{
    if (history_index_ < 0) {
        return;
    }
    const quint64 lookup = ++lookup_;
    if (IsBrowsingResults()) {
        // The results' (M29-02), told as one found in the background.
        QMetaObject::invokeMethod(
            this,
            [this, lookup, step, result = ResultBeside(step)] {
                if (lookup == lookup_) {
                    emit SiblingFound(step, result);
                }
            },
            Qt::QueuedConnection);
        return;
    }
    const VfsPath location = GetLocation();
    const SortOptions sort = sort_;
    Vfs* vfs = &vfs_;
    pool_.start([this, vfs, location, sort, step, lookup] {
        const SiblingResult result = FindSiblingCaught(vfs, location, sort, step);
        QMetaObject::invokeMethod(
            this,
            [this, lookup, step, result] {
                if (lookup == lookup_) {
                    emit SiblingFound(step, result);
                }
            },
            Qt::QueuedConnection);
    });
}

void ContentNavigator::ResetPathsInArchives(const QString& host)
{
    if (history_index_ < 0) {
        return;
    }
    CancelFolderSearch();
    const VfsPath before = GetLocation();
    const auto reset = [&host](const VfsPath& path) {
        return host.isEmpty() || path.host == host;
    };
    QList<HistoryEntry> history;
    qsizetype index = 0;
    for (qsizetype i = 0; i < history_.size(); ++i) {
        HistoryEntry entry = history_[i];
        if (reset(entry.location)) {
            entry.location.inner.clear();
        }
        if (entry.selection && !entry.selection->inner.isEmpty() && reset(*entry.selection)) {
            entry.selection.reset();
        }
        if (history.isEmpty() || !IsSameLocation(history.last().location, entry.location)) {
            history.append(entry);
        }
        if (i == history_index_) {
            index = history.size() - 1;
        }
    }
    history_ = history;
    history_index_ = index;
    // Results in an archive reset: not found there any more (M29-02).
    if (std::any_of(results_.cbegin(), results_.cend(), [&reset](const VfsPath& result) {
            return !result.inner.isEmpty() && reset(result);
        })) {
        StopBrowsingResults();
    }
    const bool in_archive =
        !before.inner.isEmpty() || KindFromFileName(before.GetName()) == NodeKind::Archive;
    if (!in_archive || !reset(before)) {
        return;  // not in an archive reset
    }
    items_.clear();
    error_.reset();
    names_not_utf8_ = 0;
    StartListing(history_[index].selection);
    emit LocationChanged(GetLocation());
}

void ContentNavigator::Clear()
{
    if (DropFolderSearch()) {
        emit FolderSearchCanceled();
    }
    ++lookup_;
    history_.clear();
    history_index_ = -1;
    items_.clear();
    error_.reset();
    names_not_utf8_ = 0;
    selection_.reset();
    listing_ = false;
    ++request_;  // drops the result of a listing still running
    DropSorting();
    UpdateBusy();
    emit LocationChanged(VfsPath{});
    StopBrowsingResults();
}

void ContentNavigator::WaitForBackgroundListing()
{
    pool_.waitForDone();
    sort_pool_.waitForDone();
}

void ContentNavigator::EnterHistoryEntry(qsizetype index, bool selection_asked)
{
    // From where it started; busy listing meanwhile. Who waits for the
    // folder beside told first: this location is not it (RD-03, PV-01,
    // M31.5).
    if (DropFolderSearch()) {
        emit FolderSearchCanceled();
    }
    ++lookup_;
    const VfsPath left = GetLocation();
    history_index_ = index;
    HistoryEntry& entry = history_[index];
    // Back from a child to its folder: select the child; a file of it opened
    // by its path selects that file (M31.5, VFS-06).
    if (!selection_asked && !left.host.isEmpty() && IsChildOf(left, entry.location)) {
        entry.selection = left;
    }
    items_.clear();
    error_.reset();
    names_not_utf8_ = 0;
    StartListing(entry.selection);
    emit LocationChanged(entry.location);
    UpdateBrowsing();
}

void ContentNavigator::StartListing(const std::optional<VfsPath>& select)
{
    const quint64 request = ++request_;
    const VfsPath location = GetLocation();
    const SortOptions sort = sort_;
    DropSorting();  // the listing's result has the order
    listing_ = true;
    selection_ = select;
    UpdateBusy();
    emit ListingStarts(location);  // before the backend is asked
    Vfs* vfs = &vfs_;
    pool_.start([this, vfs, location, sort, request, select] {
        VfsListing listing = ListCaught(vfs, location, sort);
        AddHiddenToSelect(vfs, location, select, sort, listing);
        QMetaObject::invokeMethod(
            this,
            [this, request, sort, listing = std::move(listing)]() mutable {
                OnListed(request, sort, std::move(listing));
            },
            Qt::QueuedConnection);
    });
}

void ContentNavigator::OnListed(quint64 request, const SortOptions& sort, VfsListing listing)
{
    if (request != request_) {
        return;  // a newer listing is on its way
    }
    if (!(sort == sort_) && listing.nodes.size() >= kBackgroundSortItems) {
        // The order changed while listing, and sorting again takes long
        // (StartSorting()): sorted on a listing thread, then handed over as
        // listed in that order. Still listing meanwhile.
        sort_pool_.start([this, request, sort = sort_, listing = std::move(listing)]() mutable {
            SortNodes(listing.nodes, sort);
            QMetaObject::invokeMethod(
                this,
                [this, request, sort, listing = std::move(listing)]() mutable {
                    OnListed(request, sort, std::move(listing));
                },
                Qt::QueuedConnection);
        });
        return;
    }
    listing_ = false;
    const VfsPath location = GetLocation();
    const std::optional<VfsPath> parent = location.GetParent();
    if (listing.error && listing.error->kind == VfsError::Kind::NotAFolder &&
        !location.inner.isEmpty() && parent) {
        // A file in an archive as the location (a path on the command line:
        // MainWindow::OpenPaths() knows only images there by their names):
        // its folder, with it selected, as for a file on the disk; in its
        // place in the history.
        history_[history_index_] = HistoryEntry{*parent, location};
        items_.clear();
        error_.reset();
        names_not_utf8_ = 0;
        StartListing(location);
        emit LocationChanged(*parent);
        return;
    }
    arriving_ = false;  // reached
    items_ = std::move(listing.nodes);
    error_ = std::move(listing.error);
    names_not_utf8_ = listing.names_not_utf8;
    if (!(sort == sort_)) {
        SortNodes(items_, sort_);  // the order changed while listing
    }
    UpdateBusy();
    emit ItemsReady();
}

bool ContentNavigator::GoToSibling(int step)
{
    if (history_index_ < 0 || finding_) {
        return false;
    }
    finding_ = true;
    UpdateBusy();
    const quint64 search = ++search_;
    if (IsBrowsingResults()) {
        // The results' (M29-02): told with the next pass of the event loop,
        // as one found in the background, once the caller is ready for it.
        QMetaObject::invokeMethod(
            this,
            [this, search, step, result = ResultBeside(step)] {
                OnFolderFound(search, step, result);
            },
            Qt::QueuedConnection);
        return true;
    }
    const VfsPath location = GetLocation();
    const SortOptions sort = sort_;
    Vfs* vfs = &vfs_;
    pool_.start([this, vfs, location, sort, step, search] {
        const SiblingResult result = FindSiblingCaught(vfs, location, sort, step);
        QMetaObject::invokeMethod(
            this, [this, search, step, result] { OnFolderFound(search, step, result); },
            Qt::QueuedConnection);
    });
    return true;
}

void ContentNavigator::OnFolderFound(quint64 search, int step, const SiblingResult& result)
{
    if (search != search_) {
        return;  // dropped: the location changed, or it was cancelled
    }
    finding_ = false;
    if (result.folder) {
        // Busy listing it; reached browsing the results, when among them.
        // Reached once listed: another location before is not it. Gone
        // elsewhere already as it was gone to (a slot of LocationChanged:
        // another listing since), it is not reached: told at once (code
        // review, M31.5).
        const quint64 listing = request_ + 1;  // the one NavigateTo() starts
        NavigateTo(*result.folder, std::nullopt, result.in_results ? results_tag_ : 0);
        if (request_ == listing) {
            arriving_ = true;
        } else {
            emit FolderSearchCanceled();
        }
        return;
    }
    UpdateBusy();
    folder_not_found_ = result;
    const QString none = QStringLiteral("No %1 folder beside %2:")
                             .arg(step > 0 ? QStringLiteral("next") : QStringLiteral("previous"),
                                  GetLocation().ToDisplayString());
    switch (result.failure) {
        case SiblingFailure::AtEnd:
            qCDebug(lcVfs).noquote()
                << none
                << (result.in_results ? "it is at the end of the results" : "it is at the end");
            break;
        case SiblingFailure::AtRoot:
            qCDebug(lcVfs).noquote() << none << "it is a root";
            break;
        case SiblingFailure::ParentNotListed:
            qCInfo(lcVfs).noquote() << none << "the folder above cannot be listed:"
                                    << (result.error ? result.error->ToLogString() : QString());
            break;
        case SiblingFailure::NotInParent:
            qCInfo(lcVfs).noquote() << none << "the folder above does not list it any more";
            break;
    }
    emit FolderNotFound(step);
}

}  // namespace tsuzuku
