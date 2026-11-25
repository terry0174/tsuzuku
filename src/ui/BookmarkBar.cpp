#include "ui/BookmarkBar.h"

#include <QAction>
#include <QDir>
#include <QEvent>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFontMetrics>
#include <QLabel>
#include <QMenu>
#include <QResizeEvent>
#include <QToolButton>

#include <algorithm>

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

// Where an item leads, for its tooltip: the folder or archive, or the page
// in it, as the location field shows it.
QString TipOf(const BookmarkStore::Item& item)
{
    if (item.folder) {
        return item.name;
    }
    QString where = item.location.ToDisplayString();
    if (item.page) {
        if (!where.endsWith(QDir::separator())) {
            where += QDir::separator();
        }
        where += item.page->name;
    }
    return item.name + u'\n' + where;
}

// The name as a button or menu shows it: '&' is not an accelerator.
QString Escaped(QString name)
{
    return name.replace(u'&', QStringLiteral("&&"));
}

}  // namespace

BookmarkBar::BookmarkBar(BookmarkStore& store, QWidget* parent)
    : QWidget(parent),
      store_(store),
      folder_icon_(ThemedIcon(QStringLiteral("folder"))),
      page_icon_(ThemedIcon(QStringLiteral("image")))
{
    setObjectName(QStringLiteral("bookmarkBar"));
    more_ = new QToolButton(this);
    more_->setObjectName(QStringLiteral("bookmarkMoreButton"));
    more_->setText(QStringLiteral("»"));
    more_->setToolTip(tr("More Bookmarks"));
    more_->setAutoRaise(true);
    more_->setPopupMode(QToolButton::InstantPopup);
    auto* more_menu = new QMenu(more_);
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
        FillMenu(more_menu, items);
    });
    more_->hide();

    hint_ = new QLabel(this);
    hint_->setObjectName(QStringLiteral("bookmarkHint"));
    hint_->setText(tr("Bookmark the location with the star at the end of the location field"));
    hint_->hide();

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
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    const int side = ToolBarIconSide(font());
    button->setIconSize(QSize(side, side));
    button->setIcon(IconOf(item));
    const QFontMetrics metrics(button->font());
    button->setText(Escaped(
        metrics.elidedText(item.name, Qt::ElideRight, metrics.averageCharWidth() * kMaxNameChars)));
    button->setToolTip(TipOf(item));
    button->setProperty("bookmarkId", QVariant::fromValue(item.id));
    const BookmarkStore::Id id = item.id;
    if (item.folder) {
        // Its menu as it is when opened.
        button->setPopupMode(QToolButton::InstantPopup);
        auto* menu = new QMenu(button);
        menu->setToolTipsVisible(true);
        connect(menu, &QMenu::aboutToShow, this, [this, menu, id] {
            menu->clear();
            if (const BookmarkStore::Item* folder = store_.Find(id)) {
                FillMenu(menu, folder->children);
            }
        });
        button->setMenu(menu);
    } else {
        connect(button, &QToolButton::clicked, this, [this, id] { emit OpenRequested(id); });
    }
    return button;
}

void BookmarkBar::FillMenu(QMenu* menu, const QList<BookmarkStore::Item>& items)
{
    if (items.isEmpty()) {
        menu->addAction(tr("(Empty)"))->setEnabled(false);
        return;
    }
    for (const BookmarkStore::Item& item : items) {
        if (item.folder) {
            // Filled now: an empty submenu would not open.
            QMenu* submenu = menu->addMenu(IconOf(item), Escaped(item.name));
            submenu->setToolTipsVisible(true);
            FillMenu(submenu, item.children);
            continue;
        }
        QAction* action = menu->addAction(IconOf(item), Escaped(item.name));
        action->setToolTip(TipOf(item));
        const BookmarkStore::Id id = item.id;
        connect(action, &QAction::triggered, this, [this, id] { emit OpenRequested(id); });
    }
}

}  // namespace tsuzuku
