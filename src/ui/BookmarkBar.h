#pragma once

#include <QEvent>
#include <QFileIconProvider>
#include <QHash>
#include <QIcon>
#include <QList>
#include <QPixmap>
#include <QPointF>
#include <QPointer>
#include <QRect>
#include <QWidget>

#include <memory>
#include <optional>

#include "library/BookmarkStore.h"
#include "ui/DropTarget.h"

class QAction;
class QLabel;
class QMenu;
class QMimeData;
class QMouseEvent;
class QTimer;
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
// pressed; a moment there opens its menu, to go further in: M18-11; » too).
// A button opens when let go, so that it can be dragged (a folder's menu
// too). In the menus FillMenu() filled likewise (M18-02): an item dragged
// goes between the items (a line shows where), or into a folder dropped on
// the middle of its item (chosen, its menu open to go further in); the
// menus close once a drag from or through them is over.
//
// These drags are the program's own, not the system's: on Windows the
// system's crashed (M18-09) and stopped (M18-10) with the menus open. While
// one goes on, the mouse and the keys go to the bar first (an event filter
// of the application); Esc cancels it. Over another widget that takes
// drops (the bookmark manager's list), drag events with the bookmarks' data
// are sent to it. Items dragged from the bookmark manager (the system's
// drag) are dropped on the bar and in the menus as well. The image of the
// item dragged is over the mouse, the mouse in its middle a little low
// (M18.3-01), drawn in the bar's window: no window of its own, which
// Wayland would not let follow the mouse (M19-03). The menus open below the
// bar, over the window: over the bar and the menus it is hidden, out of
// the window too. The cursor says what the drag would do there
// (DropAnswer): forbidden only where something cannot take it (M18.3-02).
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

    // The items into menu, those of folder from its row first_row on (»:
    // the bar's that do not fit): bookmarks to open (OpenRequested()),
    // folders as submenus (filled now: an empty submenu would not open);
    // "(Empty)" for none. A folder's menu, », and the Bookmarks menu of the
    // window (its own actions before them). Its items can be dragged, and
    // dropped there (M18-02).
    void FillMenu(QMenu* menu, BookmarkStore::Id folder, const QList<BookmarkStore::Item>& items,
                  int first_row = 0);

    // The window's actions at the end of the context menus (the bookmark
    // manager, showing the bar).
    void SetMenuActions(const QList<QAction*>& actions) { menu_actions_ = actions; }

    // A bookmark to add, dragged from elsewhere (M18.3: the thumbnails'
    // items).
    struct NewBookmark {
        QString name;
        VfsPath location;
        std::optional<BookmarkStore::Page> page;
    };
    // Starts a drag of new bookmarks, as the bar's own drags go (M18.3: from
    // the thumbnails, the left button held there): image over the mouse at
    // global. Let go on the bar or in its menus, adds are added there in
    // order (those bookmarked already too, as Chrome's); none to add, they
    // take nothing. Over another widget that takes drops, payload is sent
    // to it (the thumbnails' folders, which move the items there).
    void StartAddDrag(const QList<NewBookmark>& adds, std::unique_ptr<QMimeData> payload,
                      const QPixmap& image, const QPoint& global);
    // A place where its drags are let go too, asked while one is over it
    // (M18.3: the thumbnails' folders); ahead of the widgets taking drops.
    void AddDropTarget(IDropTarget* target);

    // For the tests: a drag as on Wayland (true) or not (false); none: as
    // the platform is (M19).
    static void SetWaylandForTesting(std::optional<bool> wayland);

signals:
    // Bookmark id was chosen: on the bar, in a folder's menu or in ».
    void OpenRequested(BookmarkStore::Id id);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    // The buttons' mouse (a click, or a drag); in a menu FillMenu() filled,
    // the context menu of an item, dragging an item, and drops. While a
    // drag of the bar's goes on, the mouse and the keys of the application.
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

    // Where items dropped at a point of a menu FillMenu() filled go.
    struct MenuDropTarget {
        BookmarkStore::Id folder = BookmarkStore::kBar;
        int row = -1;             // before the folder's item at row; -1: its end
        QAction* into = nullptr;  // the folder's item they go into
        QRect line;               // where the line shows, if not into one
    };
    // Into a folder's item dropped on its middle half, else before the item
    // there (after it on its lower half); before the first item when above
    // it (the window's own actions). None for a menu not filled there.
    static std::optional<MenuDropTarget> MenuDropTargetAt(const QMenu* menu, const QPoint& pos);
    // Not into one of ids, nor into a folder in one.
    bool CanDropInto(const QList<BookmarkStore::Id>& ids, BookmarkStore::Id folder) const;
    // Shows in menu where a drop goes: a line between the items, or the
    // folder's item chosen and its menu open (a folder's menu opened before
    // closes); for none, the line hidden only.
    static void ShowMenuDropTarget(QMenu* menu, const std::optional<MenuDropTarget>& target);
    // Items dragged over menu, or dropped (the system's drag, from the
    // bookmark manager); always taken.
    bool OnMenuDrag(QMenu* menu, QEvent* event);
    // The left button on an item of menu: a drag once moved far enough,
    // else what the menu does. True when the event is taken.
    bool OnMenuMouse(QMenu* menu, QMouseEvent* event);

    // A drag of the bar's (a button, or an item of a menu FillMenu() filled),
    // or of new bookmarks (StartAddDrag()).
    struct Drag {
        QList<BookmarkStore::Id> ids;
        QList<NewBookmark> adds;                      // to add, when not ids
        std::unique_ptr<QMimeData> data;              // as other widgets take them
        QPointer<QMenu> menu;                         // the menu it is over
        QPointer<QWidget> other;                      // another widget taking drops it is over
        bool other_entered = false;                   // which takes such drops (DragEnter)
        bool other_takes = false;                     // and would take it there (DragMove)
        IDropTarget* target = nullptr;                // a place of AddDropTarget() it is over
        QPointer<QWidget> target_area;                // its area, while there
        DropAnswer target_answer = DropAnswer::None;  // what it would do there
        QPointer<QToolButton> opening;                // a button whose menu opens in a moment
        QPointer<QToolButton> opened;                 // the button whose menu it opened
        bool grabbed = false;                         // the mouse grabbed by the bar
    };
    // Starts a drag of ids, image over the mouse; global: where it is.
    void StartDrag(const QList<BookmarkStore::Id>& ids, const QPixmap& image, const QPoint& global);
    // Starts drag, as StartDrag() does.
    void BeginDrag(std::unique_ptr<Drag> drag, const QPixmap& image, const QPoint& global);
    // Whether the drag goes into folder: the bar's own not into themselves
    // (CanDropInto()), new bookmarks anywhere (but none).
    bool DragGoesInto(BookmarkStore::Id folder) const;
    // What the drag would do going into folder (the bar's, a menu's): taken
    // where it goes; one of the bookmarks dragged (a folder over itself) is
    // nothing for it, as the empty space; else refused (a folder into one in
    // it, or nothing to add).
    DropAnswer DragAnswerFor(BookmarkStore::Id folder) const;
    // The mouse at global: where a drop would go, shown.
    void MoveDrag(const QPoint& global);
    // Let go at global: dropped where it is, the menus closed.
    void DropDrag(const QPoint& global);
    // What it showed hidden; the mouse and the keys as before.
    void EndDrag();
    // An event of the application while a drag goes on; true when taken.
    // The mouse and the keys are taken as they reach a widget, not before
    // in its window.
    bool OnDragEvent(QObject* watched, QEvent* event);
    // The drag's image where the mouse is, at global: in the bar's window,
    // but not over the bar or a menu (over_bar_or_menu), nor out of the
    // window (M19-03).
    void PlaceDragImage(const QPoint& global, bool over_bar_or_menu);
    // The open menu filled here at global: the last opened when they
    // overlap (the menus open are a chain).
    static QMenu* OpenMenuAt(const QPoint& global);
    // The widget at global. On Wayland the bar's window only (OnWayland():
    // where the windows are is not known, and the mouse stays with the
    // window pressed on until let go).
    QWidget* WidgetAt(const QPoint& global) const;
    // Another widget at global that takes drops, as the bookmark manager's
    // list; not the bar or a menu. The drag's image, over the mouse, is not
    // looked at.
    QWidget* OtherAt(const QPoint& global) const;
    // The place of AddDropTarget() under global; none when another widget
    // (a window over it) is.
    IDropTarget* TargetAt(const QPoint& global) const;
    // A drag event of the drag's data sent to the other widget at global;
    // whether it takes it.
    bool SendDragEvent(QWidget* other, QEvent::Type type, const QPoint& global);
    // The menu the drag opened over its button, closed.
    void CloseOpenedMenu();
    // A moment over a folder's button (or »): its menu opens.
    void OpenMenuOfButton();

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
    QPointer<QToolButton> pressed_;  // pressed with the left button, not dragged yet
    QPointF press_pos_;              // where, in it
    QPointer<QMenu> menu_pressed_;   // a menu's item pressed so, not dragged yet
    QPointer<QAction> menu_press_item_;
    QPointF menu_press_pos_;           // where, in the menu
    std::unique_ptr<Drag> drag_;       // the drag going on, if any
    QList<IDropTarget*> targets_;      // AddDropTarget()'s
    QTimer* open_timer_ = nullptr;     // a folder's menu opening (Drag::opening)
    QPointer<QLabel> drag_image_;      // the item dragged, in the bar's window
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
