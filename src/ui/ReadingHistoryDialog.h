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

namespace tsuzuku {

// The whole reading history (docs/milestones/M30-startup-history.md, 設計重點
// 3.3, 圖 2): every entry kept, the newest first, each with its name, the
// folder it is in, the page read to, the mode and when. The field above the
// list leaves the entries whose path holds what is typed, compared as the
// thumbnails' search compares (NameFilter). A double click, Enter or Open
// opens one, and the window closes; Delete removes those selected, Clear All
// every entry (asked first). The entries whose location is gone (deleted, a
// drive not there) are drawn faint: checked in the background each time the
// rows are made, as a network drive that does not answer would stop the
// window. Not modal: the history may change while it shows, and the list
// follows.
class ReadingHistoryDialog : public QDialog {
    Q_OBJECT

public:
    // Asks before the whole history, of count entries, is cleared: true to
    // clear (ConfirmClearReadingHistory(), the tests' own).
    using ConfirmClear = std::function<bool(QWidget* parent, int count)>;

    // The list's columns.
    enum Column { NameColumn, FolderColumn, PageColumn, ModeColumn, TimeColumn };

    // history must outlive the dialog.
    explicit ReadingHistoryDialog(ReadingHistory& history, QWidget* parent = nullptr);
    // Stops the check of the locations, and waits for the one being checked.
    ~ReadingHistoryDialog() override;

    void SetConfirmClear(ConfirmClear confirm) { confirm_clear_ = std::move(confirm); }

    // The locations of the rows the field leaves, in their order (tests).
    QList<VfsPath> GetShownLocations() const;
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

private:
    // The rows again from the history: those chosen kept chosen, the field's
    // text applied; the locations checked while the window shows.
    void UpdateRows();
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
    // Checks in the background whether each of the hosts is there (their
    // own files or folders: in an archive, the archive), in place of a check
    // still running; told back one by one, those found as before not told.
    void CheckLocations();
    void OnChecked(quint64 run, const QString& host, bool gone);
    // The row of each host marked as gone or not.
    void MarkGone();

    ReadingHistory& history_;
    ConfirmClear confirm_clear_;
    QLineEdit* search_ = nullptr;
    QTreeWidget* tree_ = nullptr;
    QAction* open_ = nullptr;
    QAction* delete_ = nullptr;
    QAction* clear_ = nullptr;
    QPushButton* open_button_ = nullptr;
    QIcon folder_icon_;  // shared by the rows: one drawing each
    QIcon archive_icon_;
    QIcon faint_folder_icon_;
    QIcon faint_archive_icon_;
    QList<VfsPath> locations_;  // each row's, as listed
    QList<QString> paths_;      // each row's path, normalized for the field (NameFilter)
    QSet<QString> gone_;        // the hosts found gone
    QThreadPool pool_;          // the check of the locations
    std::shared_ptr<std::atomic<bool>> stop_check_;
    quint64 check_run_ = 0;
};

// The question before the whole reading history, of count entries, is
// cleared (the window's Clear All, the History menu's Clear Reading History):
// true to clear. Cancel is the default, as it cannot be undone.
bool ConfirmClearReadingHistory(QWidget* parent, int count);

}  // namespace tsuzuku
