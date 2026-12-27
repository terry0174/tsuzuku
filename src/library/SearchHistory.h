#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

namespace tsuzuku {

// The texts searched for in the thumbnails (docs/milestones/
// M29-search-covers-sort.md, 設計重點 2.6), or found in the folder tree, a
// history of its own (docs/milestones/M29.5-tree-jump-redo.md, M29.5-07):
// newest first, each once, at most kMaxEntries; the search bar (the find
// bar) goes through them with Up and Down. Kept in a file in the data
// folder, as the reading history is (search_history.json,
// tree_find_history.json), written a while after a change (and when the
// program ends). Use it from the main thread.
class SearchHistory : public QObject {
    Q_OBJECT

public:
    static constexpr int kMaxEntries = 20;
    // How long after a change it is written, unless set (SetSaveDelay()).
    static constexpr int kSaveDelayMs = 3000;

    // What Load() found; the caller logs it.
    struct LoadResult {
        QString backup_file;   // where an unreadable file was moved; empty if none
        QStringList warnings;  // problems found, in English (for the log)
        // Read, but not written back: a later version may keep what this one
        // does not know (docs/milestones/M31-bug-fixes.md).
        bool later_version = false;
    };

    explicit SearchHistory(QString file_path, QObject* parent = nullptr);
    // Writes a change still waiting to be written.
    ~SearchHistory() override;

    // Reads the file; a missing one is an empty history. A file that cannot
    // be parsed is renamed to search_history.json.bad-<date>-<time>, as the
    // reading history is, and the history starts empty; entries that are not
    // texts are skipped.
    LoadResult Load();

    // Newest first, at most kMaxEntries.
    const QStringList& GetEntries() const { return entries_; }

    // text was searched for (Enter, or a result opened; typing paused, the
    // field left: docs/milestones/M29-search-covers-sort.md, M29-06): first,
    // without the spaces at its ends; the same text before goes, so does
    // replacing (a text kept on the way, which text was typed on from:
    // 「特」, then 「特典」), and the oldest past kMaxEntries. Nothing for a
    // text of spaces only.
    void Add(const QString& text, const QString& replacing = QString());

    // Forgets every entry, and writes that at once.
    void Clear();

    // Writes the history now if it changed since it was written. Refused,
    // without replacing the file, when the file could not be read or moved
    // aside.
    bool Save(QString* error = nullptr);

    // Writes now what changed, as Save() does, and logs why when it cannot.
    void SaveNow();

    // A change waits to be written.
    bool IsSavePending() const { return dirty_; }

    // Whether changes are written (on unless set): off, the history is kept
    // in memory only (--screenshot).
    void SetSaveEnabled(bool enabled);

    // How long after a change it is written (tests).
    void SetSaveDelay(int ms) { save_timer_.setInterval(ms); }

    QString GetFilePath() const { return file_path_; }

signals:
    // The entries changed.
    void Changed();
    // The file was written.
    void Saved();

private:
    // The entries changed: Changed(), and written after the save delay.
    void OnChanged();

    QString file_path_;
    QStringList entries_;
    QTimer save_timer_;
    bool dirty_ = false;
    bool save_refused_ = false;  // the file could not be read or moved aside
    bool save_enabled_ = true;
};

}  // namespace tsuzuku
