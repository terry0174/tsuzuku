#pragma once

#include <QDateTime>
#include <QJsonArray>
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
    // How deep folders go, those on the bar 1: deeper ones read or
    // imported are skipped. Far more than anyone makes, and far below
    // what the JSON parser reads (1024 levels, two a folder): the file is
    // always read again.
    static constexpr int kMaxDepth = 100;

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
        // Read, but not written back: a later version may keep what this one
        // does not know (docs/milestones/M31-bug-fixes.md).
        bool later_version = false;
    };

    // Why ReadBookmarksFile() refused a file. A folder has its own, to be
    // told as such, not with the log's reason (M18.5-R2, as the shortcuts).
    enum class FileError { CannotRead, Folder, TooLarge, NotJson, NoBookmarks };
    // A file of bookmarks to import is at most this large (some tens of
    // thousands of bookmarks): a larger one, chosen by mistake (a video),
    // is not read into memory.
    static constexpr qint64 kMaxFileSize = 16 * 1024 * 1024;
    // At most this many bookmarks and folders imported at a time (LB-05,
    // M31.5): a file of kMaxFileSize may hold hundreds of thousands. More,
    // none (ImportResult::too_many).
    static constexpr int kMaxImportItems = 10000;
    // The warnings kept of a file read (each one logged), the items skipped
    // past them counted (ImportResult::skipped).
    static constexpr int kMaxWarnings = 100;

    // What Import() added; the caller tells the user and logs the warnings.
    struct ImportResult {
        Id folder = kBar;       // where they were added, at its end
        QList<Id> items;        // the items added there, in order
        int bookmarks = 0;      // the bookmarks added, those in the folders too
        int folders = 0;        // the folders added, those in the folders too
        int existing = 0;       // the bookmarks left out as bookmarked already
        QStringList warnings;   // the items skipped, in English (for the log)
        int skipped = 0;        // the items skipped, all of them (kMaxWarnings)
        bool too_many = false;  // more than kMaxImportItems: none imported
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
    // from renamed (or moved) to to in Tsuzuku (docs/milestones/
    // M31-bug-fixes.md): the bookmarks of it or in it by the new path, a
    // page's name when the page itself was; their names kept. Changed()
    // (and written) when any changed.
    void RenamePaths(const QString& from, const QString& to);
    // Renames an item (not the bar); false when there is none.
    bool Rename(Id id, const QString& name);
    // Moves id into folder at position among its items without id, the end
    // when negative or past it. Refused (false) for the bar, an unknown id
    // or folder, and a folder into itself or a folder in it. Where it is
    // already, true without a change (no Changed()).
    bool Move(Id id, Id folder, int position);
    // Moves ids into folder, in their order, before the item now at row of
    // it (counted with those moved: where a drop between rows lands); at the
    // end when row is negative or past it. Each as Move(), those refused
    // left where they are; true when one moved, or was there already.
    bool MoveBefore(const QList<Id>& ids, Id folder, int row);
    // Removes an item, a folder with all in it; not the bar.
    bool Remove(Id id);
    // Removes every bookmark FindBookmark() takes for location and
    // page_name, wherever it is (M18-12: the star's Remove, as Chrome's);
    // how many.
    int RemoveBookmarks(const VfsPath& location, const std::optional<QString>& page_name);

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

    // Writes every bookmark to path as bookmarks.json is written, but the
    // folders chosen last (M18-07: the bookmark manager's Export…).
    bool Export(const QString& path, QString* error = nullptr) const;
    // The bookmarks bar of the file path, to import: as Export() writes it,
    // or a bookmarks.json (a byte order mark at the start is skipped, as an
    // editor may write it). None when it cannot be read, is larger than
    // kMaxFileSize, is not JSON, or has no bookmarks bar; then error is set,
    // and reason to why in English (for the log).
    static std::optional<QJsonArray> ReadBookmarksFile(const QString& path,
                                                       FileError* error = nullptr,
                                                       QString* reason = nullptr);
    // Adds the items of bar (ReadBookmarksFile()'s) at the end of folder,
    // the bar when it is not a folder (M18-07): read as Load() reads them,
    // those not valid skipped (folders deeper than kMaxDepth there too),
    // with new ids. skip_existing (M18-12): a bookmark FindBookmark() finds
    // already is left out, and one twice in bar the second time; then the
    // folders with no bookmark left are left out too (those empty in bar
    // as well: the same file imported again adds nothing).
    ImportResult Import(const QJsonArray& bar, Id folder, bool skip_existing = false);
    // What Import() would add of bar on the bar, adding nothing (no items):
    // whether there is something to import, before asking where it goes.
    static ImportResult Preview(const QJsonArray& bar);

    // Whether changes are written (on unless set): off, the bookmarks are
    // kept in memory only, and the file stays as it is (--screenshot, which
    // must not change the user's bookmarks).
    void SetSaveEnabled(bool enabled) { save_enabled_ = enabled; }

    // Changes are not written: the file could not be read or moved aside, or
    // is of a later version (Load()).
    bool IsSaveRefused() const { return save_refused_; }

    QString GetFilePath() const { return file_path_; }
    // The last write failed (SaveFailed()); a later Save() may succeed.
    bool IsSaveFailing() const { return failing_; }

    // The changes made between them written and told once, at the end
    // (LB-07, M31.5): many bookmarks added at a time. Nested, the outer ones.
    void BeginChanges();
    void EndChanges();

signals:
    // The items changed (added, renamed, moved, removed); also the last
    // folder.
    void Changed();
    // Writing failed (not refused: Load() told), the first time since it was
    // last written (docs/milestones/M31-bug-fixes.md): why, in English.
    void SaveFailed(const QString& why);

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
    bool kept_as_bak_ = false;   // KeepAsBak() done since Load()
    bool save_enabled_ = true;
    int changes_depth_ = 0;           // BeginChanges() not ended
    bool changed_meanwhile_ = false;  // OnChanged() then, for EndChanges()
    bool failing_ = false;            // the last write failed: SaveFailed() told it
};

}  // namespace tsuzuku
