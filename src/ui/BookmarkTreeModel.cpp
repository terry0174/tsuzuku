#include "ui/BookmarkTreeModel.h"
#include "ui/PlainText.h"

#include <QCoreApplication>
#include <QDir>
#include <QMimeData>
#include <QScopedValueRollback>

namespace tsuzuku {

BookmarkTreeModel::BookmarkTreeModel(BookmarkStore& store, IconOf icon_of, QObject* parent)
    : QAbstractItemModel(parent), store_(store), icon_of_(std::move(icon_of))
{
    Fill();
    connect(&store_, &BookmarkStore::Changed, this, [this] {
        if (!renaming_) {
            Reload();
        }
    });
}

BookmarkStore::Id BookmarkTreeModel::IdOf(const QModelIndex& index)
{
    return index.isValid() ? BookmarkStore::Id(index.internalId()) : BookmarkStore::kBar;
}

QModelIndex BookmarkTreeModel::IndexOf(BookmarkStore::Id id, int column) const
{
    const Node* node = NodeOf(id);
    if (node == nullptr || column < 0 || column >= ColumnCount) {
        return {};
    }
    return createIndex(node->row, column, quintptr(id));
}

QString BookmarkTreeModel::WhereOf(const BookmarkStore::Item& item)
{
    if (item.folder) {
        return {};
    }
    QString where = item.location.ToDisplayString();
    if (item.page) {
        if (!where.endsWith(QDir::separator())) {
            where += QDir::separator();
        }
        where += item.page->name;
    }
    return where;
}

QMimeData* BookmarkTreeModel::MimeOf(const QList<BookmarkStore::Id>& ids)
{
    // "<process>:<id>,<id>": the ids are this program's while it runs; with
    // its process, another Tsuzuku running takes none of them as its own.
    QByteArrayList texts;
    for (const BookmarkStore::Id id : ids) {
        texts.append(QByteArray::number(id));
    }
    auto* data = new QMimeData;
    data->setData(QString::fromLatin1(kMimeType),
                  QByteArray::number(QCoreApplication::applicationPid()) + ':' + texts.join(','));
    return data;
}

QList<BookmarkStore::Id> BookmarkTreeModel::IdsOf(const QMimeData* data)
{
    QList<BookmarkStore::Id> ids;
    if (data == nullptr || !data->hasFormat(QString::fromLatin1(kMimeType))) {
        return ids;
    }
    const QByteArray text = data->data(QString::fromLatin1(kMimeType));
    const qsizetype colon = text.indexOf(':');
    bool ok = false;
    const qint64 process = colon < 0 ? 0 : text.left(colon).toLongLong(&ok);
    if (!ok || process != QCoreApplication::applicationPid()) {
        return ids;  // another program's
    }
    for (const QByteArray& part : text.mid(colon + 1).split(',')) {
        const BookmarkStore::Id id = part.toULongLong(&ok);
        if (ok) {
            ids.append(id);
        }
    }
    return ids;
}

QModelIndex BookmarkTreeModel::index(int row, int column, const QModelIndex& parent) const
{
    if (row < 0 || column < 0 || column >= ColumnCount) {
        return {};
    }
    if (!parent.isValid()) {
        return row == 0 ? createIndex(0, column, quintptr(BookmarkStore::kBar)) : QModelIndex();
    }
    const Node* node = parent.column() == NameColumn ? NodeOf(IdOf(parent)) : nullptr;
    if (node == nullptr || row >= node->children.size()) {
        return {};
    }
    return createIndex(row, column, quintptr(node->children.at(row)));
}

QModelIndex BookmarkTreeModel::parent(const QModelIndex& child) const
{
    const BookmarkStore::Id id = IdOf(child);
    const Node* node = child.isValid() && id != BookmarkStore::kBar ? NodeOf(id) : nullptr;
    const Node* folder = node != nullptr ? NodeOf(node->parent) : nullptr;
    if (folder == nullptr) {
        return {};
    }
    return createIndex(folder->row, NameColumn, quintptr(node->parent));
}

int BookmarkTreeModel::rowCount(const QModelIndex& parent) const
{
    if (!parent.isValid()) {
        return 1;  // the bar
    }
    const Node* node = parent.column() == NameColumn ? NodeOf(IdOf(parent)) : nullptr;
    return node != nullptr ? int(node->children.size()) : 0;
}

int BookmarkTreeModel::columnCount(const QModelIndex& /*parent*/) const
{
    return ColumnCount;
}

QVariant BookmarkTreeModel::data(const QModelIndex& index, int role) const
{
    const Node* node = index.isValid() ? NodeOf(IdOf(index)) : nullptr;
    if (node == nullptr) {
        return {};
    }
    const bool name = index.column() == NameColumn;
    switch (role) {
        case Qt::DisplayRole:
        case Qt::EditRole:
            return name ? node->name : node->where;
        case Qt::DecorationRole:
            return name && !node->icon.isNull() ? QVariant(node->icon) : QVariant();
        case Qt::ToolTipRole:
            // As on the bookmarks bar: the whole name, and where it leads.
            return node->folder ? QVariant()
                                : QVariant(PlainToolTip(node->name + u'\n' + node->where));
        default:
            return {};
    }
}

QVariant BookmarkTreeModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch (section) {
        case NameColumn:
            return tr("Name");
        case LocationColumn:
            return tr("Location");
        default:
            return {};
    }
}

Qt::ItemFlags BookmarkTreeModel::flags(const QModelIndex& index) const
{
    const Node* node = index.isValid() ? NodeOf(IdOf(index)) : nullptr;
    if (node == nullptr) {
        return Qt::NoItemFlags;  // not dropped outside the rows, nor beside the bar
    }
    Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    flags |= node->folder ? Qt::ItemIsDropEnabled : Qt::ItemNeverHasChildren;
    if (IdOf(index) != BookmarkStore::kBar) {
        flags |= Qt::ItemIsDragEnabled;
        if (index.column() == NameColumn) {
            flags |= Qt::ItemIsEditable;
        }
    }
    return flags;
}

bool BookmarkTreeModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    const BookmarkStore::Id id = IdOf(index);
    const QString name = value.toString().trimmed();
    const auto node = nodes_.find(id);
    if (role != Qt::EditRole || !index.isValid() || index.column() != NameColumn ||
        id == BookmarkStore::kBar || node == nodes_.end() || name.isEmpty()) {
        return false;
    }
    {
        const QScopedValueRollback<bool> renaming(renaming_, true);
        if (!store_.Rename(id, name)) {
            return false;
        }
    }
    node->name = name;
    // The tooltip has the name too.
    emit dataChanged(index.siblingAtColumn(NameColumn), index.siblingAtColumn(LocationColumn));
    return true;
}

Qt::DropActions BookmarkTreeModel::supportedDropActions() const
{
    return Qt::MoveAction;
}

QStringList BookmarkTreeModel::mimeTypes() const
{
    return {QString::fromLatin1(kMimeType)};
}

QMimeData* BookmarkTreeModel::mimeData(const QModelIndexList& indexes) const
{
    // A row's columns are one item.
    QList<BookmarkStore::Id> ids;
    for (const QModelIndex& index : indexes) {
        const BookmarkStore::Id id = IdOf(index);
        if (index.isValid() && id != BookmarkStore::kBar && !ids.contains(id)) {
            ids.append(id);
        }
    }
    return ids.isEmpty() ? nullptr : MimeOf(ids);
}

bool BookmarkTreeModel::canDropMimeData(const QMimeData* data, Qt::DropAction action, int /*row*/,
                                        int /*column*/, const QModelIndex& parent) const
{
    const Node* target = NodeOf(IdOf(parent));
    const QList<BookmarkStore::Id> ids = IdsOf(data);
    if (action != Qt::MoveAction || target == nullptr || !target->folder || ids.isEmpty()) {
        return false;
    }
    // Not into itself, nor into a folder in it: the bar's drags come without
    // their source, which the view's own check needs (M23: the cursor said
    // it could be dropped there, the drop was refused).
    for (std::optional<BookmarkStore::Id> at = IdOf(parent); at; at = store_.GetParent(*at)) {
        if (ids.contains(*at)) {
            return false;
        }
    }
    return true;
}

bool BookmarkTreeModel::dropMimeData(const QMimeData* data, Qt::DropAction action, int row,
                                     int /*column*/, const QModelIndex& parent)
{
    if (action == Qt::IgnoreAction) {
        return true;
    }
    const BookmarkStore::Id folder = IdOf(parent);
    const Node* target = NodeOf(folder);
    if (action != Qt::MoveAction || target == nullptr || !target->folder) {
        return false;
    }
    return store_.MoveBefore(IdsOf(data), folder, row);  // row as the view counts it
}

void BookmarkTreeModel::Reload()
{
    beginResetModel();
    Fill();
    endResetModel();
}

void BookmarkTreeModel::Fill()
{
    nodes_.clear();
    Add(store_.GetBar(), BookmarkStore::kBar, 0);
}

void BookmarkTreeModel::Add(const BookmarkStore::Item& item, BookmarkStore::Id parent, int row)
{
    Node node;
    node.parent = parent;
    node.row = row;
    node.folder = item.folder;
    node.name = item.id == BookmarkStore::kBar ? tr("Bookmarks Bar") : item.name;
    node.where = WhereOf(item);
    if (icon_of_) {
        node.icon = icon_of_(item);
    }
    node.children.reserve(item.children.size());
    for (int i = 0; i < item.children.size(); ++i) {
        const BookmarkStore::Item& child = item.children.at(i);
        node.children.append(child.id);
        Add(child, item.id, i);
    }
    nodes_.insert(item.id, std::move(node));
}

const BookmarkTreeModel::Node* BookmarkTreeModel::NodeOf(BookmarkStore::Id id) const
{
    const auto node = nodes_.constFind(id);
    return node != nodes_.cend() ? &*node : nullptr;
}

}  // namespace tsuzuku
