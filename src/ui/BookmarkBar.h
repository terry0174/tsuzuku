#pragma once

#include <QFileIconProvider>
#include <QHash>
#include <QIcon>
#include <QList>
#include <QWidget>

#include "library/BookmarkStore.h"

class QLabel;
class QMenu;
class QToolButton;

namespace tsuzuku {

// The bookmarks bar (docs/milestones/M18-bookmarks.md, 圖 2): below the
// toolbar, the items at the top of the bookmarks left to right, each a flat
// button. A bookmark opens (OpenRequested()); a folder drops its menu down,
// its folders as submenus. What does not fit is in the menu of the » button
// at the right end. Without bookmarks it says how to add one. It follows the
// store. Named "bookmarkBar", its buttons "bookmarkButton" and
// "bookmarkMoreButton", the hint "bookmarkHint".
class BookmarkBar : public QWidget {
    Q_OBJECT

public:
    explicit BookmarkBar(BookmarkStore& store, QWidget* parent = nullptr);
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

signals:
    // Bookmark id was chosen: on the bar, in a folder's menu or in ».
    void OpenRequested(BookmarkStore::Id id);

protected:
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    // The buttons again, from the store.
    void Rebuild();
    // Which buttons fit; the others go in ».
    void LayOut();
    QToolButton* MakeButton(const BookmarkStore::Item& item);

    BookmarkStore& store_;
    QList<QToolButton*> buttons_;      // an item of the bar each, in order
    QList<BookmarkStore::Id> hidden_;  // the items in » (what did not fit)
    QToolButton* more_ = nullptr;
    QLabel* hint_ = nullptr;
    QIcon folder_icon_;
    QIcon page_icon_;
    // The system's icons are drawn by the provider that gave them: kept as
    // long as the buttons (one made for an icon and dropped at once made
    // the program crash when it ended).
    QFileIconProvider icon_provider_;
    mutable QHash<QString, QIcon> system_icons_;  // by "folder" or extension
};

}  // namespace tsuzuku
