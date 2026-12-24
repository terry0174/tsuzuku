#pragma once

#include <QKeySequence>
#include <QList>
#include <QScrollArea>

#include "library/ReadingHistory.h"
#include "vfs/VfsPath.h"

class QLabel;
class QPushButton;
class QVBoxLayout;

namespace tsuzuku {

class WelcomeBook;

// The welcome screen (docs/milestones/M30-startup-history.md, 設計重點 2,
// 圖 1): in the thumbnails' place while no location is open (the first
// time, the last location gone, its folder deleted). The program's name;
// opening a folder or a file; the newest books of the reading history, each
// opened at its page in its mode, and the whole history; links to the user
// guide, the keys and the settings. A column as wide as the font makes it,
// in the middle, scrolled in a small window. Tab goes through its buttons,
// books and links, Enter or Space opens the one with the focus; the view
// given the focus gives it to Open Folder.
class WelcomeView : public QScrollArea {
    Q_OBJECT

public:
    explicit WelcomeView(QWidget* parent = nullptr);

    // The books listed, the newest first: kRecentHistoryEntries of entries
    // at most. With none, it says there is no reading history yet, without
    // the link to the whole history. Listed as it shows (today's times as of
    // then).
    void SetEntries(const QList<ReadingHistory::Entry>& entries);
    // The key of the whole history, said beside its link; none for none.
    void SetAllHistoryKey(const QKeySequence& key);

    // The locations of the books listed, in order (tests).
    QList<VfsPath> GetListedLocations() const;

signals:
    void OpenFolderRequested();
    void OpenFileRequested();
    // A book listed was chosen: its location.
    void EntryRequested(const tsuzuku::VfsPath& location);
    void AllHistoryRequested();
    void UserGuideRequested();
    void ShortcutsRequested();
    void SettingsRequested();

protected:
    // Enter and Space for its buttons, books and links, before the keys of
    // the thumbnail mode around it (Open, of no item there; code review).
    bool event(QEvent* event) override;
    // A new font: the column's width and the books' columns again.
    void changeEvent(QEvent* event) override;
    void showEvent(QShowEvent* event) override;
    // No menu: there is no location to act on (as before M30).
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    // The rows of the books from entries_, the focus kept on the same row.
    void UpdateBooks();
    // The column as wide as the font makes it; the books' page and time as
    // wide as the widest of them.
    void UpdateWidths();

    QWidget* column_ = nullptr;
    QLabel* logo_ = nullptr;
    QPushButton* open_folder_ = nullptr;
    QPushButton* open_file_ = nullptr;
    QVBoxLayout* books_layout_ = nullptr;
    QList<WelcomeBook*> books_;
    QLabel* no_history_ = nullptr;
    QPushButton* all_history_ = nullptr;
    QList<ReadingHistory::Entry> entries_;
    QKeySequence all_history_key_;
    bool books_stale_ = false;  // entries_ set while hidden
};

}  // namespace tsuzuku
