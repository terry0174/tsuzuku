#pragma once

#include <QDialog>
#include <QSet>

#include "library/BookmarkStore.h"
#include "ui/BookmarkTreeModel.h"

class QAction;
class QPushButton;
class QTreeView;

namespace tsuzuku {

class IBookmarkPrompts;

// The bookmark manager (docs/milestones/M18-bookmarks.md, 圖 4): every
// bookmark and folder as a tree, to organize them where the bookmarks bar
// has no room: new folders, renaming (F2), deleting, dragging to move; a
// bookmark opened with a double click or Enter. Importing and exporting
// them (M18-07): Tsuzuku's own file, as bookmarks.json. Not modal: the
// window can be used while it is open.
class BookmarkManagerDialog : public QDialog {
    Q_OBJECT

public:
    BookmarkManagerDialog(BookmarkStore& store, IBookmarkPrompts& prompts,
                          BookmarkTreeModel::IconOf icon_of, QWidget* parent = nullptr);

    // The item chosen; the bar when it is chosen or nothing is.
    BookmarkStore::Id GetCurrent() const { return current_; }
    // Chooses id (the bar when there is none), its folders opened; scrolled
    // to it unless not scroll.
    void SetCurrent(BookmarkStore::Id id, bool scroll = true);

signals:
    // Bookmark id was opened (a double click, Enter, Open).
    void OpenRequested(BookmarkStore::Id id);

protected:
    // Enter on the tree: the bookmark opened, a folder opened or closed, on
    // every system (on macOS a view would edit the name: F2 does that).
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    // A new folder: in the folder chosen at its end, or after the bookmark
    // chosen.
    void NewFolder();
    // The name of the item chosen edited where it is.
    void RenameCurrent();
    // The item chosen deleted, a folder with what is in it (asked first);
    // the row after it chosen next.
    void DeleteCurrent();
    void OpenCurrent();
    // The bookmarks of a file chosen, added at the end of a folder chosen
    // (the bar at first); the first of them chosen, the user told how many.
    void Import();
    // Every bookmark written to a file chosen.
    void Export();
    void UpdateActions();
    // After a reset: the folders open again, the item chosen again.
    void Restore();
    void ShowContextMenu(const QPoint& pos);

    BookmarkStore& store_;
    IBookmarkPrompts& prompts_;
    BookmarkTreeModel* model_ = nullptr;
    QTreeView* tree_ = nullptr;
    QAction* open_ = nullptr;
    QAction* new_folder_ = nullptr;
    QAction* rename_ = nullptr;
    QAction* delete_ = nullptr;
    QAction* import_ = nullptr;
    QAction* export_ = nullptr;
    QSet<BookmarkStore::Id> expanded_;  // the folders opened, kept over resets
    BookmarkStore::Id current_ = BookmarkStore::kBar;
    int scrolled_to_ = 0;  // where it was scrolled to before the reset
};

}  // namespace tsuzuku
