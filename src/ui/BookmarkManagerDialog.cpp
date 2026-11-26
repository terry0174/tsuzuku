#include "ui/BookmarkManagerDialog.h"

#include <QAction>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMenu>
#include <QPushButton>
#include <QTreeView>
#include <QVBoxLayout>

#include <utility>

#include "ui/BookmarkPrompts.h"

namespace tsuzuku {

namespace {

// A button doing what action does, enabled with it. Clicked, it leaves the
// focus with the item chosen (M18-06: Delete, F2, the arrows); Tab reaches it.
QPushButton* ButtonOf(QAction* action, QWidget* parent)
{
    auto* button = new QPushButton(action->text(), parent);
    button->setFocusPolicy(Qt::TabFocus);
    button->setEnabled(action->isEnabled());
    QObject::connect(button, &QPushButton::clicked, action, &QAction::trigger);
    QObject::connect(action, &QAction::enabledChanged, button, &QPushButton::setEnabled);
    return button;
}

}  // namespace

BookmarkManagerDialog::BookmarkManagerDialog(BookmarkStore& store, IBookmarkPrompts& prompts,
                                             BookmarkTreeModel::IconOf icon_of, QWidget* parent)
    : QDialog(parent), store_(store), prompts_(prompts)
{
    setWindowTitle(tr("Bookmark Manager"));
    resize(720, 480);

    open_ = new QAction(tr("&Open"), this);
    new_folder_ = new QAction(tr("&New Folder…"), this);
    rename_ = new QAction(tr("&Rename"), this);
    rename_->setShortcut(Qt::Key_F2);
    delete_ = new QAction(tr("&Delete"), this);
    delete_->setShortcut(QKeySequence::Delete);
    // Their keys, wherever the focus is in the dialog (a name being edited
    // keeps Delete: the editor takes it first).
    addActions({rename_, delete_});
    connect(open_, &QAction::triggered, this, &BookmarkManagerDialog::OpenCurrent);
    connect(new_folder_, &QAction::triggered, this, &BookmarkManagerDialog::NewFolder);
    connect(rename_, &QAction::triggered, this, &BookmarkManagerDialog::RenameCurrent);
    connect(delete_, &QAction::triggered, this, &BookmarkManagerDialog::DeleteCurrent);

    model_ = new BookmarkTreeModel(store_, std::move(icon_of), this);
    tree_ = new QTreeView(this);
    tree_->setObjectName(QStringLiteral("bookmarkTree"));
    tree_->setModel(model_);
    tree_->setUniformRowHeights(true);
    tree_->setSelectionMode(QAbstractItemView::SingleSelection);
    tree_->setSelectionBehavior(QAbstractItemView::SelectRows);
    tree_->setEditTriggers(QAbstractItemView::EditKeyPressed);
    // Not InternalMove, which takes its own rows only: the bookmarks bar's
    // buttons are dropped here too. Moved only (the model's actions), and the
    // view removes nothing after (no removeRows()).
    tree_->setDragDropMode(QAbstractItemView::DragDrop);
    tree_->setDefaultDropAction(Qt::MoveAction);
    tree_->setDropIndicatorShown(true);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->header()->setStretchLastSection(true);
    tree_->setColumnWidth(BookmarkTreeModel::NameColumn, 300);
    connect(tree_, &QTreeView::expanded, this,
            [this](const QModelIndex& index) { expanded_.insert(model_->IdOf(index)); });
    connect(tree_, &QTreeView::collapsed, this,
            [this](const QModelIndex& index) { expanded_.remove(model_->IdOf(index)); });
    connect(tree_->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex& current) {
                if (current.isValid()) {
                    current_ = model_->IdOf(current);
                }
                UpdateActions();
            });
    // A double click (a folder opens or closes by itself); Enter is
    // eventFilter()'s.
    tree_->installEventFilter(this);
    connect(tree_, &QTreeView::activated, this, [this](const QModelIndex& index) {
        const BookmarkStore::Item* item = store_.Find(model_->IdOf(index));
        if (item != nullptr && !item->folder) {
            emit OpenRequested(item->id);
        }
    });
    connect(tree_, &QTreeView::customContextMenuRequested, this,
            &BookmarkManagerDialog::ShowContextMenu);
    // After the view's own handling of the reset (connected in setModel()).
    connect(model_, &QAbstractItemModel::modelReset, this, &BookmarkManagerDialog::Restore);

    auto* buttons = new QHBoxLayout;
    buttons->addWidget(ButtonOf(new_folder_, this));
    buttons->addWidget(ButtonOf(rename_, this));
    buttons->addWidget(ButtonOf(delete_, this));
    buttons->addStretch();
    auto* bottom = new QDialogButtonBox(this);
    QPushButton* close = bottom->addButton(tr("Close"), QDialogButtonBox::RejectRole);
    close->setObjectName(QStringLiteral("closeButton"));
    // The default, as the image information's (not the first button above,
    // which Qt would choose); Enter on the tree opens a bookmark instead.
    close->setDefault(true);
    connect(bottom, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(buttons);
    layout->addWidget(tree_);
    layout->addWidget(bottom);

    SetCurrent(BookmarkStore::kBar);  // the bar opened
    tree_->expand(model_->IndexOf(BookmarkStore::kBar));
    tree_->setFocus();
}

void BookmarkManagerDialog::SetCurrent(BookmarkStore::Id id)
{
    QModelIndex index = model_->IndexOf(id);
    if (!index.isValid()) {
        index = model_->IndexOf(BookmarkStore::kBar);
    }
    // Its folders opened, so that it shows.
    for (QModelIndex folder = index.parent(); folder.isValid(); folder = folder.parent()) {
        tree_->expand(folder);
    }
    current_ = model_->IdOf(index);
    tree_->setCurrentIndex(index);  // selected too
    tree_->scrollTo(index);
    UpdateActions();
}

bool BookmarkManagerDialog::eventFilter(QObject* watched, QEvent* event)
{
    // Not passed on from the editor of a name (which has the focus then).
    if (watched == tree_ && event->type() == QEvent::KeyPress && tree_->hasFocus()) {
        const auto* key = static_cast<const QKeyEvent*>(event);
        const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        if (enter && (key->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier) {
            const BookmarkStore::Item* item = store_.Find(current_);
            if (item != nullptr && item->folder) {
                const QModelIndex index = model_->IndexOf(current_);
                tree_->setExpanded(index, !tree_->isExpanded(index));
            } else {
                OpenCurrent();
            }
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void BookmarkManagerDialog::NewFolder()
{
    const std::optional<QString> name = AskNewFolderName(prompts_, this);
    tree_->setFocus();  // after the prompt, the keys on the item chosen
    if (!name) {
        return;
    }
    BookmarkStore::Id folder = BookmarkStore::kBar;
    int position = -1;
    if (const BookmarkStore::Item* item = store_.Find(current_)) {
        if (item->folder) {
            folder = item->id;
        } else {
            folder = store_.GetParent(item->id).value_or(BookmarkStore::kBar);
            position = model_->IndexOf(item->id).row() + 1;
        }
    }
    SetCurrent(store_.AddFolder(*name, folder, position));
}

void BookmarkManagerDialog::RenameCurrent()
{
    if (current_ != BookmarkStore::kBar && store_.Find(current_) != nullptr) {
        tree_->edit(model_->IndexOf(current_));
    }
}

void BookmarkManagerDialog::DeleteCurrent()
{
    if (current_ == BookmarkStore::kBar || store_.Find(current_) == nullptr) {
        return;
    }
    const BookmarkStore::Id id = current_;
    // Chosen next: the row after it, else the one before it, else its folder.
    const QModelIndex index = model_->IndexOf(id);
    QModelIndex next = index.siblingAtRow(index.row() + 1);
    if (!next.isValid()) {
        next = index.siblingAtRow(index.row() - 1);
    }
    if (!next.isValid()) {
        next = index.parent();
    }
    current_ = model_->IdOf(next);  // Restore() chooses it once deleted
    if (!DeleteAsked(store_, prompts_, this, id)) {
        current_ = id;  // kept
    }
    tree_->setFocus();  // after the prompt, the keys on the item chosen
}

void BookmarkManagerDialog::OpenCurrent()
{
    const BookmarkStore::Item* item = store_.Find(current_);
    if (item != nullptr && !item->folder) {
        emit OpenRequested(item->id);
    }
}

void BookmarkManagerDialog::UpdateActions()
{
    const BookmarkStore::Item* item = store_.Find(current_);
    const bool editable = item != nullptr && current_ != BookmarkStore::kBar;
    open_->setEnabled(item != nullptr && !item->folder);
    rename_->setEnabled(editable);
    delete_->setEnabled(editable);
}

void BookmarkManagerDialog::Restore()
{
    for (const BookmarkStore::Id id : std::exchange(expanded_, {})) {
        const QModelIndex index = model_->IndexOf(id);
        if (index.isValid()) {
            tree_->expand(index);  // in expanded_ again
        }
    }
    SetCurrent(current_);  // the bar when it is gone
}

void BookmarkManagerDialog::ShowContextMenu(const QPoint& pos)
{
    // On a row: its item; outside the rows: the bar (a new folder there).
    const QModelIndex index = tree_->indexAt(pos);
    SetCurrent(index.isValid() ? model_->IdOf(index) : BookmarkStore::kBar);
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("bookmarkManagerMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (open_->isEnabled()) {
        menu->addAction(open_);
        menu->addSeparator();
    }
    menu->addAction(new_folder_);
    menu->addAction(rename_);
    menu->addAction(delete_);
    menu->popup(tree_->viewport()->mapToGlobal(pos));
}

}  // namespace tsuzuku
