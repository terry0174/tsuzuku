#include "ui/BookmarkFolderDialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QPushButton>
#include <QSortFilterProxyModel>
#include <QTreeView>
#include <QVBoxLayout>

#include "ui/BookmarkPrompts.h"
#include "ui/BookmarkTreeModel.h"
#include "ui/Icons.h"

namespace tsuzuku {

namespace {

// The folders of the bookmarks' tree, their names: a bookmark never has
// items.
class FoldersOnly : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override
    {
        return !sourceModel()->index(row, 0, parent).flags().testFlag(Qt::ItemNeverHasChildren);
    }
    bool filterAcceptsColumn(int column, const QModelIndex& /*parent*/) const override
    {
        return column == BookmarkTreeModel::NameColumn;
    }
};

}  // namespace

BookmarkFolderDialog::BookmarkFolderDialog(BookmarkStore& store, IBookmarkPrompts& prompts,
                                           const QString& title, BookmarkStore::Id initial,
                                           QWidget* parent)
    : QDialog(parent), store_(store), prompts_(prompts)
{
    setObjectName(QStringLiteral("bookmarkFolderDialog"));
    setWindowTitle(title);
    resize(360, 420);

    const QIcon folder_icon = ThemedIcon(QStringLiteral("folder"));
    model_ = new BookmarkTreeModel(
        store_, [folder_icon](const BookmarkStore::Item&) { return folder_icon; }, this);
    folders_ = new FoldersOnly(this);
    folders_->setSourceModel(model_);
    tree_ = new QTreeView(this);
    tree_->setObjectName(QStringLiteral("bookmarkFolderTree"));
    tree_->setModel(folders_);
    tree_->setHeaderHidden(true);
    tree_->setUniformRowHeights(true);
    tree_->setSelectionMode(QAbstractItemView::SingleSelection);
    tree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    connect(tree_->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex& current) {
                if (current.isValid()) {
                    current_ = BookmarkTreeModel::IdOf(folders_->mapToSource(current));
                }
            });
    // After the view's own handling of the reset (connected in setModel()).
    connect(folders_, &QAbstractItemModel::modelReset, this, &BookmarkFolderDialog::Restore);

    auto* new_folder = new QPushButton(tr("&New Folder…"), this);
    new_folder->setObjectName(QStringLiteral("newFolderButton"));
    new_folder->setFocusPolicy(Qt::TabFocus);  // the keys stay in the tree (M18-06)
    connect(new_folder, &QPushButton::clicked, this, &BookmarkFolderDialog::NewFolder);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(new_folder);
    bottom->addStretch();
    bottom->addWidget(buttons);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(tree_);
    layout->addLayout(bottom);

    tree_->expandAll();
    SetFolder(initial);
    tree_->setFocus();
}

void BookmarkFolderDialog::SetFolder(BookmarkStore::Id folder)
{
    QModelIndex index = folders_->mapFromSource(model_->IndexOf(folder));
    if (!index.isValid()) {
        index = folders_->mapFromSource(model_->IndexOf(BookmarkStore::kBar));
    }
    current_ = BookmarkTreeModel::IdOf(folders_->mapToSource(index));
    tree_->setCurrentIndex(index);  // selected too
    tree_->scrollTo(index);
}

void BookmarkFolderDialog::ShowSkipExisting()
{
    if (skip_existing_ != nullptr) {
        return;
    }
    skip_existing_ = new QCheckBox(tr("&Skip bookmarks already added"), this);
    skip_existing_->setObjectName(QStringLiteral("bookmarkSkipExisting"));
    skip_existing_->setToolTip(
        tr("A bookmark whose location is bookmarked already (a page's: the same page) is not "
           "imported."));
    skip_existing_->setFocusPolicy(Qt::TabFocus);  // the keys stay in the tree (M18-06)
    // Under the tree, above the buttons; next to it for Tab.
    static_cast<QVBoxLayout*>(layout())->insertWidget(1, skip_existing_);
    setTabOrder(tree_, skip_existing_);
}

bool BookmarkFolderDialog::GetSkipExisting() const
{
    return skip_existing_ != nullptr && skip_existing_->isChecked();
}

void BookmarkFolderDialog::NewFolder()
{
    const std::optional<QString> name = AskNewFolderName(prompts_, this);
    tree_->setFocus();
    if (name) {
        made_ << store_.AddFolder(*name, current_);
        SetFolder(made_.constLast());
    }
}

void BookmarkFolderDialog::reject()
{
    // The last made first: one made in another, then that one.
    for (auto made = made_.crbegin(); made != made_.crend(); ++made) {
        const BookmarkStore::Item* folder = store_.Find(*made);
        if (folder != nullptr && folder->children.isEmpty()) {
            store_.Remove(*made);
        }
    }
    made_.clear();
    QDialog::reject();
}

void BookmarkFolderDialog::Restore()
{
    tree_->expandAll();
    SetFolder(current_);  // the bar when it is gone
}

}  // namespace tsuzuku
