#include "ui/FolderTreeView.h"

#include <algorithm>
#include <optional>

#include <QApplication>
#include <QHash>
#include <QHeaderView>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QToolTip>

#include "core/NameFilter.h"
#include "ui/Appearance.h"
#include "ui/FolderTreeModel.h"
#include "ui/OverlayScrollBar.h"
#include "ui/PlainText.h"
#include "ui/Theme.h"
#include "ui/ThumbnailModel.h"

namespace tsuzuku {

namespace {

// The loading look's arc turning, as the loading indicator's
// (LoadingIndicator.cpp).
constexpr int kLoadingStepMs = 50;
constexpr int kLoadingStepDegrees = 30;

// The names in the column (docs/milestones/M28.5-left-bar.md, 設計重點 4.5,
// M28.5-10): each as wide as kMostNameChars CJK characters at most, longer
// ones shortened in the middle (the view's elide mode) where their item has
// not the room, whole in their tooltip, before the model's (why it shows no
// items). A size the model gives is its own (the tests' items). Each name
// measured once in a font and an icon size (docs/milestones/
// M29.5-tree-jump-redo.md, 設計重點 3): the tree measures its rows for the
// column's width at each layout, as each level on the way to the location
// is listed, and the style's measure is slow (3000 folders took a quarter
// of a second each time).
class NameDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    // Tab and Shift+Tab as Enter, as the thumbnails' (R2-U104, M31.5): Qt
    // goes on to edit the next folder's name.
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (event->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent*>(event)->key();
            auto* editor = qobject_cast<QWidget*>(object);
            if ((key == Qt::Key_Tab || key == Qt::Key_Backtab) && editor != nullptr) {
                emit commitData(editor);
                emit closeEditor(editor, QAbstractItemDelegate::SubmitModelCache);
                return true;
            }
        }
        return QStyledItemDelegate::eventFilter(object, event);
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (index.data(Qt::SizeHintRole).isValid()) {
            return QStyledItemDelegate::sizeHint(option, index);
        }
        const QString context = QStringLiteral("%1|%2x%3|%4")
                                    .arg(option.font.key())
                                    .arg(option.decorationSize.width())
                                    .arg(option.decorationSize.height())
                                    .arg(reinterpret_cast<quintptr>(StyleOf(option)));
        if (context != measured_context_ || measured_.size() > kMostMeasured) {
            measured_.clear();
            widest_[0].reset();
            widest_[1].reset();
            measured_context_ = context;
        }
        const bool with_icon = index.data(Qt::DecorationRole).isValid();
        const QString key = (with_icon ? u'1' : u'0') + index.data(Qt::DisplayRole).toString();
        if (const auto it = measured_.constFind(key); it != measured_.cend()) {
            return *it;
        }
        const QSize size = QStyledItemDelegate::sizeHint(option, index);
        std::optional<int>& widest = widest_[with_icon ? 1 : 0];
        if (!widest) {
            QStyleOptionViewItem most = option;
            initStyleOption(&most, index);
            most.text = QString(FolderTreeView::kMostNameChars, QChar(0x4E00));
            widest = StyleOf(option)
                         ->sizeFromContents(QStyle::CT_ItemViewItem, &most, QSize(), option.widget)
                         .width();
        }
        const QSize measured(std::min(size.width(), *widest), size.height());
        measured_.insert(key, measured);
        return measured;
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        const auto* view = qobject_cast<const FolderTreeView*>(option.widget);
        if (view == nullptr || view->GetFindHighlight().IsEmpty()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        // A name that the find matches (every word, as it counts and finds
        // them): the parts of it as shown (shortened in the middle) that its
        // words match (docs/milestones/M29.5-tree-jump-redo.md, M29.5-03).
        QStyleOptionViewItem item = option;
        initStyleOption(&item, index);
        if (!view->GetFindHighlight().Matches(item.text)) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        const QStyle* style = StyleOf(option);
        const int margin =
            style->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, option.widget) + 1;
        const QRect text = style->subElementRect(QStyle::SE_ItemViewItemText, &item, option.widget)
                               .adjusted(margin, 0, -margin, 0);
        const QString shown =
            item.fontMetrics.elidedText(item.text, item.textElideMode, text.width());
        const QList<std::pair<int, int>> parts = view->FindPartsShown(index, shown);
        if (parts.isEmpty()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        // All but the text: the selection, the icon, the focus.
        QStyleOptionViewItem rest = item;
        rest.text.clear();
        style->drawControl(QStyle::CE_ItemViewItem, &rest, painter, option.widget);
        // The parts behind the text, where its line lays them out.
        QTextOption text_option;
        text_option.setWrapMode(QTextOption::ManualWrap);
        text_option.setTextDirection(item.direction);
        QTextLayout layout(shown, item.font);
        layout.setTextOption(text_option);
        layout.beginLayout();
        QTextLine line = layout.createLine();
        line.setLineWidth(text.width());
        layout.endLayout();
        const qreal top = text.top() + (text.height() - line.height()) / 2.0;
        QColor colour = CurrentTheme().find_match;
        if (item.state.testFlag(QStyle::State_Selected)) {
            colour.setAlpha(std::min(255, colour.alpha() * 2));  // seen on the selection
        }
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(colour);
        for (const auto& [start, length] : parts) {
            const qreal left = text.left() + line.cursorToX(start);
            const qreal right = text.left() + line.cursorToX(start + length);
            // Within its row: a line as high as the row or higher does not
            // reach the rows beside it.
            const QRectF box = QRectF(left - 1, top, right - left + 2, line.height())
                                   .intersected(QRectF(option.rect));
            painter->drawRoundedRect(box, 2, 2);
        }
        painter->restore();
        // The text over them as the style draws it, nothing behind it again:
        // no selection (transparent), icon, focus or hover.
        QStyleOptionViewItem words = item;
        words.icon = QIcon();
        words.backgroundBrush = Qt::NoBrush;
        words.state &= ~(QStyle::State_HasFocus | QStyle::State_MouseOver);
        for (const QPalette::ColorGroup group :
             {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
            words.palette.setBrush(group, QPalette::Highlight, Qt::transparent);
        }
        style->drawControl(QStyle::CE_ItemViewItem, &words, painter, option.widget);
    }

    bool helpEvent(QHelpEvent* event, QAbstractItemView* view, const QStyleOptionViewItem& option,
                   const QModelIndex& index) override
    {
        if (event == nullptr || view == nullptr || event->type() != QEvent::ToolTip ||
            !index.isValid()) {
            return QStyledItemDelegate::helpEvent(event, view, option, index);
        }
        QStyleOptionViewItem item = option;
        initStyleOption(&item, index);
        // Its text as the style draws it: in its rectangle less a margin on
        // either side, shortened as the view says.
        const QStyle* style = StyleOf(option);
        const int margin =
            style->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, option.widget) + 1;
        const QRect text = style->subElementRect(QStyle::SE_ItemViewItemText, &item, option.widget)
                               .adjusted(margin, 0, -margin, 0);
        if (item.fontMetrics.elidedText(item.text, item.textElideMode, text.width()) == item.text) {
            return QStyledItemDelegate::helpEvent(event, view, option, index);
        }
        QString tip = item.text;
        const QString why = index.data(Qt::ToolTipRole).toString();
        if (!why.isEmpty()) {
            tip += u'\n' + why;
        }
        QToolTip::showText(event->globalPos(), PlainToolTip(tip), view->viewport(), option.rect);
        return true;
    }

private:
    // Names kept at most: a drive of many folders browsed for long, measured
    // again from then on.
    static constexpr qsizetype kMostMeasured = 100000;

    static const QStyle* StyleOf(const QStyleOptionViewItem& option)
    {
        return option.widget != nullptr ? option.widget->style() : QApplication::style();
    }

    // The font, icon size and style the sizes were measured with; each
    // name's (with its icon or not); the widest a name counts as, with its
    // icon or not.
    mutable QString measured_context_;
    mutable QHash<QString, QSize> measured_;
    mutable std::optional<int> widest_[2];
};

}  // namespace

FolderTreeView::FolderTreeView(QWidget* parent) : QTreeView(parent)
{
    setObjectName(QStringLiteral("folderTree"));
    setHeaderHidden(true);
    setUniformRowHeights(true);  // thousands of folders listed at once
    setSelectionMode(QAbstractItemView::SingleSelection);
    setFrameShape(QFrame::NoFrame);
    // Renamed from its menu or with F2 (edit()), not by clicking the name.
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setContextMenuPolicy(Qt::CustomContextMenu);  // the window's menu
    scroll_in_timer_.setSingleShot(true);
    connect(&scroll_in_timer_, &QTimer::timeout, this, [this] {
        if (pressed_index_.isValid() && pressed_index_ == currentIndex()) {
            scrollTo(pressed_index_);
        }
    });
    // As wide as its items, deep ones scrolled to sideways (as File
    // Explorer's): narrower, the indentation of a deep folder would leave
    // no room for its name.
    header()->setStretchLastSection(false);
    header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    // Long names as wide as so many characters at most, shortened in the
    // middle (設計重點 4.5, M28.5-10): their ends (the volumes) seen.
    setItemDelegate(new NameDelegate(this));
    setTextElideMode(Qt::ElideMiddle);
    // The rows seen changing while the find shows its parts: told once, after
    // them (M29.5-03).
    find_rows_timer_.setSingleShot(true);
    find_rows_timer_.setInterval(0);
    connect(&find_rows_timer_, &QTimer::timeout, this, &FolderTreeView::FindRowsChanged);
    for (const auto signal : {&QTreeView::expanded, &QTreeView::collapsed}) {
        connect(this, signal, this, [this] {
            if (!find_highlight_.IsEmpty()) {
                find_rows_timer_.start();
            }
        });
    }
    // Its scroll bars drawn over it (docs/milestones/M29.5-tree-jump-redo.md,
    // 設計重點 6): Qt's off and followed. The tree scrolled by the user with
    // them, the wheel: where it is put (revealed_).
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    vertical_bar_ = new OverlayScrollBar(Qt::Vertical, viewport(), this);
    vertical_bar_->Follow(verticalScrollBar());
    horizontal_bar_ = new OverlayScrollBar(Qt::Horizontal, viewport(), this);
    horizontal_bar_->Follow(horizontalScrollBar());
    for (QScrollBar* bar : {horizontalScrollBar(), verticalScrollBar()}) {
        connect(bar, &QAbstractSlider::actionTriggered, this,
                [this] { revealed_ = QPersistentModelIndex(); });
    }
    for (OverlayScrollBar* bar : {vertical_bar_, horizontal_bar_}) {
        connect(bar, &OverlayScrollBar::ValueRequested, this,
                [this] { revealed_ = QPersistentModelIndex(); });
    }
    // A double click on an item (not on its arrow, which QTreeView takes)
    // opens it, the left button's; a click only selects it, as ↑↓ do
    // (設計重點 7.4, M28.5-04). Neither expanded nor collapsed by it (the
    // arrows and →← do that): QTreeView's would close an open folder, then
    // open it again once the tree follows the location.
    setExpandsOnDoubleClick(false);
    connect(this, &QAbstractItemView::doubleClicked, this, [this](const QModelIndex& index) {
        if (double_clicked_ == Qt::LeftButton) {
            emit OpenRequested(index, true);
        }
    });
    // A drag over a folder (設計重點 9.4): expanded after a moment; near an
    // edge, scrolled a step at a time (as the thumbnails, M18.3).
    expand_timer_.setSingleShot(true);
    expand_timer_.setInterval(kExpandDelayMs);
    connect(&expand_timer_, &QTimer::timeout, this, [this] {
        if (hovered_.isValid()) {
            if (tree_model_ != nullptr && tree_model_->canFetchMore(hovered_)) {
                tree_model_->fetchMore(hovered_);
            }
            expand(hovered_);
        }
    });
    scroll_timer_.setInterval(50);
    connect(&scroll_timer_, &QTimer::timeout, this, &FolderTreeView::ScrollForDrag);
    hold_paint_timer_.setSingleShot(true);
    hold_paint_timer_.setInterval(kHoldPaintMs);
    connect(&hold_paint_timer_, &QTimer::timeout, this, &FolderTreeView::ReleasePaint);
    // At the location before the loading look has shown its least: drawn
    // then, unless another reveal goes on.
    least_timer_.setSingleShot(true);
    connect(&least_timer_, &QTimer::timeout, this, [this] {
        if (!IsRevealing()) {
            ReleasePaintSoon();
        }
    });
    loading_timer_.setInterval(kLoadingStepMs);
    connect(&loading_timer_, &QTimer::timeout, this, [this] {
        loading_angle_ = (loading_angle_ + kLoadingStepDegrees) % 360;
        viewport()->update();
    });
}

void FolderTreeView::HoldPaintWhileRevealing()
{
    if (!IsRevealing()) {
        return;
    }
    if (!paint_held_) {
        // The loading look at once, no scroll bars: they show with the tree
        // (M28.5-15), not growing with the levels listed.
        paint_held_ = true;
        held_for_.start();
        loading_angle_ = 0;
        loading_timer_.start();
        vertical_bar_->SetSuppressed(true);
        horizontal_bar_->SetSuppressed(true);
        viewport()->update();
    }
    unseen_input_ = false;
    hold_paint_timer_.start();
}

bool FolderTreeView::TakeUnseenInput()
{
    // Held, the loading look shows: nothing of the tree seen, at the location
    // already too (M28.5-15).
    const bool unseen = paint_held_;
    ReleasePaint();
    unseen_input_ = unseen_input_ || unseen;
    return unseen;
}

void FolderTreeView::HoldPaintAtNextReveal()
{
    hold_next_reveal_ = true;
}

void FolderTreeView::ReleasePaint()
{
    hold_paint_timer_.stop();
    least_timer_.stop();
    if (!paint_held_) {
        return;
    }
    paint_held_ = false;
    loading_timer_.stop();
    vertical_bar_->SetSuppressed(false);
    horizontal_bar_->SetSuppressed(false);
    // Gone to while held: the location in sight once drawn (the scroll bars
    // drawn over the tree take no room since M29.5).
    if (at_location_ && currentIndex().isValid()) {
        scrollTo(currentIndex());
    }
    at_location_ = false;
    viewport()->update();
}

void FolderTreeView::ReleasePaintSoon()
{
    if (!paint_held_) {
        return;
    }
    // Measured, not only timed: a timer may go off a little early.
    const qint64 left = kLeastLoadingMs - held_for_.elapsed();
    if (left > 0) {
        least_timer_.start(static_cast<int>(left));
    } else {
        ReleasePaint();
    }
}

void FolderTreeView::PaintLoading()
{
    // An arc turning as the loading indicator's (LoadingIndicator), quieter
    // in the secondary text colour, beside its words; the two in the middle,
    // as large as the text.
    const ThemeColors& colors = CurrentTheme();
    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing);
    const QFontMetrics metrics = viewport()->fontMetrics();
    const QString text = tr("Loading…");
    const int side = metrics.height() + 2;
    const int gap = side / 2;
    const int text_width = metrics.horizontalAdvance(text);
    QRect group(0, 0, side + gap + text_width, side);
    group.moveCenter(viewport()->rect().center());
    const qreal pen_width = std::max(2.0, side / 7.0);
    QPen arc(colors.text_secondary, pen_width);
    arc.setCapStyle(Qt::RoundCap);
    painter.setPen(arc);
    painter.setBrush(Qt::NoBrush);
    const qreal inset = pen_width;
    // Three quarters of a circle, turning clockwise (Qt counts anticlockwise,
    // in sixteenths of a degree).
    painter.drawArc(
        QRectF(group.left(), group.top(), side, side).adjusted(inset, inset, -inset, -inset),
        -loading_angle_ * 16, 270 * 16);
    painter.setPen(colors.text_secondary);
    painter.drawText(QRect(group.left() + side + gap, group.top(), text_width, side),
                     Qt::AlignLeft | Qt::AlignVCenter, text);
}

void FolderTreeView::paintEvent(QPaintEvent* event)
{
    // Held: the loading look only, on the background the viewport fills
    // (設計重點 5.7, M28.5-15).
    if (paint_held_) {
        PaintLoading();
        return;
    }
    // Seen as it is: the next reveal goes on in sight.
    hold_next_reveal_ = false;
    QTreeView::paintEvent(event);
}

bool FolderTreeView::event(QEvent* event)
{
    // Held, nothing seen: a name typed with an input method shows the tree
    // only; so does the menu asked for by the keys (to the tree, not its
    // viewport), also after the key that showed it, before it is drawn
    // (the system's menu comes after its key) (code review).
    if (event->type() == QEvent::InputMethod && paint_held_ && TakeUnseenInput()) {
        event->accept();
        return true;
    }
    if (event->type() == QEvent::ContextMenu &&
        (unseen_input_ || (paint_held_ && TakeUnseenInput()))) {
        event->accept();
        return true;
    }
    return QTreeView::event(event);
}

bool FolderTreeView::viewportEvent(QEvent* event)
{
    // The tree used: it stays where it is put (revealed_).
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick ||
        event->type() == QEvent::Wheel) {
        revealed_ = QPersistentModelIndex();
    }
    // The input only: a paint before the tree is scrolled sideways at the
    // location (queued) draws the loading look still (code review); input
    // then shows the tree, doing nothing else (M28.5-15).
    if (event->type() == QEvent::ContextMenu && unseen_input_) {
        event->accept();  // after a click that showed the tree
        return true;
    }
    // After a press that only showed the tree: the mouse moved with it held
    // and let go do nothing either, no item selected as by a drag (code
    // review).
    if (swallowed_press_ &&
        (event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonRelease)) {
        if (event->type() == QEvent::MouseButtonRelease ||
            static_cast<QMouseEvent*>(event)->buttons() == Qt::NoButton) {
            swallowed_press_ = false;
        }
        event->accept();
        return true;
    }
    // A click on the tree in sight: its menu shown again.
    if (!paint_held_ && (event->type() == QEvent::MouseButtonPress ||
                         event->type() == QEvent::MouseButtonDblClick)) {
        unseen_input_ = false;
    }
    if (paint_held_) {
        switch (event->type()) {
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonDblClick:
                if (TakeUnseenInput()) {
                    swallowed_press_ = true;
                    event->accept();
                    return true;
                }
                break;
            case QEvent::Wheel:
            case QEvent::ContextMenu:
                if (TakeUnseenInput()) {
                    event->accept();
                    return true;
                }
                break;
            case QEvent::MouseButtonRelease:
            case QEvent::MouseMove:
            case QEvent::ToolTip:
                event->accept();  // nothing seen to take them
                return true;
            default:
                break;
        }
    }
    // An item dragged (M28.5-19), as the thumbnails' are (M18.3): pressed,
    // then moved far enough with the left button; before that, the moves do
    // not select the items they go over. Once started, the moves and the
    // release are the drag's; let go where the tree did not see it, the
    // next move tells.
    switch (event->type()) {
        case QEvent::MouseButtonPress: {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            press_index_ = QPersistentModelIndex();
            drag_requested_ = false;
            const QModelIndex index = indexAt(mouse->position().toPoint());
            if (mouse->button() == Qt::LeftButton && mouse->modifiers() == Qt::NoModifier &&
                index.isValid() && (tree_model_ == nullptr || tree_model_->ItemOf(index))) {
                press_index_ = index;
                press_pos_ = mouse->position().toPoint();
            }
            break;
        }
        case QEvent::MouseMove: {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            const bool held = mouse->buttons().testFlag(Qt::LeftButton);
            if (drag_requested_) {
                if (held) {
                    event->accept();
                    return true;
                }
                drag_requested_ = false;
                break;
            }
            if (!press_index_.isValid() || !held) {
                break;
            }
            if ((mouse->position().toPoint() - press_pos_).manhattanLength() <
                QApplication::startDragDistance()) {
                event->accept();
                return true;
            }
            const QModelIndex pressed = press_index_;
            press_index_ = QPersistentModelIndex();
            drag_requested_ = true;
            emit DragRequested(pressed, DragImageOf(pressed), mouse->globalPosition().toPoint());
            event->accept();
            return true;
        }
        case QEvent::MouseButtonRelease:
            press_index_ = QPersistentModelIndex();
            if (drag_requested_) {
                drag_requested_ = false;
                event->accept();
                return true;
            }
            break;
        default:
            break;
    }
    // A press on an item: scrolled sideways at once (M29.5-02).
    if (event->type() == QEvent::MouseButtonPress) {
        const QPoint pos = static_cast<QMouseEvent*>(event)->position().toPoint();
        const bool result = QTreeView::viewportEvent(event);
        ShiftSidewaysOnPress(pos);
        return result;
    }
    // Its release, the second press of a double-click after it and that
    // one's release: where they were in the items before the scroll, so that
    // the item pressed is clicked and opens, not its arrow, which a scroll to
    // the left brings under the mouse.
    const bool second_press = event->type() == QEvent::MouseButtonDblClick && pressed_shift_ != 0 &&
                              !pressed_shift_time_.hasExpired();
    if (event->type() == QEvent::MouseButtonDblClick) {
        scroll_in_timer_.stop();  // opened: Qt's double click scrolls no more either
    }
    if (second_press || (event->type() == QEvent::MouseButtonRelease && shift_release_)) {
        const auto* mouse = static_cast<QMouseEvent*>(event);
        QPointF at = mouse->position() - QPointF(pressed_shift_, 0);
        // On the row pressed, in the view: a long name's second press went
        // out of the view, where Qt drops it (docs/milestones/
        // M31-bug-fixes.md).
        if (const QRect row = visualRect(pressed_index_).intersected(viewport()->rect());
            pressed_index_.isValid() && !row.isEmpty()) {
            at.setX(std::clamp(at.x(), qreal(row.left()), qreal(row.right())));
            at.setY(std::clamp(at.y(), qreal(row.top()), qreal(row.bottom())));
        }
        const QPointF offset = mouse->position() - at;
        QMouseEvent moved(event->type(), at, mouse->scenePosition() - offset,
                          mouse->globalPosition(), mouse->button(), mouse->buttons(),
                          mouse->modifiers(), mouse->pointingDevice());
        moved.setTimestamp(mouse->timestamp());
        shift_release_ = second_press;
        const bool result = QTreeView::viewportEvent(&moved);
        event->setAccepted(moved.isAccepted());
        return result;
    }
    return QTreeView::viewportEvent(event);
}

void FolderTreeView::ShiftSidewaysOnPress(const QPoint& pos)
{
    pressed_shift_ = 0;
    shift_release_ = false;
    const QModelIndex index = indexAt(pos);
    if (!index.isValid() || index != currentIndex() || pos.x() < visualRect(index).left()) {
        return;
    }
    QScrollBar* sideways = horizontalScrollBar();
    const int before = sideways->value();
    if (const int shift = SidewaysShiftTo(index); shift != 0) {
        sideways->setValue(before + shift);
    }
    pressed_shift_ = sideways->value() - before;
    shift_release_ = pressed_shift_ != 0;
    if (pressed_shift_ != 0) {
        pressed_shift_time_.setRemainingTime(QApplication::doubleClickInterval());
        pressed_index_ = index;
        scroll_in_timer_.start(QApplication::doubleClickInterval() + 100);  // as Qt's delay
    }
}

QPixmap FolderTreeView::DragImageOf(const QModelIndex& index) const
{
    // Its row as seen, the part in sight.
    return viewport()->grab(visualRect(index).intersected(viewport()->rect()));
}

void FolderTreeView::SetMoveEnabled(bool enabled)
{
    move_enabled_ = enabled;
}

void FolderTreeView::scrollTo(const QModelIndex& index, ScrollHint hint)
{
    // QTreeView's goes sideways to the start of the column whenever the
    // column is wider than the tree, as it is once the tree can scroll
    // sideways: back to the far left a moment after a click or a right click
    // on an item (its delayed auto scroll), and when the current item changes
    // (↑↓) (M28.5-01). Sideways here only as far as the item needs to be
    // seen (SidewaysShiftTo()). Its scroll bars shown only if it moved after
    // all, not for going to the start of the column and back (M30-06).
    for (OverlayScrollBar* bar : {vertical_bar_, horizontal_bar_}) {
        if (bar != nullptr) {
            bar->BeginQuietChange();
        }
    }
    QScrollBar* sideways = horizontalScrollBar();
    const int value = sideways->value();
    QTreeView::scrollTo(index, hint);
    sideways->setValue(value);
    if (const int shift = SidewaysShiftTo(index); shift != 0) {
        sideways->setValue(value + shift);
    }
    for (OverlayScrollBar* bar : {vertical_bar_, horizontal_bar_}) {
        if (bar != nullptr) {
            bar->EndQuietChange();
        }
    }
}

void FolderTreeView::updateGeometries()
{
    QTreeView::updateGeometries();
    // The location gone to, the tree not used since: its items still seen
    // as the column and the tree change width, its items listed after it
    // was gone to (the thumbnails' listing) or the scroll bars shown
    // (M29-17).
    if (revealed_.isValid() && currentIndex() == revealed_ && reveal_.isEmpty()) {
        if (const int shift = SidewaysShiftTo(revealed_, true); shift != 0) {
            horizontalScrollBar()->setValue(horizontalScrollBar()->value() + shift);
        }
    }
}

FolderTreeView::Found FolderTreeView::Find(const NameFilter& filter, bool forward,
                                           bool from_current) const
{
    // The rows seen, in order: those of the levels expanded.
    QList<QModelIndex> rows;
    for (QModelIndex index = model() != nullptr ? model()->index(0, 0) : QModelIndex();
         index.isValid(); index = indexBelow(index)) {
        rows.append(index);
    }
    const auto matches = [&filter](const QModelIndex& index) {
        return index.flags().testFlag(Qt::ItemIsEnabled) &&
               filter.Matches(index.data(Qt::DisplayRole).toString());
    };
    const qsizetype count = rows.size();
    if (count == 0) {
        return {};
    }
    const qsizetype current = rows.indexOf(currentIndex());
    if (current >= 0 && from_current && matches(rows.at(current))) {
        return {rows.at(current), false};
    }
    // From the one after (before) the current one, round to it last; from
    // the top (the bottom) without one.
    const qsizetype step = forward ? 1 : -1;
    const qsizetype start = current >= 0 ? current + step : (forward ? 0 : count - 1);
    for (qsizetype i = 0; i < count; ++i) {
        const qsizetype at = ((start + step * i) % count + count) % count;
        if (!matches(rows.at(at))) {
            continue;
        }
        // Past the end, back at (or before) where it started.
        const bool wrapped =
            current >= 0 && (forward ? at <= current : at >= current) && at != current;
        return {rows.at(at), wrapped};
    }
    return {};
}

FolderTreeView::FindCount FolderTreeView::CountMatches(const NameFilter& filter) const
{
    FindCount count;
    if (filter.IsEmpty() || model() == nullptr) {
        return count;
    }
    const QModelIndex current = currentIndex();
    for (QModelIndex index = model()->index(0, 0); index.isValid(); index = indexBelow(index)) {
        if (index.flags().testFlag(Qt::ItemIsEnabled) &&
            filter.Matches(index.data(Qt::DisplayRole).toString())) {
            ++count.total;
            if (index == current) {
                count.current = count.total;
            }
        }
    }
    return count;
}

void FolderTreeView::SetFindHighlight(const NameFilter& filter)
{
    find_highlight_ = filter;
    if (filter.IsEmpty()) {
        find_rows_timer_.stop();
    }
    viewport()->update();
}

void FolderTreeView::currentChanged(const QModelIndex& current, const QModelIndex& previous)
{
    QTreeView::currentChanged(current, previous);
    if (!find_highlight_.IsEmpty()) {
        find_rows_timer_.start();
    }
}

void FolderTreeView::dataChanged(const QModelIndex& top_left, const QModelIndex& bottom_right,
                                 const QList<int>& roles)
{
    QTreeView::dataChanged(top_left, bottom_right, roles);
    if (!find_highlight_.IsEmpty()) {
        find_rows_timer_.start();
    }
}

void FolderTreeView::rowsInserted(const QModelIndex& parent, int start, int end)
{
    QTreeView::rowsInserted(parent, start, end);
    if (!find_highlight_.IsEmpty()) {
        find_rows_timer_.start();
    }
}

void FolderTreeView::rowsAboutToBeRemoved(const QModelIndex& parent, int start, int end)
{
    QTreeView::rowsAboutToBeRemoved(parent, start, end);
    if (!find_highlight_.IsEmpty()) {
        find_rows_timer_.start();  // told after they are gone
    }
}

void FolderTreeView::reset()
{
    QTreeView::reset();
    if (!find_highlight_.IsEmpty()) {
        find_rows_timer_.start();
    }
}

void FolderTreeView::doItemsLayout()
{
    QTreeView::doItemsLayout();
    if (!find_highlight_.IsEmpty()) {
        find_rows_timer_.start();  // sorted again, among others
    }
}

int FolderTreeView::SidewaysShiftTo(const QModelIndex& index, bool with_items) const
{
    const QRect rect = visualRect(index);
    if (rect.isEmpty()) {
        return 0;
    }
    const int arrow = rect.left() - indentation();
    if (rect.left() < 0) {
        return arrow;
    }
    // Its name as wide as its item is (the column is as wide as the widest):
    // not shortened.
    int end = rect.left() + sizeHintForIndex(index).width();
    if (with_items && isExpanded(index)) {
        // Its items in sight under it, one level deeper: their names too;
        // not the "Loading…" row (disabled) while they are listed.
        const int rows = model()->rowCount(index);
        for (int row = 0; row < rows; ++row) {
            const QModelIndex item = model()->index(row, 0, index);
            const QRect item_rect = visualRect(item);
            if (item_rect.top() >= viewport()->height()) {
                break;  // below, the rest too
            }
            if (item.flags().testFlag(Qt::ItemIsEnabled) && !item_rect.isEmpty() &&
                item_rect.bottom() >= 0) {
                end = std::max(end, item_rect.left() + sizeHintForIndex(item).width());
            }
        }
    }
    const int past = end - viewport()->width();
    return past > 0 ? std::max(0, std::min(past, arrow)) : 0;
}

DropAnswer FolderTreeView::DragOver(const QMimeData& payload, const QPoint& global)
{
    // Held, nothing seen: shown, taking nothing this time; at the location
    // already, as ever.
    if (paint_held_ && TakeUnseenInput()) {
        return DropAnswer::None;
    }
    const QList<VfsPath> items = ThumbnailModel::PathsOf(&payload);
    if (items.isEmpty()) {
        DragLeft();  // not items: the bookmarks' drags
        return DropAnswer::None;
    }
    drag_pos_ = viewport()->mapFromGlobal(global);
    const int margin = autoScrollMargin();
    if (drag_pos_.y() < margin || drag_pos_.y() >= viewport()->height() - margin) {
        if (!scroll_timer_.isActive()) {
            scroll_timer_.start();
        }
    } else {
        scroll_timer_.stop();
    }
    const QModelIndex index = indexAt(drag_pos_);
    if (index != hovered_) {
        hovered_ = index;
        expand_timer_.stop();
        if (index.isValid() && model()->hasChildren(index) && !isExpanded(index)) {
            expand_timer_.start();
        }
    }
    const QModelIndex target = DropIndexAt(items, ThumbnailModel::IsMovable(&payload), drag_pos_);
    SetDropTarget(target);
    if (target.isValid()) {
        return DropAnswer::Take;
    }
    const bool item = tree_model_ != nullptr && tree_model_->PathOf(index).has_value();
    return item ? DropAnswer::Refuse : DropAnswer::None;
}

void FolderTreeView::DragLeft()
{
    expand_timer_.stop();
    scroll_timer_.stop();
    hovered_ = QPersistentModelIndex();
    SetDropTarget({});
}

void FolderTreeView::Drop(const QMimeData& payload, const QPoint& global)
{
    const QList<VfsPath> items = ThumbnailModel::PathsOf(&payload);
    const QModelIndex target =
        DropIndexAt(items, ThumbnailModel::IsMovable(&payload), viewport()->mapFromGlobal(global));
    const std::optional<VfsPath> folder =
        tree_model_ != nullptr ? tree_model_->PathOf(target) : std::nullopt;
    DragLeft();
    if (folder) {
        emit MoveRequested(items, *folder);
    }
}

void FolderTreeView::DropRefused(const QMimeData& payload, const QPoint& /*global*/)
{
    emit MoveRefused(ThumbnailModel::PathsOf(&payload));
}

QModelIndex FolderTreeView::DropIndexAt(const QList<VfsPath>& items, bool movable,
                                        const QPoint& pos) const
{
    // Items of the file system, one operation at a time (as the thumbnails'
    // folders take them, M18.3); not those only bookmarked (M28.5-19).
    if (!movable || !move_enabled_ || tree_model_ == nullptr || items.isEmpty() ||
        std::any_of(items.cbegin(), items.cend(),
                    [](const VfsPath& item) { return !item.inner.isEmpty(); })) {
        return {};
    }
    const QModelIndex index = indexAt(pos);
    const std::optional<VfsNode> folder = tree_model_->ItemOf(index);
    // A folder or a drive: an archive cannot be written to (設計重點 9.5).
    if (!folder || folder->kind != NodeKind::Folder) {
        return {};
    }
    // Not where they are already, not into one of them or a folder in one.
    const std::optional<VfsPath> from = items.first().GetParent();
    if (from && IsSameLocation(*from, folder->path)) {
        return {};
    }
    for (const VfsPath& item : items) {
        if (IsAtOrIn(folder->path, item.host)) {
            return {};
        }
    }
    return index;
}

void FolderTreeView::SetDropTarget(const QModelIndex& index)
{
    if (QModelIndex(drop_target_) == index) {
        return;
    }
    drop_target_ = index;
    viewport()->update();
}

void FolderTreeView::ScrollForDrag()
{
    const int margin = autoScrollMargin();
    QScrollBar* bar = verticalScrollBar();
    if (drag_pos_.y() < margin) {
        bar->setValue(bar->value() - bar->singleStep());
    } else if (drag_pos_.y() >= viewport()->height() - margin) {
        bar->setValue(bar->value() + bar->singleStep());
    } else {
        scroll_timer_.stop();
    }
}

void FolderTreeView::drawRow(QPainter* painter, const QStyleOptionViewItem& option,
                             const QModelIndex& index) const
{
    QTreeView::drawRow(painter, option, index);
    if (drop_target_.isValid() && index == QModelIndex(drop_target_)) {
        // Framed in the accent colour, as the thumbnails' folder (M18.3).
        const QRect item = visualRect(index);
        painter->save();
        painter->setPen(QPen(palette().color(QPalette::Highlight), 2));
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(item.adjusted(1, 1, -1, -1));
        painter->restore();
    }
}

void FolderTreeView::setModel(QAbstractItemModel* model)
{
    QTreeView::setModel(model);
    tree_model_ = qobject_cast<FolderTreeModel*>(model);
    reveal_.clear();
    revealed_ = QPersistentModelIndex();
    if (tree_model_ != nullptr) {
        // A level listed: down to the next one.
        connect(tree_model_, &FolderTreeModel::Listed, this, [this](const QModelIndex& parent) {
            if (!reveal_.isEmpty() && tree_model_->IndexOf(reveal_.first()) == parent) {
                ContinueReveal();
            }
        });
    }
}

void FolderTreeView::Reveal(const VfsPath& location)
{
    reveal_ = tree_model_ != nullptr ? tree_model_->ChainTo(location) : QList<VfsPath>();
    looked_up_.reset();
    at_location_ = false;
    revealed_ = QPersistentModelIndex();
    if (reveal_.isEmpty()) {
        clearSelection();  // under none of the roots
        hold_next_reveal_ = false;
        ReleasePaintSoon();
        return;
    }
    ContinueReveal();
    if (hold_next_reveal_) {
        hold_next_reveal_ = false;
        HoldPaintWhileRevealing();
    }
}

void FolderTreeView::keyPressEvent(QKeyEvent* event)
{
    // A name being edited: its editor's keys (Enter, which QLineEdit
    // passes on to its parent, ends the editing; it opens nothing).
    if (state() == QAbstractItemView::EditingState) {
        QTreeView::keyPressEvent(event);
        return;
    }
    // Held, nothing seen (the loading look, at the location already too:
    // M28.5-15): a key shows the tree and does nothing else, any of them
    // (moving, selecting, expanding, opening, its menu, a name typed, with
    // Ctrl too: code review); but Esc goes on to the window as ever (out of
    // full screen), so do keys with Alt the tree does not take (the
    // system's, Alt+F4). A modifier pressed alone (before the key with it)
    // does neither.
    const int code = event->key();
    const bool modifier = code == Qt::Key_Shift || code == Qt::Key_Control || code == Qt::Key_Alt ||
                          code == Qt::Key_Meta || code == Qt::Key_AltGr;
    const bool tree_key = code == Qt::Key_Up || code == Qt::Key_Down || code == Qt::Key_Left ||
                          code == Qt::Key_Right || code == Qt::Key_Home || code == Qt::Key_End ||
                          code == Qt::Key_PageUp || code == Qt::Key_PageDown ||
                          code == Qt::Key_Return || code == Qt::Key_Enter || code == Qt::Key_F2 ||
                          code == Qt::Key_Delete || code == Qt::Key_Menu || code == Qt::Key_Space ||
                          code == Qt::Key_Plus || code == Qt::Key_Minus ||
                          code == Qt::Key_Asterisk || code == Qt::Key_Select;
    const bool goes_on =
        code == Qt::Key_Escape || (event->modifiers().testFlag(Qt::AltModifier) && !tree_key);
    if (paint_held_ && !modifier && !goes_on && TakeUnseenInput()) {
        event->accept();
        return;
    }
    if (paint_held_ && goes_on) {
        ReleasePaint();
    }
    // A key on the tree in sight: its menu shown again. The tree used: it
    // stays where it is put (revealed_).
    if (!modifier) {
        unseen_input_ = false;
        revealed_ = QPersistentModelIndex();
    }
    // Enter opens; the arrows only move and expand (設計重點 7.5).
    const bool enter = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
    if (enter && (event->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier) {
        if (currentIndex().isValid()) {
            emit OpenRequested(currentIndex(), false);
        }
        event->accept();
        return;
    }
    // Ctrl+C reaching the tree (the copy action off): nothing, not the
    // item's name on the clipboard in place of the files cut or copied, as
    // in the thumbnails (docs/milestones/M31-bug-fixes.md).
    if (event->matches(QKeySequence::Copy)) {
        event->accept();
        return;
    }
    // F2 and Delete on its item, as in the thumbnails (設計重點 7.5).
    if (event->modifiers() == Qt::NoModifier && currentIndex().isValid()) {
        if (event->key() == Qt::Key_F2) {
            emit RenameRequested(currentIndex());
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Delete) {
            emit DeleteRequested(currentIndex());
            event->accept();
            return;
        }
    }
    QTreeView::keyPressEvent(event);
}

void FolderTreeView::mouseDoubleClickEvent(QMouseEvent* event)
{
    double_clicked_ = event->button();
    QTreeView::mouseDoubleClickEvent(event);  // doubleClicked() comes from it
    double_clicked_ = Qt::NoButton;
}

QList<std::pair<int, int>> FolderTreeView::FindPartsShown(const QModelIndex& index,
                                                          const QString& shown) const
{
    // Not on a row that is not enabled: the find neither counts nor finds it.
    if (find_highlight_.IsEmpty() || !index.flags().testFlag(Qt::ItemIsEnabled)) {
        return {};
    }
    QList<std::pair<int, int>> parts = find_highlight_.FindIn(shown);
    const QString name = index.data(Qt::DisplayRole).toString();
    if (shown != name) {
        // Shortened in the middle: the "…" after what it keeps of the start
        // of the name is not of the name.
        qsizetype kept = 0;
        while (kept < shown.size() && kept < name.size() && shown.at(kept) == name.at(kept)) {
            ++kept;
        }
        // Parts next to each other come as one: split around it.
        QList<std::pair<int, int>> outside;
        for (const auto& [start, length] : std::as_const(parts)) {
            const int end = start + length;
            if (start > kept || end <= kept) {
                outside.append({start, length});
                continue;
            }
            if (start < kept) {
                outside.append({start, int(kept) - start});
            }
            if (end > kept + 1) {
                outside.append({int(kept) + 1, end - int(kept) - 1});
            }
        }
        return outside;
    }
    return parts;
}

void FolderTreeView::ScrollSidewaysTo(const QModelIndex& index)
{
    // Once the column has its width for the items now shown: as a click on
    // it would, its items under it seen too (M29-17); not once the tree was
    // used (revealed_).
    QMetaObject::invokeMethod(
        this,
        [this, item = QPersistentModelIndex(index)] {
            if (!item.isValid() || item != revealed_) {
                return;
            }
            if (const int shift = SidewaysShiftTo(item, true); shift != 0) {
                horizontalScrollBar()->setValue(horizontalScrollBar()->value() + shift);
            }
        },
        Qt::QueuedConnection);
}

void FolderTreeView::ContinueReveal()
{
    while (!reveal_.isEmpty()) {
        const QModelIndex index = tree_model_->IndexOf(reveal_.first());
        if (!index.isValid()) {
            // Not in its parent (gone; a hidden folder not found there): as
            // far as it goes.
            reveal_.clear();
            clearSelection();
            ReleasePaintSoon();
            return;
        }
        if (reveal_.size() == 1) {
            // The location expanded (its items the thumbnails', 設計重點
            // 5.5), selected and seen.
            reveal_.clear();
            expand(index);
            // Out of sight: in the middle, what is above it and its items
            // under it seen; in sight, the tree stays where it is (the next
            // volume, from the one beside it). Asked before it is the
            // current item, which scrolls it just into sight.
            const QRect rect = visualRect(index);
            const bool in_sight = rect.top() >= 0 && rect.bottom() < viewport()->height();
            setCurrentIndex(index);
            if (!in_sight) {
                scrollTo(index, QAbstractItemView::PositionAtCenter);
            }
            ScrollSidewaysTo(index);
            revealed_ = index;
            at_location_ = true;
            // Drawn there once it is scrolled sideways too (queued before)
            // and the loading look has shown its least, unless another
            // reveal goes on by then.
            QMetaObject::invokeMethod(
                this,
                [this] {
                    if (!IsRevealing()) {
                        ReleasePaintSoon();
                    }
                },
                Qt::QueuedConnection);
            return;
        }
        if (!tree_model_->IsListed(index)) {
            if (tree_model_->canFetchMore(index)) {
                tree_model_->fetchMore(index);
            }
            expand(index);
            return;  // on once it is listed (setModel())
        }
        // Its next level not among its items, listed before the location was
        // under it: a hidden folder on the way, looked for once (設計重點
        // 4.2; M28.5-05); on once it is listed again.
        if (!tree_model_->IndexOf(reveal_.at(1)).isValid() && looked_up_ != reveal_.at(1)) {
            looked_up_ = reveal_.at(1);
            if (tree_model_->LookUpHidden(index)) {
                expand(index);
                return;
            }
        }
        expand(index);
        reveal_.removeFirst();
    }
}

}  // namespace tsuzuku
