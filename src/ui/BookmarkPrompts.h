#pragma once

#include <QCoreApplication>
#include <QString>

#include <optional>

#include "library/BookmarkStore.h"

class QWidget;

namespace tsuzuku {

// What organizing the bookmarks asks the user (docs/milestones/
// M18-bookmarks.md: the bookmark manager, the bookmarks bar's context menu);
// replaced in the tests, as IFileActionsUi is.
class IBookmarkPrompts {
public:
    virtual ~IBookmarkPrompts() = default;

    // The name of a folder of bookmarks, new or renamed, starting from
    // initial; none when cancelled, and never empty (trimmed).
    virtual std::optional<QString> AskFolderName(QWidget* parent, const QString& title,
                                                 const QString& initial) = 0;
    // Before deleting the folder called name and what is in it (not asked
    // for an empty one): true to delete.
    virtual bool ConfirmDeleteFolder(QWidget* parent, const QString& name) = 0;
};

// The dialogs of the program: an input dialog, and a question.
class BookmarkPrompts : public IBookmarkPrompts {
    Q_DECLARE_TR_FUNCTIONS(BookmarkPrompts)

public:
    std::optional<QString> AskFolderName(QWidget* parent, const QString& title,
                                         const QString& initial) override;
    bool ConfirmDeleteFolder(QWidget* parent, const QString& name) override;
};

// What the bookmark manager and the bookmarks bar do alike:
// The name of a new folder of bookmarks, asked (starting from "New
// Folder"); none when cancelled.
std::optional<QString> AskNewFolderName(IBookmarkPrompts& prompts, QWidget* parent);
// Deletes item id, a folder with what is in it: asked first when there is
// something in it. False when it is kept (or there is none, or the bar).
bool DeleteAsked(BookmarkStore& store, IBookmarkPrompts& prompts, QWidget* parent,
                 BookmarkStore::Id id);

}  // namespace tsuzuku
