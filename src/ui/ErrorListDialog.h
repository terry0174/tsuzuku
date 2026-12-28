#pragma once

#include <QDialog>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>

#include <optional>

#include "diagnostics/LoadError.h"
#include "vfs/VfsError.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

class QLabel;
class QTextEdit;
class QTreeWidget;
class QTreeWidgetItem;

namespace tsuzuku {

class ErrorCenter;

// The error list (docs/milestones/M10-progress-diagnostics.md, 圖 3): what
// could not be read in the current folder or archive (images, archives that
// cannot be opened, folders that cannot be listed), the names in an archive
// that could not be decoded, or why the location itself cannot be listed. A
// window beside the main one, which tells it the location; the read errors
// come from the ErrorCenter, also while the list is hidden (the status bar
// counts them). Rows can be copied as text with tabs between the fields; a
// double-click asks for the row's item.
class ErrorListDialog : public QDialog {
    Q_OBJECT

public:
    // errors must outlive the dialog.
    explicit ErrorListDialog(ErrorCenter& errors, QWidget* parent = nullptr);

    // The location now, its items as listed (none while it is being listed)
    // and why it could not be listed: the list starts again, from the errors
    // the ErrorCenter has. Only of the items listed: those of items gone
    // (deleted, moved away, renamed) are not (docs/milestones/
    // M31-bug-fixes.md). results: the results of a search of the subfolders
    // shown, whose errors are listed too, after the items.
    void SetLocation(const VfsPath& location, const QList<VfsNode>& items,
                     const std::optional<VfsError>& error, const QList<VfsNode>& results = {});

    int GetCount() const { return static_cast<int>(rows_.size()); }

    // How far the check of the items not made yet is (the thumbnail
    // service's): done of total. Said after the count until it is done.
    void SetProgress(int done, int total);

    // The rows as copied: a line with the names of the fields, then a line
    // for each row, with tabs between the fields; only the selected rows when
    // selected_only.
    QString GetText(bool selected_only = false) const;

signals:
    // The number of rows changed.
    void CountChanged(int count);
    // A row was double-clicked: its item, or the location for its own error.
    void ItemActivated(const tsuzuku::VfsPath& path);
    // The list was shown or hidden: the items are checked while it is shown.
    void ShownChanged(bool shown);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    // A font changed while hidden: sized by it again (R3-U05, M31.5).
    void changeEvent(QEvent* event) override;
    // Enter on a row: its item, as a double click (R3-U07, M31.5).
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Row {
        VfsPath path;  // the item; the location for its own error
        QString name;
        QString reason;
        QString format;         // the format and decoder
        QString message;        // the library's or system's, in English
        QString details;        // everything, for the field under the list
        int order = 0;          // where the item is listed: the location's own error first
        bool name_row = false;  // the name could not be decoded (an item may also fail to load)
    };

    void OnErrorReported(const LoadError& error);
    // Whether error is of an item of the location.
    bool IsHere(const LoadError& error) const;
    // Adds row in the order of the items, unless the list has an error of
    // its item already (the names that cannot be decoded are listed once,
    // by SetLocation()): where it went, or -1.
    qsizetype AddRow(Row row);
    Row RowOf(const LoadError& error) const;
    static QTreeWidgetItem* MakeItem(const Row& row);
    // The size and the columns' widths in lines of the font, within the
    // screen (R3-U05, M31.5): at 32 points as many lines as at the usual size.
    void FitToFont();
    // The rows selected, in the order listed: from the selection, not by
    // looking each item up (AP-02, M31.5).
    QList<qsizetype> GetSelectedRows() const;
    // The paths of the rows selected.
    QSet<VfsPath> GetSelectedPaths() const;
    // The item of the row asked for (ItemActivated()).
    void ActivateRow(qsizetype row);
    // Shows all the rows again, with those of selected selected, and the count.
    void UpdateView(const QSet<VfsPath>& selected);
    // The count, and how far the check is.
    void UpdateSummary();
    void ShowDetails();

    ErrorCenter& errors_;
    VfsPath location_;
    // The items listed and the results shown, by LocationKey(): only their
    // errors are (IsHere()).
    QSet<QString> listed_;
    QHash<VfsPath, int> order_;      // the items' places
    QHash<VfsPath, QString> names_;  // the items' names as shown
    QList<Row> rows_;                // as the tree lists them
    QSet<VfsPath> failed_;           // the items with an error row
    int checked_ = 0;                // SetProgress()
    int to_check_ = 0;
    QLabel* summary_ = nullptr;
    QTreeWidget* tree_ = nullptr;
    QTextEdit* details_ = nullptr;
};

}  // namespace tsuzuku
