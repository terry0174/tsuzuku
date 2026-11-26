#pragma once

#include <QCoreApplication>
#include <QString>

#include <optional>

#include "library/BookmarkStore.h"

class QWidget;

namespace tsuzuku {

// What organizing the bookmarks asks and tells the user (docs/milestones/
// M18-bookmarks.md: the bookmark manager, the bookmarks bar's context menu,
// the bubble); replaced in the tests, as IFileActionsUi is.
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
    // A folder of store chosen in a dialog called title, from initial (M18-04,
    // M18-07; BookmarkFolderDialog, which can make new folders); none when
    // cancelled.
    virtual std::optional<BookmarkStore::Id> AskFolder(QWidget* parent, BookmarkStore& store,
                                                       const QString& title,
                                                       BookmarkStore::Id initial) = 0;
    // Where imported bookmarks go (M18-07): a folder of store chosen as
    // AskFolder() does, from the bar; and whether those bookmarked already
    // are left out (M18-12: a box to tick there, not ticked). None when
    // cancelled.
    struct ImportPlace {
        BookmarkStore::Id folder = BookmarkStore::kBar;
        bool skip_existing = false;
    };
    virtual std::optional<ImportPlace> AskImportPlace(QWidget* parent, BookmarkStore& store,
                                                      const QString& title) = 0;
    // The file to import bookmarks from (M18-07); none when cancelled.
    virtual std::optional<QString> AskImportFile(QWidget* parent) = 0;
    // The file to export them to, starting from initial; none when
    // cancelled.
    virtual std::optional<QString> AskExportFile(QWidget* parent, const QString& initial) = 0;
    // What an import did; why it or an export failed.
    virtual void ShowInformation(QWidget* parent, const QString& title, const QString& text) = 0;
    virtual void ShowWarning(QWidget* parent, const QString& title, const QString& text) = 0;
};

// The dialogs of the program: an input dialog, a question, the folders,
// files, messages.
class BookmarkPrompts : public IBookmarkPrompts {
    Q_DECLARE_TR_FUNCTIONS(BookmarkPrompts)

public:
    std::optional<QString> AskFolderName(QWidget* parent, const QString& title,
                                         const QString& initial) override;
    bool ConfirmDeleteFolder(QWidget* parent, const QString& name) override;
    std::optional<BookmarkStore::Id> AskFolder(QWidget* parent, BookmarkStore& store,
                                               const QString& title,
                                               BookmarkStore::Id initial) override;
    std::optional<ImportPlace> AskImportPlace(QWidget* parent, BookmarkStore& store,
                                              const QString& title) override;
    std::optional<QString> AskImportFile(QWidget* parent) override;
    std::optional<QString> AskExportFile(QWidget* parent, const QString& initial) override;
    void ShowInformation(QWidget* parent, const QString& title, const QString& text) override;
    void ShowWarning(QWidget* parent, const QString& title, const QString& text) override;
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
