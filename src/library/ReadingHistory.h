#pragma once

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "vfs/VfsPath.h"

namespace tsuzuku {

// The reading history (docs/project_plan.md, 閱讀歷史): the folders and
// archives read last in the preview mode, newest first, each with the page
// seen last. The menu of the same name goes back to them, and the thumbnail
// view marks the first one with its page. It is kept in history.json in the
// data folder: a change is written a moment later, so that pages turned in a
// row are written once, and Save() writes at once (the location changes, the
// program ends). Use it from the main thread.
class ReadingHistory : public QObject {
    Q_OBJECT

public:
    // How many entries it keeps unless set (SetMaxEntries()): 10 before
    // docs/milestones/M30-startup-history.md (設計重點 3.1).
    static constexpr int kDefaultMaxEntries = 200;
    // The most kept when loaded, whatever GetMaxEntries() (docs/milestones/
    // M31-bug-fixes.md): the largest the settings allow.
    static constexpr int kLargestMaxEntries = 1000;
    // How long after a change it is written, unless set (SetSaveDelay()).
    static constexpr int kSaveDelayMs = 3000;

    // The mode a book was read in, to open it in again (M14); "preview" or
    // "reading" in the file, the preview mode when it says neither (written
    // before M14).
    enum class Mode { Preview, Reading };

    struct Entry {
        VfsPath location;
        QString page_name;          // the file name of the page seen last
        int page_index = 0;         // its index, from 0: the page when the name is gone
        int page_count = 0;         // how many pages the location had then (total_pages)
        QDateTime updated;          // when, in UTC
        Mode mode = Mode::Preview;  // what it was read in (M14)
        // Read to the end: the last page shown, or the spread or the view
        // with it (docs/milestones/M30-startup-history.md, M30-15).
        bool finished = false;
    };

    // What Load() found; the caller logs it.
    struct LoadResult {
        QString backup_file;   // where an unreadable file was moved; empty if none
        QStringList warnings;  // problems found, in English (for the log)
        // Read, but not written back: a later version may keep what this one
        // does not know (docs/milestones/M31-bug-fixes.md).
        bool later_version = false;
    };

    explicit ReadingHistory(QString file_path, QObject* parent = nullptr);
    // Writes a change still waiting to be written.
    ~ReadingHistory() override;

    // Reads the file; a missing one is an empty history. A file that cannot
    // be parsed is renamed to history.json.bad-<date>-<time>, as settings.json
    // is, and the history starts empty; entries that are not valid are
    // skipped.
    LoadResult Load();

    // Newest first, at most GetMaxEntries().
    const QList<Entry>& GetEntries() const { return entries_; }

    // How many entries it keeps, at least one (viewer.reading_history.
    // max_entries): those past it are dropped, the oldest, now (written after
    // the save delay, as a page turned) and when loaded. Set before Load(),
    // for as many of the file's entries to be kept.
    void SetMaxEntries(int count);
    int GetMaxEntries() const { return max_entries_; }

    // The entry of location (IsSameLocation()), or null.
    const Entry* Find(const VfsPath& location) const;

    // The page at page_index (from 0) of the page_count pages of location,
    // named page_name, was seen in mode, read to the end or not (finished,
    // M30-15): the location's entry comes first,
    // and the oldest goes past GetMaxEntries(). Written after the save delay,
    // unless the first entry says so already. Nothing for a location without
    // pages.
    void Update(const VfsPath& location, const QString& page_name, int page_index, int page_count,
                Mode mode = Mode::Preview, bool finished = false);

    // from renamed (or moved) to to in Tsuzuku (docs/milestones/
    // M31-bug-fixes.md): the entries at it or in it by the new path, the
    // page's name when the page itself was; two at the same location after,
    // the newer kept. Changed() when any changed.
    void RenamePaths(const QString& from, const QString& to);
    // Forgets every entry, and writes that at once.
    void Clear();

    // Forgets the entries of locations (IsSameLocation()), and writes that at
    // once, as Clear() does (docs/milestones/M30-startup-history.md, 設計重點
    // 3.3: those chosen in the whole history deleted). Nothing when none of
    // them is listed.
    void Remove(const QList<VfsPath>& locations);

    // Writes the history now if it changed since it was written. Refused,
    // without replacing the file, when the file could not be read or moved
    // aside, as settings.json is.
    bool Save(QString* error = nullptr);

    // Writes now what changed, as Save() does, and logs why when it cannot
    // (the location changes, the window closes); not when it refuses to,
    // which Load() told.
    void SaveNow();

    // A change waits to be written.
    bool IsSavePending() const { return dirty_; }

    // Changes are not written: the file could not be read or moved aside, or
    // is of a later version (Load()).
    bool IsSaveRefused() const { return save_refused_; }

    // Whether changes are written (on unless set): off, the history is kept
    // in memory only, and the file stays as it is (--screenshot, which must
    // not change the history of the user's program).
    void SetSaveEnabled(bool enabled);

    // How long after a change it is written (tests).
    void SetSaveDelay(int ms) { save_timer_.setInterval(ms); }

    QString GetFilePath() const { return file_path_; }

signals:
    // The entries changed.
    void Changed();
    // The file was written.
    void Saved();
    // Writing failed (not refused: Load() told), the first time since it was
    // last written (docs/milestones/M31-bug-fixes.md): why, in English.
    void SaveFailed(const QString& why);

private:
    // The entries changed: Changed(), and written after the save delay.
    void OnChanged();

    QString file_path_;
    QList<Entry> entries_;
    int max_entries_ = kDefaultMaxEntries;
    QTimer save_timer_;
    bool dirty_ = false;
    bool save_refused_ = false;  // the file could not be read or moved aside
    bool save_enabled_ = true;
    bool kept_as_bak_ = false;  // KeepAsBak() done since Load()
    bool failing_ = false;      // the last write failed: SaveFailed() told it
    // Loaded past max_entries_ (as many as kLargestMaxEntries): kept until the
    // limit changes.
    int loaded_count_ = 0;
};

}  // namespace tsuzuku
