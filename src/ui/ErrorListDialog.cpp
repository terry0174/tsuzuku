#include "ui/ErrorListDialog.h"

#include <QAction>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDir>
#include <QGuiApplication>
#include <QHeaderView>
#include <QItemSelection>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStringList>
#include <QTextEdit>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

#include "diagnostics/ErrorCenter.h"
#include "ui/Appearance.h"
#include "ui/ErrorText.h"
#include "ui/PlainText.h"
#include "utils/Paths.h"

namespace tsuzuku {

namespace {

// path as IsSameLocation() compares paths, to look up.
QString LocationKey(const VfsPath& path)
{
    const QString host = QDir::cleanPath(path.host);
    return (kPathCase == Qt::CaseInsensitive ? host.toCaseFolded() : host) + QChar(0) + path.inner;
}

// A field of a copied row: on one line, without tabs.
QString Field(QString text)
{
    for (QChar& c : text) {
        if (c == u'\t' || c == u'\n' || c == u'\r') {
            c = u' ';
        }
    }
    return text;
}

}  // namespace

ErrorListDialog::ErrorListDialog(ErrorCenter& errors, QWidget* parent)
    : QDialog(parent), errors_(errors)
{
    summary_ = new QLabel(this);
    summary_->setObjectName(QStringLiteral("summary"));

    tree_ = new QTreeWidget(this);
    tree_->setObjectName(QStringLiteral("errors"));
    tree_->setRootIsDecorated(false);
    tree_->setUniformRowHeights(true);
    tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree_->setHeaderLabels({tr("Name"), tr("Reason"), tr("Format and decoder"), tr("Message")});
    tree_->header()->setStretchLastSection(true);
    tree_->installEventFilter(this);
    connect(tree_, &QTreeWidget::itemSelectionChanged, this, &ErrorListDialog::ShowDetails);
    connect(tree_, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* item) { ActivateRow(tree_->indexOfTopLevelItem(item)); });
    // Ctrl+C: the rows selected, as "Copy All" copies them all.
    auto* copy_selected = new QAction(tree_);
    copy_selected->setShortcut(QKeySequence::Copy);
    copy_selected->setShortcutContext(Qt::WidgetShortcut);
    connect(copy_selected, &QAction::triggered, this,
            [this] { QGuiApplication::clipboard()->setText(GetText(true)); });
    tree_->addAction(copy_selected);

    details_ = new QTextEdit(this);
    details_->setObjectName(QStringLiteral("details"));
    details_->setReadOnly(true);
    details_->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);

    auto* splitter = new QSplitter(Qt::Vertical, this);
    splitter->addWidget(tree_);
    splitter->addWidget(details_);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);

    auto* buttons = new QDialogButtonBox(this);
    QPushButton* copy = buttons->addButton(tr("Copy &All"), QDialogButtonBox::ActionRole);
    copy->setObjectName(QStringLiteral("copyAllButton"));
    // Enter goes to a row's item, or closes the list: it does not put the
    // whole list on the clipboard, over what was there (R3-U07, M31.5).
    copy->setAutoDefault(false);
    QPushButton* close = buttons->addButton(tr("Close"), QDialogButtonBox::RejectRole);
    close->setObjectName(QStringLiteral("closeButton"));
    close->setDefault(true);
    connect(copy, &QPushButton::clicked, this,
            [this] { QGuiApplication::clipboard()->setText(GetText()); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(summary_);
    layout->addWidget(splitter, 1);
    layout->addWidget(buttons);

    connect(&errors_, &ErrorCenter::ErrorReported, this, &ErrorListDialog::OnErrorReported);
    UpdateView({});
    FitToFont();
}

void ErrorListDialog::FitToFont()
{
    // 760 × 460 and columns of 200, 200 and 160 at the usual size (15 pixels
    // a line), as before; at 32 points within the screen, the columns as
    // much narrower as the window is.
    constexpr int kWidth = 51;
    const QSize size = SizeInLines(*this, kWidth, 31);
    resize(size);
    const int line = fontMetrics().height();
    const double scale = static_cast<double>(size.width()) / (kWidth * line);
    tree_->setColumnWidth(0, qRound(13 * line * scale));
    tree_->setColumnWidth(1, qRound(13 * line * scale));
    tree_->setColumnWidth(2, qRound(11 * line * scale));
}

void ErrorListDialog::SetLocation(const VfsPath& location, const QList<VfsNode>& items,
                                  const std::optional<VfsError>& error,
                                  const QList<VfsNode>& results)
{
    const QSet<VfsPath> selected = GetSelectedPaths();  // the same location listed again
    location_ = location;
    checked_ = 0;
    to_check_ = 0;
    order_.clear();
    names_.clear();
    listed_.clear();
    // The items, then the results shown (docs/milestones/M31-bug-fixes.md).
    int order = 0;
    for (const QList<VfsNode>* nodes : {&items, &results}) {
        for (const VfsNode& node : *nodes) {
            order_.insert(node.path, order++);
            names_.insert(node.path, node.name);
            listed_.insert(LocationKey(node.path));
        }
    }
    rows_.clear();
    failed_.clear();
    if (error) {
        Row row;
        row.path = location;
        row.name = location.GetName();
        row.reason = ListingErrorText(*error);
        row.message = ListingDetail(*error);  // not what the reason says already
        row.order = -1;
        QStringList details{tr("Location: %1").arg(location.ToDisplayString()),
                            tr("Reason: %1").arg(row.reason)};
        if (!row.message.isEmpty()) {
            details << tr("Message: %1").arg(row.message);
        }
        row.details = details.join(u'\n');
        rows_ << row;
    }
    for (const VfsNode& node : items) {
        if (node.name_unreadable) {
            // A name in an archive that could not be read at all (M31.5,
            // ARC-06): listed by its place.
            Row row;
            row.path = node.path;
            row.name = node.name;
            row.reason = tr("The name cannot be read");
            row.message = tr("Listed by its place in the archive");
            row.order = order_.value(node.path);
            row.name_row = true;
            row.details = QStringList{tr("Location: %1").arg(node.path.ToDisplayString()),
                                      tr("Reason: %1").arg(row.reason), row.message}
                              .join(u'\n');
            AddRow(row);
            continue;
        }
        if (node.undecoded_name.isEmpty()) {
            continue;
        }
        // A name in an archive with bytes that could not be decoded (M9).
        Row row;
        row.path = node.path;
        row.name = node.name;
        row.reason = tr("The name cannot be decoded as %1").arg(node.name_encoding);
        row.message = QString::fromLatin1(node.undecoded_name.toHex(' ').toUpper());
        row.order = order_.value(node.path);
        row.name_row = true;
        row.details = QStringList{tr("Location: %1").arg(node.path.ToDisplayString()),
                                  tr("Reason: %1").arg(row.reason),
                                  tr("Bytes as stored: %1").arg(row.message)}
                          .join(u'\n');
        AddRow(row);
    }
    for (const LoadError& reported : errors_.GetErrors()) {
        if (IsHere(reported)) {
            AddRow(RowOf(reported));
        }
    }
    UpdateView(selected);
}

QString ErrorListDialog::GetText(bool selected_only) const
{
    QStringList lines{QStringList{tr("Name"), tr("Location"), tr("Reason"),
                                  tr("Format and decoder"), tr("Message")}
                          .join(u'\t')};
    for (qsizetype i = 0; i < rows_.size(); ++i) {
        if (selected_only && !tree_->topLevelItem(static_cast<int>(i))->isSelected()) {
            continue;
        }
        const Row& row = rows_[i];
        lines << QStringList{Field(row.name), Field(row.path.ToDisplayString()), Field(row.reason),
                             Field(row.format), Field(row.message)}
                     .join(u'\t');
    }
    return lines.join(u'\n');
}

void ErrorListDialog::OnErrorReported(const LoadError& error)
{
    if (!IsHere(error)) {
        return;
    }
    // In its place, the rows listed as they are: thousands may come one by
    // one (a folder of broken files).
    const qsizetype row = AddRow(RowOf(error));
    if (row < 0) {
        return;
    }
    tree_->insertTopLevelItem(static_cast<int>(row), MakeItem(rows_.at(row)));
    UpdateSummary();
    emit CountChanged(GetCount());
}

bool ErrorListDialog::IsHere(const LoadError& error) const
{
    // Only the items listed now, and the results shown: not those deleted,
    // moved away or renamed since (docs/milestones/M31-bug-fixes.md). The
    // errors of another location are gone from the ErrorCenter.
    return !location_.host.isEmpty() && listed_.contains(LocationKey(error.path));
}

ErrorListDialog::Row ErrorListDialog::RowOf(const LoadError& error) const
{
    Row row;
    row.path = error.path;
    row.name = names_.value(error.path, error.path.GetName());
    row.reason = ReasonText(error);
    row.format = FormatAndDecoder(error);
    row.message = Detail(error);
    row.order = order_.value(error.path, static_cast<int>(order_.size()));
    QStringList details{tr("Location: %1").arg(error.path.ToDisplayString()),
                        tr("Reason: %1").arg(row.reason),
                        tr("Stage: %1").arg(StageText(error.stage))};
    if (!error.detected_format.isEmpty()) {
        details << tr("Format: %1").arg(error.detected_format);
    }
    if (!error.decoder.isEmpty()) {
        details << tr("Decoder: %1").arg(error.decoder);
    }
    if (!row.message.isEmpty()) {
        details << tr("Message: %1").arg(row.message);
    }
    row.details = details.join(u'\n');
    return row;
}

qsizetype ErrorListDialog::AddRow(Row row)
{
    // Once per item: a page fails in the preview mode as its thumbnail did.
    if (!row.name_row) {
        if (failed_.contains(row.path)) {
            return -1;
        }
        failed_.insert(row.path);
    }
    const auto place =
        std::upper_bound(rows_.begin(), rows_.end(), row,
                         [](const Row& a, const Row& b) { return a.order < b.order; });
    const qsizetype index = place - rows_.begin();
    rows_.insert(place, std::move(row));
    return index;
}

QTreeWidgetItem* ErrorListDialog::MakeItem(const Row& row)
{
    auto* item = new QTreeWidgetItem({row.name, row.reason, row.format, row.message});
    item->setToolTip(0, PlainToolTip(row.path.ToDisplayString()));
    return item;
}

QList<qsizetype> ErrorListDialog::GetSelectedRows() const
{
    QList<qsizetype> rows;
    for (const QModelIndex& index : tree_->selectionModel()->selectedRows()) {
        if (index.row() < rows_.size()) {
            rows << index.row();
        }
    }
    std::sort(rows.begin(), rows.end());
    return rows;
}

QSet<VfsPath> ErrorListDialog::GetSelectedPaths() const
{
    QSet<VfsPath> paths;
    for (const qsizetype row : GetSelectedRows()) {
        paths.insert(rows_.at(row).path);
    }
    return paths;
}

void ErrorListDialog::ActivateRow(qsizetype row)
{
    if (row >= 0 && row < rows_.size()) {
        emit ItemActivated(rows_.at(row).path);
    }
}

void ErrorListDialog::UpdateView(const QSet<VfsPath>& selected)
{
    setWindowTitle(location_.host.isEmpty() ? tr("Error List")
                                            : tr("Error List - %1").arg(location_.GetName()));
    UpdateSummary();
    {
        // The rows and their selection at once, the details shown once after:
        // each row selected on its own showed the details of all those before
        // it again, thousands of times with thousands of rows (AP-02, M31.5).
        const QSignalBlocker blocker(tree_);
        tree_->clear();
        QList<QTreeWidgetItem*> items;
        items.reserve(rows_.size());
        for (const Row& row : std::as_const(rows_)) {
            items << MakeItem(row);
        }
        tree_->addTopLevelItems(items);
        QItemSelection selection;
        const QAbstractItemModel* model = tree_->model();
        for (qsizetype first = 0; first < rows_.size(); ++first) {
            if (!selected.contains(rows_.at(first).path)) {
                continue;
            }
            qsizetype last = first;  // a run of rows selected
            while (last + 1 < rows_.size() && selected.contains(rows_.at(last + 1).path)) {
                ++last;
            }
            selection.select(model->index(static_cast<int>(first), 0),
                             model->index(static_cast<int>(last), 0));
            first = last;
        }
        tree_->selectionModel()->select(selection,
                                        QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
    ShowDetails();
    emit CountChanged(GetCount());
}

void ErrorListDialog::SetProgress(int done, int total)
{
    checked_ = done;
    to_check_ = total;
    UpdateSummary();
}

void ErrorListDialog::showEvent(QShowEvent* event)
{
    QDialog::showEvent(event);
    emit ShownChanged(true);
}

void ErrorListDialog::hideEvent(QHideEvent* event)
{
    QDialog::hideEvent(event);
    emit ShownChanged(false);
}

void ErrorListDialog::changeEvent(QEvent* event)
{
    QDialog::changeEvent(event);
    // Shown, it keeps the size it has (the user's, perhaps).
    if (event->type() == QEvent::FontChange && !isVisible()) {
        FitToFont();
    }
}

bool ErrorListDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == tree_ && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        // On no row: on to the dialog, whose default button closes it.
        if (enter && (key->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier &&
            tree_->currentIndex().isValid()) {
            ActivateRow(tree_->currentIndex().row());
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void ErrorListDialog::UpdateSummary()
{
    const QString count =
        rows_.isEmpty() ? tr("No errors")
                        : (GetCount() == 1 ? tr("%1 error") : tr("%1 errors")).arg(GetCount());
    summary_->setText(
        checked_ < to_check_
            ? tr("%1 (checked %2 of %3 items)").arg(count).arg(checked_).arg(to_check_)
            : count);
}

void ErrorListDialog::ShowDetails()
{
    QStringList details;
    for (const qsizetype row : GetSelectedRows()) {
        details << rows_.at(row).details;
    }
    details_->setPlainText(details.join(QStringLiteral("\n\n")));
}

}  // namespace tsuzuku
