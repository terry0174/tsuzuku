#include "ui/FileProgressDialog.h"

#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

#include "core/FileJob.h"
#include "ui/SizeText.h"

namespace tsuzuku {

namespace {

// The steps of the bar: the counts may not fit in an int.
constexpr int kBarSteps = 1000;
// The width of the dialog, in average characters; a long name is shortened
// in the middle.
constexpr int kWidthChars = 60;

// The item as the user knows it, with the folder it is in: "第1卷\001.jpg".
QString ItemText(const QString& path)
{
    const QFileInfo info(path);
    const QString folder = info.dir().dirName();
    return QDir::toNativeSeparators(folder.isEmpty() ? info.fileName()
                                                     : folder + u'/' + info.fileName());
}

}  // namespace

FileProgressDialog::FileProgressDialog(FileJob& job, const QString& title, const QString& doing,
                                       QWidget* parent)
    : QDialog(parent), job_(&job), doing_(doing)
{
    setWindowTitle(title);
    setWindowModality(Qt::WindowModal);

    current_ = new QLabel(this);
    current_->setObjectName(QStringLiteral("progressCurrent"));
    current_->setTextFormat(Qt::PlainText);
    // A long name does not widen the dialog.
    current_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    bar_ = new QProgressBar(this);
    bar_->setObjectName(QStringLiteral("progressBar"));
    bar_->setTextVisible(false);
    counts_ = new QLabel(this);
    counts_->setObjectName(QStringLiteral("progressCounts"));
    counts_->setTextFormat(Qt::PlainText);
    cancel_ = new QPushButton(tr("Cancel"), this);
    cancel_->setObjectName(QStringLiteral("progressCancel"));
    // Enter does not cancel by mistake.
    cancel_->setAutoDefault(false);

    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(cancel_);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(current_);
    layout->addWidget(bar_);
    layout->addWidget(counts_);
    layout->addLayout(buttons);
    setMinimumWidth(fontMetrics().averageCharWidth() * kWidthChars);

    connect(cancel_, &QPushButton::clicked, this, &FileProgressDialog::reject);
    connect(&job, &FileJob::ProgressChanged, this, &FileProgressDialog::OnProgress);
    connect(&job, &FileJob::Finished, this, [this] {
        show_timer_.stop();
        hide();
        deleteLater();
    });
    show_timer_.setSingleShot(true);
    connect(&show_timer_, &QTimer::timeout, this, [this] {
        if (job_ != nullptr && job_->IsRunning()) {
            open();
        }
    });
    show_timer_.start(kShowDelayMs);
    OnProgress(job.GetProgress());  // what it reported so far
}

void FileProgressDialog::reject()
{
    if (job_ != nullptr) {
        job_->Cancel();
    }
    cancel_->setEnabled(false);
    cancel_->setText(tr("Canceling…"));
}

void FileProgressDialog::OnProgress(const FileProgress& progress)
{
    if (progress.total_items <= 0) {
        current_->setText(tr("Counting the items…"));
        bar_->setRange(0, 0);  // moving to and fro
        counts_->clear();
        return;
    }
    if (!progress.current.isEmpty()) {
        const int width = current_->isVisible() ? current_->width() : minimumWidth();
        current_->setText(current_->fontMetrics().elidedText(doing_.arg(ItemText(progress.current)),
                                                             Qt::ElideMiddle, width));
    }
    // The bytes when there are: a large file takes longer than a small one.
    const double done =
        progress.total_bytes > 0
            ? static_cast<double>(progress.done_bytes) / static_cast<double>(progress.total_bytes)
            : static_cast<double>(progress.done_items) / static_cast<double>(progress.total_items);
    bar_->setRange(0, kBarSteps);
    bar_->setValue(static_cast<int>(std::clamp(done, 0.0, 1.0) * kBarSteps + 0.5));
    const QLocale locale;
    const QString items =
        tr("%1 of %2 items done")
            .arg(locale.toString(progress.done_items), locale.toString(progress.total_items));
    counts_->setText(progress.total_bytes > 0
                         ? tr("%1, %2 of %3")
                               .arg(items, FileSizeText(progress.done_bytes, locale),
                                    FileSizeText(progress.total_bytes, locale))
                         : items);
}

}  // namespace tsuzuku
