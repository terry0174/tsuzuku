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

    std::optional<QString> name;  // AskFolderName()'s answer; none: cancelled
    bool confirm = false;         // ConfirmDeleteFolder()'s
    QStringList titles;
    QStringList initials;
    QStringList asked_to_delete;
};

}  // namespace tsuzuku
