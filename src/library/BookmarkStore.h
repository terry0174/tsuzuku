#pragma once

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <optional>

#include "library/ReadingHistory.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

// The bookmarks (docs/project_plan.md, 書籤; docs/milestones/
// M18-bookmarks.md): a tree of bookmarks and folders, the bookmarks bar at
// its top. A bookmark keeps a location as the location bar shows it: a
// folder or an archive, or a page of one with the mode it was seen in. Kept
// in bookmarks.json in the data folder and written at once on each change:
// bookmarks change seldom. Use it from the main thread.
class BookmarkStore : public QObject {
    Q_OBJECT

public:
    // An item's id, for as long as the program runs (not written): the bar,
    // the menus and the bookmark manager name items with it.
    using Id = quint64;
    // The bookmarks bar, the folder at the top of the tree.
    static constexpr Id kBar = 0;

    // The mode a page was seen in, to open it in again; as the reading
    // history's.
    using Mode = ReadingHistory::Mode;

    // The page of a bookmark made in the preview or reading mode.
    struct Page {
        QString name;               // its file name
        int index = 0;              // its index (from 0): the page when the name is gone
        Mode mode = Mode::Preview;  // the mode it was seen in

        friend bool operator==(const Page&, const Page&) = default;
    };

    // A bookmark or a folder.
    struct Item {
        Id id = kBar;
        bool folder = false;
        QString name;
        QDateTime added;  // in UTC
        // A bookmark's: the folder or archive (the book of the page).
        VfsPath location;
        std::optional<Page> page;  // none: the folder or archive itself
        // A folder's: what is in it, in order.
        QList<Item> children;
    };

    // What Load() found; the caller logs it.
    struct LoadResult {
        QString backup_file;   // where an unreadable file was moved; empty if none
        QStringList warnings;  // problems found, in English (for the log)
    };

    explicit BookmarkStore(QString file_path, QObject* parent = nullptr);

    // Reads the file; a missing one is no bookmarks. A file that cannot be
    // parsed is renamed to bookmarks.json.bad-<date>-<time>, as settings.json
    // is, and the bookmarks start empty; items that are not valid are
    // skipped.
    LoadResult Load();

    // The bookmarks bar: the folder at the top.
    const Item& GetBar() const { return bar_; }
    // The item id; null when there is none (removed).
    const Item* Find(Id id) const;
    // The folder id is in; none for the bar or an unknown id.
    std::optional<Id> GetParent(Id id) const;
    // The first bookmark, in the order of the tree, of location (compared as
    // IsSameLocation() does) and of the page named page_name, or of the
    // folder or archive itself without one: the bookmark the star shows.
    const Item* FindBookmark(const VfsPath& location,
                             const std::optional<QString>& page_name) const;

    // Adds a bookmark into folder (the bar when it is not a folder) at
    // position, the end when it is negative or past it; gives its id.
    Id AddBookmark(const QString& name, const VfsPath& location, std::optional<Page> page,
                   Id folder, int position = -1);
    // Adds a folder, as AddBookmark() does.
    Id AddFolder(const QString& name, Id folder, int position = -1);
    // Renames an item (not the bar); false when there is none.
    bool Rename(Id id, const QString& name);
    // Moves id into folder at position among its items without id, the end
    // when negative or past it. Refused (false) for the bar, an unknown id
    // or folder, and a folder into itself or a folder in it.
    bool Move(Id id, Id folder, int position);
    // Moves ids into folder, in their order, before the item now at row of
    // it (counted with those moved: where a drop between rows lands); at the
    // end when row is negative or past it. Each as Move(), those refused
    // left where they are; true when one moved.
    bool MoveBefore(const QList<Id>& ids, Id folder, int row);
    // Removes an item, a folder with all in it; not the bar.
    bool Remove(Id id);

    // The folders chosen last, the most recent first, at most
    // kRecentFolders (M18-04: the bubble lists them, as Chrome's); those gone
    // are left out. The bar may be one of them.
    static constexpr int kRecentFolders = 5;
    QList<Id> GetRecentFolders() const;
    // The folder chosen last, where a new bookmark goes (docs/milestones/
    // M18-bookmarks.md, 待確認問題 5): the first of GetRecentFolders(); the
    // bar when none was or they are gone.
    Id GetLastFolder() const;
    // folder first among the recent ones. Not a folder: unchanged.
    void SetLastFolder(Id folder);

    // Writes the bookmarks now. Refused, without replacing the file, when
    // the file could not be read or moved aside, as settings.json is.
    bool Save(QString* error = nullptr);

    // Whether changes are written (on unless set): off, the bookmarks are
    // kept in memory only, and the file stays as it is (--screenshot, which
    // must not change the user's bookmarks).
    void SetSaveEnabled(bool enabled) { save_enabled_ = enabled; }

    QString GetFilePath() const { return file_path_; }

signals:
    // The items changed (added, renamed, moved, removed); also the last
    // folder.
    void Changed();

private:
    Item* FindItem(Id id);
    // The folder holding id, and id's position in it; null for none.
    Item* FindParent(Id id, int* position);
    Id NextId() { return next_id_++; }
    // Changed(), and written when that is on (the error logged).
    void OnChanged();

    QString file_path_;
    Item bar_;
    Id next_id_ = kBar + 1;
    QList<Id> recent_folders_;   // the most recent first; maybe gone since
    bool save_refused_ = false;  // the file could not be read or moved aside
    bool save_enabled_ = true;
};

}  // namespace tsuzuku
