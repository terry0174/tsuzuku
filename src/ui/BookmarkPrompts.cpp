#include "ui/BookmarkPrompts.h"

#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>

#include "ui/BookmarkFolderDialog.h"

namespace tsuzuku {

std::optional<QString> BookmarkPrompts::AskFolderName(QWidget* parent, const QString& title,
                                                      const QString& initial)
{
    bool ok = false;
    const QString name =
        QInputDialog::getText(parent, title, tr("&Name:"), QLineEdit::Normal, initial, &ok)
            .trimmed();
    if (!ok || name.isEmpty()) {
        return std::nullopt;
    }
    return name;
}

bool BookmarkPrompts::ConfirmDeleteFolder(QWidget* parent, const QString& name)
{
    QMessageBox box(parent);
    box.setIcon(QMessageBox::Question);
    box.setWindowTitle(tr("Delete Folder"));
    box.setText(tr("Delete the folder \"%1\" and everything in it?").arg(name));
    box.setInformativeText(tr("This cannot be undone."));
    QPushButton* yes = box.addButton(tr("&Delete"), QMessageBox::AcceptRole);
    QPushButton* no = box.addButton(QMessageBox::Cancel);
    // Enter does not delete by mistake, as with files for good (FileActions).
    box.setDefaultButton(no);
    box.exec();
    return box.clickedButton() == yes;
}

std::optional<BookmarkStore::Id> BookmarkPrompts::AskFolder(QWidget* parent, BookmarkStore& store,
                                                            const QString& title,
                                                            BookmarkStore::Id initial)
{
    BookmarkFolderDialog dialog(store, *this, title, initial, parent);
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return dialog.GetFolder();
}

std::optional<QString> AskNewFolderName(IBookmarkPrompts& prompts, QWidget* parent)
{
    return prompts.AskFolderName(
        parent, BookmarkPrompts::tr("New Folder"),
        BookmarkPrompts::tr("New Folder", "the name a new folder of bookmarks starts with"));
}

bool DeleteAsked(BookmarkStore& store, IBookmarkPrompts& prompts, QWidget* parent,
                 BookmarkStore::Id id)
{
    const BookmarkStore::Item* item = store.Find(id);
    if (item == nullptr || id == BookmarkStore::kBar) {
        return false;
    }
    if (item->folder && !item->children.isEmpty()) {
        const QString name = item->name;  // the item is the store's while asked
        if (!prompts.ConfirmDeleteFolder(parent, name)) {
            return false;
        }
    }
    return store.Remove(id);  // false when it went while asked
}

}  // namespace tsuzuku
