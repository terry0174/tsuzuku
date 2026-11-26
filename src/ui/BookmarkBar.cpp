#include "ui/BookmarkBar.h"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDir>
#include <QDrag>
#include <QDropEvent>
#include <QEvent>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFontMetrics>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QStyleOptionToolButton>
#include <QTimer>
#include <QToolButton>

#include <algorithm>
#include <functional>

#include "ui/BookmarkBubble.h"
#include "ui/BookmarkPrompts.h"
#include "ui/BookmarkTreeModel.h"
#include "ui/Icons.h"
#include "vfs/VfsNode.h"

namespace tsuzuku {

namespace {

// A button's name at most this wide, in average characters; longer ones end
// in "…" (the tooltip has the whole name).
constexpr int kMaxNameChars = 20;
// Between the buttons, and at the ends of the bar.
constexpr int kSpacing = 2;
constexpr int kMargin = 4;

// An item's tooltip: its whole name, and where a bookmark leads.
QString TipOf(const BookmarkStore::Item& item)
{
    return item.folder ? item.name : item.name + u'\n' + BookmarkTreeModel::WhereOf(item);
}

// The name as a button or menu shows it: '&' is not an accelerator.
QString Escaped(QString name)
{
    return name.replace(u'&', QStringLiteral("&&"));
}

// The properties of a menu FillMenu() filled: the folder whose items it
// lists, and the row of the first (», the bar's that do not fit).
constexpr char kMenuFolder[] = "bookmarkFolder";
constexpr char kMenuFirstRow[] = "bookmarkFirstRow";
// The name of the line in a menu where a drop goes.
const QString kDropLine = QStringLiteral("bookmarkDropLine");

// Where a drop in a menu goes (M18-02), over its items: a line between
// them, as the bar's between the buttons; or a frame around a folder's
// item that cannot open while the drag goes on (M18-09).
class DropLine : public QWidget {
public:
    explicit DropLine(QWidget* parent) : QWidget(parent)
    {
        setObjectName(kDropLine);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    void SetFrame(bool frame)
    {
        if (frame_ != frame) {
            frame_ = frame;
            update();
        }
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override
    {
        QPainter painter(this);
        const QColor color = palette().color(QPalette::Highlight);
        if (!frame_) {
            painter.fillRect(rect(), color);
            return;
        }
        painter.setPen(QPen(color, 2));
        painter.drawRect(QRectF(rect()).adjusted(1, 1, -1, -1));
    }

private:
    bool frame_ = false;
};

// » (M18-05): one icon, as large as the buttons'. Its menu opens as a
// button's (on Windows a right click in a menu opened by no widget is a
// click; a press on the button closes the menu only; the button is let up
// as the menu closes), without the arrow styles draw on a button with a
// menu.
class MoreButton : public QToolButton {
public:
    using QToolButton::QToolButton;

protected:
    void initStyleOption(QStyleOptionToolButton* option) const override
    {
        QToolButton::initStyleOption(option);
        option->features &= ~QStyleOptionToolButton::HasMenu;
    }
};

// The menus open (a folder's, », the window's Bookmarks menu), closed.
void ClosePopups()
{
    // At most a few: a popup that would not close is not waited for.
    for (int i = 0; i < 16; ++i) {
        QWidget* popup = QApplication::activePopupWidget();
        if (popup == nullptr) {
            return;
        }
        popup->close();
    }
}

}  // namespace

BookmarkBar::BookmarkBar(BookmarkStore& store, IBookmarkPrompts& prompts, QWidget* parent)
    : QWidget(parent),
      store_(store),
      prompts_(prompts),
      folder_icon_(ThemedIcon(QStringLiteral("folder"))),
      page_icon_(ThemedIcon(QStringLiteral("image")))
{
    setObjectName(QStringLiteral("bookmarkBar"));
    more_ = new MoreButton(this);
    more_->setObjectName(QStringLiteral("bookmarkMoreButton"));
    more_->setIcon(ThemedIcon(QStringLiteral("chevrons-right")));
    more_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    more_->setToolTip(tr("More Bookmarks"));
    more_->setAutoRaise(true);
    more_->setFocusPolicy(Qt::NoFocus);  // as the buttons
    more_->setPopupMode(QToolButton::InstantPopup);
    auto* more_menu = new QMenu(more_);
    more_menu->setObjectName(QStringLiteral("bookmarkMoreMenu"));
    more_menu->setToolTipsVisible(true);
    more_->setMenu(more_menu);
    connect(more_menu, &QMenu::aboutToShow, this, [this, more_menu] {
        more_menu->clear();
        QList<BookmarkStore::Item> items;
        for (const BookmarkStore::Id id : std::as_const(hidden_)) {
            if (const BookmarkStore::Item* item = store_.Find(id)) {
                items.append(*item);
            }
        }
        // After those shown (LayOut()).
        FillMenu(more_menu, BookmarkStore::kBar, items, int(buttons_.size() - hidden_.size()));
    });
    more_->hide();

    hint_ = new QLabel(this);
    hint_->setObjectName(QStringLiteral("bookmarkHint"));
    hint_->setText(tr("Bookmark the location with the star at the end of the location field"));
    hint_->hide();

    setAcceptDrops(true);  // the buttons dragged, the manager's items
    connect(&store_, &BookmarkStore::Changed, this, &BookmarkBar::Rebuild);
    Rebuild();
}

BookmarkBar::~BookmarkBar()
{
    // Also those dropped by Rebuild() and not deleted yet.
    qDeleteAll(findChildren<QToolButton*>(Qt::FindDirectChildrenOnly));
}

QSize BookmarkBar::sizeHint() const
{
    // As high as a button with an icon and a line of text, whether there
    // are buttons or not.
    QToolButton probe;
    probe.setFont(font());
    probe.setAutoRaise(true);
    probe.setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    const int side = ToolBarIconSide(font());
    probe.setIconSize(QSize(side, side));
    probe.setIcon(folder_icon_);
    probe.setText(QStringLiteral("Ag"));
    const int height = std::max(probe.sizeHint().height(), hint_->sizeHint().height());
    return {2 * kMargin + more_->sizeHint().width(), height};
}

QSize BookmarkBar::minimumSizeHint() const
{
    return sizeHint();
}

QIcon BookmarkBar::IconOf(const BookmarkStore::Item& item) const
{
    if (item.folder) {
        return folder_icon_;
    }
    if (item.page) {
        return page_icon_;
    }
    // An archive itself, or a folder (also one in an archive): the system's
    // icon, by type through a name that does not exist, as the thumbnails'
    // (ThumbnailModel): a real file may have marks added by other tools.
    const bool archive = item.location.inner.isEmpty() &&
                         KindFromFileName(item.location.GetName()) == NodeKind::Archive;
    const QString suffix = QFileInfo(item.location.host).suffix().toLower();
    const QString key = archive ? suffix : QStringLiteral("/folder");
    if (const auto cached = system_icons_.constFind(key); cached != system_icons_.cend()) {
        return *cached;
    }
    const QFileIconProvider& provider = icon_provider_;
    QIcon icon = archive ? provider.icon(QFileInfo(QDir::temp().filePath(
                               QStringLiteral("tsuzuku-file-type.") + suffix)))
                         : provider.icon(QAbstractFileIconProvider::Folder);
    if (icon.isNull()) {
        icon = provider.icon(QAbstractFileIconProvider::File);
    }
    system_icons_.insert(key, icon);
    return icon;
}

void BookmarkBar::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    LayOut();
}

void BookmarkBar::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    // The buttons' sizes and the names cut follow the font (ui.font_size).
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
        Rebuild();
        updateGeometry();
    }
}

void BookmarkBar::Rebuild()
{
    // Later: a button whose menu is open may be what changed the store.
    for (QToolButton* button : std::as_const(buttons_)) {
        button->hide();
        button->deleteLater();
    }
    buttons_.clear();
    const int side = ToolBarIconSide(font());
    more_->setIconSize(QSize(side, side));  // as the buttons' (the font may change)
    for (const BookmarkStore::Item& item : store_.GetBar().children) {
        buttons_.append(MakeButton(item));
    }
    LayOut();
}

void BookmarkBar::LayOut()
{
    hidden_.clear();
    hint_->setVisible(buttons_.isEmpty());
    if (buttons_.isEmpty()) {
        more_->hide();
        hint_->setGeometry(kMargin, 0, std::max(0, width() - 2 * kMargin), height());
        return;
    }
    int needed = kMargin;
    for (const QToolButton* button : std::as_const(buttons_)) {
        needed += button->sizeHint().width() + kSpacing;
    }
    needed += kMargin - kSpacing;
    // Not all fit: » at the right end takes room from them.
    const bool overflow = needed > width();
    const QSize more = more_->sizeHint();
    const int room = overflow ? width() - kMargin - more.width() - kSpacing : width() - kMargin;
    int x = kMargin;
    bool full = false;
    for (QToolButton* button : std::as_const(buttons_)) {
        const QSize size = button->sizeHint();
        if (!full && x + size.width() <= room) {
            button->setGeometry(x, (height() - size.height()) / 2, size.width(), size.height());
            button->show();
            x += size.width() + kSpacing;
            continue;
        }
        full = true;
        button->hide();
        hidden_.append(button->property("bookmarkId").value<BookmarkStore::Id>());
    }
    more_->setVisible(overflow);
    if (overflow) {
        more_->setGeometry(width() - kMargin - more.width(), (height() - more.height()) / 2,
                           more.width(), more.height());
    }
}

QToolButton* BookmarkBar::MakeButton(const BookmarkStore::Item& item)
{
    auto* button = new QToolButton(this);
    button->setObjectName(QStringLiteral("bookmarkButton"));
    button->setAutoRaise(true);
    // The keys stay with the view, as with the toolbar's buttons (Tab would
    // take them here); the Bookmarks menu has the bookmarks for the keys.
    button->setFocusPolicy(Qt::NoFocus);
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    const int side = ToolBarIconSide(font());
    button->setIconSize(QSize(side, side));
    button->setIcon(IconOf(item));
    const QFontMetrics metrics(button->font());
    button->setText(Escaped(
        metrics.elidedText(item.name, Qt::ElideRight, metrics.averageCharWidth() * kMaxNameChars)));
    button->setToolTip(TipOf(item));
    button->setProperty("bookmarkId", QVariant::fromValue(item.id));
    button->installEventFilter(this);  // OnButtonMouse(): a click or a drag
    const BookmarkStore::Id id = item.id;
    if (item.folder) {
        // Its menu as it is when opened (by OnButtonMouse()).
        button->setPopupMode(QToolButton::InstantPopup);
        auto* menu = new QMenu(button);
        menu->setToolTipsVisible(true);
        connect(menu, &QMenu::aboutToShow, this, [this, menu, id] {
            menu->clear();
            if (const BookmarkStore::Item* folder = store_.Find(id)) {
                FillMenu(menu, id, folder->children);
            }
        });
        button->setMenu(menu);
    } else {
        // A click not by the mouse (accessibility tools); the mouse's is
        // OnButtonMouse()'s.
        connect(button, &QToolButton::clicked, this, [this, id] { emit OpenRequested(id); });
    }
    return button;
}

void BookmarkBar::FillMenu(QMenu* menu, BookmarkStore::Id folder,
                           const QList<BookmarkStore::Item>& items, int first_row)
{
    // The folders' submenus of the last time: QMenu::clear() leaves them, as
    // their actions are theirs (one more of each each time it opens).
    qDeleteAll(menu->findChildren<QMenu*>(QStringLiteral("bookmarkFolderMenu"),
                                          Qt::FindDirectChildrenOnly));
    // The context menus of its items, dragging them, drops (once).
    menu->installEventFilter(this);
    menu->setProperty(kMenuFolder, QVariant::fromValue(folder));
    menu->setProperty(kMenuFirstRow, first_row);
    menu->setAcceptDrops(true);
    if (items.isEmpty()) {
        menu->addAction(tr("(Empty)"))->setEnabled(false);
        return;
    }
    for (const BookmarkStore::Item& item : items) {
        if (item.folder) {
            // Filled now: an empty submenu would not open.
            QMenu* submenu = menu->addMenu(IconOf(item), Escaped(item.name));
            submenu->setObjectName(QStringLiteral("bookmarkFolderMenu"));
            submenu->setToolTipsVisible(true);
            submenu->menuAction()->setProperty("bookmarkId", QVariant::fromValue(item.id));
            FillMenu(submenu, item.id, item.children);
            continue;
        }
        QAction* action = menu->addAction(IconOf(item), Escaped(item.name));
        action->setToolTip(TipOf(item));
        action->setProperty("bookmarkId", QVariant::fromValue(item.id));
        const BookmarkStore::Id id = item.id;
        connect(action, &QAction::triggered, this, [this, id] { emit OpenRequested(id); });
    }
}

void BookmarkBar::contextMenuEvent(QContextMenuEvent* event)
{
    // On an item's button: its menu; elsewhere (between them, », the hint):
    // the bar's.
    std::optional<BookmarkStore::Id> id;
    auto* button = qobject_cast<QToolButton*>(childAt(event->pos()));
    if (button != nullptr && buttons_.contains(button)) {
        id = button->property("bookmarkId").value<BookmarkStore::Id>();
    }
    ShowContextMenu(id, event->globalPos(), false);
    event->accept();
}

bool BookmarkBar::eventFilter(QObject* watched, QEvent* event)
{
    switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseMove:
        case QEvent::MouseButtonRelease:
            if (auto* button = qobject_cast<QToolButton*>(watched);
                button != nullptr && buttons_.contains(button)) {
                return OnButtonMouse(button, static_cast<QMouseEvent*>(event));
            }
            break;
        default:
            break;
    }
    // A menu filled here: dragging its items, drops (M18-02).
    if (auto* menu = qobject_cast<QMenu*>(watched);
        menu != nullptr && menu->property(kMenuFolder).isValid()) {
        switch (event->type()) {
            case QEvent::MouseButtonPress:
            case QEvent::MouseMove:
            case QEvent::MouseButtonRelease:
                if (OnMenuMouse(menu, static_cast<QMouseEvent*>(event))) {
                    return true;
                }
                break;
            case QEvent::DragEnter:
            case QEvent::DragMove:
            case QEvent::DragLeave:
            case QEvent::Drop:
                return OnMenuDrag(menu, event);
            case QEvent::Close:
                // Closed by Qt meanwhile (a menu's timer): not until the
                // drag ends (HoldsTheDragSource()).
                if (HoldsTheDragSource(menu)) {
                    event->ignore();
                    return true;
                }
                break;
            default:
                break;
        }
    }
    // An item of a menu filled here (not the window's own actions).
    if (event->type() == QEvent::ContextMenu) {
        if (auto* menu = qobject_cast<QMenu*>(watched)) {
            const auto* context = static_cast<const QContextMenuEvent*>(event);
            // With the menu key: the item chosen, not the one in the middle
            // of the menu, where Qt says the event is.
            const bool keys = context->reason() == QContextMenuEvent::Keyboard;
            QAction* action = keys ? menu->activeAction() : menu->actionAt(context->pos());
            // A right press on a folder opens its submenu first, which then
            // gets the event (Windows sends it on the release; M18-02): the
            // item under the mouse is in a menu it came from. Only outside
            // the submenu: its border or padding may lie over another item
            // there (as QMenu passes on the mouse).
            const bool outside = !menu->rect().contains(context->pos());
            for (auto* from = qobject_cast<QMenu*>(menu->parentWidget());
                 !keys && outside && action == nullptr && from != nullptr;
                 from = qobject_cast<QMenu*>(from->parentWidget())) {
                action = from->actionAt(from->mapFromGlobal(context->globalPos()));
            }
            const QVariant id = action != nullptr ? action->property("bookmarkId") : QVariant();
            if (id.isValid()) {
                const QPoint at = keys ? menu->mapToGlobal(menu->actionGeometry(action).center())
                                       : context->globalPos();
                ShowContextMenu(id.value<BookmarkStore::Id>(), at, true);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void BookmarkBar::ShowContextMenu(std::optional<BookmarkStore::Id> id, const QPoint& global_pos,
                                  bool in_menu)
{
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("bookmarkBarMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const auto add = [this, menu, in_menu](const QString& text, std::function<void()> act) {
        menu->addAction(text, this, [in_menu, act = std::move(act)] {
            if (in_menu) {
                ClosePopups();  // before what it does: a bubble, a prompt
            }
            act();
        });
    };
    if (const BookmarkStore::Item* item = id ? store_.Find(*id) : nullptr) {
        const BookmarkStore::Id item_id = item->id;
        if (item->folder) {
            // On the bar: its menu, once this one is gone (in a menu it opens
            // as a submenu).
            if (!in_menu) {
                add(tr("&Open"), [this, item_id] {
                    if (QToolButton* button = ShownButtonOf(item_id)) {
                        QTimer::singleShot(0, button, &QToolButton::showMenu);
                    }
                });
            }
            add(tr("&Rename…"), [this, item_id] { RenameFolder(item_id); });
        } else {
            add(tr("&Open"), [this, item_id] { emit OpenRequested(item_id); });
            // From a menu (also the window's Bookmarks menu, its buttons
            // there or not): at the mouse.
            add(tr("&Edit…"), [this, item_id, global_pos, in_menu] {
                EditBookmark(item_id, in_menu ? std::optional<QPoint>(global_pos) : std::nullopt);
            });
        }
        add(tr("&Delete"), [this, item_id] { DeleteAsked(store_, prompts_, window(), item_id); });
        menu->addSeparator();
    }
    add(tr("&New Folder…"), [this, id] { NewFolder(id); });
    if (!menu_actions_.isEmpty()) {
        menu->addSeparator();
        menu->addActions(menu_actions_);
        if (in_menu) {
            // After the window's (the bookmark manager shown, the bar hidden);
            // not after the others, which closed them first (an Edit bubble
            // is a popup too).
            connect(menu, &QMenu::triggered, this, [this](QAction* action) {
                if (menu_actions_.contains(action)) {
                    ClosePopups();
                }
            });
        }
    }
    menu->popup(global_pos);
}

void BookmarkBar::EditBookmark(BookmarkStore::Id id, std::optional<QPoint> at)
{
    const QToolButton* button = ShownButtonOf(id);
    if (store_.Find(id) == nullptr || (!at && button == nullptr)) {
        return;
    }
    auto* bubble = new BookmarkBubble(store_, prompts_, id, false, window());
    // A click on the bar closes it only: as it applies, the buttons may move.
    // Hidden (the default), the bar is not there.
    if (isVisible()) {
        bubble->SetNoReplayArea(QRegion(QRect(mapToGlobal(QPoint(0, 0)), size())));
    }
    bubble->ShowAt(at ? *at : button->mapToGlobal(QPoint(0, button->height())), Qt::TopLeftCorner);
}

void BookmarkBar::RenameFolder(BookmarkStore::Id id)
{
    const BookmarkStore::Item* folder = store_.Find(id);
    if (folder == nullptr) {
        return;
    }
    const QString initial = folder->name;  // the item is the store's while asked
    if (const std::optional<QString> name =
            prompts_.AskFolderName(window(), tr("Rename Folder"), initial)) {
        store_.Rename(id, *name);
    }
}

void BookmarkBar::NewFolder(std::optional<BookmarkStore::Id> on)
{
    const std::optional<QString> name = AskNewFolderName(prompts_, window());
    if (!name) {
        return;
    }
    BookmarkStore::Id folder = BookmarkStore::kBar;
    int position = -1;
    if (const BookmarkStore::Item* item = on ? store_.Find(*on) : nullptr; item && item->folder) {
        folder = item->id;  // in it, at its end (M18-03, as Chrome's)
    } else if (const std::optional<BookmarkStore::Id> parent =
                   item != nullptr ? store_.GetParent(item->id) : std::nullopt) {
        // After the bookmark, beside it.
        const QList<BookmarkStore::Item>& items = store_.Find(*parent)->children;
        for (int i = 0; i < items.size(); ++i) {
            if (items.at(i).id == item->id) {
                folder = *parent;
                position = i + 1;
                break;
            }
        }
    }
    store_.AddFolder(*name, folder, position);
}

QToolButton* BookmarkBar::ShownButtonOf(BookmarkStore::Id id) const
{
    for (QToolButton* button : buttons_) {
        if (!button->isHidden() &&
            button->property("bookmarkId").value<BookmarkStore::Id>() == id) {
            return button;
        }
    }
    return nullptr;
}

bool BookmarkBar::OnButtonMouse(QToolButton* button, QMouseEvent* event)
{
    switch (event->type()) {
        case QEvent::MouseButtonPress:
            if (event->button() != Qt::LeftButton) {
                return false;
            }
            pressed_ = button;
            press_pos_ = event->position();
            button->setDown(true);  // looks pressed, as it is not told
            return true;
        case QEvent::MouseButtonDblClick:
            // Its first click opened it already: not twice.
            return event->button() == Qt::LeftButton;
        case QEvent::MouseMove:
            if (pressed_ != button) {
                return false;  // hovered
            }
            if (!event->buttons().testFlag(Qt::LeftButton)) {
                pressed_ = nullptr;  // let go where it was not told
                button->setDown(false);
                return false;
            }
            if ((event->position() - press_pos_).manhattanLength() >=
                QApplication::startDragDistance()) {
                StartDrag(button);
            }
            return true;
        case QEvent::MouseButtonRelease:
            if (event->button() != Qt::LeftButton || pressed_ != button) {
                return false;
            }
            pressed_ = nullptr;
            button->setDown(false);
            // Let go on it: a click.
            if (button->rect().contains(event->position().toPoint())) {
                if (button->menu() != nullptr) {
                    button->showMenu();  // as the button would (Qt 6.12: not waiting)
                } else {
                    emit OpenRequested(button->property("bookmarkId").value<BookmarkStore::Id>());
                }
            }
            return true;
        default:
            return false;
    }
}

void BookmarkBar::StartDrag(QToolButton* button)
{
    pressed_ = nullptr;
    button->setDown(false);
    const BookmarkStore::Id id = button->property("bookmarkId").value<BookmarkStore::Id>();
    // The bar's, not the button's: dropped, the items move and the buttons
    // are made again before the drag ends.
    auto* drag = new QDrag(this);
    drag->setMimeData(BookmarkTreeModel::MimeOf({id}));
    drag->setPixmap(button->grab());
    drag->setHotSpot(press_pos_.toPoint());
    RunDrag(drag);
    ShowDropTarget(std::nullopt);
}

BookmarkBar::DropTarget BookmarkBar::DropTargetAt(const QPoint& pos) const
{
    DropTarget target;
    int shown = 0;  // the buttons shown are the first ones (LayOut())
    for (QToolButton* button : buttons_) {
        if (button->isHidden()) {
            break;
        }
        const QRect area = button->geometry();
        const int quarter = area.width() / 4;
        if (button->menu() != nullptr && pos.x() >= area.left() + quarter &&
            pos.x() <= area.right() - quarter) {
            target.folder = button->property("bookmarkId").value<BookmarkStore::Id>();
            target.into = button;
            return target;
        }
        if (pos.x() < area.center().x()) {
            target.row = shown;
            target.line_x = area.left() - kSpacing;  // in the gap before it
            return target;
        }
        ++shown;
    }
    target.row = shown;  // after the last shown, before those in »
    target.line_x = shown > 0 ? buttons_.at(shown - 1)->geometry().right() + 1 : kMargin - kSpacing;
    return target;
}

bool BookmarkBar::CanDrop(const QList<BookmarkStore::Id>& ids, const DropTarget& target)
{
    return !ids.isEmpty() && !(target.into != nullptr && ids.contains(target.folder));
}

void BookmarkBar::ShowDropTarget(const std::optional<DropTarget>& target)
{
    QToolButton* into = target ? target->into : nullptr;
    if (drop_into_ != into) {
        if (drop_into_ != nullptr) {
            drop_into_->setDown(false);
        }
        drop_into_ = into;
        if (into != nullptr) {
            into->setDown(true);
        }
    }
    const int line_x = target && target->into == nullptr ? target->line_x : -1;
    if (drop_line_x_ != line_x) {
        drop_line_x_ = line_x;
        update();
    }
}

void BookmarkBar::dragEnterEvent(QDragEnterEvent* event)
{
    // Bookmarks only (the bar's, the manager's). Taken for the whole bar:
    // where they may go is told as they move.
    const QList<BookmarkStore::Id> ids = BookmarkTreeModel::IdsOf(event->mimeData());
    if (ids.isEmpty()) {
        event->ignore();
        return;
    }
    event->setDropAction(Qt::MoveAction);
    event->accept();
    const DropTarget target = DropTargetAt(event->position().toPoint());
    ShowDropTarget(CanDrop(ids, target) ? std::optional(target) : std::nullopt);
}

void BookmarkBar::dragMoveEvent(QDragMoveEvent* event)
{
    const DropTarget target = DropTargetAt(event->position().toPoint());
    if (!CanDrop(BookmarkTreeModel::IdsOf(event->mimeData()), target)) {
        ShowDropTarget(std::nullopt);
        event->ignore();
        return;
    }
    ShowDropTarget(target);
    event->setDropAction(Qt::MoveAction);
    event->accept();
}

void BookmarkBar::dragLeaveEvent(QDragLeaveEvent* event)
{
    ShowDropTarget(std::nullopt);
    QWidget::dragLeaveEvent(event);
}

void BookmarkBar::dropEvent(QDropEvent* event)
{
    ShowDropTarget(std::nullopt);
    const QList<BookmarkStore::Id> ids = BookmarkTreeModel::IdsOf(event->mimeData());
    const DropTarget target = DropTargetAt(event->position().toPoint());
    if (!CanDrop(ids, target)) {
        event->ignore();
        return;
    }
    event->setDropAction(Qt::MoveAction);
    event->accept();
    store_.MoveBefore(ids, target.folder, target.row);  // the buttons made again
}

std::optional<BookmarkBar::MenuDropTarget> BookmarkBar::MenuDropTargetAt(const QMenu* menu,
                                                                         const QPoint& pos)
{
    const QVariant folder = menu->property(kMenuFolder);
    if (!folder.isValid()) {
        return std::nullopt;
    }
    MenuDropTarget target;
    target.folder = folder.value<BookmarkStore::Id>();
    const int first_row = menu->property(kMenuFirstRow).toInt();
    // Across an item, in the gap above y.
    const auto line_at = [](const QRect& item, int y) {
        return QRect(item.left(), y - 1, item.width(), 2);
    };
    QList<QAction*> items;
    for (QAction* action : menu->actions()) {
        if (action->property("bookmarkId").isValid()) {
            items << action;
        }
    }
    if (items.isEmpty()) {
        // "(Empty)": into the folder all the same.
        target.row = first_row;
        if (!menu->actions().isEmpty()) {
            const QRect area = menu->actionGeometry(menu->actions().constLast());
            target.line = line_at(area, area.top());
        }
        return target;
    }
    // Among the items of the column at pos: a menu too tall for the screen
    // has several (all of them between the columns).
    const auto in_column = [&pos](const QRect& area) {
        return pos.x() >= area.left() && pos.x() <= area.right();
    };
    const bool in_one = std::any_of(items.cbegin(), items.cend(), [&](QAction* item) {
        return in_column(menu->actionGeometry(item));
    });
    qsizetype last = items.size() - 1;  // the column's last item
    for (qsizetype i = 0; i < items.size(); ++i) {
        const QRect area = menu->actionGeometry(items.at(i));
        if (in_one && !in_column(area)) {
            continue;
        }
        last = i;
        if (pos.y() > area.bottom()) {
            continue;
        }
        const int quarter = area.height() / 4;
        if (items.at(i)->menu() != nullptr && pos.y() >= area.top() + quarter &&
            pos.y() <= area.bottom() - quarter) {
            target.folder = items.at(i)->property("bookmarkId").value<BookmarkStore::Id>();
            target.into = items.at(i);
            return target;
        }
        const bool before = pos.y() < area.center().y();
        target.row = first_row + int(i) + (before ? 0 : 1);
        target.line = line_at(area, before ? area.top() : area.bottom() + 1);
        return target;
    }
    // Below the column's last item: after it.
    const QRect area = menu->actionGeometry(items.at(last));
    target.row = first_row + int(last) + 1;
    target.line = line_at(area, area.bottom() + 1);
    return target;
}

bool BookmarkBar::CanDropInto(const QList<BookmarkStore::Id>& ids, BookmarkStore::Id folder) const
{
    if (ids.isEmpty()) {
        return false;
    }
    // The folder and those it is in, up to the bar.
    for (std::optional<BookmarkStore::Id> at = folder; at; at = store_.GetParent(*at)) {
        if (ids.contains(*at)) {
            return false;
        }
    }
    return true;
}

void BookmarkBar::ShowMenuDropTarget(QMenu* menu, const std::optional<MenuDropTarget>& target)
{
    // Over a folder: chosen, its menu open, as Chrome's; elsewhere none
    // (a menu opened before closes, also a moment later). Not the menu a
    // drag goes from: the folder is framed.
    bool frame = false;
    if (target && menu->activeAction() != target->into) {
        if (OpensTheDragSource(menu)) {
            frame = target->into != nullptr;
        } else {
            menu->setActiveAction(target->into);
        }
    }
    auto* line =
        static_cast<DropLine*>(menu->findChild<QWidget*>(kDropLine, Qt::FindDirectChildrenOnly));
    if (target && (frame || (target->into == nullptr && target->line.isValid()))) {
        if (line == nullptr) {
            line = new DropLine(menu);
        }
        line->SetFrame(frame);
        line->setGeometry(frame ? menu->actionGeometry(target->into) : target->line);
        line->show();
        line->raise();
        menu_drop_line_ = line;
    } else if (line != nullptr) {
        line->hide();
    }
}

bool BookmarkBar::HoldsTheDragSource(const QMenu* menu) const
{
    for (const QWidget* at = menu_drag_source_; at != nullptr; at = at->parentWidget()) {
        if (at == menu) {
            return true;
        }
    }
    return false;
}

bool BookmarkBar::OpensTheDragSource(const QMenu* menu) const
{
    const QAction* chosen = menu->activeAction();
    const QMenu* open = chosen != nullptr ? chosen->menu() : nullptr;
    return open != nullptr && HoldsTheDragSource(open);
}

bool BookmarkBar::OnMenuDrag(QMenu* menu, QEvent* event)
{
    if (event->type() == QEvent::DragLeave) {
        // The line only: a folder's menu opened stays, the drag may go in.
        ShowMenuDropTarget(menu, std::nullopt);
        return true;
    }
    // QDragEnterEvent is a QDragMoveEvent; QDragMoveEvent, a QDropEvent.
    auto* drop = static_cast<QDropEvent*>(event);
    const QList<BookmarkStore::Id> ids = BookmarkTreeModel::IdsOf(drop->mimeData());
    if (ids.isEmpty()) {
        drop->ignore();  // bookmarks only
        return true;
    }
    std::optional<MenuDropTarget> target = MenuDropTargetAt(menu, drop->position().toPoint());
    if (target && !CanDropInto(ids, target->folder)) {
        target.reset();
    }
    if (event->type() == QEvent::Drop) {
        ShowMenuDropTarget(menu, std::nullopt);
        if (!target) {
            drop->ignore();
            return true;
        }
        drop->setDropAction(Qt::MoveAction);
        drop->accept();
        // The menus are as they were: they close as the drag ends.
        store_.MoveBefore(ids, target->folder, target->row);
        return true;
    }
    ShowMenuDropTarget(menu, target);
    // Entering, taken for the whole menu, as the bar: where they may go is
    // told as they move.
    if (event->type() == QEvent::DragEnter || target) {
        drop->setDropAction(Qt::MoveAction);
        drop->accept();
    } else {
        drop->ignore();
    }
    return true;
}

bool BookmarkBar::OnMenuMouse(QMenu* menu, QMouseEvent* event)
{
    switch (event->type()) {
        case QEvent::MouseButtonPress: {
            menu_pressed_ = nullptr;
            QAction* item = event->button() == Qt::LeftButton
                                ? menu->actionAt(event->position().toPoint())
                                : nullptr;
            if (item != nullptr && item->property("bookmarkId").isValid()) {
                menu_pressed_ = menu;
                menu_press_item_ = item;
                menu_press_pos_ = event->position();
            }
            return false;  // the menu's own too: a folder's item opens its menu
        }
        case QEvent::MouseMove:
            if (menu_pressed_ != menu || menu_press_item_ == nullptr ||
                !event->buttons().testFlag(Qt::LeftButton) ||
                (event->position() - menu_press_pos_).manhattanLength() <
                    QApplication::startDragDistance()) {
                return false;
            }
            StartMenuDrag(menu, menu_press_item_);
            return true;
        case QEvent::MouseButtonRelease:
            menu_pressed_ = nullptr;
            return false;
        default:
            return false;
    }
}

void BookmarkBar::StartMenuDrag(QMenu* menu, QAction* item)
{
    menu_pressed_ = nullptr;
    const BookmarkStore::Id id = item->property("bookmarkId").value<BookmarkStore::Id>();
    // The bar's, as a button's drag.
    auto* drag = new QDrag(this);
    drag->setMimeData(BookmarkTreeModel::MimeOf({id}));
    const QRect area = menu->actionGeometry(item);
    drag->setPixmap(menu->grab(area));
    drag->setHotSpot(menu_press_pos_.toPoint() - area.topLeft());
    menu_drag_source_ = menu;  // and the menus it is in kept open (M18-09)
    RunDrag(drag);
    menu_drag_source_ = nullptr;
    if (menu_drop_line_ != nullptr) {
        menu_drop_line_->hide();  // not left over the menu, which shows again
    }
    ShowDropTarget(std::nullopt);
    // What they list may have changed: they close, as Chrome's.
    ClosePopups();
}

Qt::DropAction BookmarkBar::RunDrag(QDrag* drag)
{
    // Until dropped (the drag deleted by Qt).
    return drag_runner_ ? drag_runner_(drag) : drag->exec(Qt::MoveAction);
}

void BookmarkBar::paintEvent(QPaintEvent* event)
{
    QWidget::paintEvent(event);
    if (drop_line_x_ >= 0) {
        // Where a drop between the buttons goes: the gap before a button.
        QPainter painter(this);
        painter.fillRect(QRect(drop_line_x_, 1, kSpacing, height() - 2),
                         palette().color(QPalette::Highlight));
    }
}

}  // namespace tsuzuku
