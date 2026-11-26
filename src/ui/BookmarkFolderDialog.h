#pragma once

#include <QDialog>

#include "library/BookmarkStore.h"

class QSortFilterProxyModel;
class QTreeView;

namespace tsuzuku {

class BookmarkTreeModel;
class IBookmarkPrompts;

// Choosing a folder of bookmarks (docs/milestones/M18-bookmarks.md, M18-04:
// 「選擇其他資料夾…」 of the bubble; M18-07: where imported bookmarks go):
// the folders as a tree, the bookmarks bar at the top, all open; a new
// folder made in the one chosen. Cancelled, the folders made in it go again
// while nothing is in them (as Chrome's editor). Named
// "bookmarkFolderDialog", its tree "bookmarkFolderTree".
class BookmarkFolderDialog : public QDialog {
    Q_OBJECT

public:
    BookmarkFolderDialog(BookmarkStore& store, IBookmarkPrompts& prompts, const QString& title,
                         BookmarkStore::Id initial, QWidget* parent = nullptr);

    // The folder chosen; the bar when none is.
    BookmarkStore::Id GetFolder() const { return current_; }
    // Chooses folder (the bar when it is none).
    void SetFolder(BookmarkStore::Id folder);

    // The folders made here removed again, those still empty.
    void reject() override;

private:
    // A new folder in the one chosen, at its end, then chosen.
    void NewFolder();
    // After the bookmarks changed: all open, the folder chosen again.
    void Restore();

    BookmarkStore& store_;
    IBookmarkPrompts& prompts_;
    BookmarkTreeModel* model_ = nullptr;
    QSortFilterProxyModel* folders_ = nullptr;  // the folders, their names only
    QTreeView* tree_ = nullptr;
    BookmarkStore::Id current_ = BookmarkStore::kBar;
    QList<BookmarkStore::Id> made_;  // the folders made here, in order
};

}  // namespace tsuzuku
