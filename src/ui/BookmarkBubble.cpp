#include "ui/BookmarkBubble.h"

#include <QComboBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>
#include <utility>

#include "ui/BookmarkPrompts.h"
#include "ui/PlainText.h"

namespace tsuzuku {

namespace {

// How wide the name field is, in average characters.
constexpr int kNameChars = 32;

}  // namespace

BookmarkBubble::BookmarkBubble(BookmarkStore& store, IBookmarkPrompts& prompts,
                               BookmarkStore::Id id, bool added, QWidget* parent)
    : QFrame(parent, Qt::Popup), store_(store), prompts_(prompts), id_(id)
{
    setObjectName(QStringLiteral("bookmarkBubble"));
    setAttribute(Qt::WA_DeleteOnClose);
    setFrameShape(QFrame::StyledPanel);  // a border, as a menu has

    auto* title = new QLabel(added ? tr("Bookmark Added") : tr("Edit Bookmark"), this);
    title->setObjectName(QStringLiteral("bookmarkTitle"));
    // In the style sheet: the application's sets the fonts (ui.font_size).
    title->setStyleSheet(QStringLiteral("font-weight: bold;"));

    name_ = new QLineEdit(this);
    name_->setObjectName(QStringLiteral("bookmarkName"));
    name_->setMinimumWidth(fontMetrics().averageCharWidth() * kNameChars);
    folder_ = new QComboBox(this);
    folder_->setObjectName(QStringLiteral("bookmarkFolder"));
    folder_->installEventFilter(this);  // the wheel
    FillFolders();
    connect(folder_, &QComboBox::activated, this, [this](int index) {
        if (index == choose_) {
            ChooseAnotherFolder();
        }
    });
    if (const BookmarkStore::Item* item = store_.Find(id_)) {
        name_->setText(item->name);
    }
    auto* form = new QFormLayout;
    form->addRow(tr("&Name:"), name_);
    form->addRow(tr("&Folder:"), folder_);

    auto* remove = new QPushButton(tr("&Remove"), this);
    remove->setObjectName(QStringLiteral("bookmarkRemove"));
    connect(remove, &QPushButton::clicked, this, [this] {
        done_ = true;
        const BookmarkStore::Item* bookmark = store_.Find(id_);
        if (remove_all_ && bookmark != nullptr) {
            const VfsPath location = bookmark->location;  // copied: it goes
            const std::optional<QString> page =
                bookmark->page ? std::optional<QString>(bookmark->page->name) : std::nullopt;
            store_.RemoveBookmarks(location, page);
        } else {
            store_.Remove(id_);
        }
        close();
    });
    auto* done = new QPushButton(tr("&Done"), this);
    done->setObjectName(QStringLiteral("bookmarkDone"));
    connect(done, &QPushButton::clicked, this, [this] {
        Apply();
        close();
    });
    connect(name_, &QLineEdit::returnPressed, done, &QPushButton::click);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(remove);
    buttons->addWidget(done);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(title);
    layout->addLayout(form);
    layout->addLayout(buttons);
}

void BookmarkBubble::FillFolders()
{
    using Id = BookmarkStore::Id;
    const Id in = store_.GetParent(id_).value_or(BookmarkStore::kBar);
    // The one it is in, then those chosen last: at most kRecentFolders, as
    // Chrome's; the bar comes after them.
    QList<Id> recent;
    if (in != BookmarkStore::kBar) {
        recent << in;
    }
    for (const Id folder : store_.GetRecentFolders()) {
        if (folder != BookmarkStore::kBar && !recent.contains(folder)) {
            recent << folder;
        }
    }
    recent = recent.mid(0, BookmarkStore::kRecentFolders);
    for (const Id folder : std::as_const(recent)) {
        folder_->addItem(store_.Find(folder)->name, QVariant::fromValue(folder));
        folder_->setItemData(folder_->count() - 1, PlainToolTip(PathOf(folder)), Qt::ToolTipRole);
    }
    if (!recent.isEmpty()) {
        folder_->insertSeparator(folder_->count());
    }
    folder_->addItem(tr("Bookmarks Bar"), QVariant::fromValue(BookmarkStore::kBar));
    folder_->insertSeparator(folder_->count());
    choose_ = folder_->count();
    folder_->addItem(tr("Choose Another Folder…"));  // no data: not a folder
    current_ = std::max(0, folder_->findData(QVariant::fromValue(in)));
    folder_->setCurrentIndex(current_);
}

QString BookmarkBubble::PathOf(BookmarkStore::Id folder) const
{
    QStringList names;
    for (std::optional<BookmarkStore::Id> at = folder; at && *at != BookmarkStore::kBar;
         at = store_.GetParent(*at)) {
        const BookmarkStore::Item* item = store_.Find(*at);
        if (item == nullptr) {
            break;
        }
        names.prepend(item->name);
    }
    names.prepend(tr("Bookmarks Bar"));
    return names.join(QStringLiteral(" › "));
}

void BookmarkBubble::ChooseAnotherFolder()
{
    // As Chrome's: the bubble goes, the name applied and the folder left as
    // it is, then the dialog. Asked once the popup is gone: this is from its
    // combo box's signal, while its events are still being handled.
    folder_->setCurrentIndex(current_);
    BookmarkStore& store = store_;
    IBookmarkPrompts& prompts = prompts_;
    const BookmarkStore::Id id = id_;
    const QPointer<QWidget> parent = parentWidget();
    close();
    QTimer::singleShot(0, &store, [&store, &prompts, id, parent] {
        if (store.Find(id) == nullptr) {
            return;  // removed meanwhile
        }
        const BookmarkStore::Id in = store.GetParent(id).value_or(BookmarkStore::kBar);
        const std::optional<BookmarkStore::Id> folder =
            prompts.AskFolder(parent, store, BookmarkBubble::tr("Choose Folder"), in);
        // Chosen there: where the next bookmark goes, as in the bubble.
        if (folder && store.Find(id) != nullptr && store.GetParent(id) != *folder &&
            store.Move(id, *folder, -1)) {
            store.SetLastFolder(*folder);
        }
    });
}

void BookmarkBubble::ShowAt(const QPoint& point, Qt::Corner corner)
{
    adjustSize();
    const bool right = corner == Qt::TopRightCorner || corner == Qt::BottomRightCorner;
    const bool bottom = corner == Qt::BottomLeftCorner || corner == Qt::BottomRightCorner;
    QPoint at(right ? point.x() - width() + 1 : point.x(),
              bottom ? point.y() - height() + 1 : point.y());
    // Kept on the screen of point (not of its other corners: past the edge,
    // or on the screen beside).
    const QScreen* screen = QGuiApplication::screenAt(point);
    if (screen == nullptr && parentWidget() != nullptr) {
        screen = parentWidget()->screen();
    }
    if (screen != nullptr) {
        const QRect area = screen->availableGeometry();
        at.setX(std::clamp(at.x(), area.left(), std::max(area.left(), area.right() - width() + 1)));
        at.setY(std::clamp(at.y(), area.top(), std::max(area.top(), area.bottom() - height() + 1)));
    }
    move(at);
    show();
    name_->setFocus(Qt::PopupFocusReason);
    name_->selectAll();
}

bool BookmarkBubble::eventFilter(QObject* watched, QEvent* event)
{
    // It would choose the items in turn, and at "Choose Another Folder…"
    // close the bubble for the dialog: a turn of the wheel over the bubble
    // is no choice.
    if (watched == folder_ && event->type() == QEvent::Wheel) {
        return true;
    }
    return QFrame::eventFilter(watched, event);
}

void BookmarkBubble::keyPressEvent(QKeyEvent* event)
{
    switch (event->key()) {
        case Qt::Key_Escape:
            done_ = true;  // as it was
            close();
            return;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            Apply();
            close();
            return;
        default:
            break;
    }
    QFrame::keyPressEvent(event);
}

void BookmarkBubble::mousePressEvent(QMouseEvent* event)
{
    // Outside, it closes (QWidget's, for a popup); there the click is not
    // passed on.
    if (!rect().contains(event->position().toPoint()) &&
        no_replay_.contains(event->globalPosition().toPoint())) {
        setAttribute(Qt::WA_NoMouseReplay);
    }
    QFrame::mousePressEvent(event);
}

void BookmarkBubble::hideEvent(QHideEvent* event)
{
    Apply();  // closed by a click elsewhere, as a popup is
    QFrame::hideEvent(event);
}

void BookmarkBubble::Apply()
{
    if (std::exchange(done_, true) || store_.Find(id_) == nullptr) {
        return;  // removed meanwhile
    }
    // Left empty: the name it had.
    const QString name = name_->text().trimmed();
    if (!name.isEmpty()) {
        store_.Rename(id_, name);
    }
    const QVariant chosen = folder_->currentData();
    if (!chosen.isValid()) {
        return;  // not a folder
    }
    const auto folder = chosen.value<BookmarkStore::Id>();
    if (store_.GetParent(id_) != folder) {
        store_.Move(id_, folder, -1);
        // Chosen here: where the next bookmark goes (待確認問題 5).
        store_.SetLastFolder(folder);
    }
}

}  // namespace tsuzuku
