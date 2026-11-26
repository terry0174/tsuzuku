#pragma once

#include <QFrame>
#include <QRegion>

#include "library/BookmarkStore.h"

class QComboBox;
class QLineEdit;

namespace tsuzuku {

class IBookmarkPrompts;

// The bubble below the star of the location field (docs/milestones/
// M18-bookmarks.md, 圖 1): the name and the folder of a bookmark, which can be
// changed, and Remove. Shown when a location was just bookmarked ("Bookmark
// Added"), or to edit its bookmark ("Edit Bookmark"). A popup: Done, Enter
// and a click elsewhere close it and apply the name and the folder (the
// folder is then where the next bookmark goes); Esc closes it leaving the
// bookmark as it was. Deleted once closed. Named "bookmarkBubble", its parts
// "bookmarkTitle", "bookmarkName", "bookmarkFolder", "bookmarkRemove" and
// "bookmarkDone".
//
// The folders, as Chrome's (M18-04): the one it is in and those chosen last,
// by their names (where they are in the tooltip), then the bookmarks bar,
// then "Choose Another Folder…", which closes it with the name applied and
// asks for the folder in a dialog (IBookmarkPrompts::AskFolder).
class BookmarkBubble : public QFrame {
    Q_OBJECT

public:
    // added: the bookmark was just made; otherwise it is edited.
    BookmarkBubble(BookmarkStore& store, IBookmarkPrompts& prompts, BookmarkStore::Id id,
                   bool added, QWidget* parent = nullptr);

    // Shows it with its corner at point (global): the top right below the
    // star, at the right end of the location field; the top left below a
    // button of the bookmarks bar or at the mouse. Kept on the screen of
    // point (the window's when it is on none).
    void ShowAt(const QPoint& point, Qt::Corner corner = Qt::TopRightCorner);
    // A click in area (global) closes it and is not passed on to what is
    // there, as Qt does on Windows: the star that opened it (it would open
    // again, as Chrome's does not), the bookmarks bar (its buttons may move
    // as the bubble's changes are applied, and another be clicked).
    void SetNoReplayArea(const QRegion& area) { no_replay_ = area; }
    // Remove takes away every bookmark of its location (M18-12: opened by
    // the star, which stands for the location, as Chrome's), not this one
    // only (opened for it: the bookmarks bar's Edit…).
    void SetRemoveAllOfTheLocation(bool all) { remove_all_ = all; }

protected:
    // The wheel over the folders: not taken (they change by their list or
    // the keys).
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    // The folders to choose from, the one it is in chosen.
    void FillFolders();
    // Where folder is, from the bar down: "Bookmarks Bar › 連載中 › 番外篇".
    QString PathOf(BookmarkStore::Id folder) const;
    // "Choose Another Folder…": closes, the name applied and the folder left
    // as it is (as Chrome's), then asks for the folder.
    void ChooseAnotherFolder();
    // The name (unless left empty) and the folder, once.
    void Apply();

    BookmarkStore& store_;
    IBookmarkPrompts& prompts_;
    BookmarkStore::Id id_;
    QLineEdit* name_ = nullptr;
    QComboBox* folder_ = nullptr;
    int current_ = 0;          // the item of the folder it is in
    int choose_ = -1;          // the item "Choose Another Folder…"
    bool done_ = false;        // applied, cancelled or removed: nothing more to do
    bool remove_all_ = false;  // SetRemoveAllOfTheLocation()
    QRegion no_replay_;
};

}  // namespace tsuzuku
