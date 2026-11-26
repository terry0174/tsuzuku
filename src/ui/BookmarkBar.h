#pragma once

#include <QFileIconProvider>
#include <QHash>
#include <QIcon>
#include <QList>
#include <QPointF>
#include <QPointer>
#include <QWidget>

#include <optional>

#include "library/BookmarkStore.h"

class QAction;
class QLabel;
class QMenu;
class QMouseEvent;
class QToolButton;

namespace tsuzuku {

class IBookmarkPrompts;

// The bookmarks bar (docs/milestones/M18-bookmarks.md, 圖 2): below the
// toolbar, the items at the top of the bookmarks left to right, each a flat
// button. A bookmark opens (OpenRequested()); a folder drops its menu down,
// its folders as submenus. What does not fit is in the menu of the » button
// at the right end. Without bookmarks it says how to add one. It follows the
// store. Named "bookmarkBar", its buttons "bookmarkButton" and
// "bookmarkMoreButton", the hint "bookmarkHint".
//
// Right-clicked, as in Chrome (書籤列): an item's button, or an item in the
// menus, has its context menu (open, edit or rename, delete, a new folder);
// elsewhere the bar's (a new folder). Named "bookmarkBarMenu".
//
// A button dragged goes where it is dropped: between the buttons (a line
// shows where), or into a folder dropped on the middle of its button (shown
// pressed). Items dragged from the bookmark manager too. A button opens when
// let go, so that it can be dragged (a folder's menu too).
class BookmarkBar : public QWidget {
    Q_OBJECT

public:
    BookmarkBar(BookmarkStore& store, IBookmarkPrompts& prompts, QWidget* parent = nullptr);
    // The buttons go first: their icons may be the provider's.
    ~BookmarkBar() override;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

    // The icon of an item: a folder's own outline; a bookmark of a folder or
    // an archive, the system's icon for it (as the thumbnails have); a page,
    // the image icon.
    QIcon IconOf(const BookmarkStore::Item& item) const;

    // The items into menu: bookmarks to open (OpenRequested()), folders as
    // submenus (filled now: an empty submenu would not open); "(Empty)"
    // for none. A folder's menu, », and the Bookmarks menu of the window.
    void FillMenu(QMenu* menu, const QList<BookmarkStore::Item>& items);

    // The window's actions at the end of the context menus (the bookmark
    // manager, showing the bar).
    void SetMenuActions(const QList<QAction*>& actions) { menu_actions_ = actions; }

signals:
    // Bookmark id was chosen: on the bar, in a folder's menu or in ».
    void OpenRequested(BookmarkStore::Id id);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    // The buttons' mouse (a click, or a drag); the context menu of an item in
    // a menu FillMenu() filled.
    bool eventFilter(QObject* watched, QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    // Where items dropped at a point go.
    struct DropTarget {
        BookmarkStore::Id folder = BookmarkStore::kBar;
        int row = -1;                 // before the bar's item at row; -1: the folder's end
        QToolButton* into = nullptr;  // the button of the folder they go into
        int line_x = -1;              // the line between the buttons, if not into one
    };
    // Into a folder's button dropped on its middle half, else between the
    // buttons shown (before those in »).
    DropTarget DropTargetAt(const QPoint& pos) const;
    // Not a folder into itself.
    static bool CanDrop(const QList<BookmarkStore::Id>& ids, const DropTarget& target);
    // Shows where a drop goes; nothing for none.
    void ShowDropTarget(const std::optional<DropTarget>& target);
    // The left button on a button: a drag once moved far enough, else a
    // click when let go on it. True when the event is taken.
    bool OnButtonMouse(QToolButton* button, QMouseEvent* event);
    void StartDrag(QToolButton* button);

    // The buttons again, from the store.
    void Rebuild();
    // Which buttons fit; the others go in ».
    void LayOut();
    QToolButton* MakeButton(const BookmarkStore::Item& item);
    // The context menu at global_pos of item id, or the bar's without one.
    // Opened in a menu (in_menu): the menus open are closed when it is used,
    // as what they list may change.
    void ShowContextMenu(std::optional<BookmarkStore::Id> id, const QPoint& global_pos,
                         bool in_menu);
    // The bubble of bookmark id with its top left at at (a menu's item, at
    // the mouse); without it, below its button.
    void EditBookmark(BookmarkStore::Id id, std::optional<QPoint> at);
    void RenameFolder(BookmarkStore::Id id);
    // A new folder: in folder on, at its end; after bookmark on, beside it;
    // at the end of the bar without one.
    void NewFolder(std::optional<BookmarkStore::Id> on);
    // The button of item id shown on the bar; null when there is none.
    QToolButton* ShownButtonOf(BookmarkStore::Id id) const;

    BookmarkStore& store_;
    IBookmarkPrompts& prompts_;
    QList<QAction*> menu_actions_;
    QList<QToolButton*> buttons_;      // an item of the bar each, in order
    QList<BookmarkStore::Id> hidden_;  // the items in » (what did not fit)
    QToolButton* more_ = nullptr;
    QLabel* hint_ = nullptr;
    QPointer<QToolButton> pressed_;    // pressed with the left button, not dragged yet
    QPointF press_pos_;                // where, in it
    int drop_line_x_ = -1;             // the line of a drop between buttons; -1: none
    QPointer<QToolButton> drop_into_;  // the folder's button a drop goes into
    QIcon folder_icon_;
    QIcon page_icon_;
    // The system's icons are drawn by the provider that gave them: kept as
    // long as the buttons (one made for an icon and dropped at once made
    // the program crash when it ended).
    QFileIconProvider icon_provider_;
    mutable QHash<QString, QIcon> system_icons_;  // by "folder" or extension
};

}  // namespace tsuzuku
