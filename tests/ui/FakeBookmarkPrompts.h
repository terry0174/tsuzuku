#pragma once

#include <QString>
#include <QStringList>

#include <optional>

#include "ui/BookmarkPrompts.h"

namespace tsuzuku {

// Answers as set, and remembers what was asked and told: for the tests of
// organizing the bookmarks (the bookmark manager, the bookmarks bar's
// context menu, the bubble).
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
    std::optional<ImportPlace> AskImportPlace(QWidget* /*parent*/, BookmarkStore& /*store*/,
                                              const QString& title) override
    {
        // As AskFolder() from the bar; the box as set.
        folder_titles << title;
        folder_initials << BookmarkStore::kBar;
        if (!chosen_folder) {
            return std::nullopt;
        }
        return ImportPlace{*chosen_folder, skip_existing};
    }
    std::optional<QString> AskImportFile(QWidget* /*parent*/) override
    {
        ++import_files_asked;
        return import_file;
    }
    std::optional<QString> AskExportFile(QWidget* /*parent*/, const QString& initial) override
    {
        export_initials << initial;
        return export_file;
    }
    void ShowInformation(QWidget* /*parent*/, const QString& title, const QString& text) override
    {
        informed << title + QStringLiteral(": ") + text;
    }
    void ShowWarning(QWidget* /*parent*/, const QString& title, const QString& text) override
    {
        warned << title + QStringLiteral(": ") + text;
    }

    std::optional<QString> name;                     // AskFolderName()'s answer; none: cancelled
    bool confirm = false;                            // ConfirmDeleteFolder()'s
    std::optional<BookmarkStore::Id> chosen_folder;  // AskFolder()'s; none: cancelled
    bool skip_existing = false;                      // AskImportPlace()'s box
    std::optional<QString> import_file;              // AskImportFile()'s; none: cancelled
    std::optional<QString> export_file;              // AskExportFile()'s; none: cancelled
    QStringList titles;
    QStringList initials;
    QStringList asked_to_delete;
    QStringList folder_titles;
    QList<BookmarkStore::Id> folder_initials;
    int import_files_asked = 0;
    QStringList export_initials;
    QStringList informed;  // "title: text" of each, in order
    QStringList warned;
};

}  // namespace tsuzuku
