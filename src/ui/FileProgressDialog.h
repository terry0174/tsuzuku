#pragma once

#include <QDialog>
#include <QPointer>
#include <QString>
#include <QTimer>

class QLabel;
class QProgressBar;
class QPushButton;

namespace tsuzuku {

class FileJob;
struct FileProgress;

// The progress of a long file operation (docs/milestones/
// M6.5-file-management.md, 圖 4): the item being handled, a bar, and how many
// items (and bytes) are done; Cancel stops it. Shown only when the operation
// takes longer than kShowDelayMs, so that a quick one does not flash a dialog;
// while shown, it blocks the window. It deletes itself once the operation is
// done.
class FileProgressDialog : public QDialog {
    Q_OBJECT

public:
    static constexpr int kShowDelayMs = 500;

    // Follows job, which has started. title: what it does; doing: what is
    // done to the item being handled, with %1 for it ("Copying %1").
    FileProgressDialog(FileJob& job, const QString& title, const QString& doing, QWidget* parent);

    // Esc and the close button cancel, as Cancel does: the dialog stays until
    // the work has stopped.
    void reject() override;

private:
    void OnProgress(const FileProgress& progress);

    QPointer<FileJob> job_;
    QString doing_;
    QLabel* current_ = nullptr;
    QProgressBar* bar_ = nullptr;
    QLabel* counts_ = nullptr;
    QPushButton* cancel_ = nullptr;
    QTimer show_timer_;
};

}  // namespace tsuzuku
