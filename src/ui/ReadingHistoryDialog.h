#pragma once

#include <QDialog>
#include <QIcon>
#include <QList>
#include <QSet>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <functional>
#include <memory>

#include "library/ReadingHistory.h"
#include "vfs/VfsPath.h"

class QAction;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace tsuzuku {

// The whole reading history (docs/milestones/M30-startup-history.md, 設計重點
// 3.3, 圖 2; M30-01～M30-03): every entry kept, the newest first, under the
// heading of the day it was read (HistoryDayText()), each with the time,
// its name, the folder it is in and the page read to (look D of the
// mock-ups: no column headers, no frame, a line under each heading). The
// headings are not chosen: the arrows go past them. The field above the
// list leaves the entries whose path holds what is typed, compared as the
// thumbnails' search compares (NameFilter), and the headings of those left.
// A double click, Enter or Open opens one, and the window closes; Delete
// removes those selected, Clear All every entry (asked first). The entries
// whose location is gone (deleted, a drive not there) are drawn faint:
// checked in the background each time the rows are made, as a network drive
// that does not answer would stop the window. Not modal: the history may
// change while it shows, and the list follows.
class ReadingHistoryDialog : public QDialog {
    Q_OBJECT

public:
    // Asks before the whole history, of count entries, is cleared: true to
    // clear (ConfirmClearReadingHistory(), the tests' own).
    using ConfirmClear = std::function<bool(QWidget* parent, int count)>;

    // What a row holds, besides its text (an entry's name, a heading's day):
    // the entry it is of (-1 for a heading), whether its location is gone,
    // the time, the folder and the page as drawn, whether it is an archive.
    enum Role {
        EntryRole = Qt::UserRole + 1,
        GoneRole,
        TimeRole,
        FolderRole,
        PageRole,
        ArchiveRole,
    };

    // history must outlive the dialog.
    explicit ReadingHistoryDialog(ReadingHistory& history, QWidget* parent = nullptr);
    // Stops the check of the locations, and waits for the one being checked.
    ~ReadingHistoryDialog() override;

    void SetConfirmClear(ConfirmClear confirm) { confirm_clear_ = std::move(confirm); }

    // The locations of the rows the field leaves, in their order (tests).
    QList<VfsPath> GetShownLocations() const;
    // The headings the field leaves, in their order (tests).
    QStringList GetShownHeadings() const;
    // The row of location's entry (tests): none if it is not listed.
    QTreeWidgetItem* GetRow(const VfsPath& location) const;
    // Whether the row of location is drawn as gone (tests).
    bool IsGone(const VfsPath& location) const;
    // For tests: waits until the locations are checked, and takes what was
    // found.
    void WaitForCheck();

signals:
    // An entry was opened (a double click, Enter, Open): its location. The
    // window has closed.
    void OpenRequested(const tsuzuku::VfsPath& location);

protected:
    // Enter on the list: the entry opened, on every system. ↑, ↓, PageUp and
    // PageDown in the field: through the list, the focus staying there.
    bool eventFilter(QObject* watched, QEvent* event) override;
    // The rows as the history is now (today's times as of now), the field
    // empty, the newest chosen; the locations checked again.
    void showEvent(QShowEvent* event) override;
    // The check of the locations stopped: nothing to show it on.
    void hideEvent(QHideEvent* event) override;

private:
    class RowDelegate;

    // The rows again from the history: those chosen kept chosen, the field's
    // text applied; the locations checked while the window shows.
    void UpdateRows();
    // The widths the entries' parts are drawn in, for the rows and the
    // list's width: the name as wide as the longest, at most 2/5 of the list.
    void UpdateWidths();
    // The entry of item (-1 for a heading), and the rows of the entries.
    static int EntryOf(const QTreeWidgetItem* item);
    QList<QTreeWidgetItem*> EntryRows() const;
    // Shows the rows whose path holds every word of the field's text; the
    // current row the first shown when it is not shown, none chosen that is
    // not shown (Delete would remove what is not seen).
    void Filter();
    void UpdateActions();
    // The rows selected, in order.
    QList<int> SelectedRows() const;
    void OpenSelected();
    // Removes the entries of the rows selected; the row shown after them
    // chosen next, else the one before them.
    void DeleteSelected();
    void ClearAll();
    void ShowContextMenu(const QPoint& pos);
    // Checks in the background whether the hosts of the rows not checked
    // since the window showed are there (their own files or folders: in an
    // archive, the archive), after those asked for before; told back one by
    // one, those found as before not told. Not those on a network drive: one
    // that does not answer would hold the check for long, and the program
    // closing waits for it (code review); they are never drawn faint.
    void CheckLocations();
    void OnChecked(quint64 generation, const QString& host, bool gone);
    // The row of each host marked as gone or not.
    void MarkGone();

    ReadingHistory& history_;
    ConfirmClear confirm_clear_;
    QLineEdit* search_ = nullptr;
    QTreeWidget* tree_ = nullptr;
    RowDelegate* delegate_ = nullptr;
    QAction* open_ = nullptr;
    QAction* delete_ = nullptr;
    QAction* clear_ = nullptr;
    QPushButton* open_button_ = nullptr;
    QIcon folder_icon_;  // shared by the rows: one drawing each
    QIcon archive_icon_;
    QIcon faint_folder_icon_;
    QIcon faint_archive_icon_;
    QList<VfsPath> locations_;  // each entry's, as listed
    QList<QString> paths_;      // each entry's path, normalized for the field (NameFilter)
    QSet<QString> gone_;        // the hosts found gone
    QSet<QString> checked_;     // the hosts checked, or to be, since the window showed
    QThreadPool pool_;          // the check of the locations, one host at a time
    // Of the checks asked for: those of an older one stop and are not told.
    std::shared_ptr<std::atomic<quint64>> check_generation_ =
        std::make_shared<std::atomic<quint64>>(0);
};

// The question before the whole reading history, of count entries, is
// cleared (the window's Clear All, the History menu's Clear Reading History):
// true to clear. Cancel is the default, as it cannot be undone.
bool ConfirmClearReadingHistory(QWidget* parent, int count);

}  // namespace tsuzuku
