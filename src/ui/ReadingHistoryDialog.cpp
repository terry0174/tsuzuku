#include "ui/ReadingHistoryDialog.h"

#include <QAction>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHeaderView>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QShowEvent>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

#include "core/NameFilter.h"
#include "ui/Icons.h"
#include "ui/ReadingHistoryText.h"
#include "vfs/VfsNode.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace tsuzuku {

namespace {

// A row whose location is gone, on its name: drawn faint.
constexpr int kGoneRole = Qt::UserRole + 1;

// The rows as the list draws them: a gone one's text faint (the palette's
// disabled text, so that it follows the theme), the folder shortened in the
// middle as paths are.
class RowDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (index.column() == ReadingHistoryDialog::FolderColumn) {
            option->textElideMode = Qt::ElideMiddle;
        }
        if (index.siblingAtColumn(ReadingHistoryDialog::NameColumn).data(kGoneRole).toBool()) {
            option->palette.setColor(QPalette::Text,
                                     option->palette.color(QPalette::Disabled, QPalette::Text));
        }
    }
};

bool IsArchive(const VfsPath& location)
{
    return KindFromFileName(location.GetName()) == NodeKind::Archive;
}

// Whether host is on a network drive: a share (//server/share), or on
// Windows a drive mapped to one. Told without asking the network.
bool IsOnNetwork(const QString& host)
{
    if (host.startsWith(QLatin1String("//")) || host.startsWith(QLatin1String("\\\\"))) {
        return true;
    }
#ifdef Q_OS_WIN
    if (host.size() >= 2 && host.at(1) == u':' && host.at(0).isLetter()) {
        const std::wstring root = QStringLiteral("%1:\\").arg(host.at(0)).toStdWString();
        return GetDriveTypeW(root.c_str()) == DRIVE_REMOTE;
    }
#endif
    return false;
}

}  // namespace

ReadingHistoryDialog::ReadingHistoryDialog(ReadingHistory& history, QWidget* parent)
    : QDialog(parent),
      history_(history),
      confirm_clear_(ConfirmClearReadingHistory),
      folder_icon_(ThemedIcon(QStringLiteral("folder"))),
      archive_icon_(ThemedIcon(QStringLiteral("archive"))),
      faint_folder_icon_(FaintThemedIcon(QStringLiteral("folder"))),
      faint_archive_icon_(FaintThemedIcon(QStringLiteral("archive")))
{
    setWindowTitle(tr("All Reading History"));
    pool_.setMaxThreadCount(1);

    open_ = new QAction(tr("&Open"), this);
    delete_ = new QAction(tr("&Delete"), this);
    delete_->setShortcut(QKeySequence::Delete);
    clear_ = new QAction(tr("C&lear All…"), this);
    // The field again, its text chosen (as the thumbnails' search).
    auto* find = new QAction(this);
    find->setShortcut(QKeySequence::Find);
    // Delete wherever the focus is: the field takes it first, as text.
    addActions({delete_, find});
    connect(open_, &QAction::triggered, this, &ReadingHistoryDialog::OpenSelected);
    connect(delete_, &QAction::triggered, this, &ReadingHistoryDialog::DeleteSelected);
    connect(clear_, &QAction::triggered, this, &ReadingHistoryDialog::ClearAll);

    search_ = new QLineEdit(this);
    search_->setObjectName(QStringLiteral("historySearchField"));
    search_->setPlaceholderText(tr("Search"));
    search_->setClearButtonEnabled(true);
    search_->installEventFilter(this);
    connect(search_, &QLineEdit::textChanged, this, &ReadingHistoryDialog::Filter);
    connect(find, &QAction::triggered, this, [this] {
        search_->setFocus();
        search_->selectAll();
    });

    tree_ = new QTreeWidget(this);
    tree_->setObjectName(QStringLiteral("historyList"));
    tree_->setRootIsDecorated(false);
    tree_->setUniformRowHeights(true);
    tree_->setAllColumnsShowFocus(true);
    tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree_->setSelectionBehavior(QAbstractItemView::SelectRows);
    tree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->setItemDelegate(new RowDelegate(tree_));
    tree_->setHeaderLabels({tr("Name"), tr("Folder"), tr("Page"), tr("Mode"), tr("Time")});
    // The name takes the room left; the folder as wide as set (a long path
    // shortened), the rest as wide as their texts.
    QHeaderView* header = tree_->header();
    header->setStretchLastSection(false);
    header->setSectionResizeMode(NameColumn, QHeaderView::Stretch);
    header->setSectionResizeMode(FolderColumn, QHeaderView::Interactive);
    for (const int column : {PageColumn, ModeColumn, TimeColumn}) {
        header->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    }
    tree_->headerItem()->setTextAlignment(PageColumn, Qt::AlignRight | Qt::AlignVCenter);
    tree_->installEventFilter(this);
    // A double click (Enter is eventFilter()'s).
    connect(tree_, &QTreeWidget::itemActivated, this, [this] { OpenSelected(); });
    connect(tree_, &QTreeWidget::itemSelectionChanged, this, &ReadingHistoryDialog::UpdateActions);
    connect(tree_, &QTreeWidget::customContextMenuRequested, this,
            &ReadingHistoryDialog::ShowContextMenu);

    auto* buttons = new QDialogButtonBox(this);
    open_button_ = buttons->addButton(open_->text(), QDialogButtonBox::AcceptRole);
    open_button_->setObjectName(QStringLiteral("openButton"));
    QPushButton* remove = buttons->addButton(delete_->text(), QDialogButtonBox::ActionRole);
    remove->setObjectName(QStringLiteral("deleteButton"));
    QPushButton* clear = buttons->addButton(clear_->text(), QDialogButtonBox::ActionRole);
    clear->setObjectName(QStringLiteral("clearAllButton"));
    QPushButton* close = buttons->addButton(QDialogButtonBox::Close);
    close->setObjectName(QStringLiteral("closeButton"));
    // Clicked, the buttons leave the focus where it was (the list's rows
    // chosen, the field's text): Tab reaches them.
    for (QPushButton* button : {open_button_, remove, clear, close}) {
        button->setFocusPolicy(Qt::TabFocus);
    }
    // The default: Enter in the field opens the row chosen (the first shown).
    open_button_->setDefault(true);
    connect(open_button_, &QPushButton::clicked, open_, &QAction::trigger);
    connect(remove, &QPushButton::clicked, delete_, &QAction::trigger);
    connect(clear, &QPushButton::clicked, clear_, &QAction::trigger);
    connect(open_, &QAction::enabledChanged, open_button_, &QPushButton::setEnabled);
    connect(delete_, &QAction::enabledChanged, remove, &QPushButton::setEnabled);
    connect(clear_, &QAction::enabledChanged, clear, &QPushButton::setEnabled);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(search_);
    layout->addWidget(tree_);
    layout->addWidget(buttons);

    // As large as some forty characters of its font are wide, within the
    // screen (32 points: larger).
    ensurePolished();
    const int line = fontMetrics().height();
    QSize size(52 * line, 34 * line);
    if (const QScreen* screen = parent != nullptr ? parent->screen() : this->screen()) {
        size = size.boundedTo(screen->availableGeometry().size() * 0.8);
    }
    resize(size);
    tree_->setColumnWidth(FolderColumn, size.width() / 4);

    // The rows follow the history while shown; made again when it shows.
    connect(&history_, &ReadingHistory::Changed, this, [this] {
        if (isVisible()) {
            UpdateRows();
        }
    });
    UpdateRows();
}

ReadingHistoryDialog::~ReadingHistoryDialog()
{
    ++*check_generation_;  // the one running stops after its host (a local one)
    pool_.waitForDone();
}

QList<VfsPath> ReadingHistoryDialog::GetShownLocations() const
{
    QList<VfsPath> shown;
    for (int row = 0; row < tree_->topLevelItemCount(); ++row) {
        if (!tree_->topLevelItem(row)->isHidden()) {
            shown << locations_.at(row);
        }
    }
    return shown;
}

bool ReadingHistoryDialog::IsGone(const VfsPath& location) const
{
    const qsizetype row = locations_.indexOf(location);
    return row >= 0 && tree_->topLevelItem(int(row))->data(NameColumn, kGoneRole).toBool();
}

void ReadingHistoryDialog::WaitForCheck()
{
    pool_.waitForDone();
    QCoreApplication::sendPostedEvents(this, QEvent::MetaCall);
}

bool ReadingHistoryDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        const bool plain = (key->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
        if (watched == tree_ && plain &&
            (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)) {
            OpenSelected();
            return true;
        }
        if (watched == search_ && plain &&
            (key->key() == Qt::Key_Down || key->key() == Qt::Key_Up ||
             key->key() == Qt::Key_PageDown || key->key() == Qt::Key_PageUp)) {
            QKeyEvent moved(QEvent::KeyPress, key->key(), Qt::NoModifier);
            QCoreApplication::sendEvent(tree_, &moved);
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void ReadingHistoryDialog::showEvent(QShowEvent* event)
{
    QDialog::showEvent(event);
    if (event->spontaneous()) {
        return;  // shown again by the system (restored): as it was
    }
    {
        const QSignalBlocker blocker(search_);
        search_->clear();
    }
    tree_->clearSelection();
    checked_.clear();  // all checked again, as they are now
    UpdateRows();      // today's times as of now; the locations checked
    // The newest chosen: Enter opens it again.
    if (tree_->topLevelItemCount() > 0) {
        tree_->setCurrentItem(tree_->topLevelItem(0));
        tree_->scrollToTop();
    }
    search_->setFocus();
}

void ReadingHistoryDialog::hideEvent(QHideEvent* event)
{
    QDialog::hideEvent(event);
    ++*check_generation_;
}

void ReadingHistoryDialog::UpdateRows()
{
    // Where the list is scrolled to: kept (a page turned in the window
    // meanwhile changes the first entry; code review).
    const int scrolled = tree_->verticalScrollBar()->value();
    // Those chosen and the current one, by their locations.
    QSet<VfsPath> selected;
    for (const int row : SelectedRows()) {
        selected.insert(locations_.at(row));
    }
    std::optional<VfsPath> current;
    if (QTreeWidgetItem* item = tree_->currentItem()) {
        current = locations_.value(tree_->indexOfTopLevelItem(item));
    }

    const QSignalBlocker blocker(tree_);  // UpdateActions() once, below
    tree_->clear();
    locations_.clear();
    paths_.clear();
    const QDateTime now = QDateTime::currentDateTime();
    QList<QTreeWidgetItem*> items;
    for (const ReadingHistory::Entry& entry : history_.GetEntries()) {
        const QString path = entry.location.ToDisplayString();
        const std::optional<VfsPath> parent = entry.location.GetParent();
        auto* item = new QTreeWidgetItem(
            QStringList{entry.location.GetName(), parent ? parent->ToDisplayString() : QString(),
                        HistoryPageText(entry), HistoryModeText(entry.mode),
                        HistoryTimeText(entry.updated, now)});
        item->setToolTip(NameColumn, path);
        item->setToolTip(FolderColumn, parent ? parent->ToDisplayString() : QString());
        item->setTextAlignment(PageColumn, Qt::AlignRight | Qt::AlignVCenter);
        items << item;
        locations_ << entry.location;
        paths_ << NameFilter::Normalize(path);
    }
    tree_->addTopLevelItems(items);
    MarkGone();

    for (int row = 0; row < tree_->topLevelItemCount(); ++row) {
        if (current && locations_.at(row) == *current) {
            tree_->setCurrentItem(tree_->topLevelItem(row), 0, QItemSelectionModel::NoUpdate);
        }
    }
    for (int row = 0; row < tree_->topLevelItemCount(); ++row) {
        tree_->topLevelItem(row)->setSelected(selected.contains(locations_.at(row)));
    }
    Filter();
    // Laid out now, for the scroll bar to have its range again.
    tree_->doItemsLayout();
    tree_->verticalScrollBar()->setValue(scrolled);
    if (isVisible()) {
        CheckLocations();  // those new among them
    }
}

void ReadingHistoryDialog::Filter()
{
    const NameFilter filter(search_->text());
    QTreeWidgetItem* first = nullptr;
    for (int row = 0; row < tree_->topLevelItemCount(); ++row) {
        QTreeWidgetItem* item = tree_->topLevelItem(row);
        const bool shown = filter.MatchesNormalized(paths_.at(row));
        item->setHidden(!shown);
        if (!shown) {
            item->setSelected(false);
        } else if (first == nullptr) {
            first = item;
        }
    }
    const QTreeWidgetItem* current = tree_->currentItem();
    if (current == nullptr || current->isHidden()) {
        // The first shown, chosen: Enter in the field opens it.
        if (first != nullptr) {
            tree_->setCurrentItem(first);
        } else {
            tree_->setCurrentItem(nullptr);
        }
    }
    UpdateActions();
}

void ReadingHistoryDialog::UpdateActions()
{
    const qsizetype selected = SelectedRows().size();
    open_->setEnabled(selected == 1);
    delete_->setEnabled(selected > 0);
    clear_->setEnabled(!history_.GetEntries().isEmpty());
}

QList<int> ReadingHistoryDialog::SelectedRows() const
{
    QList<int> rows;
    for (int row = 0; row < tree_->topLevelItemCount(); ++row) {
        const QTreeWidgetItem* item = tree_->topLevelItem(row);
        if (item->isSelected() && !item->isHidden()) {
            rows << row;
        }
    }
    return rows;
}

void ReadingHistoryDialog::OpenSelected()
{
    const QList<int> rows = SelectedRows();
    if (rows.size() != 1) {
        return;
    }
    const VfsPath location = locations_.at(rows.first());
    close();
    emit OpenRequested(location);
}

void ReadingHistoryDialog::DeleteSelected()
{
    const QList<int> rows = SelectedRows();
    if (rows.isEmpty()) {
        return;
    }
    QList<VfsPath> locations;
    for (const int row : rows) {
        locations << locations_.at(row);
    }
    // Chosen next: the row shown after the last of them, else the one shown
    // before the first.
    std::optional<VfsPath> next;
    for (int row = rows.last() + 1; row < tree_->topLevelItemCount() && !next; ++row) {
        if (!tree_->topLevelItem(row)->isHidden()) {
            next = locations_.at(row);
        }
    }
    for (int row = rows.first() - 1; row >= 0 && !next; --row) {
        if (!tree_->topLevelItem(row)->isHidden()) {
            next = locations_.at(row);
        }
    }
    history_.Remove(locations);  // the rows again (Changed())
    if (next) {
        const qsizetype row = locations_.indexOf(*next);
        if (row >= 0) {
            tree_->setCurrentItem(tree_->topLevelItem(int(row)));
        }
    }
    UpdateActions();
}

void ReadingHistoryDialog::ClearAll()
{
    const auto count = static_cast<int>(history_.GetEntries().size());
    if (count > 0 && confirm_clear_(this, count)) {
        history_.Clear();
    }
}

void ReadingHistoryDialog::ShowContextMenu(const QPoint& pos)
{
    QTreeWidgetItem* item = tree_->itemAt(pos);
    if (item == nullptr) {
        return;
    }
    // On a row not chosen: that one alone, as the file explorer.
    if (!item->isSelected()) {
        tree_->setCurrentItem(item);
    }
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("historyMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (open_->isEnabled()) {
        menu->addAction(open_);
        menu->addSeparator();
    }
    menu->addAction(delete_);
    menu->popup(tree_->viewport()->mapToGlobal(pos));
}

void ReadingHistoryDialog::CheckLocations()
{
    QStringList hosts;
    for (const VfsPath& location : std::as_const(locations_)) {
        if (!checked_.contains(location.host) && !IsOnNetwork(location.host)) {
            checked_.insert(location.host);
            hosts << location.host;
        }
    }
    if (hosts.isEmpty()) {
        return;
    }
    const quint64 generation = *check_generation_;
    // Waited for when the window is destroyed (the destructor): local hosts
    // only, quick.
    pool_.start([this, generation, current = check_generation_, hosts, known = gone_] {
        for (const QString& host : hosts) {
            if (*current != generation) {
                return;  // hidden since
            }
            const bool gone = !QFileInfo::exists(host);
            if (gone != known.contains(host)) {
                QMetaObject::invokeMethod(
                    this, [this, generation, host, gone] { OnChecked(generation, host, gone); },
                    Qt::QueuedConnection);
            }
        }
    });
}

void ReadingHistoryDialog::OnChecked(quint64 generation, const QString& host, bool gone)
{
    if (generation != *check_generation_) {
        return;  // hidden since
    }
    if (gone) {
        gone_.insert(host);
    } else {
        gone_.remove(host);
    }
    MarkGone();
}

void ReadingHistoryDialog::MarkGone()
{
    for (int row = 0; row < tree_->topLevelItemCount(); ++row) {
        QTreeWidgetItem* item = tree_->topLevelItem(row);
        const VfsPath& location = locations_.at(row);
        const bool gone = gone_.contains(location.host);
        if (item->data(NameColumn, kGoneRole).toBool() == gone &&
            !item->icon(NameColumn).isNull()) {
            continue;
        }
        item->setData(NameColumn, kGoneRole, gone);
        const bool archive = IsArchive(location);
        item->setIcon(NameColumn, gone ? (archive ? faint_archive_icon_ : faint_folder_icon_)
                                       : (archive ? archive_icon_ : folder_icon_));
        const QString path = location.ToDisplayString();
        item->setToolTip(NameColumn,
                         gone ? tr("%1\nThis location cannot be found.").arg(path) : path);
    }
}

bool ConfirmClearReadingHistory(QWidget* parent, int count)
{
    QMessageBox box(parent);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(ReadingHistoryDialog::tr("Clear Reading History"));
    box.setText(
        count == 1
            ? ReadingHistoryDialog::tr("Clear the one entry of the reading history?")
            : ReadingHistoryDialog::tr("Clear all %1 entries of the reading history?").arg(count));
    box.setInformativeText(ReadingHistoryDialog::tr("This cannot be undone."));
    QPushButton* clear = box.addButton(ReadingHistoryDialog::tr("C&lear"), QMessageBox::AcceptRole);
    QPushButton* cancel = box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(cancel);  // Enter does not clear by mistake
    box.exec();
    return box.clickedButton() == clear;
}

}  // namespace tsuzuku
