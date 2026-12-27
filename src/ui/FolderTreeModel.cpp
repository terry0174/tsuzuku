#include "ui/FolderTreeModel.h"

#include <algorithm>
#include <exception>
#include <iterator>
#include <utility>

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QStorageInfo>

#include "diagnostics/LogCategories.h"
#include "ui/ErrorText.h"
#include "ui/Icons.h"
#include "ui/PlainText.h"
#include "vfs/Vfs.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace tsuzuku {

namespace {

// What IsSameLocation() compares, as a key to look items up by (code
// review: a folder of thousands of folders).
QString LocationKey(const VfsPath& path)
{
#ifdef Q_OS_WIN
    return path.host.toCaseFolded() + QChar(u'\0') + path.inner;
#else
    return path.host + QChar(u'\0') + path.inner;
#endif
}

}  // namespace

struct FolderTreeModel::Node {
    enum class Kind { Root, Folder, Archive, Loading };
    enum class State { NotListed, Listing, Listed };

    Kind kind = Kind::Folder;
    VfsNode item;            // its path, its name, and what it is sorted by
    QString name;            // a root's, as shown: its letter, then its label
    Node* parent = nullptr;  // none for a root
    std::vector<std::unique_ptr<Node>> children;
    State state = State::NotListed;
    std::optional<VfsError> error;
    quint64 request = 0;  // the listing whose result is wanted
    // Not listed by its folder, listed as it is on the way to the location
    // (設計重點 4.2): drawn faint.
    bool hidden = false;

    bool CanHaveItems() const { return kind == Kind::Root || kind == Kind::Folder; }
};

FolderTreeModel::FolderTreeModel(Vfs& vfs, QList<Root> roots, LabelReader read_label,
                                 QObject* parent)
    : QAbstractItemModel(parent),
      vfs_(vfs),
      read_label_(std::move(read_label)),
      drive_icon_(ThemedIcon(QStringLiteral("drive"))),
      folder_icon_(ThemedIcon(QStringLiteral("folder"))),
      archive_icon_(ThemedIcon(QStringLiteral("archive"))),
      faint_folder_icon_(FaintThemedIcon(QStringLiteral("folder"))),
      faint_archive_icon_(FaintThemedIcon(QStringLiteral("archive")))
{
    pool_.setMaxThreadCount(kListingThreads);
    label_pool_.setMaxThreadCount(kLabelThreads);
    for (Root& root : roots) {
        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::Root;
        node->item.path = std::move(root.path);
        node->item.kind = NodeKind::Folder;
        node->item.name = root.name;
        node->name = std::move(root.name);
        roots_.push_back(std::move(node));
    }
    if (read_label_) {
        for (const auto& root : roots_) {
            ReadLabel(root.get());
        }
    }
}

FolderTreeModel::~FolderTreeModel()
{
    // Those not started are not wanted any more.
    pool_.clear();
    label_pool_.clear();
    pool_.waitForDone();
    label_pool_.waitForDone();
}

QList<FolderTreeModel::Root> FolderTreeModel::SystemRoots()
{
    QList<Root> roots;
#ifdef Q_OS_WIN
    // GetLogicalDrives(): the letters, no disk asked (設計重點 5.4).
    for (const QFileInfo& drive : QDir::drives()) {
        const QString path = drive.absoluteFilePath();  // "C:/"
        roots << Root{VfsPath{path, QString()}, path.chopped(1)};
    }
#else
    roots << Root{VfsPath{QDir::homePath(), QString()}, tr("Home")};
    roots << Root{VfsPath{QStringLiteral("/"), QString()}, QStringLiteral("/")};
#endif
    return roots;
}

QString FolderTreeModel::TitleOf(const VfsPath& location)
{
    if (location.host.isEmpty()) {
        return {};
    }
    if (IsRootPath(location.host)) {
        QString root = QDir::toNativeSeparators(location.host);
        if (root.size() > 1 && root.endsWith(QDir::separator())) {
            root.chop(1);
        }
        return root;
    }
    return VfsPath{location.host, QString()}.GetName();
}

QString FolderTreeModel::ReadVolumeLabel(const QString& root)
{
#ifdef Q_OS_WIN
    // A network drive is not asked: one not connected keeps the reading
    // until the system gives up, and closing waits for it (code review).
    // Named by its letter.
    const std::wstring native = QDir::toNativeSeparators(root).toStdWString();
    if (GetDriveTypeW(native.c_str()) == DRIVE_REMOTE) {
        return {};
    }
#endif
    const QStorageInfo info(root);
    return info.isValid() ? info.name() : QString();
}

QModelIndex FolderTreeModel::index(int row, int column, const QModelIndex& parent) const
{
    if (column != 0 || row < 0) {
        return {};
    }
    const auto& nodes = parent.isValid() ? NodeOf(parent)->children : roots_;
    if (row >= static_cast<int>(nodes.size())) {
        return {};
    }
    return createIndex(row, 0, nodes[row].get());
}

QModelIndex FolderTreeModel::parent(const QModelIndex& child) const
{
    const Node* node = NodeOf(child);
    return node != nullptr && node->parent != nullptr ? IndexOfNode(node->parent) : QModelIndex();
}

int FolderTreeModel::rowCount(const QModelIndex& parent) const
{
    if (parent.column() > 0) {
        return 0;
    }
    return static_cast<int>(parent.isValid() ? NodeOf(parent)->children.size() : roots_.size());
}

int FolderTreeModel::columnCount(const QModelIndex& /*parent*/) const
{
    return 1;
}

bool FolderTreeModel::hasChildren(const QModelIndex& parent) const
{
    if (!parent.isValid()) {
        return !roots_.empty();
    }
    const Node* node = NodeOf(parent);
    if (!node->CanHaveItems()) {
        return false;
    }
    // Not listed: the arrow to expand it; listed without folders, none
    // (設計重點 5.2).
    return node->state != Node::State::Listed || !node->children.empty();
}

bool FolderTreeModel::canFetchMore(const QModelIndex& parent) const
{
    const Node* node = NodeOf(parent);
    if (node == nullptr || !node->CanHaveItems() || node->state != Node::State::NotListed) {
        return false;
    }
    // The location's items come from the thumbnails (設計重點 5.5).
    return !location_ || !IsSameLocation(node->item.path, *location_);
}

void FolderTreeModel::fetchMore(const QModelIndex& parent)
{
    if (canFetchMore(parent)) {
        StartListing(NodeOf(parent), false);
    }
}

QVariant FolderTreeModel::data(const QModelIndex& index, int role) const
{
    const Node* node = NodeOf(index);
    if (node == nullptr) {
        return {};
    }
    switch (role) {
        case Qt::EditRole:
            return node->kind == Node::Kind::Loading ? QVariant() : QVariant(node->item.name);
        case Qt::DisplayRole:
            if (node->kind == Node::Kind::Loading) {
                return tr("Loading…");
            }
            return node->kind == Node::Kind::Root ? node->name : node->item.name;
        case Qt::DecorationRole:
            switch (node->kind) {
                case Node::Kind::Root:
                    return drive_icon_;
                case Node::Kind::Folder:
                case Node::Kind::Archive: {
                    // A hidden one on the way to the location, faint (設計重點 4.2);
                    // a hidden one listed (viewer.show_hidden_items, docs/
                    // milestones/M29-search-covers-sort.md, 設計重點 6), too.
                    const bool faint = node->hidden || node->item.hidden;
                    if (node->kind == Node::Kind::Folder) {
                        return faint ? faint_folder_icon_ : folder_icon_;
                    }
                    return faint ? faint_archive_icon_ : archive_icon_;
                }
                case Node::Kind::Loading:
                    break;
            }
            return {};
        case Qt::ToolTipRole:
            // Why it shows no items (設計重點 5.3), as the thumbnails say it.
            return node->error ? QVariant(PlainToolTip(ListingErrorText(*node->error)))
                               : QVariant();
        default:
            return {};
    }
}

Qt::ItemFlags FolderTreeModel::flags(const QModelIndex& index) const
{
    const Node* node = NodeOf(index);
    if (node == nullptr || node->kind == Node::Kind::Loading) {
        return Qt::NoItemFlags;  // drawn faint, not chosen
    }
    Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (!node->CanHaveItems()) {
        flags |= Qt::ItemNeverHasChildren;
    }
    if (node->kind != Node::Kind::Root) {
        flags |= Qt::ItemIsEditable;  // renamed (設計重點 9.2)
    }
    return flags;
}

bool FolderTreeModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    const Node* node = NodeOf(index);
    if (role != Qt::EditRole || node == nullptr || !flags(index).testFlag(Qt::ItemIsEditable)) {
        return false;
    }
    // Copies: renaming it renames the item, whose path the receivers would
    // otherwise see change under them.
    const VfsPath path = node->item.path;
    const QString old_name = node->item.name;
    const QString name = value.toString();
    if (name != old_name) {
        emit RenameRequested(path, old_name, name);
    }
    return false;  // as it is until renamed
}

std::optional<VfsPath> FolderTreeModel::PathOf(const QModelIndex& index) const
{
    const Node* node = NodeOf(index);
    if (node == nullptr || node->kind == Node::Kind::Loading) {
        return std::nullopt;
    }
    return node->item.path;
}

std::optional<VfsNode> FolderTreeModel::ItemOf(const QModelIndex& index) const
{
    const Node* node = NodeOf(index);
    if (node == nullptr || node->kind == Node::Kind::Loading) {
        return std::nullopt;
    }
    VfsNode item = node->item;
    if (node->kind == Node::Kind::Root) {
        item.name = node->name;
        item.kind = NodeKind::Folder;
    }
    return item;
}

bool FolderTreeModel::IsRoot(const QModelIndex& index) const
{
    const Node* node = NodeOf(index);
    return node != nullptr && node->kind == Node::Kind::Root;
}

QModelIndex FolderTreeModel::IndexOf(const VfsPath& path) const
{
    return IndexOfNode(FindNode(path));
}

QList<VfsPath> FolderTreeModel::ChainTo(const VfsPath& path) const
{
    // Up from path's host to the nearest root.
    QList<VfsPath> chain;
    std::optional<VfsPath> at = VfsPath{path.host, QString()};
    while (at) {
        chain.prepend(*at);
        for (const auto& root : roots_) {
            if (IsSameLocation(root->item.path, *at)) {
                return chain;
            }
        }
        at = at->GetParent();
    }
    return {};
}

bool FolderTreeModel::IsListed(const QModelIndex& index) const
{
    const Node* node = NodeOf(index);
    return node != nullptr && node->state == Node::State::Listed;
}

std::optional<VfsError> FolderTreeModel::ErrorOf(const QModelIndex& index) const
{
    const Node* node = NodeOf(index);
    return node != nullptr ? node->error : std::nullopt;
}

bool FolderTreeModel::LookUpHidden(const QModelIndex& index)
{
    Node* node = NodeOf(index);
    if (node == nullptr || !node->CanHaveItems() || node->state != Node::State::Listed) {
        return false;
    }
    const std::optional<VfsPath> next = NextOnTheWay(node->item.path);
    if (!next) {
        return false;
    }
    for (const auto& child : node->children) {
        if (child->kind != Node::Kind::Loading && IsSameLocation(child->item.path, *next)) {
            return false;
        }
    }
    StartListing(node, true);  // looks for it (StartListing())
    return true;
}

void FolderTreeModel::SetSortOptions(const SortOptions& sort)
{
    if (sort == sort_) {
        return;
    }
    sort_ = sort;
    std::vector<Node*> listed;
    for (const auto& root : roots_) {
        ForEachListed(root.get(), [&listed](Node* node) { listed.push_back(node); });
    }
    for (Node* node : listed) {
        QList<VfsNode> items;
        for (const auto& child : node->children) {
            if (child->kind != Node::Kind::Loading) {
                items << child->item;
            }
        }
        SortNodes(items, sort_);
        SetItems(node, items);
    }
}

void FolderTreeModel::SetLocation(const VfsPath& location)
{
    location_.reset();
    if (!location.host.isEmpty() && location.inner.isEmpty()) {
        location_ = VfsPath{location.host, QString()};
    }
    location_items_.reset();
    location_error_.reset();
    // The hidden folders on the way there (設計重點 4.2): those on the way
    // before, off it now, gone; the others looked for as their folders are
    // listed (StartListing(), LookUpHidden()).
    way_to_.reset();
    if (!location.host.isEmpty()) {
        way_to_ = VfsPath{location.host, QString()};
    }
    RemoveHiddenOffTheWay();
}

void FolderTreeModel::SetListing(const VfsPath& location, const QList<VfsNode>& items,
                                 const std::optional<VfsError>& error)
{
    if (!location.inner.isEmpty()) {
        return;  // inside an archive: not in the tree
    }
    location_ = VfsPath{location.host, QString()};
    QList<VfsNode> containers;
    for (const VfsNode& item : items) {
        if (item.IsContainer()) {
            containers << item;
        }
    }
    location_items_ = containers;
    location_error_ = error;
    ApplyLocationListing(true);
}

void FolderTreeModel::ApplyLocationListing(bool again)
{
    if (!location_ || !location_items_) {
        return;
    }
    for (Node* node : FindNodes(*location_)) {
        if (!node->CanHaveItems() || (!again && node->state == Node::State::Listed)) {
            continue;
        }
        node->request = ++next_request_;  // a listing running is not wanted now
        SetItems(node, *location_items_);
        node->state = Node::State::Listed;
        node->error = location_error_;
        const QModelIndex index = IndexOfNode(node);
        emit dataChanged(index, index);
        emit Listed(index);
    }
}

void FolderTreeModel::SetNetworkRoot(const std::optional<VfsPath>& share)
{
    if (has_network_root_ && share && IsSameLocation(roots_.back()->item.path, *share)) {
        return;
    }
    if (has_network_root_) {
        const int row = static_cast<int>(roots_.size()) - 1;
        beginRemoveRows({}, row, row);
        roots_.pop_back();
        endRemoveRows();
        has_network_root_ = false;
    }
    if (share) {
        const int row = static_cast<int>(roots_.size());
        beginInsertRows({}, row, row);
        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::Root;
        node->item.path = VfsPath{share->host, QString()};
        node->item.kind = NodeKind::Folder;
        node->item.name = share->ToDisplayString();
        node->name = node->item.name;
        roots_.push_back(std::move(node));
        endInsertRows();
        has_network_root_ = true;
        ApplyLocationListing(false);  // the location may be the share itself
    }
}

void FolderTreeModel::UpdateRoots(QList<Root> roots)
{
    const auto fixed = [this] {
        return static_cast<int>(roots_.size()) - (has_network_root_ ? 1 : 0);
    };
    const auto has = [](const QList<Root>& in, const VfsPath& path) {
        return std::any_of(in.cbegin(), in.cend(),
                           [&path](const Root& root) { return IsSameLocation(root.path, path); });
    };
    // Gone, from the end.
    for (int row = fixed() - 1; row >= 0; --row) {
        if (!has(roots, roots_[row]->item.path)) {
            beginRemoveRows({}, row, row);
            roots_.erase(roots_.begin() + row);
            endRemoveRows();
        }
    }
    // New, where they are among the others (which keep their order).
    int row = 0;
    for (Root& root : roots) {
        const auto known = std::find_if(
            roots_.begin(), roots_.begin() + fixed(),
            [&root](const auto& node) { return IsSameLocation(node->item.path, root.path); });
        if (known != roots_.begin() + fixed()) {
            row = static_cast<int>(known - roots_.begin()) + 1;
            continue;
        }
        beginInsertRows({}, row, row);
        auto node = std::make_unique<Node>();
        node->kind = Node::Kind::Root;
        node->item.path = std::move(root.path);
        node->item.kind = NodeKind::Folder;
        node->item.name = root.name;
        node->name = std::move(root.name);
        Node* added = node.get();
        roots_.insert(roots_.begin() + row, std::move(node));
        endInsertRows();
        if (read_label_) {
            ReadLabel(added);
        }
        ++row;
    }
}

bool FolderTreeModel::HasRootFor(const VfsPath& location) const
{
    const int fixed = static_cast<int>(roots_.size()) - (has_network_root_ ? 1 : 0);
    return std::any_of(roots_.cbegin(), roots_.cbegin() + fixed, [&location](const auto& root) {
        return IsAtOrIn(location, root->item.path.host);
    });
}

void FolderTreeModel::RefreshListed(const VfsPath& except)
{
    std::vector<Node*> listed;
    for (const auto& root : roots_) {
        ForEachListed(root.get(), [&listed](Node* node) { listed.push_back(node); });
    }
    for (Node* node : listed) {
        if (!IsSameLocation(node->item.path, VfsPath{except.host, QString()})) {
            StartListing(node, true);
        }
    }
}

void FolderTreeModel::RefreshItem(const VfsPath& path)
{
    for (Node* node : FindNodes(path)) {
        if (node->CanHaveItems() && node->state != Node::State::NotListed &&
            !(location_ && IsSameLocation(node->item.path, *location_))) {
            StartListing(node, true);
        }
    }
}

void FolderTreeModel::RenamePaths(const QString& from, const QString& to)
{
    // What is under it (and it), named as it is now; those being listed,
    // listed again by their new names: what comes for the old ones is not
    // applied (code review).
    std::vector<Node*> listing;
    std::function<void(Node*)> rename = [&rename, &from, &to, &listing](Node* node) {
        node->item.path = RenamedPath(node->item.path, from, to);
        if (node->state == Node::State::Listing) {
            listing.push_back(node);
        }
        for (const auto& child : node->children) {
            rename(child.get());
        }
    };
    for (Node* renamed : FindNodes(VfsPath{from, QString()})) {
        rename(renamed);
        if (renamed->kind != Node::Kind::Root) {
            renamed->item.name = renamed->item.path.GetName();
        }
        const QModelIndex index = IndexOfNode(renamed);
        emit dataChanged(index, index);
        // Its place among the others by its new name.
        if (renamed->parent != nullptr) {
            QList<VfsNode> items;
            for (const auto& child : renamed->parent->children) {
                if (child->kind != Node::Kind::Loading) {
                    items << child->item;
                }
            }
            SortNodes(items, sort_);
            SetItems(renamed->parent, items);
        }
    }
    for (Node* node : listing) {
        StartListing(node, true);
    }
    if (location_) {
        location_ = RenamedPath(*location_, from, to);
    }
    if (way_to_) {
        way_to_ = RenamedPath(*way_to_, from, to);
    }
    if (location_items_) {
        for (VfsNode& item : *location_items_) {
            item.path = RenamedPath(item.path, from, to);
        }
    }
}

void FolderTreeModel::WaitForBackgroundListing()
{
    pool_.waitForDone();
}

FolderTreeModel::Node* FolderTreeModel::NodeOf(const QModelIndex& index) const
{
    return index.isValid() ? static_cast<Node*>(index.internalPointer()) : nullptr;
}

QModelIndex FolderTreeModel::IndexOfNode(const Node* node) const
{
    if (node == nullptr) {
        return {};
    }
    const auto& siblings = node->parent != nullptr ? node->parent->children : roots_;
    const auto found = std::find_if(siblings.begin(), siblings.end(),
                                    [node](const auto& each) { return each.get() == node; });
    if (found == siblings.end()) {
        return {};
    }
    return createIndex(static_cast<int>(found - siblings.begin()), 0, const_cast<Node*>(node));
}

FolderTreeModel::Node* FolderTreeModel::FindNode(const VfsPath& path) const
{
    const QList<VfsPath> chain = ChainTo(path);
    if (chain.isEmpty()) {
        return nullptr;
    }
    Node* node = nullptr;
    for (const auto& root : roots_) {
        if (IsSameLocation(root->item.path, chain.first())) {
            node = root.get();
            break;
        }
    }
    for (qsizetype step = 1; node != nullptr && step < chain.size(); ++step) {
        Node* found = nullptr;
        for (const auto& child : node->children) {
            if (child->kind != Node::Kind::Loading &&
                IsSameLocation(child->item.path, chain[step])) {
                found = child.get();
                break;
            }
        }
        node = found;
    }
    return node;
}

std::vector<FolderTreeModel::Node*> FolderTreeModel::FindNodes(const VfsPath& path) const
{
    std::vector<Node*> nodes;
    for (const auto& root : roots_) {
        if (Node* node = FindNodeUnder(root.get(), path)) {
            nodes.push_back(node);
        }
    }
    return nodes;
}

FolderTreeModel::Node* FolderTreeModel::FindNodeUnder(Node* root, const VfsPath& path)
{
    // Up from path's host to the root.
    QList<VfsPath> chain;
    std::optional<VfsPath> at = VfsPath{path.host, QString()};
    while (at && !IsSameLocation(*at, root->item.path)) {
        chain.prepend(*at);
        at = at->GetParent();
    }
    if (!at) {
        return nullptr;  // not under it
    }
    Node* node = root;
    for (const VfsPath& step : chain) {
        Node* found = nullptr;
        for (const auto& child : node->children) {
            if (child->kind != Node::Kind::Loading && IsSameLocation(child->item.path, step)) {
                found = child.get();
                break;
            }
        }
        if (found == nullptr) {
            return nullptr;
        }
        node = found;
    }
    return node;
}

void FolderTreeModel::StartListing(Node* node, bool quietly)
{
    node->request = ++next_request_;
    if (!quietly && node->state != Node::State::Listed) {
        node->state = Node::State::Listing;
        if (node->children.empty()) {
            const QModelIndex parent = IndexOfNode(node);
            beginInsertRows(parent, 0, 0);
            auto loading = std::make_unique<Node>();
            loading->kind = Node::Kind::Loading;
            loading->parent = node;
            node->children.push_back(std::move(loading));
            endInsertRows();
        }
    }
    const VfsPath path = node->item.path;
    const quint64 request = node->request;
    const SortOptions sort = sort_;
    // The next folder on the way to the location (設計重點 4.2), when the
    // listing does not have it: hidden if it is there.
    const std::optional<VfsPath> next = NextOnTheWay(path);
    // Its folders and archives only, sorted there (docs/milestones/
    // M29.5-tree-jump-redo.md, 設計重點 3): the other files were sorted with
    // them, then dropped.
    pool_.start([this, path, request, sort, next] {
        // Thrown: as a listing that failed (docs/milestones/M31-bug-fixes.md).
        const VfsListing listing =
            Vfs::Caught(path, [&] { return vfs_.ListContainers(path, sort); });
        std::optional<VfsPath> hidden;
        if (next && !listing.error &&
            std::none_of(
                listing.nodes.cbegin(), listing.nodes.cend(),
                [&next](const VfsNode& item) { return IsSameLocation(item.path, *next); })) {
            const VfsListing its = Vfs::Caught(*next, [&] { return vfs_.ListContainers(*next); });
            if (!its.error || its.error->kind != VfsError::Kind::NotFound) {
                hidden = next;
            }
        }
        QMetaObject::invokeMethod(
            this,
            [this, path, request, listing, hidden, sort] {
                OnListed(path, request, listing, hidden, sort);
            },
            Qt::QueuedConnection);
    });
}

void FolderTreeModel::OnListed(const VfsPath& path, quint64 request, const VfsListing& listing,
                               const std::optional<VfsPath>& hidden, const SortOptions& sorted_by)
{
    Node* node = nullptr;
    for (Node* each : FindNodes(path)) {
        if (each->request == request) {
            node = each;
            break;
        }
    }
    if (node == nullptr) {
        return;  // gone, renamed, or listed again since
    }
    QList<VfsNode> containers;
    for (const VfsNode& item : listing.nodes) {
        if (item.IsContainer()) {
            containers << item;
        }
    }
    // The hidden folder on the way to the location, still on it: listed too
    // (設計重點 4.2). Only the location's own can be an archive.
    const std::optional<VfsPath> next = NextOnTheWay(node->item.path);
    const bool with_hidden = hidden && next && IsSameLocation(*hidden, *next);
    if (with_hidden) {
        VfsNode item;
        item.path = *next;
        item.name = next->GetName();
        item.kind =
            IsSameLocation(*next, *way_to_) && KindFromFileName(item.name) == NodeKind::Archive
                ? NodeKind::Archive
                : NodeKind::Folder;
        containers << item;
    }
    // Sorted as it was listed: again only when the order changed meanwhile,
    // or with the hidden folder added (thousands of folders took tens of
    // milliseconds here, M29.5).
    if (with_hidden || !(sorted_by == sort_)) {
        SortNodes(containers, sort_);
    }
    SetItems(node, containers);
    // Faint: that one only, not one its folder lists now.
    const QModelIndex parent = IndexOfNode(node);
    for (size_t row = 0; row < node->children.size(); ++row) {
        Node* child = node->children[row].get();
        const bool is_hidden = with_hidden && child->kind != Node::Kind::Loading &&
                               IsSameLocation(child->item.path, *next);
        if (child->hidden != is_hidden) {
            child->hidden = is_hidden;
            const QModelIndex index = this->index(static_cast<int>(row), 0, parent);
            emit dataChanged(index, index);
        }
    }
    node->state = Node::State::Listed;
    node->error = listing.error;
    const QModelIndex index = IndexOfNode(node);
    emit dataChanged(index, index);
    emit Listed(index);
    // The location among the items listed: its items from the thumbnails.
    ApplyLocationListing(false);
}

void FolderTreeModel::SetItems(Node* node, const QList<VfsNode>& items)
{
    // Looked up by key, and changed a run of rows at a time: a folder of
    // thousands of folders is listed again at once (code review).
    const QModelIndex parent = IndexOfNode(node);
    auto& children = node->children;
    QHash<QString, qsizetype> wanted;  // where each item goes
    wanted.reserve(items.size());
    for (qsizetype row = 0; row < items.size(); ++row) {
        wanted.insert(LocationKey(items[row].path), row);
    }
    // Those not listed any more, and the "Loading…" row, go.
    std::vector<qsizetype> goes_to(children.size(), -1);
    for (size_t row = 0; row < children.size(); ++row) {
        if (children[row]->kind != Node::Kind::Loading) {
            goes_to[row] = wanted.value(LocationKey(children[row]->item.path), -1);
        }
    }
    for (int last = static_cast<int>(children.size()) - 1; last >= 0;) {
        if (goes_to[last] >= 0) {
            --last;
            continue;
        }
        int first = last;
        while (first > 0 && goes_to[first - 1] < 0) {
            --first;
        }
        beginRemoveRows(parent, first, last);
        children.erase(children.begin() + first, children.begin() + last + 1);
        goes_to.erase(goes_to.begin() + first, goes_to.begin() + last + 1);
        endRemoveRows();
        last = first - 1;
    }
    // Those staying in the items' order: at once when it is another (the
    // order changed), what is under them and open kept.
    if (!std::is_sorted(goes_to.begin(), goes_to.end())) {
        emit layoutAboutToBeChanged({QPersistentModelIndex(parent)},
                                    QAbstractItemModel::VerticalSortHint);
        std::vector<size_t> order(children.size());
        for (size_t row = 0; row < order.size(); ++row) {
            order[row] = row;
        }
        std::sort(order.begin(), order.end(),
                  [&goes_to](size_t a, size_t b) { return goes_to[a] < goes_to[b]; });
        std::vector<std::unique_ptr<Node>> sorted;
        sorted.reserve(children.size());
        std::vector<qsizetype> sorted_goes_to;
        sorted_goes_to.reserve(children.size());
        for (const size_t row : order) {
            sorted.push_back(std::move(children[row]));
            sorted_goes_to.push_back(goes_to[row]);
        }
        children = std::move(sorted);
        goes_to = std::move(sorted_goes_to);
        QHash<const Node*, int> rows;
        for (size_t row = 0; row < children.size(); ++row) {
            rows.insert(children[row].get(), static_cast<int>(row));
        }
        QModelIndexList from;
        QModelIndexList to;
        for (const QModelIndex& index : persistentIndexList()) {
            const Node* each = NodeOf(index);
            if (each == nullptr || each->parent != node) {
                continue;
            }
            const int row = rows.value(each, -1);
            if (row >= 0 && row != index.row()) {
                from << index;
                to << createIndex(row, index.column(), const_cast<Node*>(each));
            }
        }
        changePersistentIndexList(from, to);
        emit layoutChanged({QPersistentModelIndex(parent)}, QAbstractItemModel::VerticalSortHint);
    }
    // The new ones added where they go, a run at a time; the others as
    // listed now.
    std::vector<bool> there(items.size(), false);
    for (const qsizetype row : goes_to) {
        there[row] = true;
    }
    int row = 0;
    for (qsizetype at = 0; at < items.size();) {
        if (there[at]) {
            const VfsNode& item = items[at];
            Node* child = children[row].get();
            if (child->item.name != item.name || child->item.path != item.path ||
                child->item.modified != item.modified || child->item.size != item.size) {
                child->item = item;
                const QModelIndex index = this->index(row, 0, parent);
                emit dataChanged(index, index);
            }
            ++row;
            ++at;
            continue;
        }
        qsizetype end = at;
        while (end < items.size() && !there[end]) {
            ++end;
        }
        std::vector<std::unique_ptr<Node>> added;
        added.reserve(end - at);
        for (qsizetype each = at; each < end; ++each) {
            auto child = std::make_unique<Node>();
            child->kind =
                items[each].kind == NodeKind::Archive ? Node::Kind::Archive : Node::Kind::Folder;
            child->item = items[each];
            child->parent = node;
            added.push_back(std::move(child));
        }
        beginInsertRows(parent, row, row + static_cast<int>(end - at) - 1);
        children.insert(children.begin() + row, std::make_move_iterator(added.begin()),
                        std::make_move_iterator(added.end()));
        endInsertRows();
        row += static_cast<int>(end - at);
        at = end;
    }
}

void FolderTreeModel::ReadLabel(Node* root)
{
    const VfsPath path = root->item.path;
    label_pool_.start([this, path] {
        // Thrown: no label, the drive's letter as it is (docs/milestones/
        // M31-bug-fixes.md).
        QString label;
        try {
            label = read_label_(path.host);
        } catch (const std::exception& exception) {
            qCWarning(lcVfs).noquote() << "No label read:" << path.host << exception.what();
        } catch (...) {
            qCWarning(lcVfs).noquote() << "No label read:" << path.host;
        }
        QMetaObject::invokeMethod(
            this, [this, path, label] { OnLabel(path, label); }, Qt::QueuedConnection);
    });
}

void FolderTreeModel::OnLabel(const VfsPath& root, const QString& label)
{
    if (label.isEmpty()) {
        return;
    }
    for (const auto& node : roots_) {
        if (node->item.path == root) {
            // "Data (D:)", as File Explorer names it.
            node->name = QStringLiteral("%1 (%2)").arg(label, node->item.name);
            const QModelIndex index = IndexOfNode(node.get());
            emit dataChanged(index, index);
            return;
        }
    }
}

void FolderTreeModel::ForEachListed(Node* node, const std::function<void(Node*)>& each)
{
    if (!node->CanHaveItems() || node->state != Node::State::Listed) {
        return;
    }
    each(node);
    for (const auto& child : node->children) {
        ForEachListed(child.get(), each);
    }
}

std::optional<VfsPath> FolderTreeModel::NextOnTheWay(const VfsPath& from) const
{
    // Up from the location to the one under from.
    std::optional<VfsPath> at = way_to_;
    while (at) {
        std::optional<VfsPath> parent = at->GetParent();
        if (parent && IsSameLocation(*parent, from)) {
            return at;
        }
        at = std::move(parent);
    }
    return std::nullopt;
}

bool FolderTreeModel::IsOnTheWay(const VfsPath& path) const
{
    return way_to_ && (IsSameLocation(path, *way_to_) || NextOnTheWay(path));
}

void FolderTreeModel::RemoveHiddenOffTheWay()
{
    // Their paths first: one under another is gone with it.
    QList<VfsPath> off;
    for (const auto& root : roots_) {
        ForEachListed(root.get(), [this, &off](Node* node) {
            for (const auto& child : node->children) {
                if (child->hidden && !IsOnTheWay(child->item.path)) {
                    off << child->item.path;
                }
            }
        });
    }
    for (const VfsPath& path : off) {
        for (Node* node : FindNodes(path)) {
            if (!node->hidden || node->parent == nullptr) {
                continue;
            }
            Node* folder = node->parent;
            const int row = IndexOfNode(node).row();
            beginRemoveRows(IndexOfNode(folder), row, row);
            folder->children.erase(folder->children.begin() + row);
            endRemoveRows();
        }
    }
}

}  // namespace tsuzuku
