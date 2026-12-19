#include "ui/FolderTreeModel.h"

#include <algorithm>
#include <utility>

#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>

#include "ui/ErrorText.h"
#include "ui/Icons.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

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

    bool CanHaveItems() const { return kind == Kind::Root || kind == Kind::Folder; }
};

FolderTreeModel::FolderTreeModel(Vfs& vfs, QList<Root> roots, LabelReader read_label,
                                 QObject* parent)
    : QAbstractItemModel(parent), vfs_(vfs), read_label_(std::move(read_label))
{
    pool_.setMaxThreadCount(kListingThreads);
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
    pool_.waitForDone();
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

QString FolderTreeModel::ReadVolumeLabel(const QString& root)
{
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
                    return ThemedIcon(QStringLiteral("drive"));
                case Node::Kind::Folder:
                    return ThemedIcon(QStringLiteral("folder"));
                case Node::Kind::Archive:
                    return ThemedIcon(QStringLiteral("archive"));
                case Node::Kind::Loading:
                    break;
            }
            return {};
        case Qt::ToolTipRole:
            // Why it shows no items (設計重點 5.3), as the thumbnails say it.
            return node->error ? QVariant(ListingErrorText(*node->error)) : QVariant();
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
    Node* node = FindNode(*location_);
    if (node == nullptr || !node->CanHaveItems() ||
        (!again && node->state == Node::State::Listed)) {
        return;
    }
    node->request = ++next_request_;  // a listing running is not wanted now
    SetItems(node, *location_items_);
    node->state = Node::State::Listed;
    node->error = location_error_;
    const QModelIndex index = IndexOfNode(node);
    emit dataChanged(index, index);
    emit Listed(index);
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
    Node* node = FindNode(path);
    if (node == nullptr || !node->CanHaveItems() || node->state == Node::State::NotListed ||
        (location_ && IsSameLocation(node->item.path, *location_))) {
        return;
    }
    StartListing(node, true);
}

void FolderTreeModel::RenamePaths(const QString& from, const QString& to)
{
    Node* renamed = FindNode(VfsPath{from, QString()});
    // What is under it (and it), named as it is now.
    std::function<void(Node*)> rename = [&rename, &from, &to](Node* node) {
        node->item.path = RenamedPath(node->item.path, from, to);
        for (const auto& child : node->children) {
            rename(child.get());
        }
    };
    if (renamed != nullptr) {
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
    if (location_) {
        location_ = RenamedPath(*location_, from, to);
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
    pool_.start([this, path, request, sort] {
        const VfsListing listing = vfs_.List(path, sort);
        QMetaObject::invokeMethod(
            this, [this, path, request, listing] { OnListed(path, request, listing); },
            Qt::QueuedConnection);
    });
}

void FolderTreeModel::OnListed(const VfsPath& path, quint64 request, const VfsListing& listing)
{
    Node* node = FindNode(path);
    if (node == nullptr || node->request != request) {
        return;  // gone, or listed again since
    }
    QList<VfsNode> containers;
    for (const VfsNode& item : listing.nodes) {
        if (item.IsContainer()) {
            containers << item;
        }
    }
    SortNodes(containers, sort_);  // the order may have changed meanwhile
    SetItems(node, containers);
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
    const QModelIndex parent = IndexOfNode(node);
    auto& children = node->children;
    const auto listed = [&items](const Node* child) {
        return child->kind != Node::Kind::Loading &&
               std::any_of(items.begin(), items.end(), [child](const VfsNode& item) {
                   return IsSameLocation(item.path, child->item.path);
               });
    };
    for (int row = static_cast<int>(children.size()) - 1; row >= 0; --row) {
        if (!listed(children[row].get())) {
            beginRemoveRows(parent, row, row);
            children.erase(children.begin() + row);
            endRemoveRows();
        }
    }
    for (int row = 0; row < items.size(); ++row) {
        const VfsNode& item = items[row];
        int at = -1;
        for (int each = row; each < static_cast<int>(children.size()); ++each) {
            if (IsSameLocation(children[each]->item.path, item.path)) {
                at = each;
                break;
            }
        }
        if (at < 0) {
            beginInsertRows(parent, row, row);
            auto child = std::make_unique<Node>();
            child->kind = item.kind == NodeKind::Archive ? Node::Kind::Archive : Node::Kind::Folder;
            child->item = item;
            child->parent = node;
            children.insert(children.begin() + row, std::move(child));
            endInsertRows();
            continue;
        }
        if (at != row) {
            beginMoveRows(parent, at, at, parent, row);
            auto moved = std::move(children[at]);
            children.erase(children.begin() + at);
            children.insert(children.begin() + row, std::move(moved));
            endMoveRows();
        }
        Node* child = children[row].get();
        if (child->item.name != item.name || child->item.path != item.path ||
            child->item.modified != item.modified || child->item.size != item.size) {
            child->item = item;
            const QModelIndex index = this->index(row, 0, parent);
            emit dataChanged(index, index);
        }
    }
}

void FolderTreeModel::ReadLabel(Node* root)
{
    const VfsPath path = root->item.path;
    pool_.start([this, path] {
        const QString label = read_label_(path.host);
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

}  // namespace tsuzuku
