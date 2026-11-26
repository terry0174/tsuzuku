#pragma once

#include <QString>
#include <QStringList>

#include <optional>

#include "ui/BookmarkPrompts.h"

namespace tsuzuku {

// Answers as set, and remembers what was asked: for the tests of organizing
// the bookmarks (the bookmark manager, the bookmarks bar's context menu).
class FakeBookmarkPrompts : public IBookmarkPrompts {
public:
    std::optional<QString> AskFolderName(QWidget* /*parent*/, const QString& title,
                                         const QString& initial) override
    {
        titles << title;
        initials << initial;
        return name;
    }
    bool ConfirmDeleteFolder(QWidget* /*parent*/, const QString& folder) override
    {
        asked_to_delete << folder;
        return confirm;
    }
    std::optional<BookmarkStore::Id> AskFolder(QWidget* /*parent*/, BookmarkStore& /*store*/,
                                               const QString& title,
                                               BookmarkStore::Id initial) override
    {
        folder_titles << title;
        folder_initials << initial;
        return chosen_folder;
    }

    std::optional<QString> name;                     // AskFolderName()'s answer; none: cancelled
    bool confirm = false;                            // ConfirmDeleteFolder()'s
    std::optional<BookmarkStore::Id> chosen_folder;  // AskFolder()'s; none: cancelled
    QStringList titles;
    QStringList initials;
    QStringList asked_to_delete;
    QStringList folder_titles;
    QList<BookmarkStore::Id> folder_initials;
};

}  // namespace tsuzuku
