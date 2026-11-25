#include "ui/BookmarkPrompts.h"

#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>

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

}  // namespace tsuzuku
