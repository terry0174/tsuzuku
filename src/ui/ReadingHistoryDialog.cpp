#include "ui/ReadingHistoryDialog.h"
#include "ui/PlainText.h"

#include <QAction>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QScrollBar>
#include <QShowEvent>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

#include "core/NameFilter.h"
#include "ui/Appearance.h"
#include "ui/Icons.h"
#include "ui/InterfaceStyle.h"
#include "ui/ReadingHistoryText.h"
#include "ui/Theme.h"
#include "vfs/VfsNode.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace tsuzuku {

namespace {

// The room of a row (look D of the mock-ups, M30-02), in pixels of the
// system's font (larger with a larger font): the rows' sides; between an
// entry's parts; above and under a heading (more above all but the first);
// an entry's height beyond its line.
constexpr int kSide = 8;
constexpr int kInside = 10;
constexpr int kGap = 14;
constexpr int kHeadingAbove = 18;
constexpr int kFirstHeadingAbove = 6;
constexpr int kHeadingUnder = 8;
constexpr int kEntryRoom = 10;
// Under a heading's line, beyond the room an entry's selection keeps within
// its row: the first entry chosen not against the line (M30-10).
constexpr int kUnderLine = 3;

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

// The rows as the list draws them (look D, M30-02): a heading in bold with a
// line under it; an entry's time, icon and name, the folder (shortened in
// the middle, as paths are) and the page at the right, the time, the folder
// and the page in the secondary text's colour; a gone one faint. Chosen: in
// the dark theme on the accent, in the light one on light gray (M30-04).
// Where the keys are, chosen or not: a frame as large as the selection, of
// the accent in the light theme, the style's (faint) in the dark one; no
// other across the row (M30-10).
class ReadingHistoryDialog::RowDelegate : public QStyledItemDelegate {
public:
    RowDelegate(QTreeWidget* view, const QIcon* folder, const QIcon* archive,
                const QIcon* faint_folder, const QIcon* faint_archive)
        : QStyledItemDelegate(view),
          view_(view),
          folder_(folder),
          archive_(archive),
          faint_folder_(faint_folder),
          faint_archive_(faint_archive)
    {
    }

    void SetWidths(int time, int name, int page)
    {
        time_width_ = time;
        name_width_ = name;
        page_width_ = page;
    }

    QSize sizeHint(const QStyleOptionViewItem& /*option*/, const QModelIndex& index) const override
    {
        const int line = view_->fontMetrics().height();
        if (index.data(EntryRole).toInt() < 0) {
            const bool first = index.row() == 0;
            return {0, Px(first ? kFirstHeadingAbove : kHeadingAbove) + line + Px(kHeadingUnder) +
                           Px(kUnderLine)};
        }
        return {0, line + Px(kEntryRoom)};
    }

    // pixels of the system's font, as large as the font is larger.
    int Px(int pixels) const { return qRound(pixels * InterfaceStyle::Scale(view_)); }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        const ThemeColors& colors = CurrentTheme();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect row = option.rect;
        const QFontMetrics metrics(view_->font());
        const int line = metrics.height();
        const int left = row.left() + Px(kSide);
        const int right = row.right() - Px(kSide);
        if (index.data(EntryRole).toInt() < 0) {
            QFont bold = view_->font();
            bold.setBold(true);
            painter->setFont(bold);
            painter->setPen(colors.text);
            const int under = row.bottom() - Px(kUnderLine);  // the line's
            const QRect text(left + 2, under - Px(kHeadingUnder) - line, right - left - 4, line);
            painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter,
                              QFontMetrics(bold).elidedText(index.data().toString(), Qt::ElideRight,
                                                            text.width()));
            painter->setPen(QPen(colors.border, 1));
            painter->drawLine(QPointF(left, under + 0.5), QPointF(right, under + 0.5));
            painter->restore();
            return;
        }

        // The selection, then time | icon name | folder | page.
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool active = option.state.testFlag(QStyle::State_Active);
        const QRectF area(left + 0.5, row.top() + 1.5, right - left, row.height() - 3);
        QColor text = colors.text;
        QColor secondary = colors.text_secondary;
        bool white_icons = false;
        if (selected) {
            painter->setPen(Qt::NoPen);
            if (colors.dark) {
                painter->setBrush(option.palette.color(
                    active ? QPalette::Active : QPalette::Inactive, QPalette::Highlight));
                text = secondary = option.palette.color(QPalette::HighlightedText);
                white_icons = true;
            } else {
                painter->setBrush(active ? colors.list_selection : colors.list_inactive_selection);
                text = active ? colors.list_selection_text : colors.list_inactive_selection_text;
            }
            painter->drawRoundedRect(area, 4, 4);
        }
        if (option.state.testFlag(QStyle::State_HasFocus) && view_->currentIndex() == index) {
            if (colors.dark) {
                QStyleOptionFocusRect focus;
                focus.QStyleOption::operator=(option);
                focus.rect = area.toAlignedRect();
                focus.state |= QStyle::State_KeyboardFocusChange;
                focus.backgroundColor =
                    option.palette.color(selected ? QPalette::Highlight : QPalette::Base);
                view_->style()->drawPrimitive(QStyle::PE_FrameFocusRect, &focus, painter, view_);
            } else {
                painter->setPen(QPen(colors.accent, 1));
                painter->setBrush(Qt::NoBrush);
                painter->drawRoundedRect(area, 4, 4);
            }
        }
        const bool gone = index.data(GoneRole).toBool();
        if (gone) {
            text = secondary = option.palette.color(QPalette::Disabled, QPalette::Text);
        }
        const int top = static_cast<int>(area.top()) + (static_cast<int>(area.height()) - line) / 2;
        painter->setFont(view_->font());
        const int gap = Px(kGap);
        int x = left + Px(kInside);
        painter->setPen(secondary);
        painter->drawText(QRect(x, top, time_width_, line), Qt::AlignLeft | Qt::AlignVCenter,
                          index.data(TimeRole).toString());
        x += time_width_ + gap;
        const bool archive = index.data(ArchiveRole).toBool();
        const QIcon& icon =
            gone ? (archive ? *faint_archive_ : *faint_folder_) : (archive ? *archive_ : *folder_);
        // As the lists' icons, larger with a larger font (InterfaceStyle).
        const int icon_size = view_->style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, view_);
        icon.paint(painter, QRect(x, top + (line - icon_size) / 2, icon_size, icon_size),
                   Qt::AlignCenter, white_icons ? QIcon::Selected : QIcon::Normal);
        x += icon_size + Px(6);
        const QRect page(right - Px(kInside) - page_width_, top, page_width_, line);
        painter->drawText(page, Qt::AlignRight | Qt::AlignVCenter, index.data(PageRole).toString());
        const int name_width = std::max(0, std::min(name_width_, page.left() - gap - x));
        painter->setPen(text);
        painter->drawText(QRect(x, top, name_width, line), Qt::AlignLeft | Qt::AlignVCenter,
                          metrics.elidedText(index.data().toString(), Qt::ElideRight, name_width));
        x += name_width + gap;
        const int folder_width = std::max(0, page.left() - gap - x);
        painter->setPen(secondary);
        painter->drawText(
            QRect(x, top, folder_width, line), Qt::AlignLeft | Qt::AlignVCenter,
            metrics.elidedText(index.data(FolderRole).toString(), Qt::ElideMiddle, folder_width));
        painter->restore();
    }

private:
    QTreeWidget* view_;
    const QIcon* folder_;
    const QIcon* archive_;
    const QIcon* faint_folder_;
    const QIcon* faint_archive_;
    int time_width_ = 0;
    int name_width_ = 0;
    int page_width_ = 0;
};

ReadingHistoryDialog::ReadingHistoryDialog(ReadingHistory& history, QWidget* parent)
    : QDialog(parent),
      history_(history),
      confirm_clear_(ConfirmClearReadingHistory),
      folder_icon_(ThemedIcon(QStringLiteral("folder"))),
      archive_icon_(ThemedIcon(QStringLiteral("archive"))),
      faint_folder_icon_(FaintThemedIcon(QStringLiteral("folder"))),
      faint_archive_icon_(FaintThemedIcon(QStringLiteral("archive")))
{
    setWindowTitle(tr("Reading History Manager"));  // M32.5-05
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

    // One column drawn by the rows (look D, M30-02): no headers, no frame;
    // the headings taller than the entries.
    tree_ = new QTreeWidget(this);
    tree_->setObjectName(QStringLiteral("historyList"));
    tree_->setColumnCount(1);
    tree_->setHeaderHidden(true);
    tree_->setFrameShape(QFrame::NoFrame);
    tree_->setRootIsDecorated(false);
    tree_->setIndentation(0);
    // The frame where the keys are the rows' own, as large as their rounded
    // selection (M30-10).
    InterfaceStyle::FrameRowsItself(tree_);
    tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree_->setSelectionBehavior(QAbstractItemView::SelectRows);
    tree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);  // its rows as wide as it
    delegate_ = new RowDelegate(tree_, &folder_icon_, &archive_icon_, &faint_folder_icon_,
                                &faint_archive_icon_);
    tree_->setItemDelegate(delegate_);
    tree_->installEventFilter(this);
    tree_->viewport()->installEventFilter(this);  // its width: the parts' (UpdateWidths())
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

int ReadingHistoryDialog::EntryOf(const QTreeWidgetItem* item)
{
    return item != nullptr ? item->data(0, EntryRole).toInt() : -1;
}

QList<QTreeWidgetItem*> ReadingHistoryDialog::EntryRows() const
{
    QList<QTreeWidgetItem*> rows;
    for (int row = 0; row < tree_->topLevelItemCount(); ++row) {
        if (QTreeWidgetItem* item = tree_->topLevelItem(row); EntryOf(item) >= 0) {
            rows << item;
        }
    }
    return rows;
}

QList<VfsPath> ReadingHistoryDialog::GetShownLocations() const
{
    QList<VfsPath> shown;
    for (const QTreeWidgetItem* item : EntryRows()) {
        if (!item->isHidden()) {
            shown << locations_.at(EntryOf(item));
        }
    }
    return shown;
}

QStringList ReadingHistoryDialog::GetShownHeadings() const
{
    QStringList shown;
    for (int row = 0; row < tree_->topLevelItemCount(); ++row) {
        const QTreeWidgetItem* item = tree_->topLevelItem(row);
        if (EntryOf(item) < 0 && !item->isHidden()) {
            shown << item->text(0);
        }
    }
    return shown;
}

QTreeWidgetItem* ReadingHistoryDialog::GetRow(const VfsPath& location) const
{
    const qsizetype entry = locations_.indexOf(location);
    if (entry < 0) {
        return nullptr;
    }
    for (QTreeWidgetItem* item : EntryRows()) {
        if (EntryOf(item) == entry) {
            return item;
        }
    }
    return nullptr;
}

bool ReadingHistoryDialog::IsGone(const VfsPath& location) const
{
    const QTreeWidgetItem* item = GetRow(location);
    return item != nullptr && item->data(0, GoneRole).toBool();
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
    if (event->type() == QEvent::Resize && watched == tree_->viewport()) {
        UpdateWidths();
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
    UpdateRows();      // today's headings as of now; the locations checked
    // The newest chosen: Enter opens it again.
    if (const QList<QTreeWidgetItem*> rows = EntryRows(); !rows.isEmpty()) {
        tree_->setCurrentItem(rows.first());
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
    for (const int entry : SelectedRows()) {
        selected.insert(locations_.at(entry));
    }
    std::optional<VfsPath> current;
    if (const int entry = EntryOf(tree_->currentItem()); entry >= 0) {
        current = locations_.value(entry);
    }

    const QSignalBlocker blocker(tree_);  // UpdateActions() once, below
    tree_->clear();
    locations_.clear();
    paths_.clear();
    const QDate today = QDate::currentDate();
    QList<QTreeWidgetItem*> items;
    std::optional<QDate> day;  // of the heading last added; invalid: not known
    for (const ReadingHistory::Entry& entry : history_.GetEntries()) {
        const QDate read = entry.updated.isValid() ? entry.updated.toLocalTime().date() : QDate();
        if (!day || *day != read) {
            day = read;
            auto* heading = new QTreeWidgetItem(QStringList{HistoryDayText(read, today)});
            heading->setData(0, EntryRole, -1);
            heading->setFlags(Qt::NoItemFlags);  // not chosen, gone past
            items << heading;
        }
        const QString path = entry.location.ToDisplayString();
        const std::optional<VfsPath> parent = entry.location.GetParent();
        auto* item = new QTreeWidgetItem(QStringList{entry.location.GetName()});
        item->setData(0, EntryRole, static_cast<int>(locations_.size()));
        item->setData(0, TimeRole, HistoryClockText(entry.updated));
        item->setData(0, FolderRole, parent ? parent->ToDisplayString() : QString());
        item->setData(0, PageRole, HistoryPageText(entry));
        item->setData(0, ArchiveRole, IsArchive(entry.location));
        item->setToolTip(0, PlainToolTip(path));
        items << item;
        locations_ << entry.location;
        paths_ << NameFilter::Normalize(path);
    }
    tree_->addTopLevelItems(items);
    MarkGone();
    UpdateWidths();

    for (QTreeWidgetItem* item : EntryRows()) {
        const VfsPath& location = locations_.at(EntryOf(item));
        if (current && location == *current) {
            tree_->setCurrentItem(item, 0, QItemSelectionModel::NoUpdate);
        }
        item->setSelected(selected.contains(location));
    }
    Filter();
    // Laid out now, for the scroll bar to have its range again.
    tree_->doItemsLayout();
    tree_->verticalScrollBar()->setValue(scrolled);
    if (isVisible()) {
        CheckLocations();  // those new among them
    }
}

void ReadingHistoryDialog::UpdateWidths()
{
    const QFontMetrics metrics(tree_->font());
    int name = 0;
    int page = metrics.horizontalAdvance(QStringLiteral("000 / 000"));
    for (const QTreeWidgetItem* item : EntryRows()) {
        name = std::max(name, metrics.horizontalAdvance(item->text(0)));
        page = std::max(page, metrics.horizontalAdvance(item->data(0, PageRole).toString()));
    }
    // The name as wide as the longest, at most 2/5 of the list; the folder
    // the room left (M30-02).
    name = std::min(name, tree_->viewport()->width() * 2 / 5);
    delegate_->SetWidths(metrics.horizontalAdvance(QStringLiteral("00:00")) + 4, name, page);
    tree_->viewport()->update();
}

void ReadingHistoryDialog::Filter()
{
    const NameFilter filter(search_->text());
    QTreeWidgetItem* first = nullptr;
    QTreeWidgetItem* heading = nullptr;
    bool any_under_heading = false;
    for (int row = 0; row < tree_->topLevelItemCount(); ++row) {
        QTreeWidgetItem* item = tree_->topLevelItem(row);
        const int entry = EntryOf(item);
        if (entry < 0) {
            if (heading != nullptr) {
                heading->setHidden(!any_under_heading);
            }
            heading = item;
            any_under_heading = false;
            continue;
        }
        const bool shown = filter.MatchesNormalized(paths_.at(entry));
        item->setHidden(!shown);
        if (!shown) {
            item->setSelected(false);
        } else {
            any_under_heading = true;
            if (first == nullptr) {
                first = item;
            }
        }
    }
    if (heading != nullptr) {
        heading->setHidden(!any_under_heading);  // the last day's
    }
    const QTreeWidgetItem* current = tree_->currentItem();
    if (current == nullptr || current->isHidden() || EntryOf(current) < 0) {
        // The first shown, chosen: Enter in the field opens it.
        tree_->setCurrentItem(first);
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
    QList<int> entries;
    for (const QTreeWidgetItem* item : EntryRows()) {
        if (item->isSelected() && !item->isHidden()) {
            entries << EntryOf(item);
        }
    }
    return entries;
}

void ReadingHistoryDialog::OpenSelected()
{
    const QList<int> entries = SelectedRows();
    if (entries.size() != 1) {
        return;
    }
    const VfsPath location = locations_.at(entries.first());
    close();
    emit OpenRequested(location);
}

void ReadingHistoryDialog::DeleteSelected()
{
    const QList<int> entries = SelectedRows();
    if (entries.isEmpty()) {
        return;
    }
    QList<VfsPath> locations;
    for (const int entry : entries) {
        locations << locations_.at(entry);
    }
    // Chosen next: the entry shown after the last of them, else the one
    // shown before the first.
    const QList<QTreeWidgetItem*> rows = EntryRows();
    std::optional<VfsPath> next;
    for (qsizetype row = entries.last() + 1; row < rows.size() && !next; ++row) {
        if (!rows.at(row)->isHidden()) {
            next = locations_.at(EntryOf(rows.at(row)));
        }
    }
    for (qsizetype row = entries.first() - 1; row >= 0 && !next; --row) {
        if (!rows.at(row)->isHidden()) {
            next = locations_.at(EntryOf(rows.at(row)));
        }
    }
    history_.Remove(locations);  // the rows again (Changed())
    if (next) {
        if (QTreeWidgetItem* item = GetRow(*next)) {
            tree_->setCurrentItem(item);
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
    if (EntryOf(item) < 0) {
        return;  // none, or a heading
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
    bool changed = false;
    for (QTreeWidgetItem* item : EntryRows()) {
        const VfsPath& location = locations_.at(EntryOf(item));
        const bool gone = gone_.contains(location.host);
        if (item->data(0, GoneRole).toBool() == gone) {
            continue;
        }
        item->setData(0, GoneRole, gone);
        const QString path = location.ToDisplayString();
        item->setToolTip(
            0, PlainToolTip(gone ? tr("%1\nThis location cannot be found.").arg(path) : path));
        changed = true;
    }
    if (changed) {
        tree_->viewport()->update();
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
