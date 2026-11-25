#pragma once

#include <QFrame>
#include <QRegion>

#include "library/BookmarkStore.h"

class QComboBox;
class QLineEdit;

namespace tsuzuku {

// The bubble below the star of the location field (docs/milestones/
// M18-bookmarks.md, 圖 1): the name and the folder of a bookmark, which can be
// changed, and Remove. Shown when a location was just bookmarked ("Bookmark
// Added"), or to edit its bookmark ("Edit Bookmark"). A popup: Done, Enter
// and a click elsewhere close it and apply the name and the folder (the
// folder is then where the next bookmark goes); Esc closes it leaving the
// bookmark as it was. Deleted once closed. Named "bookmarkBubble", its parts
// "bookmarkTitle", "bookmarkName", "bookmarkFolder", "bookmarkRemove" and
// "bookmarkDone".
class BookmarkBubble : public QFrame {
    Q_OBJECT

public:
    // added: the bookmark was just made; otherwise it is edited.
    BookmarkBubble(BookmarkStore& store, BookmarkStore::Id id, bool added,
                   QWidget* parent = nullptr);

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

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    // The name (unless left empty) and the folder, once.
    void Apply();

    BookmarkStore& store_;
    BookmarkStore::Id id_;
    QLineEdit* name_ = nullptr;
    QComboBox* folder_ = nullptr;
    bool done_ = false;  // applied, cancelled or removed: nothing more to do
    QRegion no_replay_;
};

}  // namespace tsuzuku
