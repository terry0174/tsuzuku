#pragma once

#include <QAbstractItemModel>
#include <QHash>
#include <QIcon>
#include <QList>

#include <functional>

#include "library/BookmarkStore.h"

class QMimeData;

namespace tsuzuku {

// The bookmarks as a tree for the bookmark manager (docs/milestones/
// M18-bookmarks.md, 圖 4): one row at the top, the bookmarks bar, with its
// bookmarks and folders under it; two columns, the name and where a bookmark
// leads. Names can be edited (the item renamed); rows dragged and dropped
// are moved there. It shows the tree as it was when the store last changed,
// so that a view is told of a change (a reset) before it sees it.
class BookmarkTreeModel : public QAbstractItemModel {
    Q_OBJECT

public:
    // What a dragged item carries: its id.
    static constexpr char kMimeType[] = "application/x-tsuzuku-bookmark";
    enum Column { NameColumn, LocationColumn, ColumnCount };
    using IconOf = std::function<QIcon(const BookmarkStore::Item&)>;

    // icon_of: an item's icon (the bookmarks bar's); none without it.
    explicit BookmarkTreeModel(BookmarkStore& store, IconOf icon_of = {},
                               QObject* parent = nullptr);

    // The item of index: the bar for its row and for an invalid index.
    static BookmarkStore::Id IdOf(const QModelIndex& index);
    // The row of id in column; invalid when there is none.
    QModelIndex IndexOf(BookmarkStore::Id id, int column = NameColumn) const;
    // Where a bookmark leads, as the location field shows it: the folder or
    // archive, or the page in it; empty for a folder.
    static QString WhereOf(const BookmarkStore::Item& item);
    // Dragged items as kMimeType, and back (the bookmark manager, the
    // bookmarks bar); none for other data, or another program's (the ids
    // are this one's while it runs).
    static QMimeData* MimeOf(const QList<BookmarkStore::Id>& ids);
    static QList<BookmarkStore::Id> IdsOf(const QMimeData* data);

    QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
    QModelIndex parent(const QModelIndex& child) const override;
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    // A name, trimmed and not empty: the item renamed, its row changed (no
    // reset: an editor closing keeps its place).
    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;

    Qt::DropActions supportedDropActions() const override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;
    // This program's items, moved into a folder (as a view asks while
    // dragging).
    bool canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                         const QModelIndex& parent) const override;
    // Moves the items dropped into the folder at parent (the bar outside the
    // rows) before row (the end when -1). The store moves them: a view that
    // dragged them removes nothing, as removeRows() is not there.
    bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                      const QModelIndex& parent) override;

private:
    // An item as it was.
    struct Node {
        BookmarkStore::Id parent = BookmarkStore::kBar;  // the bar's: itself
        int row = 0;                                     // in its parent
        bool folder = false;
        QString name;
        QString where;
        QIcon icon;
        QList<BookmarkStore::Id> children;
    };

    // The store's tree again, the views told (a reset).
    void Reload();
    void Fill();
    void Add(const BookmarkStore::Item& item, BookmarkStore::Id parent, int row);
    const Node* NodeOf(BookmarkStore::Id id) const;

    BookmarkStore& store_;
    IconOf icon_of_;
    QHash<BookmarkStore::Id, Node> nodes_;  // the bar's too
    bool renaming_ = false;                 // setData(): no reset
};

}  // namespace tsuzuku
