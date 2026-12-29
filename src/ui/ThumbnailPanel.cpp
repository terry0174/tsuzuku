#include "ui/ThumbnailPanel.h"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QEvent>
#include <QItemSelection>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QScopeGuard>
#include <QScrollBar>
#include <QStackedLayout>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cstdlib>

#include "core/KeyboardShortcutManager.h"
#include "core/SettingSteps.h"
#include "diagnostics/LogCategories.h"
#include "image/ThumbnailService.h"
#include "ui/Appearance.h"
#include "ui/OverlayScrollBar.h"
#include "ui/PageErrorView.h"
#include "ui/SearchBar.h"
#include "ui/Theme.h"
#include "ui/ThumbnailDelegate.h"
#include "ui/ThumbnailModel.h"
#include "ui/WelcomeView.h"
#include "vfs/FolderImagesCheck.h"
#include "vfs/SubfolderSearch.h"

namespace tsuzuku {

namespace {

// Whether nodes holds the item at path, found as ThumbnailModel::FindRow()
// finds it.
bool Holds(const QList<VfsNode>& nodes, const VfsPath& path)
{
    return std::any_of(nodes.cbegin(), nodes.cend(), [&path](const VfsNode& node) {
        return node.path == path || IsSameLocation(node.path, path);
    });
}

// Whether path is one of the items dragged.
bool IsOneOf(const QList<VfsPath>& items, const VfsPath& path)
{
    return std::any_of(items.cbegin(), items.cend(),
                       [&path](const VfsPath& item) { return IsSameLocation(item, path); });
}

// Whether an item is of the kind the search bar's toggles ask for
// (docs/milestones/M29-search-covers-sort.md, 設計重點 2.1).
bool IsOfKind(NodeKind kind, SearchKind wanted)
{
    switch (wanted) {
        case SearchKind::Images:
            return kind == NodeKind::Image;
        case SearchKind::FoldersAndArchives:
            return kind == NodeKind::Folder || kind == NodeKind::Archive;
        case SearchKind::All:
            break;
    }
    return true;
}

// More results than this are shown once typing pauses (設計重點 2.2): putting
// them in the view takes long, about 0.1 s for 100,000.
constexpr int kManyResults = 10'000;
constexpr int kTypingPauseMs = 200;
// While walking, the results are shown again at most this often; less often
// when showing them takes long, so that they take a third of the time at most.
constexpr int kResultsMs = 200;
constexpr int kResultsCostShare = 3;
// Found while the view is in use (ThumbnailPanel::IsViewBusy()): tried again
// this much later.
constexpr int kBusyRetryMs = 100;

// rows as few ranges as they make (any order): one for each row was slow for
// 100,000 selected (docs/milestones/M31-bug-fixes.md).
QItemSelection RowRanges(const QAbstractItemModel& model, QList<int> rows)
{
    std::sort(rows.begin(), rows.end());
    QItemSelection selection;
    for (qsizetype at = 0; at < rows.size();) {
        qsizetype end = at;
        while (end + 1 < rows.size() && rows.at(end + 1) <= rows.at(end) + 1) {
            ++end;
        }
        selection.select(model.index(rows.at(at), 0), model.index(rows.at(end), 0));
        at = end + 1;
    }
    return selection;
}

// Whether a and b show the same: the same items, as the results list them.
bool SameNodes(const QList<VfsNode>& a, const QList<VfsNode>& b)
{
    return std::equal(
        a.cbegin(), a.cend(), b.cbegin(), b.cend(), [](const VfsNode& x, const VfsNode& y) {
            return x.path == y.path && x.name == y.name && x.kind == y.kind && x.size == y.size &&
                   x.modified == y.modified && x.hidden == y.hidden;
        });
}

}  // namespace

// While a drag is near the top or bottom edge of the thumbnails, a step is
// scrolled this often (M18.3).
constexpr int kDragScrollInterval = 50;  // milliseconds

// A group of the results of a search of the subfolders as the view lays it
// out (docs/milestones/M29-search-covers-sort.md, 設計重點 2.5): its rows in
// the model one after another, under a header.
struct GroupLayout {
    QString title;  // the header's: the folder and how many
    int first = 0;  // its first row
    int count = 0;
    bool folded = false;  // the rows hidden
};
// Around a header's text, above and below, and on its left.
constexpr int kHeaderPadding = 6;
// The drag's image is at most this large, the cell scaled down.
constexpr int kLargestDragImage = 160;  // logical pixels

// The grid of the thumbnail view: a QListView whose moves with the arrow keys
// the panel's shortcuts can make, and which leaves Ctrl+A alone, so that
// selecting all follows its shortcut only.
class ThumbnailListView : public QListView {
public:
    using QListView::QListView;

    // Moves the current item as the arrow key does, selecting only it: the
    // key is replayed into QListView, which also keeps the anchor that Shift
    // with the arrows and clicks extend from.
    void Move(Qt::Key arrow)
    {
        QKeyEvent press(QEvent::KeyPress, arrow, Qt::NoModifier);
        QListView::keyPressEvent(&press);
    }

    // Opens the editor of the name of index; false when none opened.
    bool EditName(const QModelIndex& index) { return edit(index, AllEditTriggers, nullptr); }
    // A name is being edited in its cell.
    bool IsEditing() const { return state() == EditingState; }

    // Grouped (docs/milestones/M29-search-covers-sort.md, 設計重點 2.5): each
    // group's rows under its header, the folded groups' rows hidden; the
    // items placed by hand (Free movement), again after each of QListView's
    // own layouts (resized, a font, a size), whose grid they keep. None: the
    // grid of QListView, as before.
    void SetGroups(QList<GroupLayout> groups)
    {
        if (groups.isEmpty() && groups_.isEmpty()) {
            return;
        }
        const bool grouped = !groups.isEmpty();
        // Shown again: what was hidden, from the rows before.
        for (const GroupLayout& group : std::as_const(groups_)) {
            if (group.folded) {
                for (int row = group.first; row < group.first + group.count; ++row) {
                    setRowHidden(row, false);
                }
            }
        }
        groups_ = std::move(groups);
        if (grouped != (movement() == Free)) {
            setMovement(grouped ? Free : Static);
            // Free lets the items be dragged in the view and takes drops:
            // the panel drags its own way (M18.3).
            setDragEnabled(false);
            viewport()->setAcceptDrops(false);
        }
        // Hidden before they are laid out: hiding lays them out again later,
        // which would undo the places set (Qt 6.12).
        for (const GroupLayout& group : std::as_const(groups_)) {
            if (group.folded) {
                for (int row = group.first; row < group.first + group.count; ++row) {
                    setRowHidden(row, true);
                }
            }
        }
        hovered_ = -1;
        doItemsLayout();
        viewport()->update();
    }
    bool IsGrouped() const { return !groups_.isEmpty(); }
    const QList<GroupLayout>& GetGroups() const { return groups_; }

    // A group's header, in the viewport; empty when there is none.
    QRect HeaderRect(int group) const
    {
        return headers_.value(group).translated(-horizontalOffset(), -verticalOffset());
    }
    // The group whose header is at pos (in the viewport); -1 when none.
    int HeaderAt(const QPoint& pos) const
    {
        for (int group = 0; group < int(headers_.size()); ++group) {
            if (HeaderRect(group).contains(pos)) {
                return group;
            }
        }
        return -1;
    }
    // The header the mouse is over, drawn so.
    void SetHoveredHeader(int group)
    {
        if (group == hovered_) {
            return;
        }
        viewport()->update(HeaderRect(hovered_));
        hovered_ = group;
        viewport()->update(HeaderRect(hovered_));
    }
    // Grouped: the first and the last row with items between top and bottom
    // (in the viewport), as laid out; the folded groups' rows between them
    // are hidden. first > last when none.
    std::pair<int, int> GroupedRowsIn(int top, int bottom) const
    {
        const QSize cell = gridSize();
        int first = -1;
        int last = -2;
        top += verticalOffset();
        bottom += verticalOffset();
        for (int group = 0; group < int(groups_.size()); ++group) {
            const GroupLayout& layout = groups_.at(group);
            if (layout.folded || layout.count == 0 || cell.height() <= 0) {
                continue;
            }
            const int rows = (layout.count + columns_ - 1) / columns_;
            const int items_top = items_tops_.at(group);
            const int lowest = std::max(0, (top - items_top) / cell.height());
            const int highest = std::min(rows - 1, (bottom - items_top) / cell.height());
            if (bottom < items_top || top >= items_top + rows * cell.height() || lowest > highest) {
                continue;
            }
            const int from = layout.first + lowest * columns_;
            const int to =
                std::min(layout.first + (highest + 1) * columns_, layout.first + layout.count) - 1;
            first = first < 0 ? from : std::min(first, from);
            last = std::max(last, to);
        }
        return {first < 0 ? 0 : first, first < 0 ? -1 : last};
    }

    void doItemsLayout() override
    {
        QListView::doItemsLayout();
        if (!groups_.isEmpty()) {
            LayOutGroups();
        }
    }

    // The width QListView lays its items out in, as Qt 6.12's
    // QListViewPrivate::prepareItemsLayout() takes it: the viewport's largest,
    // less the vertical scroll bar's room as if the bar were there (so that
    // it does not come and go), and less the frame some styles draw around
    // the contents. Qt's bar is off since the one drawn over the thumbnails
    // (OverlayScrollBar, docs/milestones/M29.5-tree-jump-redo.md, 設計重點
    // 6.5): none of its room kept.
    int GetLayoutWidth() const
    {
        int width = maximumViewportSize().width();
        const QScrollBar* bar = verticalScrollBar();
        if (verticalScrollBarPolicy() == Qt::ScrollBarAsNeeded &&
            style()->pixelMetric(QStyle::PM_ScrollView_ScrollBarOverlap, nullptr, bar) == 0) {
            int frame = 0;
            if (style()->styleHint(QStyle::SH_ScrollView_FrameOnlyAroundContents, nullptr, this) !=
                0) {
                QStyleOption option;
                option.initFrom(this);
                frame = style()->pixelMetric(QStyle::PM_DefaultFrameWidth, &option, this) * 2;
            }
            width -= style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, bar) + frame;
        }
        return width;
    }

protected:
    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->matches(QKeySequence::SelectAll)) {
            event->ignore();  // the select-all action has its own shortcut
            return;
        }
        // The copy action off (in an archive, nothing selected): nothing,
        // not the current item's name on the clipboard in place of the files
        // cut or copied (docs/milestones/M31-bug-fixes.md).
        if (event->matches(QKeySequence::Copy)) {
            event->accept();
            return;
        }
        QListView::keyPressEvent(event);
    }

    void paintEvent(QPaintEvent* event) override
    {
        QListView::paintEvent(event);
        if (!groups_.isEmpty()) {
            PaintHeaders(event->rect());
        }
    }

    // Grouped, ↓ and ↑ go by the groups' lines (docs/milestones/
    // M31-bug-fixes.md), not as the free layout's nearest item, which passed
    // groups narrower than the column by: down or up a line in the group, the
    // column kept, the line's last item where it is shorter; out of it, the
    // next unfolded group's first line, or the previous one's last line, as
    // File Explorer's.
    QModelIndex moveCursor(CursorAction action, Qt::KeyboardModifiers modifiers) override
    {
        const QModelIndex current = currentIndex();
        if (groups_.isEmpty() || (action != MoveDown && action != MoveUp) || !current.isValid()) {
            return QListView::moveCursor(action, modifiers);
        }
        const int row = current.row();
        const auto group =
            std::find_if(groups_.cbegin(), groups_.cend(), [row](const GroupLayout& at) {
                return !at.folded && row >= at.first && row < at.first + at.count;
            });
        if (group == groups_.cend()) {
            return QListView::moveCursor(action, modifiers);
        }
        const int at = row - group->first;
        const int column = at % columns_;
        const int line = at / columns_;
        const int last_line = (group->count - 1) / columns_;
        // In a group, the column on a line, or the line's last item.
        const auto in = [this, column](const GroupLayout& in_group, int on_line) {
            const int start = on_line * columns_;
            const int last = std::min(start + columns_, in_group.count) - 1;
            return model()->index(in_group.first + std::min(start + column, last), 0);
        };
        if (action == MoveDown) {
            if (line < last_line) {
                return in(*group, line + 1);
            }
            for (auto next = group + 1; next != groups_.cend(); ++next) {
                if (!next->folded && next->count > 0) {
                    return in(*next, 0);
                }
            }
            return current;  // the last line of the last group
        }
        if (line > 0) {
            return in(*group, line - 1);
        }
        for (auto previous = group; previous != groups_.cbegin();) {
            --previous;
            if (!previous->folded && previous->count > 0) {
                return in(*previous, (previous->count - 1) / columns_);
            }
        }
        return current;  // the first line of the first group
    }

private:
    int HeaderHeight() const { return fontMetrics().height() + 2 * kHeaderPadding; }

    // The headers and the items under them, a group after another; the rows
    // of a group as many in a row as the grid has (the panel's cells).
    void LayOutGroups()
    {
        const QSize cell = gridSize();
        const int width = std::max(1, GetLayoutWidth() - 1);
        columns_ = std::max(1, width / std::max(1, cell.width()));
        // Each item in the middle of its cell, as the list's own layout
        // places them (M29-04).
        const int item =
            model()->rowCount() > 0
                ? std::min(cell.width(), sizeHintForIndex(model()->index(0, 0)).width())
                : cell.width();
        const int inset = (cell.width() - item) / 2;
        const int header = HeaderHeight();
        headers_.clear();
        items_tops_.clear();
        int y = 0;
        for (const GroupLayout& group : std::as_const(groups_)) {
            headers_.append(QRect(0, y, width, header));
            y += header;
            items_tops_.append(y);
            if (group.folded) {
                continue;
            }
            for (int i = 0; i < group.count; ++i) {
                setPositionForIndex(QPoint((i % columns_) * cell.width() + inset,
                                           y + (i / columns_) * cell.height()),
                                    model()->index(group.first + i, 0));
            }
            y += (group.count + columns_ - 1) / columns_ * cell.height();
        }
        // The last headers too, though no item is below them.
        resizeContents(width, y);
        updateGeometries();
    }

    // A header: the arrow (down unfolded, right folded), the folder and how
    // many, and a line to the right edge, as File Explorer's groups.
    void PaintHeaders(const QRect& area)
    {
        const ThemeColors& theme = CurrentTheme();
        QPainter painter(viewport());
        painter.setRenderHint(QPainter::Antialiasing);
        const QFontMetrics metrics = fontMetrics();
        const int arrow = std::max(6, metrics.height() / 3);  // its size
        for (int group = 0; group < int(headers_.size()); ++group) {
            const QRect rect = HeaderRect(group);
            if (!rect.intersects(area)) {
                continue;
            }
            if (group == hovered_) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(theme.list_hover);
                painter.drawRoundedRect(QRectF(rect).adjusted(1, 1, -1, -1), 4, 4);
            }
            const QPointF center(rect.left() + kHeaderPadding + arrow / 2.0,
                                 rect.center().y() + 0.5);
            QPainterPath path;
            if (groups_.at(group).folded) {
                path.moveTo(center + QPointF(-arrow / 4.0, -arrow / 2.0));
                path.lineTo(center + QPointF(arrow / 4.0, 0));
                path.lineTo(center + QPointF(-arrow / 4.0, arrow / 2.0));
            } else {
                path.moveTo(center + QPointF(-arrow / 2.0, -arrow / 4.0));
                path.lineTo(center + QPointF(0, arrow / 4.0));
                path.lineTo(center + QPointF(arrow / 2.0, -arrow / 4.0));
            }
            painter.setPen(QPen(theme.text, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);
            const int text_left = rect.left() + 2 * kHeaderPadding + arrow;
            const int room = std::max(0, rect.right() - kHeaderPadding - text_left);
            const QString text = metrics.elidedText(groups_.at(group).title, Qt::ElideMiddle, room);
            painter.setPen(theme.text);
            painter.drawText(QRect(text_left, rect.top(), room, rect.height()),
                             Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, text);
            const int line_left = text_left + metrics.horizontalAdvance(text) + kHeaderPadding;
            if (line_left < rect.right() - kHeaderPadding) {
                painter.setPen(QPen(theme.border, 1));
                const qreal y = rect.center().y() + 0.5;
                painter.drawLine(QPointF(line_left, y), QPointF(rect.right() - kHeaderPadding, y));
            }
        }
    }

    QList<GroupLayout> groups_;
    QList<QRect> headers_;   // in the content's coordinates
    QList<int> items_tops_;  // each group's first row of items, the same
    int columns_ = 1;
    int hovered_ = -1;  // SetHoveredHeader()
};

ThumbnailPanel::ThumbnailPanel(ContentNavigator& navigator, int thumbnail_size, QWidget* parent)
    : QWidget(parent), navigator_(navigator), thumbnail_size_(thumbnail_size)
{
    model_ = new ThumbnailModel(this);
    connect(model_, &ThumbnailModel::NameEdited, this, [this](int row, const QString& name) {
        const VfsNode* node = model_->GetNode(row);
        if (node != nullptr && name.trimmed() != node->name) {
            emit RenameRequested(*node, name);
        }
    });
    delegate_ = new ThumbnailDelegate(this);

    list_ = new ThumbnailListView(this);
    list_->setObjectName(QStringLiteral("thumbnailList"));
    list_->setViewMode(QListView::IconMode);
    list_->setFlow(QListView::LeftToRight);
    list_->setWrapping(true);
    list_->setResizeMode(QListView::Adjust);
    list_->setMovement(QListView::Static);
    list_->setUniformItemSizes(true);  // the layout does not ask every item for its size
    list_->setSpacing(0);
    // Several items with Ctrl, Shift and a rubber band on the empty space.
    list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list_->setSelectionRectVisible(true);
    list_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list_->setFrameShape(QFrame::NoFrame);
    // The scroll bar drawn over the thumbnails (docs/milestones/
    // M29.5-tree-jump-redo.md, 設計重點 6): Qt's off and followed, the cells
    // using the whole width. Across them too: a cell wider than the list (a
    // large thumbnail size, a narrow window) is cut off at its right
    // (M30-06).
    list_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    (new OverlayScrollBar(Qt::Vertical, list_->viewport(), list_))
        ->Follow(list_->verticalScrollBar());
    (new OverlayScrollBar(Qt::Horizontal, list_->viewport(), list_))
        ->Follow(list_->horizontalScrollBar());
    // Hover events for the box under the mouse: Fusion does not ask for them.
    list_->viewport()->setAttribute(Qt::WA_Hover);
    list_->setItemDelegate(delegate_);
    list_->setModel(model_);
    list_->installEventFilter(this);
    list_->viewport()->installEventFilter(this);

    message_page_ = new QWidget(this);
    // A click on it takes the keys, as one on the list does (M18-01): from the
    // location field, Backspace then goes up.
    message_page_->setFocusPolicy(Qt::ClickFocus);
    message_page_->installEventFilter(this);  // its context menu
    message_ = new QLabel(message_page_);
    message_->setObjectName(QStringLiteral("messageLabel"));
    message_->setAlignment(Qt::AlignCenter);
    message_->setWordWrap(true);
    // The text searched for is said as typed, also <b> (M16.6 code review).
    message_->setTextFormat(Qt::PlainText);
    // A folder or archive that cannot be opened: as a page that cannot be
    // shown (docs/milestones/M17-rar-7z.md, M17-01), over all the page.
    error_view_ = new PageErrorView(message_page_);
    error_view_->hide();
    auto* message_layout = new QVBoxLayout(message_page_);
    message_layout->addStretch();
    message_layout->addWidget(message_);
    message_layout->addWidget(error_view_, 1);
    message_layout->addStretch();

    // No location: the welcome screen (docs/milestones/
    // M30-startup-history.md, 設計重點 2).
    welcome_ = new WelcomeView(this);

    pages_ = new QStackedLayout(this);
    pages_->addWidget(list_);
    pages_->addWidget(message_page_);
    pages_->addWidget(welcome_);
    // Focusing the view (back from the preview mode) puts the keys in the list.
    setFocusProxy(list_);
    // Over the list or the message, not in their layout; hidden until asked
    // for (docs/milestones/M16.6-thumbnail-search.md, 搜尋列).
    search_bar_ = new SearchBar(this);
    connect(search_bar_, &SearchBar::TextChanged, this, &ThumbnailPanel::SetFilterText);
    connect(search_bar_, &SearchBar::Accepted, this, &ThumbnailPanel::OnSearchAccepted);
    connect(search_bar_, &SearchBar::CloseRequested, this, &ThumbnailPanel::CloseSearch);
    connect(search_bar_, &SearchBar::OptionsChanged, this, [this] {
        SetSearchOptions(search_bar_->GetOptions());
        emit SearchOptionsChanged();
    });
    connect(search_bar_, &SearchBar::ConditionsShownChanged, this, [this] {
        PlaceSearchBar();  // taller or not, wider or not
        emit SearchConditionsShownChanged();
    });
    // The text kept in the history as typing pauses, or as the field is left
    // (docs/milestones/M29-search-covers-sort.md, M29-06).
    keep_timer_.setSingleShot(true);
    keep_timer_.setInterval(kKeepSearchMs);
    connect(&keep_timer_, &QTimer::timeout, this, [this] { KeepSearchText(false); });
    connect(search_bar_->GetField(), &QLineEdit::textEdited, this, [this] { keep_timer_.start(); });
    // Up or Down soon after typing: an entry of the history shown is not kept
    // for the pause, which would put it first and start the history over.
    connect(search_bar_, &SearchBar::HistoryStepped, this, [this] { keep_timer_.stop(); });
    connect(search_bar_, &SearchBar::FocusLeft, this, [this] {
        if (!dropping_ && IsSearchOpen()) {
            KeepSearchText(false);
        }
    });
    results_timer_.setSingleShot(true);
    connect(&results_timer_, &QTimer::timeout, this, [this] {
        if (!IsShowingSubfolderResults()) {
            return;
        }
        // Found in the background: not while the view is in use (docs/
        // milestones/M31-bug-fixes.md); what was typed, at once.
        if (results_keep_view_ && IsViewBusy()) {
            results_timer_.start(kBusyRetryMs);
            return;
        }
        const bool typed = !results_keep_view_;
        ShowResults(MatchResults(), results_keep_view_, std::exchange(results_changed_, false));
        if (typed) {
            emit FilterChanged();  // what was typed shown: counted again
                                   // (docs/milestones/M31-bug-fixes.md)
        }
    });

    request_timer_.setSingleShot(true);
    request_timer_.setInterval(0);
    connect(&request_timer_, &QTimer::timeout, this, &ThumbnailPanel::RequestThumbnails);
    held_off_timer_.setSingleShot(true);
    held_off_timer_.setInterval(kHeldOffRetryMs);
    connect(&held_off_timer_, &QTimer::timeout, this, &ThumbnailPanel::RequestThumbnailsAgain);
    connect(&navigator_, &ContentNavigator::LocationChanged, this,
            &ThumbnailPanel::OnLocationChanged);
    connect(&navigator_, &ContentNavigator::ItemsReady, this, &ThumbnailPanel::OnItemsReady);
    connect(list_, &QAbstractItemView::doubleClicked, this, &ThumbnailPanel::ActivateCurrent);
    connect(list_->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        DropHiddenSelection();
        emit SelectionChanged();
    });
    connect(list_->selectionModel(), &QItemSelectionModel::currentChanged, this,
            &ThumbnailPanel::SelectionChanged);
    // Sorted again in the background (docs/milestones/
    // M32-performance-settings.md, VFS-09): the item made current meanwhile is
    // the one to select once sorted, not the one current when it started.
    connect(list_->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex& current) {
                if (!navigator_.IsSorting() || !current.isValid()) {
                    return;
                }
                if (const VfsNode* node = model_->GetNode(current.row())) {
                    navigator_.MoveSelection(node->path);
                }
            });
    connect(list_->verticalScrollBar(), &QScrollBar::valueChanged, this,
            &ThumbnailPanel::ScheduleRequests);
    drag_scroll_timer_.setInterval(kDragScrollInterval);
    connect(&drag_scroll_timer_, &QTimer::timeout, this, &ThumbnailPanel::ScrollForDrag);

    UpdateCellSize();
}

ThumbnailPanel::~ThumbnailPanel()
{
    // A name editor still open commits as it goes with the children, after
    // this destructor: the panel is half destroyed then (M19.5, the
    // sanitizers). Nothing is asked from here on. Closing the window hides
    // it first, which commits the name while the panel is whole.
    disconnect(model_, &ThumbnailModel::NameEdited, this, nullptr);
}

void ThumbnailPanel::SetThumbnailService(ThumbnailService* service)
{
    if (service_) {
        disconnect(service_, nullptr, this, nullptr);
    }
    service_ = service;
    if (service_) {
        connect(service_, &ThumbnailService::ThumbnailChanged, this,
                &ThumbnailPanel::OnThumbnailChanged);
        connect(service_, &ThumbnailService::ThumbnailHeldOff, this,
                &ThumbnailPanel::OnThumbnailHeldOff);
    }
    model_->SetThumbnailBox(GetThumbnailBox());
    model_->SetThumbnailService(service);
    ScheduleRequests();
}

void ThumbnailPanel::SetThumbnailSize(int size)
{
    const bool changed = size != thumbnail_size_;
    thumbnail_size_ = size;
    UpdateCellSize();
    model_->SetThumbnailBox(GetThumbnailBox());
    ScheduleRequests();
    if (changed) {
        emit ThumbnailSizeChanged(size);
    }
}

void ThumbnailPanel::SetShowFilenames(bool show)
{
    show_filenames_ = show;
    delegate_->SetShowNames(show);
    UpdateCellSize();
    ScheduleRequests();  // more or fewer rows in view
}

void ThumbnailPanel::SetFilenameFontSize(int point_size)
{
    if (point_size == filename_font_size_) {
        return;  // every change of the settings comes here
    }
    filename_font_size_ = point_size;
    delegate_->SetNameFontSize(point_size);
    UpdateCellSize();
    list_->viewport()->update();  // the names, also when the cells keep their size
    ScheduleRequests();           // more or fewer rows in view
}

void ThumbnailPanel::StepThumbnailSize(int steps, std::optional<QPoint> mouse)
{
    int size = thumbnail_size_;
    for (int i = 0; i < std::abs(steps); ++i) {
        size = steps > 0 ? NextStep(kThumbnailSizeSteps, size)
                         : PreviousStep(kThumbnailSizeSteps, size);
    }
    if (size == thumbnail_size_) {
        return;  // at the end already
    }
    // The item to keep in place: under the mouse, or else the current one.
    QModelIndex anchor = mouse ? list_->indexAt(*mouse) : QModelIndex();
    if (!anchor.isValid()) {
        anchor = list_->currentIndex();
    }
    const QRect before = anchor.isValid() ? list_->visualRect(anchor) : QRect();
    const bool in_view = !before.isEmpty() && list_->viewport()->rect().intersects(before);
    // The point to keep at the same height: the mouse, or the item's middle,
    // and where it is in the item.
    const int y = mouse && before.contains(*mouse) ? mouse->y() : before.center().y();
    const double fraction =
        before.height() > 0 ? static_cast<double>(y - before.top()) / before.height() : 0.5;
    SetThumbnailSize(size);
    if (!anchor.isValid()) {
        return;
    }
    if (!in_view) {
        list_->scrollTo(anchor);
        return;
    }
    const QRect after = list_->visualRect(anchor);  // laid out again for the new size
    const int moved = after.top() + qRound(fraction * after.height()) - y;
    list_->verticalScrollBar()->setValue(list_->verticalScrollBar()->value() + moved);
}

QSize ThumbnailPanel::BoxFor(int thumbnail_size, qreal scale)
{
    const int side = qRound(thumbnail_size * scale);
    return QSize(side, side);
}

QSize ThumbnailPanel::GetThumbnailBox() const
{
    return BoxFor(thumbnail_size_, list_->viewport()->devicePixelRatioF());
}

QList<VfsNode> ThumbnailPanel::GetWantedNodes(int* in_view) const
{
    if (in_view != nullptr) {
        *in_view = 0;
    }
    const auto [first, last] = VisibleRows();
    if (first > last) {
        return {};
    }
    const int count = model_->rowCount();
    const int page = last - first + 1;
    QList<VfsNode> nodes;
    const auto add = [this, &nodes](int row) {
        if (!list_->isRowHidden(row)) {  // a folded group's (設計重點 2.5)
            nodes.append(*model_->GetNode(row));
        }
    };
    for (int row = first; row <= last; ++row) {
        add(row);
    }
    if (in_view != nullptr) {
        *in_view = static_cast<int>(nodes.size());
    }
    for (int row = last + 1; row <= std::min(last + page, count - 1); ++row) {
        add(row);  // scrolling on
    }
    for (int row = first - 1; row >= std::max(first - page, 0); --row) {
        add(row);  // scrolling back, nearest first
    }
    return nodes;
}

void ThumbnailPanel::RequestThumbnails()
{
    request_timer_.stop();
    if (!service_) {
        if (first_screen_pending_ && !navigator_.IsListing()) {
            FinishFirstScreen();  // nothing to wait for
        }
        return;
    }
    const QSize box = GetThumbnailBox();
    model_->SetThumbnailBox(box);
    int in_view = 0;
    const QList<VfsNode> wanted = GetWantedNodes(&in_view);
    service_->Request(wanted, box, in_view);
    for (const VfsNode& node : wanted) {
        ReportIfFailed(node);  // known from an earlier visit
    }
    if (first_screen_pending_ && !first_screen_known_ && !navigator_.IsListing()) {
        // The first screen: what is in view once the location is listed.
        const auto [first, last] = VisibleRows();
        for (int row = first; row <= last; ++row) {
            if (list_->isRowHidden(row)) {
                continue;  // a folded group's
            }
            if (ThumbnailService::HasThumbnail(*model_->GetNode(row))) {
                first_screen_.append(*model_->GetNode(row));
            }
        }
        first_screen_known_ = true;
    }
    if (first_screen_pending_ && first_screen_known_) {
        // Scrolled away before they were made: their jobs were just dropped,
        // so they are not waited for.
        QSet<VfsPath> wanted_paths;
        for (const VfsNode& node : wanted) {
            wanted_paths.insert(node.path);
        }
        first_screen_.removeIf(
            [&wanted_paths](const VfsNode& node) { return !wanted_paths.contains(node.path); });
    }
    CheckFirstScreen();
}

void ThumbnailPanel::RefreshThumbnails()
{
    if (service_) {
        // Every item of the location, those the search hides too (M16.6 code
        // review): they are made again once shown. The results of a search of
        // the subfolders too (docs/milestones/M31-bug-fixes.md).
        QList<VfsNode> nodes = navigator_.GetItems();
        if (IsShowingSubfolderResults()) {
            nodes += model_->GetNodes();
        }
        service_->Forget(nodes);
    }
    reported_.clear();
    list_->viewport()->update();
}

void ThumbnailPanel::RequestThumbnailsAgain()
{
    if (navigator_.IsListing()) {
        return;  // asked for once listed (OnItemsReady())
    }
    ScheduleRequests();
}

void ThumbnailPanel::OnThumbnailHeldOff(const VfsPath& path)
{
    // Of this location's items: again while the operation goes on, until
    // it is done (a moment apart, not at once: it is still held).
    if (model_->FindRow(path) >= 0 && !held_off_timer_.isActive()) {
        held_off_timer_.start();
    }
}

void ThumbnailPanel::RefreshContainerThumbnails()
{
    QList<VfsNode> containers;
    QSet<VfsPath> seen;
    for (const QList<VfsNode>& nodes : {navigator_.GetItems(), model_->GetNodes()}) {
        for (const VfsNode& node : nodes) {
            if (node.IsContainer() && !seen.contains(node.path)) {
                seen.insert(node.path);
                containers.append(node);
            }
        }
    }
    RefreshThumbnails(containers);
}

void ThumbnailPanel::RefreshThumbnails(const QList<VfsNode>& nodes)
{
    if (service_) {
        service_->Forget(nodes);
    }
    for (const VfsNode& node : nodes) {
        reported_.remove(node.path);
    }
    list_->viewport()->update();
    ScheduleRequests();
}

void ThumbnailPanel::ShowWelcome()
{
    model_->SetNodes({});
    ShowPage(welcome_);
    emit SelectionChanged();
    if (first_screen_pending_) {
        FinishFirstScreen();  // no location: nothing to show
    }
}

bool ThumbnailPanel::EditSelectedName()
{
    if (pages_->currentWidget() != list_) {
        return false;
    }
    const QModelIndexList selected = list_->selectionModel()->selectedIndexes();
    if (selected.size() != 1) {
        return false;  // one at a time
    }
    const QModelIndex index = selected.first();
    list_->selectionModel()->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
    list_->scrollTo(index);
    return list_->EditName(index);
}

const VfsNode* ThumbnailPanel::GetCurrentNode() const
{
    // In a folded group: not seen, not the current item (docs/milestones/
    // M31-bug-fixes.md), which Enter, 2 and 3 would open.
    const int row = list_->currentIndex().row();
    return row >= 0 && list_->isRowHidden(row) ? nullptr : model_->GetNode(row);
}

QList<VfsNode> ThumbnailPanel::GetSelectedNodes() const
{
    QModelIndexList selected = list_->selectionModel()->selectedIndexes();
    std::sort(selected.begin(), selected.end(),
              [](const QModelIndex& a, const QModelIndex& b) { return a.row() < b.row(); });
    QList<VfsNode> nodes;
    nodes.reserve(selected.size());
    for (const QModelIndex& index : std::as_const(selected)) {
        if (const VfsNode* node = model_->GetNode(index.row())) {
            nodes.append(*node);
        }
    }
    return nodes;
}

ThumbnailPanel::SelectionSummary ThumbnailPanel::GetSelectionSummary() const
{
    SelectionSummary summary;
    // Ranges that do not overlap (QItemSelectionModel::selection()).
    for (const QItemSelectionRange& range : list_->selectionModel()->selection()) {
        for (int row = range.top(); row <= range.bottom(); ++row) {
            const VfsNode* node = model_->GetNode(row);
            if (node == nullptr) {
                continue;
            }
            ++summary.count;
            summary.single = summary.count == 1 ? node : nullptr;
            if (node->kind != NodeKind::Folder) {
                summary.file_bytes += node->size;
                summary.has_files = true;
            }
        }
    }
    return summary;
}

bool ThumbnailPanel::HasSelection() const
{
    return list_->selectionModel()->hasSelection();
}

bool ThumbnailPanel::IsCurrentNodeSelected() const
{
    const QModelIndex current = list_->currentIndex();
    return current.isValid() && list_->selectionModel()->isSelected(current);
}

void ThumbnailPanel::OnContextMenu(const QContextMenuEvent& event)
{
    QItemSelectionModel* selection = list_->selectionModel();
    QPoint pos;  // in the viewport
    if (event.reason() == QContextMenuEvent::Keyboard) {
        const QRect current = list_->visualRect(list_->currentIndex());
        pos = list_->viewport()->rect().intersects(current) ? current.center() : QPoint();
    } else {
        pos = event.pos();
        // A group's header: its own menu.
        if (const int group = list_->IsGrouped() ? list_->HeaderAt(pos) : -1; group >= 0) {
            const std::unique_ptr<QMenu> menu(CreateGroupMenu(group, this));
            menu->exec(list_->viewport()->mapToGlobal(pos));
            return;
        }
        const QModelIndex index = list_->indexAt(pos);
        if (!index.isValid()) {
            selection->clearSelection();
        } else if (!selection->isSelected(index)) {
            selection->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
        }
    }
    emit ContextMenuRequested(list_->viewport()->mapToGlobal(pos), selection->hasSelection());
}

void ThumbnailPanel::SetShortcuts(KeyboardShortcutManager& shortcuts)
{
    const auto make = [this, &shortcuts](KeyAction action, auto handler) {
        QAction* qaction = shortcuts.CreateAction(KeyContext::ThumbnailMode, action, this);
        addAction(qaction);
        connect(qaction, &QAction::triggered, this, handler);
        actions_[action] = qaction;
        return qaction;
    };
    make(KeyAction::SelectNext, [this] { list_->Move(Qt::Key_Right); });
    make(KeyAction::SelectPrevious, [this] { list_->Move(Qt::Key_Left); });
    make(KeyAction::SelectUp, [this] { list_->Move(Qt::Key_Up); });
    make(KeyAction::SelectDown, [this] { list_->Move(Qt::Key_Down); });
    make(KeyAction::OpenSelected, [this] { ActivateCurrent(); })->setText(tr("&Open"));
    // The next and previous folder or archive beside, every one, as in a file
    // manager (docs/milestones/M9.5-keyboard.md); found in the background.
    // With the global keys, as zooming in and out (M26.5).
    make(KeyAction::NextFolder, [this] {
        navigator_.GoToNextSibling();
    })->setText(tr("Next F&older"));
    make(KeyAction::PreviousFolder, [this] {
        navigator_.GoToPreviousSibling();
    })->setText(tr("Pre&vious Folder"));
    make(KeyAction::SelectAll, [this] { SelectAll(); })->setText(tr("Select &All"));
    make(KeyAction::ZoomIn, [this] { StepThumbnailSize(1); })->setText(tr("&Larger"));
    make(KeyAction::ZoomOut, [this] { StepThumbnailSize(-1); })->setText(tr("&Smaller"));
    // docs/milestones/M16.6-thumbnail-search.md: in the Edit menu.
    make(KeyAction::Search, [this] { OpenSearch(); })->setText(tr("&Search"));
    // The groups of the results (docs/milestones/M29-search-covers-sort.md,
    // 設計重點 2.5): the View menu's, the context menus' and the headers'.
    make(KeyAction::ExpandAllGroups, [this] { ExpandAllGroups(); })->setText(tr("E&xpand All"));
    make(KeyAction::CollapseAllGroups, [this] {
        CollapseAllGroups();
    })->setText(tr("&Collapse All"));
    UpdateGroupActions();
}

QAction* ThumbnailPanel::GetAction(KeyAction action) const
{
    const auto it = actions_.find(action);
    return it != actions_.end() ? it->second : nullptr;
}

void ThumbnailPanel::SelectItems(const QStringList& paths)
{
    QList<VfsPath> in_file_system;
    for (const QString& path : paths) {
        in_file_system << VfsPath{path, QString()};
    }
    SelectItems(in_file_system);
}

void ThumbnailPanel::SelectItems(const QList<VfsPath>& paths)
{
    // Hidden by the search: seen once it is dropped (docs/milestones/
    // M16.6-thumbnail-search.md, 開啟與檔案操作). By the paths as listed,
    // which the window and the file operations give, gathered once: a
    // thousand items pasted in a large folder (code review).
    if (IsFiltered()) {
        QSet<VfsPath> listed;
        for (const VfsNode& node : navigator_.GetItems()) {
            listed.insert(node.path);
        }
        QSet<VfsPath> shown;
        for (const VfsNode& node : GetShownNodes()) {
            shown.insert(node.path);
        }
        const bool hidden = std::any_of(paths.cbegin(), paths.cend(), [&](const VfsPath& path) {
            return !shown.contains(path) && listed.contains(path);
        });
        if (hidden) {
            DropSearch();
            ApplyFilter();
            emit FilterChanged();
        }
    }
    QItemSelection selection;
    QModelIndex first;
    for (const VfsPath& path : paths) {
        const int row = model_->FindRow(path);
        if (row < 0) {
            continue;
        }
        const QModelIndex index = model_->index(row);
        selection.select(index, index);
        if (!first.isValid()) {
            first = index;
        }
    }
    if (!first.isValid()) {
        return;
    }
    list_->selectionModel()->setCurrentIndex(first, QItemSelectionModel::NoUpdate);
    list_->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
    list_->scrollTo(first);
}

void ThumbnailPanel::SetCutPaths(const QStringList& paths)
{
    model_->SetCutPaths(paths);
}

void ThumbnailPanel::SetLastRead(std::optional<ReadingHistory::Entry> entry)
{
    model_->SetLastRead(std::move(entry));
}

void ThumbnailPanel::SelectAll()
{
    if (pages_->currentWidget() == list_) {
        list_->selectAll();
    }
}

void ThumbnailPanel::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::FontChange) {
        UpdateCellSize();
        PlaceSearchBar();  // its height and width follow the font
    }
    QWidget::changeEvent(event);
}

void ThumbnailPanel::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    PlaceSearchBar();
}

bool ThumbnailPanel::event(QEvent* event)
{
    if (event->type() == QEvent::DevicePixelRatioChange) {
        // Moved to a screen of another scale: thumbnails for its pixels.
        model_->SetThumbnailBox(GetThumbnailBox());
        ScheduleRequests();
    }
    if (event->type() == QEvent::Show) {
        // Shown again, back from the preview mode: nothing was asked for
        // while it was hidden.
        ScheduleRequests();
    }
    return QWidget::event(event);
}

void ThumbnailPanel::SetMoveEnabled(bool enabled)
{
    move_enabled_ = enabled;
    if (!enabled) {
        model_->SetDropTargetRow(-1);
    }
}

QWidget* ThumbnailPanel::GetDropArea() const
{
    return list_->viewport();
}

DropAnswer ThumbnailPanel::DragOver(const QMimeData& payload, const QPoint& global)
{
    drag_items_ = ThumbnailModel::PathsOf(&payload);
    if (drag_items_.isEmpty()) {
        DragLeft();  // not items: the bookmarks' drags
        return DropAnswer::None;
    }
    drag_pos_ = list_->viewport()->mapFromGlobal(global);
    const int margin = list_->autoScrollMargin();
    const bool movable = ThumbnailModel::IsMovable(&payload);
    // Scrolled to the folders further down, when one could take them.
    if (movable && CanMove(drag_items_) &&
        (drag_pos_.y() < margin || drag_pos_.y() >= list_->viewport()->height() - margin)) {
        if (!drag_scroll_timer_.isActive()) {
            drag_scroll_timer_.start();
        }
    } else {
        drag_scroll_timer_.stop();
    }
    const int row = DropRowAt(drag_items_, movable, drag_pos_);
    model_->SetDropTargetRow(row);
    if (row >= 0) {
        return DropAnswer::Take;
    }
    // One of them, or the empty space: nothing there for them, which is not
    // refusing them (M18.3-02: the arrow, not the forbidden cursor).
    const QModelIndex index = list_->indexAt(drag_pos_);
    const VfsNode* node = index.isValid() ? model_->GetNode(index.row()) : nullptr;
    if (node == nullptr || IsOneOf(drag_items_, node->path)) {
        return DropAnswer::None;
    }
    return DropAnswer::Refuse;
}

void ThumbnailPanel::DragLeft()
{
    drag_scroll_timer_.stop();
    drag_items_.clear();
    model_->SetDropTargetRow(-1);
}

void ThumbnailPanel::Drop(const QMimeData& payload, const QPoint& global)
{
    const QList<VfsPath> items = ThumbnailModel::PathsOf(&payload);
    const int row = DropRowAt(items, ThumbnailModel::IsMovable(&payload),
                              list_->viewport()->mapFromGlobal(global));
    const VfsNode* folder = model_->GetNode(row);
    const std::optional<VfsPath> into =
        folder != nullptr ? std::optional<VfsPath>(folder->path) : std::nullopt;
    DragLeft();
    if (into) {
        emit MoveRequested(items, *into);
    }
}

void ThumbnailPanel::DropRefused(const QMimeData& payload, const QPoint& /*global*/)
{
    emit MoveRefused(ThumbnailModel::PathsOf(&payload));
}

bool ThumbnailPanel::CanMove(const QList<VfsPath>& items) const
{
    if (!move_enabled_ || items.isEmpty() || pages_->currentWidget() != list_) {
        return false;
    }
    // Items in an archive cannot be moved.
    return std::none_of(items.cbegin(), items.cend(),
                        [](const VfsPath& item) { return !item.inner.isEmpty(); });
}

int ThumbnailPanel::DropRowAt(const QList<VfsPath>& items, bool movable, const QPoint& pos) const
{
    if (!movable || !CanMove(items)) {
        return -1;
    }
    const QModelIndex index = list_->indexAt(pos);
    const VfsNode* node = index.isValid() ? model_->GetNode(index.row()) : nullptr;
    // A folder of the file system: an archive, or a folder in one, cannot be
    // written to.
    if (node == nullptr || node->kind != NodeKind::Folder || !node->path.inner.isEmpty()) {
        return -1;
    }
    // Not into one of them or a folder in one, nor where they are (the
    // folder tree's items, from elsewhere, M28.5-19).
    if (IsOneOf(items, node->path) ||
        std::any_of(items.cbegin(), items.cend(),
                    [node](const VfsPath& item) { return IsAtOrIn(node->path, item.host); })) {
        return -1;
    }
    // Where they all are already: nothing to move. Not only the first: the
    // results of a search of the subfolders come from several folders
    // (docs/milestones/M31-bug-fixes.md).
    const bool all_there = std::all_of(items.cbegin(), items.cend(), [node](const VfsPath& item) {
        const std::optional<VfsPath> from = item.GetParent();
        return from && IsSameLocation(*from, node->path);
    });
    if (all_there) {
        return -1;
    }
    return index.row();
}

void ThumbnailPanel::ScrollForDrag()
{
    const int margin = list_->autoScrollMargin();
    const int height = list_->viewport()->height();
    int direction = 0;
    if (drag_pos_.y() < margin) {
        direction = -1;
    } else if (drag_pos_.y() >= height - margin) {
        direction = 1;
    }
    QScrollBar* bar = list_->verticalScrollBar();
    const int before = bar->value();
    // About a screen a second.
    bar->setValue(before + direction * std::max(8, height / 20));
    if (direction == 0 || bar->value() == before) {
        drag_scroll_timer_.stop();  // away from the edges, or at the end
        return;
    }
    // Another item under the mouse (scrolling only for items movable,
    // DragOver()).
    model_->SetDropTargetRow(DropRowAt(drag_items_, true, drag_pos_));
}

bool ThumbnailPanel::OnViewportMouse(QMouseEvent* event)
{
    switch (event->type()) {
        case QEvent::MouseButtonPress:
            drag_requested_ = false;
            ignoring_press_ = false;
            press_index_ = QPersistentModelIndex();
            if (event->button() == Qt::LeftButton) {
                const QModelIndex index = list_->indexAt(event->position().toPoint());
                if (index.isValid()) {
                    press_index_ = index;
                    press_pos_ = event->position().toPoint();
                }
            }
            return false;  // the list selects as it does
        case QEvent::MouseMove: {
            if (drag_requested_ || ignoring_press_) {
                if (event->buttons().testFlag(Qt::LeftButton)) {
                    return true;  // the drag's, or nothing to drag until let go
                }
                // Let go where the list did not see it (the drag ended in
                // another program): the moves are the list's again.
                drag_requested_ = false;
                ignoring_press_ = false;
                return false;
            }
            if (!press_index_.isValid() || !event->buttons().testFlag(Qt::LeftButton)) {
                return false;  // a rubber band from the empty space, or hovering
            }
            // Not a rubber band from an item, which would change the
            // selection to drag; nothing until far enough.
            if ((event->position().toPoint() - press_pos_).manhattanLength() <
                QApplication::startDragDistance()) {
                return true;
            }
            const QModelIndex pressed = press_index_;
            press_index_ = QPersistentModelIndex();
            if (!list_->selectionModel()->isSelected(pressed)) {
                // Taken out with Ctrl: nothing to drag, and no rubber band
                // from it either, until let go.
                ignoring_press_ = true;
                return true;
            }
            const QList<VfsNode> nodes = GetSelectedNodes();
            if (nodes.isEmpty()) {
                return true;
            }
            drag_requested_ = true;
            emit DragRequested(nodes, DragImageOf(pressed, nodes.size()),
                               event->globalPosition().toPoint());
            return true;
        }
        case QEvent::MouseButtonRelease:
            press_index_ = QPersistentModelIndex();
            ignoring_press_ = false;
            if (drag_requested_) {
                drag_requested_ = false;
                return true;  // the drag's
            }
            return false;
        default:
            return false;
    }
}

QPixmap ThumbnailPanel::DragImageOf(const QModelIndex& pressed, qsizetype count) const
{
    QPixmap image = list_->viewport()->grab(list_->visualRect(pressed));
    const qreal ratio = image.devicePixelRatio();
    if (image.width() > kLargestDragImage * ratio || image.height() > kLargestDragImage * ratio) {
        image = image.scaled(QSize(kLargestDragImage, kLargestDragImage) * ratio,
                             Qt::KeepAspectRatio, Qt::SmoothTransformation);
        image.setDevicePixelRatio(ratio);
    }
    if (count > 1 && !image.isNull()) {
        // How many, at the bottom right (as the file explorer's).
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        QFont bold = font();
        bold.setBold(true);
        painter.setFont(bold);
        const QFontMetrics metrics(bold);
        const QString text = QString::number(count);
        const int height = metrics.height();
        const int width = std::max(height, metrics.horizontalAdvance(text) + height / 2);
        const QSize size = image.deviceIndependentSize().toSize();
        const QRect badge(size.width() - width - 2, size.height() - height - 2, width, height);
        const ThemeColors& theme = CurrentTheme();
        painter.setPen(Qt::NoPen);
        painter.setBrush(theme.accent);
        painter.drawRoundedRect(badge, height / 2.0, height / 2.0);
        painter.setPen(theme.menu_selection_text);  // on the accent, as Highlight's text
        painter.drawText(badge, Qt::AlignCenter, text);
    }
    return image;
}

bool ThumbnailPanel::eventFilter(QObject* watched, QEvent* event)
{
    // The left button over the view, and when it was pressed: results found
    // meanwhile wait (IsViewBusy()). The event is a mouse event only for these
    // types: cast after checking it (M31-01, the sanitizers' vptr check).
    if (watched == list_->viewport() &&
        (event->type() == QEvent::MouseButtonPress ||
         event->type() == QEvent::MouseButtonDblClick ||
         event->type() == QEvent::MouseButtonRelease) &&
        static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
        left_held_ = event->type() != QEvent::MouseButtonRelease;
        if (left_held_) {
            last_press_.start();
        }
    }
    // A group's header (docs/milestones/M29-search-covers-sort.md, 設計重點
    // 2.5): a click folds or unfolds it; the mouse over it shown.
    if (watched == list_->viewport() && list_->IsGrouped()) {
        switch (event->type()) {
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonDblClick: {
                const auto* mouse = static_cast<QMouseEvent*>(event);
                const int group = list_->HeaderAt(mouse->position().toPoint());
                if (group >= 0 && mouse->button() == Qt::LeftButton) {
                    header_pressed_ = true;
                    SetGroupFolded(group, !IsGroupFolded(group));
                    return true;
                }
                break;
            }
            case QEvent::MouseButtonRelease:
                if (std::exchange(header_pressed_, false)) {
                    return true;
                }
                break;
            case QEvent::MouseMove: {
                const auto* mouse = static_cast<QMouseEvent*>(event);
                list_->SetHoveredHeader(mouse->buttons() == Qt::NoButton
                                            ? list_->HeaderAt(mouse->position().toPoint())
                                            : -1);
                if (header_pressed_) {
                    return true;  // the header's: no rubber band (docs/milestones/M31-bug-fixes.md)
                }
                break;
            }
            case QEvent::Leave:
                list_->SetHoveredHeader(-1);
                break;
            default:
                break;
        }
    }
    if (watched == list_->viewport() &&
        (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseMove ||
         event->type() == QEvent::MouseButtonRelease) &&
        OnViewportMouse(static_cast<QMouseEvent*>(event))) {
        return true;
    }
    if (watched == list_->viewport() && event->type() == QEvent::Resize) {
        FitCellsToWidth();
        ScheduleRequests();  // more or fewer items in view
        PlaceSearchBar();    // the scroll bar shown or hidden
    }
    // From the mouse to the viewport, from the keyboard to the list.
    if ((watched == list_ || watched == list_->viewport()) &&
        event->type() == QEvent::ContextMenu) {
        OnContextMenu(*static_cast<QContextMenuEvent*>(event));
        return true;
    }
    // The message in place of the items (empty, nothing found, cannot be
    // opened; also over its text): the empty space's menu, for a new folder
    // or pasting there (docs/milestones/M29-search-covers-sort.md, M29-03).
    // None before a location is opened.
    if (watched == message_page_ && event->type() == QEvent::ContextMenu) {
        if (!navigator_.GetLocation().host.isEmpty()) {
            const auto* menu = static_cast<QContextMenuEvent*>(event);
            const QPoint pos = menu->reason() == QContextMenuEvent::Keyboard
                                   ? message_page_->rect().center()
                                   : menu->pos();
            emit ContextMenuRequested(message_page_->mapToGlobal(pos), false);
        }
        return true;
    }
    if (watched == list_->viewport() && event->type() == QEvent::Wheel) {
        const auto* wheel = static_cast<QWheelEvent*>(event);
        if (wheel->modifiers().testFlag(Qt::ControlModifier)) {
            // A step of the thumbnail size per notch; the small turns of a
            // touchpad add up to one.
            wheel_delta_ += wheel->angleDelta().y();
            const int steps = wheel_delta_ / QWheelEvent::DefaultDeltasPerStep;
            wheel_delta_ -= steps * QWheelEvent::DefaultDeltasPerStep;
            if (steps != 0) {
                StepThumbnailSize(steps, wheel->position().toPoint());
            }
            return true;  // not a scroll
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ThumbnailPanel::OnLocationChanged()
{
    // A new visit: the first screen is timed again, failures reported again.
    first_screen_pending_ = true;
    first_screen_known_ = false;
    first_screen_.clear();
    first_screen_timer_.start();
    reported_.clear();
    if (service_) {
        service_->Request({}, GetThumbnailBox());  // drops the previous location's
        // Those that could not be read then, made again the next visit
        // (docs/milestones/M29-search-covers-sort.md, M29-13).
        service_->ForgetUnreadable();
    }
    // A search of the subfolders is kept with its place in the history, to
    // be shown again coming back (docs/milestones/M29-search-covers-sort.md,
    // 設計重點 2.7); another search was in the location left (docs/
    // milestones/M16.6-thumbnail-search.md, 換位置時).
    select_on_return_.reset();
    if (searching_subfolders_) {
        ParkSubfolderSearch();
    } else if (folder_search_tag_ != 0 && IsFiltered()) {
        // A search of the location alone kept for browsing (M29-02): as it
        // is left, each time.
        ParkedSearch parked = SearchAsItIs();
        parked.root = folder_search_root_;
        Park(folder_search_tag_, parked);
    }
    folder_search_tag_ = 0;
    const bool dropped = DropSearch();
    restoring_.reset();
    if (const quint64 tag = navigator_.GetHistoryTag(); tag != 0) {
        if (const auto parked = parked_.constFind(tag);
            parked != parked_.cend() && IsSameLocation(parked->root, navigator_.GetLocation())) {
            restoring_ = std::pair(tag, *parked);
        }
    }
    listing_new_location_ = !navigator_.GetLocation().host.isEmpty();
    if (navigator_.GetLocation().host.isEmpty()) {
        ShowWelcome();  // the navigator was cleared
    } else {
        // Empty until listed: the window's loading indicator shows the wait
        // (docs/milestones/M16.5-loading-and-reading-animation.md; "Loading…"
        // here before). Not the results' cells either (code review).
        ClearGroups();
        SetResultsLayout(false);
        model_->SetNodes({});
        ShowList();
        emit SelectionChanged();
    }
    // The results browsed from here on, as the walk and the folders looked
    // into find them (M29-02).
    UpdateBrowsedResults();
    if (dropped) {
        emit FilterChanged();
    }
}

void ThumbnailPanel::OnItemsReady()
{
    const bool new_location = std::exchange(listing_new_location_, false);
    // A search parked here: once listed (not when it failed or is empty).
    const std::optional<std::pair<quint64, ParkedSearch>> restoring =
        std::exchange(restoring_, std::nullopt);
    if (const std::optional<VfsError> error = navigator_.GetError()) {
        model_->SetNodes({});
        // The library's or system's message too, where the reason alone does
        // not tell enough. Unsupported and Encrypted have the format there,
        // which the reason names.
        bool with_detail = true;
        switch (error->kind) {
            case VfsError::Kind::NotFound:
            case VfsError::Kind::AccessDenied:
            case VfsError::Kind::NotAFolder:
            case VfsError::Kind::Unsupported:
            case VfsError::Kind::Encrypted:
            case VfsError::Kind::Busy:
                with_detail = false;
                break;
            case VfsError::Kind::Corrupt:
            case VfsError::Kind::TooLarge:
            case VfsError::Kind::OutOfMemory:
            case VfsError::Kind::NotAFile:
            case VfsError::Kind::DataCorrupt:
            case VfsError::Kind::UnsupportedMethod:
            case VfsError::Kind::Other:
                break;
        }
        const bool archive = error->path.inner.isEmpty() &&
                             KindFromFileName(error->path.GetName()) == NodeKind::Archive;
        ShowError(archive ? tr("Cannot open this archive") : tr("Cannot open this folder"), *error,
                  with_detail ? error->detail : QString());
        emit SelectionChanged();
        if (first_screen_pending_) {
            FinishFirstScreen();
        }
        return;
    }

    const QList<VfsNode> items = navigator_.GetItems();
    if (items.isEmpty()) {
        model_->SetNodes({});
        ShowMessage(tr("This folder is empty"));
        emit SelectionChanged();
        if (first_screen_pending_) {
            FinishFirstScreen();
        }
        return;
    }
    if (restoring && new_location) {
        if (restoring->second.options.subfolders && subfolder_search_ != nullptr) {
            RestoreSubfolderSearch(restoring->first, restoring->second);
        } else {
            RestoreFolderSearch(restoring->first, restoring->second);
        }
        return;
    }
    if (searching_subfolders_) {
        // Sorted again: what was found too, in the background (設計重點 2.7).
        subfolder_search_->SetSort(navigator_.GetSortOptions());
        if (IsFiltered()) {
            UpdateResults(ResultsUpdate::Now);
            return;
        }
    }
    // Listed again or sorted: the same search. The item to select is seen,
    // the search dropped when it hides it (docs/milestones/
    // M16.6-thumbnail-search.md, 開啟與檔案操作); not for a new location's
    // first listing, whose selection was not asked for (code review): a
    // search typed meanwhile shows its first item then.
    const std::optional<VfsPath> selection = navigator_.GetSelection();
    ClearGroups();
    SetResultsLayout(false);
    QList<VfsNode> shown = Filter(items);
    bool dropped = false;
    if (selection && !new_location && shown.size() < items.size() && !Holds(shown, *selection) &&
        Holds(items, *selection)) {
        dropped = DropSearch();
        shown = items;
    }
    model_->SetNodes(shown);
    if (shown.isEmpty()) {
        ShowSearchMessage();
        emit SelectionChanged();
        if (first_screen_pending_) {
            FinishFirstScreen();
        }
        return;
    }
    ShowList();
    int row = 0;
    if (selection) {
        row = std::max(model_->FindRow(*selection), 0);
    }
    const QModelIndex index = model_->index(row);
    list_->setCurrentIndex(index);
    list_->scrollTo(index, QAbstractItemView::PositionAtCenter);
    ScheduleRequests();
    if (dropped) {
        emit FilterChanged();
    }
}

void ThumbnailPanel::SetFilterText(const QString& text)
{
    // The bar shows the search, also one set from outside.
    if (search_bar_->GetText() != text) {
        search_bar_->SetText(text);
    }
    if (!text.isEmpty() && search_bar_->isHidden()) {
        ForgetFolderImages();  // a new search
        search_bar_->show();
        search_bar_->raise();
        PlaceSearchBar();
    }
    if (text == filter_text_) {
        return;
    }
    filter_text_ = text;
    filter_ = NameFilter(text);
    if (IsShowingSubfolderResults()) {
        UpdateResults(ResultsUpdate::Typed);
    } else {
        ApplyFilter();
    }
    emit FilterChanged();
}

void ThumbnailPanel::SetSearchOptions(const SearchOptions& options)
{
    search_bar_->SetOptions(options);
    if (options == search_options_) {
        return;
    }
    const bool subfolders = options.subfolders != search_options_.subfolders;
    const bool kind = options.kind != search_options_.kind;
    search_options_ = options;
    bool changed = IsFiltered();
    if (subfolders) {
        // The walk starts as the toggle is lit, with the bar open (設計重點
        // 2.2); put out, what it found is forgotten.
        if (options.subfolders) {
            StartSubfolderSearch();
            changed = changed || searching_subfolders_;
        } else {
            changed = DropSubfolderSearch() || changed;
        }
    } else if (kind && searching_subfolders_ && subfolder_search_->IsStarted() &&
               !WalkSuits(options)) {
        // Found for another kind (M29-10): walked again for this one.
        RefreshSubfolderSearch();
    }
    if (IsFiltered()) {
        ApplyFilter();
    }
    if (changed) {
        emit FilterChanged();
    }
}

void ThumbnailPanel::SetShowSearchConditions(bool shown)
{
    search_bar_->SetConditionsShown(shown);
    PlaceSearchBar();
}

bool ThumbnailPanel::IsShowingSearchConditions() const
{
    return search_bar_->IsConditionsShown();
}

bool ThumbnailPanel::WalksContainersOnly(const SearchOptions& options)
{
    return options.kind == SearchKind::FoldersAndArchives;
}

bool ThumbnailPanel::WalkSuits(const SearchOptions& options) const
{
    if (subfolder_search_->IsContainersOnly()) {
        return WalksContainersOnly(options);  // no images or other files kept
    }
    // All of them found: for folders and archives too, once found to the
    // end; stopped at the limit (or still going), walked again counting
    // those only, to go further.
    return !WalksContainersOnly(options) ||
           (!subfolder_search_->IsRunning() && !subfolder_search_->IsPartial());
}

bool ThumbnailPanel::ExcludesFoldersWithoutImages() const
{
    return search_options_.exclude_folders_without_images &&
           search_options_.kind != SearchKind::Images;
}

void ThumbnailPanel::SetFolderImagesCheck(FolderImagesCheck* check)
{
    folder_images_ = check;
    // More folders known (M29-01): shown as found, the view kept; and that
    // the search has ended.
    connect(check, &FolderImagesCheck::Checked, this, [this] {
        UpdateBrowsedResults();  // the results browsed follow them (M29-02)
        if (!IsFiltered() || !ExcludesFoldersWithoutImages()) {
            return;
        }
        if (IsShowingSubfolderResults()) {
            // The last at once, as the walk's: the search has ended.
            UpdateResults(folder_images_->IsLooking() ? ResultsUpdate::Found
                                                      : ResultsUpdate::Walked);
        } else {
            ApplyFilter(true);
        }
        emit FilterChanged();  // the counts, searching or not
    });
}

bool ThumbnailPanel::IsLookingIntoFolders() const
{
    return folder_images_ != nullptr && folder_images_->IsLooking() && IsFiltered() &&
           ExcludesFoldersWithoutImages();
}

void ThumbnailPanel::SetSubfolderSearch(SubfolderSearch* search)
{
    subfolder_search_ = search;
    connect(search, &SubfolderSearch::Found, this, &ThumbnailPanel::OnSubfolderFound);
    connect(search, &SubfolderSearch::Finished, this, &ThumbnailPanel::OnSubfolderFinished);
    // Ordered again for another sort: shown at once, as the location's items.
    connect(search, &SubfolderSearch::Ordered, this, [this] {
        UpdateBrowsedResults();
        if (IsShowingSubfolderResults()) {
            UpdateResults(ResultsUpdate::Now);
        }
    });
    // A file operation changed what was found (設計重點 2.7).
    connect(search, &SubfolderSearch::Changed, this, [this] {
        // Listed again up to the limit, what was found no longer suits the
        // kind (code review of M29-10): walked again for it. Away from the
        // search, coming back decides (RestoreSubfolderSearch()).
        if (searching_subfolders_ && !WalkSuits(search_options_)) {
            RefreshSubfolderSearch();
            return;
        }
        UpdateBrowsedResults();
        if (IsShowingSubfolderResults()) {
            UpdateResults(ResultsUpdate::Changed);
            emit FilterChanged();  // the counts
        }
    });
}

void ThumbnailPanel::StartSubfolderSearch()
{
    if (subfolder_search_ == nullptr || searching_subfolders_ || !search_options_.subfolders ||
        search_bar_->isHidden() || navigator_.GetLocation().host.isEmpty()) {
        return;
    }
    // Its place in the history, to show it again coming back (設計重點 2.7).
    quint64 tag = navigator_.GetHistoryTag();
    if (tag == 0) {
        tag = ++last_tag_;
        navigator_.SetHistoryTag(tag);
    }
    searching_subfolders_ = true;
    search_tag_ = tag;
    walk_tag_ = tag;
    folded_.clear();  // a new search: every group unfolded
    subfolder_search_->Start(navigator_.GetLocation(), search_levels_, navigator_.GetSortOptions(),
                             WalksContainersOnly(search_options_));
}

void ThumbnailPanel::SetSearchLevels(int levels)
{
    if (levels == search_levels_) {
        return;
    }
    search_levels_ = levels;
    RefreshSubfolderSearch();
}

void ThumbnailPanel::RefreshSubfolderSearch()
{
    if (subfolder_search_ == nullptr) {
        return;
    }
    if (!searching_subfolders_) {
        // Kept for going back: walked again then.
        if (walk_tag_ != 0) {
            walk_tag_ = 0;
            subfolder_search_->Clear();
        }
        return;
    }
    if (IsFiltered()) {
        results_view_ = SearchAsItIs();
    }
    walk_tag_ = search_tag_;
    subfolder_search_->Start(navigator_.GetLocation(), search_levels_, navigator_.GetSortOptions(),
                             WalksContainersOnly(search_options_));
    if (IsShowingSubfolderResults()) {
        UpdateResults(ResultsUpdate::Now);
    }
    emit FilterChanged();  // walking
}

void ThumbnailPanel::SetSearchGrouping(const SearchGrouping& grouping)
{
    if (grouping == grouping_) {
        return;
    }
    grouping_ = grouping;
    if (IsShowingSubfolderResults()) {
        UpdateResults(ResultsUpdate::Now);
    }
}

VfsPath ThumbnailPanel::GetGroupFolder(int group) const
{
    return group >= 0 && group < int(groups_.size()) ? groups_.at(group).folder : VfsPath();
}

bool ThumbnailPanel::IsGroupFolded(int group) const
{
    return group >= 0 && group < int(groups_.size()) && folded_.contains(groups_.at(group).folder);
}

QRect ThumbnailPanel::GetGroupHeaderRect(int group) const
{
    return list_->HeaderRect(group);
}

void ThumbnailPanel::SetGroupFolded(int group, bool folded)
{
    if (group < 0 || group >= int(groups_.size()) || folded == IsGroupFolded(group)) {
        return;
    }
    if (folded) {
        folded_.insert(groups_.at(group).folder);
    } else {
        folded_.remove(groups_.at(group).folder);
    }
    ApplyGroupLayouts();
}

void ThumbnailPanel::ExpandAllGroups()
{
    if (groups_.isEmpty()) {
        return;
    }
    folded_.clear();
    ApplyGroupLayouts();
}

void ThumbnailPanel::CollapseAllGroups()
{
    if (groups_.isEmpty()) {
        return;
    }
    for (const ResultGroup& group : std::as_const(groups_)) {
        folded_.insert(group.folder);
    }
    ApplyGroupLayouts();
}

void ThumbnailPanel::ExpandOnlyGroup(int group)
{
    if (group < 0 || group >= int(groups_.size())) {
        return;
    }
    for (const ResultGroup& other : std::as_const(groups_)) {
        folded_.insert(other.folder);
    }
    folded_.remove(groups_.at(group).folder);
    ApplyGroupLayouts();
    list_->verticalScrollBar()->setValue(list_->HeaderRect(group).top() +
                                         list_->verticalScrollBar()->value());
}

void ThumbnailPanel::SelectGroup(int group)
{
    if (group < 0 || group >= int(groups_.size())) {
        return;
    }
    SetGroupFolded(group, false);
    const ResultGroup& selected = groups_.at(group);
    QItemSelectionModel* selection = list_->selectionModel();
    selection->setCurrentIndex(model_->index(selected.first), QItemSelectionModel::NoUpdate);
    selection->select(QItemSelection(model_->index(selected.first),
                                     model_->index(selected.first + selected.count - 1)),
                      QItemSelectionModel::ClearAndSelect);
    list_->scrollTo(model_->index(selected.first));
}

void ThumbnailPanel::OpenGroupFolder(int group)
{
    const VfsPath folder = GetGroupFolder(group);
    if (folder.host.isEmpty()) {
        return;
    }
    if (IsSameLocation(folder, navigator_.GetLocation())) {
        CloseSearch();  // the location's own items
        return;
    }
    navigator_.Navigate(folder);  // the search kept for coming back
}

QMenu* ThumbnailPanel::CreateGroupMenu(int group, QWidget* parent)
{
    auto* menu = new QMenu(parent);
    // By its folder: more found while the menu is open orders the groups
    // again (docs/milestones/M31-bug-fixes.md). Gone by then: nothing.
    const VfsPath folder = GetGroupFolder(group);
    const auto add = [this, menu, folder](const char* name, const QString& text,
                                          void (ThumbnailPanel::*handler)(int)) {
        QAction* action = menu->addAction(text);
        action->setObjectName(QLatin1String(name));
        connect(action, &QAction::triggered, this, [this, folder, handler] {
            if (const int now = GroupOf(folder); now >= 0) {
                (this->*handler)(now);
            }
        });
        return action;
    };
    add("actionExpandOnlyGroup", tr("&Expand Only This Group"), &ThumbnailPanel::ExpandOnlyGroup);
    // The shortcuts' (設計重點 2.5): their keys shown.
    for (const KeyAction action : {KeyAction::ExpandAllGroups, KeyAction::CollapseAllGroups}) {
        if (QAction* qaction = GetAction(action)) {
            menu->addAction(qaction);
        }
    }
    menu->addSeparator();
    add("actionSelectGroup", tr("&Select This Group"), &ThumbnailPanel::SelectGroup);
    add("actionOpenGroupFolder", tr("&Open This Folder"), &ThumbnailPanel::OpenGroupFolder);
    return menu;
}

bool ThumbnailPanel::SameGroups(const QList<ResultGroup>& a, const QList<ResultGroup>& b)
{
    return std::equal(a.cbegin(), a.cend(), b.cbegin(), b.cend(),
                      [](const ResultGroup& x, const ResultGroup& y) {
                          return x.folder == y.folder && x.title == y.title && x.first == y.first &&
                                 x.count == y.count;
                      });
}

QList<std::pair<VfsPath, int>> ThumbnailPanel::ItemsInView() const
{
    QList<std::pair<VfsPath, int>> items;
    if (pages_->currentWidget() != list_ || list_->verticalScrollBar()->value() == 0) {
        return items;  // at the top: kept there
    }
    const auto [first, last] = VisibleRows();
    for (int row = first; row <= last; ++row) {
        const VfsNode* node = model_->GetNode(row);
        if (node != nullptr && !list_->isRowHidden(row)) {
            items.append({node->path, -list_->visualRect(model_->index(row)).top()});
        }
    }
    return items;
}

std::pair<int, int> ThumbnailPanel::FirstStillShown(
    const QList<std::pair<VfsPath, int>>& items) const
{
    for (const auto& [path, offset] : items) {
        if (const int row = model_->FindRow(path); row >= 0 && !list_->isRowHidden(row)) {
            return {row, offset};
        }
    }
    return {-1, 0};
}

bool ThumbnailPanel::IsViewBusy() const
{
    // Held, as the system has it: the release may never reach the list (a
    // drag of the thumbnails is the bookmark bar's, whose filter on the
    // application takes it; code review).
    if (left_held_ && !(QGuiApplication::mouseButtons() & Qt::LeftButton)) {
        left_held_ = false;
    }
    return list_->IsEditing() || left_held_ ||
           (last_press_.isValid() && last_press_.elapsed() < QApplication::doubleClickInterval());
}

std::optional<std::pair<int, int>> ThumbnailPanel::GetResultPage(const VfsPath& image) const
{
    const std::optional<VfsPath> folder = image.GetParent();
    if (!folder || !IsShowingSubfolderResults()) {
        return std::nullopt;
    }
    // Its folder's images, in the order of the results, as its pages are.
    const QList<SubfolderSearch::Item>& items = subfolder_search_->GetItems();
    const QList<SubfolderSearch::Folder>& folders = subfolder_search_->GetFolders();
    int index = -1;
    int count = 0;
    for (const int at : subfolder_search_->GetOrder()) {
        const SubfolderSearch::Item& item = items.at(at);
        if (item.kind != NodeKind::Image ||
            !IsSameLocation(folders.at(item.folder).path, *folder)) {
            continue;
        }
        if (IsSameLocation(SubfolderSearch::PathOf(folders.at(item.folder), item.name), image)) {
            index = count;
        }
        ++count;
    }
    return index >= 0 ? std::optional(std::pair(index, count)) : std::nullopt;
}

int ThumbnailPanel::GroupOf(const VfsPath& folder) const
{
    if (folder.host.isEmpty()) {
        return -1;
    }
    for (int group = 0; group < int(groups_.size()); ++group) {
        if (IsSameLocation(groups_.at(group).folder, folder)) {
            return group;
        }
    }
    return -1;
}

void ThumbnailPanel::ApplyGroupLayouts()
{
    QList<GroupLayout> layouts;
    layouts.reserve(groups_.size());
    for (const ResultGroup& group : std::as_const(groups_)) {
        layouts.append(
            GroupLayout{group.title, group.first, group.count, folded_.contains(group.folder)});
    }
    // The header clicked where it was: what is above it does not move.
    const int scroll = list_->verticalScrollBar()->value();
    list_->SetGroups(layouts);
    list_->verticalScrollBar()->setValue(scroll);
    DropHiddenSelection();
    if (const QModelIndex current = list_->currentIndex();
        current.isValid() && list_->isRowHidden(current.row())) {
        // Folded: the current item the first one shown, not selected.
        for (int row = 0; row < model_->rowCount(); ++row) {
            if (!list_->isRowHidden(row)) {
                list_->selectionModel()->setCurrentIndex(model_->index(row),
                                                         QItemSelectionModel::NoUpdate);
                break;
            }
        }
    }
    emit SelectionChanged();
    ScheduleRequests();
}

void ThumbnailPanel::ClearGroups()
{
    groups_.clear();
    list_->SetGroups({});
    UpdateGroupActions();
}

void ThumbnailPanel::UpdateGroupActions()
{
    for (const KeyAction action : {KeyAction::ExpandAllGroups, KeyAction::CollapseAllGroups}) {
        if (QAction* qaction = GetAction(action)) {
            qaction->setEnabled(!groups_.isEmpty());
        }
    }
}

void ThumbnailPanel::DropHiddenSelection()
{
    if (dropping_hidden_ || !list_->IsGrouped() || folded_.isEmpty()) {
        return;
    }
    QList<int> rows;
    for (const QItemSelectionRange& range : list_->selectionModel()->selection()) {
        for (int row = range.top(); row <= range.bottom(); ++row) {
            if (list_->isRowHidden(row)) {
                rows << row;
            }
        }
    }
    const QItemSelection hidden = RowRanges(*model_, rows);
    if (!hidden.isEmpty()) {
        dropping_hidden_ = true;
        list_->selectionModel()->select(hidden, QItemSelectionModel::Deselect);
        dropping_hidden_ = false;
    }
}

void ThumbnailPanel::RenamePaths(const QString& from, const QString& to)
{
    if (searching_subfolders_) {
        renamed_.append(std::pair(from, to));
    }
    for (ParkedSearch& parked : parked_) {
        parked.root = RenamedPath(parked.root, from, to);
        for (VfsPath& path : parked.selected) {
            path = RenamedPath(path, from, to);
        }
        if (parked.current) {
            parked.current = RenamedPath(*parked.current, from, to);
        }
    }
}

ThumbnailPanel::ParkedSearch ThumbnailPanel::SearchAsItIs() const
{
    ParkedSearch search;
    search.root = searching_subfolders_ && subfolder_search_ != nullptr
                      ? subfolder_search_->GetRoot()
                      : navigator_.GetLocation();
    search.text = filter_text_;
    search.options = search_options_;
    for (const VfsNode& node : GetSelectedNodes()) {
        search.selected.append(node.path);
    }
    if (const VfsNode* node = GetCurrentNode()) {
        search.current = node->path;
    }
    search.scroll = list_->verticalScrollBar()->value();
    search.folded = folded_;
    return search;
}

void ThumbnailPanel::ParkSubfolderSearch()
{
    results_timer_.stop();
    Park(search_tag_, results_view_.value_or(SearchAsItIs()));
    results_view_.reset();
    // Its walk goes on, for coming back; nothing shown meanwhile.
    searching_subfolders_ = false;
}

void ThumbnailPanel::Park(quint64 tag, ParkedSearch parked)
{
    parked.left = ++last_parked_;
    parked_.insert(tag, parked);
    if (parked_.size() > kMaxParked) {
        // The one left longest ago (not the one started first: one shown
        // again and left again is the latest).
        const auto oldest = std::min_element(
            parked_.cbegin(), parked_.cend(),
            [](const ParkedSearch& a, const ParkedSearch& b) { return a.left < b.left; });
        parked_.remove(oldest.key());
    }
}

QList<VfsPath> ThumbnailPanel::GetResultStops() const
{
    QList<VfsPath> stops;
    if (!IsFiltered()) {
        return stops;
    }
    for (int row = 0; row < model_->rowCount(); ++row) {
        const VfsNode* node = model_->GetNode(row);
        if (node != nullptr && node->IsContainer() && !list_->isRowHidden(row)) {
            stops.append(node->path);
        }
    }
    return stops;
}

quint64 ThumbnailPanel::KeepSearchForBrowsing()
{
    if (searching_subfolders_) {
        return search_tag_;  // parked as the location changes
    }
    // A search of the location alone (M29-02): kept as the location changes
    // (OnLocationChanged()); its folders and archives matched, those not
    // known to hold images too, to be browsed as they are looked into.
    quint64 tag = navigator_.GetHistoryTag();
    if (tag == 0) {
        tag = ++last_tag_;
        navigator_.SetHistoryTag(tag);
    }
    folder_search_tag_ = tag;
    folder_search_root_ = navigator_.GetLocation();
    browsed_folders_.tag = tag;
    browsed_folders_.exclude = ExcludesFoldersWithoutImages();
    browsed_folders_.candidates.clear();
    for (const VfsNode& node : navigator_.GetItems()) {
        if (node.IsContainer() && IsOfKind(node.kind, search_options_.kind) &&
            filter_.MatchesNormalized(NameFilter::Normalize(node.name))) {
            browsed_folders_.candidates.append(node);
        }
    }
    return tag;
}

void ThumbnailPanel::SelectOnReturn(const VfsPath& path)
{
    select_on_return_ = path;
}

void ThumbnailPanel::UpdateBrowsedResults()
{
    browsed_unknown_.clear();
    const quint64 tag = navigator_.GetResultsTag();
    const auto parked = parked_.constFind(tag);
    if (tag == 0 || parked == parked_.cend()) {
        return;  // not browsing a search left
    }
    QList<VfsPath> stops;
    if (parked->options.subfolders) {
        if (tag != walk_tag_ || subfolder_search_ == nullptr) {
            return;  // not the latest walk's
        }
        stops = StopsOf(MatchItems(NameFilter(parked->text), parked->options, &browsed_unknown_),
                        parked->folded);
    } else if (tag == browsed_folders_.tag) {
        // A search of the location alone: those matched as they are known.
        for (const VfsNode& node : std::as_const(browsed_folders_.candidates)) {
            if (browsed_folders_.exclude && node.kind == NodeKind::Folder) {
                bool holds_images = false;
                bool stale = false;
                if (!LookedInto(node.path, &holds_images, &stale) || stale) {
                    browsed_unknown_.append(node.path);
                }
                if (!holds_images) {
                    continue;
                }
            }
            stops.append(node.path);
        }
    } else {
        return;
    }
    navigator_.SetResults(tag, stops);
    if (!IsFiltered()) {
        RequestFolderImages({});  // the results browsed's, no search shown
    }
}

bool ThumbnailPanel::LookedInto(const VfsPath& folder, bool* holds_images, bool* stale) const
{
    *holds_images = false;
    *stale = false;
    if (folder_images_ == nullptr) {
        return false;
    }
    const std::optional<bool> found = folder_images_->Get(folder);
    if (!found) {
        return false;
    }
    *holds_images = *found;
    *stale = folder_images_->IsStale(folder);
    return true;
}

void ThumbnailPanel::RequestFolderImages(const QList<VfsPath>& unknown)
{
    if (folder_images_ == nullptr) {
        return;
    }
    // A search shown: its own; none, those of the results browsed, still
    // looked into while they are (M29-02).
    folder_images_->Request(IsFiltered() ? unknown : browsed_unknown_);
}

QList<VfsPath> ThumbnailPanel::StopsOf(const QList<int>& matches, const QSet<VfsPath>& folded) const
{
    const QList<SubfolderSearch::Item>& items = subfolder_search_->GetItems();
    const QList<SubfolderSearch::Folder>& walked = subfolder_search_->GetFolders();
    const auto is_container = [&items](int index) {
        return items.at(index).kind == NodeKind::Folder ||
               items.at(index).kind == NodeKind::Archive;
    };
    // In the order of the results shown (ShowResults()).
    QList<int> shown;
    if (grouping_.by_folder) {
        QList<QList<int>> in_folder(walked.size());
        for (const int index : matches) {
            if (is_container(index)) {
                in_folder[items.at(index).folder].append(index);
            }
        }
        QList<int> folder_order = subfolder_search_->GetFolderOrder();
        if (grouping_.descending) {
            std::reverse(folder_order.begin(), folder_order.end());
        }
        for (const int folder : std::as_const(folder_order)) {
            if (!folded.contains(walked.at(folder).path)) {
                shown += in_folder.at(folder);
            }
        }
    } else {
        for (const int index : matches) {
            if (is_container(index)) {
                shown.append(index);
            }
        }
    }
    QList<VfsPath> stops;
    stops.reserve(shown.size());
    for (const int index : std::as_const(shown)) {
        stops.append(
            SubfolderSearch::PathOf(walked.at(items.at(index).folder), items.at(index).name));
    }
    return stops;
}

void ThumbnailPanel::RestoreSubfolderSearch(quint64 tag, const ParkedSearch& parked)
{
    parked_.remove(tag);  // parked again when left
    // The bar as it was; the keys stay with the items, the one opened
    // selected (設計重點 2.8).
    search_options_ = parked.options;
    search_bar_->SetOptions(parked.options);
    search_bar_->SetText(parked.text);
    search_bar_->show();
    search_bar_->raise();
    PlaceSearchBar();
    filter_text_ = parked.text;
    filter_ = NameFilter(parked.text);
    searching_subfolders_ = true;
    search_tag_ = tag;
    folded_ = parked.folded;  // as left
    if (!parked.text.isEmpty()) {
        results_view_ = parked;
    }
    const VfsPath location = navigator_.GetLocation();
    if (walk_tag_ == tag && subfolder_search_->IsStarted() &&
        IsSameLocation(subfolder_search_->GetRoot(), location) &&
        subfolder_search_->GetLevels() == search_levels_ && WalkSuits(parked.options)) {
        // What was found, kept (設計重點 2.7): in the order there is now.
        subfolder_search_->SetSort(navigator_.GetSortOptions());
    } else {
        walk_tag_ = tag;
        subfolder_search_->Start(location, search_levels_, navigator_.GetSortOptions(),
                                 WalksContainersOnly(parked.options));
    }
    ApplyFilter();
    emit FilterChanged();
}

void ThumbnailPanel::RestoreFolderSearch(quint64 tag, const ParkedSearch& parked)
{
    parked_.remove(tag);  // kept again as it is left
    folder_search_tag_ = tag;
    folder_search_root_ = parked.root;
    search_options_ = parked.options;
    search_bar_->SetOptions(parked.options);
    search_bar_->SetText(parked.text);
    search_bar_->show();
    search_bar_->raise();
    PlaceSearchBar();
    filter_text_ = parked.text;
    filter_ = NameFilter(parked.text);
    ApplyFilter();
    // As left; or the result left browsing them (SelectOnReturn()).
    QList<VfsPath> selected = parked.selected;
    std::optional<VfsPath> current = parked.current;
    const bool returned = select_on_return_ && model_->FindRow(*select_on_return_) >= 0;
    if (returned) {
        selected = {*select_on_return_};
        current = select_on_return_;
    }
    select_on_return_.reset();
    if (pages_->currentWidget() == list_) {
        QList<int> rows;
        for (const VfsPath& path : std::as_const(selected)) {
            if (const int row = model_->FindRow(path); row >= 0) {
                rows << row;
            }
        }
        const QItemSelection selection = RowRanges(*model_, rows);
        const int current_row = current ? model_->FindRow(*current) : -1;
        QItemSelectionModel* selection_model = list_->selectionModel();
        selection_model->setCurrentIndex(model_->index(std::max(current_row, 0)),
                                         QItemSelectionModel::NoUpdate);
        selection_model->select(selection, QItemSelectionModel::ClearAndSelect);
        list_->doItemsLayout();  // for the scroll bar's range
        list_->verticalScrollBar()->setValue(parked.scroll);
        if (returned) {
            list_->scrollTo(list_->currentIndex());
        }
        emit SelectionChanged();
    }
    emit FilterChanged();
}

bool ThumbnailPanel::DropSubfolderSearch()
{
    results_timer_.stop();
    results_view_.reset();
    renamed_.clear();
    if (!searching_subfolders_) {
        return false;
    }
    // Not kept for coming back either.
    searching_subfolders_ = false;
    folded_.clear();
    parked_.remove(search_tag_);
    walk_tag_ = 0;
    subfolder_search_->Clear();
    return true;
}

void ThumbnailPanel::OnSubfolderFound()
{
    UpdateBrowsedResults();
    if (IsShowingSubfolderResults()) {
        UpdateResults(ResultsUpdate::Found);
        emit FilterChanged();  // the counts
    }
}

void ThumbnailPanel::OnSubfolderFinished()
{
    UpdateBrowsedResults();
    if (!IsShowingSubfolderResults()) {
        return;
    }
    // Searching… gives way to the message that nothing was found, and the
    // last batch is shown at once.
    UpdateResults(ResultsUpdate::Walked);
    emit FilterChanged();  // the counts, no longer walking
}

void ThumbnailPanel::UpdateResults(ResultsUpdate why)
{
    switch (why) {
        case ResultsUpdate::Now:
            break;
        case ResultsUpdate::Walked:
        case ResultsUpdate::Changed:
            // Not while the view is in use: a name edited, the left button
            // held, between the clicks of a double click (docs/milestones/
            // M31-bug-fixes.md); shown once it is not.
            if (IsViewBusy()) {
                if (!results_timer_.isActive()) {
                    results_keep_view_ = true;
                    results_timer_.start(kBusyRetryMs);
                }
                results_changed_ = results_changed_ || why == ResultsUpdate::Changed;
                return;
            }
            ShowResults(MatchResults(), true, why == ResultsUpdate::Changed);
            return;
        case ResultsUpdate::Typed: {
            // Matching is quick (3 ms for 100,000 names); showing many is not.
            const QList<int> matches = MatchResults();
            if (matches.size() > kManyResults) {
                results_keep_view_ = false;
                results_timer_.start(kTypingPauseMs);
                return;
            }
            ShowResults(matches, false);
            return;
        }
        case ResultsUpdate::Found: {
            if (results_timer_.isActive()) {
                return;  // shown with the next one
            }
            const qint64 wait = std::max<qint64>(kResultsMs, kResultsCostShare * results_cost_ms_);
            if (IsViewBusy()) {
                results_keep_view_ = true;
                results_timer_.start(kBusyRetryMs);
                return;
            }
            if (since_results_.isValid() && since_results_.elapsed() < wait) {
                results_keep_view_ = true;
                results_timer_.start(int(wait - since_results_.elapsed()));
                return;
            }
            ShowResults(MatchResults(), true);
            return;
        }
    }
    ShowResults(MatchResults(), false);
}

QList<int> ThumbnailPanel::MatchResults()
{
    QList<VfsPath> unknown;  // folders matched, whether they hold images to look into
    const QList<int> matches = MatchItems(filter_, search_options_, &unknown);
    RequestFolderImages(unknown);
    return matches;
}

QList<int> ThumbnailPanel::MatchItems(const NameFilter& filter, const SearchOptions& options,
                                      QList<VfsPath>* unknown) const
{
    QList<int> matches;
    const bool exclude =
        options.exclude_folders_without_images && options.kind != SearchKind::Images;
    const QList<SubfolderSearch::Item>& items = subfolder_search_->GetItems();
    const QList<SubfolderSearch::Folder>& folders = subfolder_search_->GetFolders();
    const QList<std::optional<bool>>& holds = subfolder_search_->GetHoldsImages();
    for (const int index : subfolder_search_->GetOrder()) {
        const SubfolderSearch::Item& item = items.at(index);
        if (!IsOfKind(item.kind, options.kind) || !filter.MatchesNormalized(item.normalized_name)) {
            continue;
        }
        if (exclude && item.kind == NodeKind::Folder) {
            // Known by the walk, listed (M29-01); or as the walk gets there;
            // else looked into, shown once it holds images.
            const bool walked = item.walked >= 0 && item.walked < holds.size();
            bool known = walked && holds.at(item.walked).has_value();
            bool holds_images = known && *holds.at(item.walked);
            if (!known && walked && subfolder_search_->IsRunning()) {
                continue;
            }
            if (!known) {
                const VfsPath path = SubfolderSearch::PathOf(folders.at(item.folder), item.name);
                bool stale = false;
                known = LookedInto(path, &holds_images, &stale);
                // Stale (rechecked): shown as it was until looked into again.
                if (unknown != nullptr && (!known || stale)) {
                    unknown->append(path);
                }
            }
            if (!holds_images) {
                continue;
            }
        }
        matches.append(index);
    }
    return matches;
}

void ThumbnailPanel::ShowResults(const QList<int>& matches, bool keep_view, bool changed)
{
    results_timer_.stop();
    if (navigator_.GetItems().isEmpty()) {
        return;  // not listed yet, empty or failed: their own messages stay
    }
    QElapsedTimer cost;
    cost.start();
    // The model is replaced: the selection is kept by path, and the item at
    // the top of the view when kept there (not at the top: the first found
    // stay in view).
    QSet<VfsPath> selected;
    for (const VfsNode& node : GetSelectedNodes()) {
        selected.insert(node.path);
    }
    std::optional<VfsPath> current;
    if (const VfsNode* node = GetCurrentNode()) {
        current = node->path;
    }
    const int current_row_before = list_->currentIndex().row();
    // Shown again or walked again: the selection and the scroll kept for it,
    // once walked.
    std::optional<ParkedSearch> view;
    if (results_view_ && !subfolder_search_->IsRunning() && !IsLookingIntoFolders()) {
        view = std::exchange(results_view_, std::nullopt);
        selected = QSet<VfsPath>(view->selected.cbegin(), view->selected.cend());
        current = view->current;
    }
    if (changed) {
        // Renamed: by their new names.
        for (const auto& [from, to] : std::exchange(renamed_, {})) {
            QSet<VfsPath> followed;
            for (const VfsPath& path : selected) {
                followed.insert(RenamedPath(path, from, to));
            }
            selected = followed;
            if (current) {
                current = RenamedPath(*current, from, to);
            }
        }
    }
    // Those in view, how far above the view's top each is: the first still
    // there kept where it was (the one at the top deleted: the next,
    // docs/milestones/M31-bug-fixes.md).
    const QList<std::pair<VfsPath, int>> tops =
        keep_view ? ItemsInView() : QList<std::pair<VfsPath, int>>();

    const QList<SubfolderSearch::Item>& items = subfolder_search_->GetItems();
    const QList<SubfolderSearch::Folder>& walked = subfolder_search_->GetFolders();
    // Those in the location itself say its name (設計重點 2.4).
    const QString location_name = subfolder_search_->GetRoot().GetName();
    const auto folder_name = [&location_name](const SubfolderSearch::Folder& folder) {
        return folder.relative.isEmpty() ? location_name : folder.relative;
    };
    // Grouped (設計重點 2.5): a group for each folder, in the order of the
    // tree (reversed when descending), the results' order in each.
    QList<int> shown = matches;
    const QList<ResultGroup> old_groups = std::exchange(groups_, {});
    const bool grouped = grouping_.by_folder;
    if (grouped) {
        QList<QList<int>> in_folder(walked.size());
        for (const int index : matches) {
            in_folder[items.at(index).folder].append(index);
        }
        QList<int> folder_order = subfolder_search_->GetFolderOrder();
        if (grouping_.descending) {
            std::reverse(folder_order.begin(), folder_order.end());
        }
        shown.clear();
        shown.reserve(matches.size());
        for (const int folder : std::as_const(folder_order)) {
            const QList<int>& found = in_folder.at(folder);
            if (found.isEmpty()) {
                continue;
            }
            groups_.append(
                ResultGroup{walked.at(folder).path,
                            tr("%1 (%2)", "a group's header: its folder, how many")
                                .arg(folder_name(walked.at(folder)), QString::number(found.size())),
                            int(shown.size()), int(found.size())});
            shown += found;
        }
    }
    QList<VfsNode> nodes;
    QStringList folders;
    nodes.reserve(shown.size());
    folders.reserve(shown.size());
    for (const int index : std::as_const(shown)) {
        const SubfolderSearch::Item& item = items.at(index);
        const SubfolderSearch::Folder& folder = walked.at(item.folder);
        VfsNode node;
        node.path = SubfolderSearch::PathOf(folder, item.name);
        node.name = item.name;
        node.kind = item.kind;
        node.size = item.size;
        node.modified = item.modified;
        node.hidden = item.hidden;
        nodes.append(std::move(node));
        folders.append(folder_name(folder));
    }
    // Nothing shown changed (a folder listed again as it was): the list is
    // not set again, nothing in it lost (docs/milestones/M31-bug-fixes.md).
    // Not when a view is shown again, nor without results: their message
    // follows the walk.
    if (!view && !nodes.isEmpty() && pages_->currentWidget() == list_ &&
        results_layout_ == !grouped && SameNodes(model_->GetNodes(), nodes) &&
        model_->GetFolders() == folders && SameGroups(old_groups, groups_)) {
        since_results_.start();
        results_cost_ms_ = cost.elapsed();
        return;
    }
    // The folders under the names when not grouped: the headers say them.
    SetResultsLayout(!grouped);
    model_->SetNodes(std::move(nodes), std::move(folders));
    QList<GroupLayout> layouts;
    layouts.reserve(groups_.size());
    for (const ResultGroup& group : std::as_const(groups_)) {
        layouts.append(
            GroupLayout{group.title, group.first, group.count, folded_.contains(group.folder)});
    }
    list_->SetGroups(layouts);
    UpdateGroupActions();
    if (model_->rowCount() == 0) {
        ShowSearchMessage();
        emit SelectionChanged();
        ScheduleRequests();  // none in view: the jobs of those hidden are dropped
        if (first_screen_pending_) {
            FinishFirstScreen();  // nothing to wait for (shown again, coming back)
        }
        since_results_.start();
        results_cost_ms_ = cost.elapsed();
        emit ResultsShown();
        return;
    }
    ShowList();
    // Back from the results browsed: the one left (SelectOnReturn(), M29-02).
    bool returned = false;
    if (view && select_on_return_) {
        const int row = model_->FindRow(*select_on_return_);
        if (row >= 0 && !list_->isRowHidden(row)) {
            selected = {*select_on_return_};
            current = select_on_return_;
            returned = true;
        }
        select_on_return_.reset();
    }
    QList<int> selected_rows;
    for (int row = 0; row < model_->rowCount(); ++row) {
        if (!list_->isRowHidden(row) && selected.contains(model_->GetNode(row)->path)) {
            selected_rows << row;
        }
    }
    QItemSelection selection = RowRanges(*model_, selected_rows);
    int current_row = current ? model_->FindRow(*current) : -1;
    if (current_row >= 0 && list_->isRowHidden(current_row)) {
        current_row = -1;  // in a folded group
    }
    if (changed && current && current_row < 0 && current_row_before >= 0 &&
        !list_->isRowHidden(std::min(current_row_before, model_->rowCount() - 1))) {
        // Gone by a file operation (deleted, moved away): the one in its
        // place.
        current_row = std::min(current_row_before, model_->rowCount() - 1);
        selection.select(model_->index(current_row), model_->index(current_row));
    }
    for (int row = 0; row < model_->rowCount() && current_row < 0; ++row) {
        if (!list_->isRowHidden(row)) {
            current_row = row;  // the first shown, not selected
        }
    }
    QItemSelectionModel* selection_model = list_->selectionModel();
    selection_model->setCurrentIndex(model_->index(std::max(current_row, 0)),
                                     QItemSelectionModel::NoUpdate);
    selection_model->select(selection, QItemSelectionModel::ClearAndSelect);
    const auto [top_row, top_offset] = FirstStillShown(tops);
    if (view) {
        // As left (laid out first, for the scroll bar's range).
        list_->doItemsLayout();
        list_->verticalScrollBar()->setValue(view->scroll);
        if (returned) {
            list_->scrollTo(list_->currentIndex());
        }
    } else if (top_row >= 0) {
        // Laid out (scrollTo() does it), then the item as high as it was.
        list_->scrollTo(model_->index(top_row), QAbstractItemView::PositionAtTop);
        list_->verticalScrollBar()->setValue(list_->verticalScrollBar()->value() + top_offset);
    } else if (keep_view) {
        list_->scrollToTop();
    } else if (current_row >= 0) {
        list_->scrollTo(list_->currentIndex());
    } else {
        list_->scrollToTop();
    }
    emit SelectionChanged();
    ScheduleRequests();
    since_results_.start();
    results_cost_ms_ = cost.elapsed();
    emit ResultsShown();
}

void ThumbnailPanel::SetResultsLayout(bool results)
{
    if (results == results_layout_) {
        return;
    }
    results_layout_ = results;
    delegate_->SetShowFolders(results);
    UpdateCellSize();
}

const QList<VfsNode>& ThumbnailPanel::GetShownNodes() const
{
    return model_->GetNodes();
}

QList<VfsNode> ThumbnailPanel::Filter(const QList<VfsNode>& items)
{
    if (filter_.IsEmpty()) {
        RequestFolderImages({});  // those asked for not wanted
        return items;
    }
    // Normalized once per listing (or order): the names of another list are
    // normalized again.
    if (normalized_of_.constData() != items.constData() ||
        normalized_names_.size() != items.size()) {
        normalized_of_ = items;
        normalized_names_.clear();
        normalized_names_.reserve(items.size());
        for (const VfsNode& node : items) {
            normalized_names_.append(NameFilter::Normalize(node.name));
        }
    }
    // The kind, as the search bar's conditions say (設計重點 2.1); the
    // folders without images left out, those matched looked into, shown once
    // they hold images (M29-01).
    const bool exclude = ExcludesFoldersWithoutImages();
    QList<VfsPath> unknown;
    QList<VfsNode> shown;
    for (qsizetype i = 0; i < items.size(); ++i) {
        const VfsNode& node = items.at(i);
        if (!IsOfKind(node.kind, search_options_.kind) ||
            !filter_.MatchesNormalized(normalized_names_.at(i))) {
            continue;
        }
        if (exclude && node.kind == NodeKind::Folder) {
            bool holds_images = false;
            bool stale = false;
            if (!LookedInto(node.path, &holds_images, &stale) || stale) {
                unknown.append(node.path);
            }
            if (!holds_images) {
                continue;
            }
        }
        shown.append(node);
    }
    RequestFolderImages(unknown);
    return shown;
}

void ThumbnailPanel::ApplyFilter(bool keep_view)
{
    if (IsShowingSubfolderResults()) {
        UpdateResults(ResultsUpdate::Now);
        return;
    }
    results_timer_.stop();
    SetResultsLayout(false);
    ClearGroups();
    const QList<VfsNode> items = navigator_.GetItems();
    if (items.isEmpty()) {
        return;  // not listed yet, empty or failed: their own messages stay
    }
    // The model is replaced: the selection is kept by path.
    QSet<VfsPath> selected;
    for (const VfsNode& node : GetSelectedNodes()) {
        selected.insert(node.path);
    }
    std::optional<VfsPath> current;
    if (const VfsNode* node = GetCurrentNode()) {
        current = node->path;
    }
    // Those in view, how far above the view's top each is: the first still
    // there kept where it was (the one at the top deleted: the next,
    // docs/milestones/M31-bug-fixes.md).
    const QList<std::pair<VfsPath, int>> tops =
        keep_view ? ItemsInView() : QList<std::pair<VfsPath, int>>();
    const QList<VfsNode> shown = Filter(items);
    model_->SetNodes(shown);
    if (shown.isEmpty()) {
        ShowSearchMessage();
        emit SelectionChanged();
        ScheduleRequests();  // none in view: the jobs of those hidden are dropped
        return;
    }
    ShowList();
    QList<int> rows;
    for (int row = 0; row < int(shown.size()); ++row) {
        if (selected.contains(shown.at(row).path)) {
            rows << row;
        }
    }
    const QItemSelection selection = RowRanges(*model_, rows);
    const int current_row = current ? model_->FindRow(*current) : -1;
    QItemSelectionModel* selection_model = list_->selectionModel();
    selection_model->setCurrentIndex(model_->index(std::max(current_row, 0)),
                                     QItemSelectionModel::NoUpdate);
    selection_model->select(selection, QItemSelectionModel::ClearAndSelect);
    const auto [top_row, top_offset] = FirstStillShown(tops);
    if (top_row >= 0) {
        // Laid out (scrollTo() does it), then the item as high as it was.
        list_->scrollTo(model_->index(top_row), QAbstractItemView::PositionAtTop);
        list_->verticalScrollBar()->setValue(list_->verticalScrollBar()->value() + top_offset);
    } else if (keep_view || current_row < 0) {
        list_->scrollToTop();
    } else {
        list_->scrollTo(list_->currentIndex());
    }
    emit SelectionChanged();
    ScheduleRequests();
}

void ThumbnailPanel::ShowSearchMessage()
{
    if ((IsShowingSubfolderResults() && subfolder_search_->IsRunning()) || IsLookingIntoFolders()) {
        ShowMessage(tr("Searching…"));
    } else {
        ShowNoMatch();
    }
}

bool ThumbnailPanel::DropSearch()
{
    // Closed: nothing more kept in the history, not as the field is left now
    // either (M29-06).
    ForgetKeptSearchText();
    dropping_ = true;
    const auto dropped = qScopeGuard([this] { dropping_ = false; });
    // The keys to the items, not where Qt would move them from the bar.
    if (search_bar_->isAncestorOf(QApplication::focusWidget())) {
        FocusItems();
    }
    search_bar_->Close();
    // The names normalized hold a listing, maybe of a location left (code
    // review): made again when searched.
    normalized_of_.clear();
    normalized_names_.clear();
    // The walk of the subfolders stops with it (設計重點 2.3); the folders
    // asked for are not looked into (M29-01).
    const bool walked = DropSubfolderSearch();
    folder_search_tag_ = 0;  // closed: not kept
    RequestFolderImages({});
    if (filter_text_.isEmpty()) {
        return walked;
    }
    filter_text_.clear();
    filter_ = NameFilter();
    return true;
}

QString ThumbnailPanel::LimitNotice()
{
    return tr(
        "This search reached its range limit, and some deeper folders were not included. "
        "Open a folder further down and search again.");
}

void ThumbnailPanel::ShowNoMatch()
{
    // docs/milestones/M16.6-thumbnail-search.md, 圖 2.
    QString message = tr("No names contain \"%1\"").arg(filter_text_.trimmed());
    // Found in part (M29-20): what was not searched may hold it.
    if (IsShowingSubfolderResults() && subfolder_search_->IsPartial()) {
        message += u'\n' + LimitNotice();
    }
    ShowMessage(message);
}

void ThumbnailPanel::ForgetFolderImages()
{
    // A new search looks into the folders again (M29-01): changes made
    // elsewhere meanwhile are seen. As found until then, not forgotten: the
    // results being browsed keep their folders meanwhile (docs/milestones/
    // M31-bug-fixes.md). Not one shown again coming back, whose folders are
    // as they were shown.
    if (folder_images_ != nullptr) {
        folder_images_->RecheckAll();
    }
}

void ThumbnailPanel::OpenSearch()
{
    if (search_bar_->isHidden()) {
        ForgetFolderImages();
        ForgetKeptSearchText();  // a search begins
    }
    search_bar_->Open();
    PlaceSearchBar();
    if (search_options_.subfolders && !searching_subfolders_) {
        StartSubfolderSearch();
        if (searching_subfolders_) {
            emit FilterChanged();  // walking
        }
    }
}

void ThumbnailPanel::CloseSearch()
{
    if (DropSearch()) {
        ApplyFilter();
        emit FilterChanged();
    }
}

bool ThumbnailPanel::IsSearchOpen() const
{
    return !search_bar_->isHidden();
}

QLineEdit* ThumbnailPanel::GetSearchField() const
{
    return search_bar_->GetField();
}

void ThumbnailPanel::PlaceSearchBar()
{
    if (search_bar_ == nullptr || search_bar_->isHidden()) {
        return;
    }
    constexpr int kMargin = 12;  // as the toasts' (ToastStack)
    QRect area = rect();
    if (pages_->currentWidget() == list_) {
        const QWidget* viewport = list_->viewport();
        area = QRect(viewport->mapTo(this, QPoint(0, 0)), viewport->size());
    }
    search_bar_->ensurePolished();  // the font of the style sheet
    const int width =
        std::clamp(search_bar_->GetPreferredWidth(), 0, std::max(0, area.width() - 2 * kMargin));
    search_bar_->FitWidth(width);  // the conditions wrapped where they do not fit
    search_bar_->setGeometry(area.x() + area.width() - kMargin - width, area.y() + kMargin, width,
                             search_bar_->sizeHint().height());
    // Over the page shown: the stacked layout raises the one it switches to.
    search_bar_->raise();
}

void ThumbnailPanel::SetSearchHistory(const QStringList& entries)
{
    history_entries_ = entries;
    search_bar_->SetHistory(entries);
}

void ThumbnailPanel::KeepSearchText(bool always)
{
    keep_timer_.stop();
    const QString text = filter_text_.trimmed();
    if (text.isEmpty() || (!always && text == kept_)) {
        return;
    }
    QString replacing;
    if (text != kept_) {
        // Typed on from the one kept on the way, new then: in its place.
        if (kept_new_ && !kept_.isEmpty() && text.startsWith(kept_)) {
            replacing = kept_;
        }
        kept_new_ = !history_entries_.contains(text);
        kept_ = text;
    }
    // Searched with Enter, or a result opened: it stays in the history, not
    // given way to the text typed on from it (code review).
    if (always) {
        kept_new_ = false;
    }
    emit SearchUsed(text, replacing);
}

void ThumbnailPanel::ForgetKeptSearchText()
{
    keep_timer_.stop();
    kept_.clear();
    kept_new_ = false;
}

void ThumbnailPanel::OnSearchAccepted()
{
    if (IsFiltered()) {
        KeepSearchText(true);
    }
    // What was typed waiting for the pause (many results): shown first, the
    // first of them selected, not of those before (docs/milestones/
    // M31-bug-fixes.md).
    if (results_timer_.isActive() && !results_keep_view_ && IsShowingSubfolderResults()) {
        ShowResults(MatchResults(), false, std::exchange(results_changed_, false));
        emit FilterChanged();
    }
    if (pages_->currentWidget() != list_ || model_->rowCount() == 0) {
        return;  // nothing found: the keys stay in the bar
    }
    // The first one shown: not in a folded group.
    int row = 0;
    while (row < model_->rowCount() && list_->isRowHidden(row)) {
        ++row;
    }
    if (row == model_->rowCount()) {
        return;
    }
    const QModelIndex first = model_->index(row);
    list_->selectionModel()->setCurrentIndex(first, QItemSelectionModel::ClearAndSelect);
    list_->scrollTo(first);
    list_->setFocus(Qt::OtherFocusReason);
}

void ThumbnailPanel::FocusItems()
{
    pages_->currentWidget()->setFocus(Qt::OtherFocusReason);  // the welcome's: Open Folder
}

bool ThumbnailPanel::IsShowingWelcome() const
{
    return pages_->currentWidget() == welcome_;
}

void ThumbnailPanel::ShowList()
{
    ShowPage(list_);
    PlaceSearchBar();  // left of the scroll bar
}

void ThumbnailPanel::ShowMessagePage()
{
    ShowPage(message_page_);
    PlaceSearchBar();  // no scroll bar
}

void ThumbnailPanel::ShowPage(QWidget* page)
{
    // The keys stay in the panel as a page goes, not on to the next widget;
    // and the view given the keys gives them to the page shown: a hidden
    // page would leave them where they were, the location field (M18-01).
    // The message page itself too (FocusItems(), a click).
    const QWidget* focus = QApplication::focusWidget();
    bool had_focus = false;
    for (const QWidget* each :
         {static_cast<QWidget*>(list_), message_page_, static_cast<QWidget*>(welcome_)}) {
        had_focus = had_focus || focus == each || each->isAncestorOf(focus);
    }
    pages_->setCurrentWidget(page);
    setFocusProxy(page);  // the welcome's gives them to Open Folder
    if (had_focus || QApplication::focusWidget() == nullptr) {
        page->setFocus(Qt::OtherFocusReason);
    }
}

void ThumbnailPanel::ShowMessage(const QString& message)
{
    message_->setText(message);
    message_->show();
    error_view_->hide();
    ShowMessagePage();
}

void ThumbnailPanel::ShowError(const QString& title, const VfsError& error, const QString& detail)
{
    error_view_->SetListingError(title, error, detail);
    error_view_->show();
    message_->hide();
    ShowMessagePage();
}

void ThumbnailPanel::UpdateCellSize()
{
    const ThumbnailDelegate::Layout layout =
        ThumbnailDelegate::ComputeLayout(thumbnail_size_, QFontMetrics(delegate_->NameFont(font())),
                                         show_filenames_, results_layout_);
    delegate_->SetThumbnailSize(thumbnail_size_);
    list_->setIconSize(layout.icon);
    cell_ = layout.cell;
    FitCellsToWidth();
}

int ThumbnailPanel::GetRowWidth() const
{
    // An item goes to the next row once it would reach the layout's width
    // (Qt 6.12's QIconModeViewBase::doDynamicLayout()): one pixel less.
    return std::max(0, list_->GetLayoutWidth() - 1);
}

void ThumbnailPanel::FitCellsToWidth()
{
    if (cell_.isEmpty()) {
        return;
    }
    const int width = GetRowWidth();
    const int columns = std::max(1, width / cell_.width());
    const QSize grid(std::max(cell_.width(), width / columns), cell_.height());
    if (list_->gridSize() != grid) {
        // The items as wide as they are, each in the middle of its cell as
        // the list places them (Qt 6.12's QIconModeViewBase::doDynamicLayout());
        // beside them is empty space (M29-04).
        list_->setGridSize(grid);
    }
}

void ThumbnailPanel::ActivateCurrent()
{
    if (const VfsNode* node = GetCurrentNode()) {
        if (IsFiltered()) {
            KeepSearchText(true);  // a result opened
        }
        emit ItemActivated(*node);
    }
}

std::pair<int, int> ThumbnailPanel::VisibleRows() const
{
    const int count = model_->rowCount();
    if (count == 0 || pages_->currentWidget() != list_ || !list_->isVisible()) {
        return {0, -1};
    }
    // Grouped: from the groups' places (a folded group's rows are hidden).
    if (list_->IsGrouped()) {
        return list_->GroupedRowsIn(0, list_->viewport()->height() - 1);
    }
    // Laid out left to right and top to bottom: the cells' tops and bottoms
    // grow with the row, so the rows in view are found by halving.
    const int height = list_->viewport()->height();
    const auto rect_of = [this](int row) {
        return list_->visualRect(model_->index(row));
    };
    int low = 0;
    int high = count;
    while (low < high) {
        const int middle = low + (high - low) / 2;
        if (rect_of(middle).bottom() >= 0) {
            high = middle;
        } else {
            low = middle + 1;
        }
    }
    const int first = low;
    high = count;
    while (low < high) {
        const int middle = low + (high - low) / 2;
        if (rect_of(middle).top() < height) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return {first, low - 1};
}

void ThumbnailPanel::ScheduleRequests()
{
    request_timer_.start();
}

void ThumbnailPanel::OnThumbnailChanged(const VfsPath& path)
{
    const VfsNode* node = model_->GetNode(model_->FindRow(path));
    if (node == nullptr || !(node->path == path)) {
        return;  // another location's
    }
    ReportIfFailed(*node);
    CheckFirstScreen();
}

void ThumbnailPanel::ReportIfFailed(const VfsNode& node)
{
    // Images, archives that cannot be opened and folders that cannot be
    // listed (below, the error is of the item itself): a folder or archive
    // whose cover failed is fine itself.
    if (!service_ || node.kind == NodeKind::Other) {
        return;
    }
    if (reported_.contains(node.path)) {
        return;
    }
    const Thumbnail* thumbnail = service_->Find(node, GetThumbnailBox());
    if (thumbnail != nullptr && thumbnail->error && thumbnail->error->path == node.path) {
        reported_.insert(node.path);
        const LoadError error = *thumbnail->error;  // a copy: the slots may change the cache
        emit ThumbnailFailed(error);
    }
}

void ThumbnailPanel::CheckFirstScreen()
{
    if (!first_screen_pending_ || !first_screen_known_ || !service_) {
        return;
    }
    const QSize box = GetThumbnailBox();
    for (const VfsNode& node : std::as_const(first_screen_)) {
        if (service_->Find(node, box) == nullptr) {
            return;
        }
    }
    FinishFirstScreen();
}

void ThumbnailPanel::FinishFirstScreen()
{
    first_screen_pending_ = false;
    qCDebug(lcUi).noquote() << QStringLiteral("First screen of %1: %2 thumbnails in %3 ms")
                                   .arg(navigator_.GetLocation().ToDisplayString(),
                                        QString::number(first_screen_.size()),
                                        QString::number(first_screen_timer_.isValid()
                                                            ? first_screen_timer_.elapsed()
                                                            : qint64(0)));
    first_screen_.clear();
    emit FirstScreenShown();
}

}  // namespace tsuzuku
