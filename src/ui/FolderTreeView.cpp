#include "ui/FolderTreeView.h"

#include <QHeaderView>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QScrollBar>

#include "ui/FolderTreeModel.h"
#include "ui/ThumbnailModel.h"

namespace tsuzuku {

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
    // As wide as its items, deep ones scrolled to sideways (as File
    // Explorer's): narrower, the indentation of a deep folder would leave
    // no room for its name.
    header()->setStretchLastSection(false);
    header()->setSectionResizeMode(QHeaderView::ResizeToContents);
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
    // (↑↓) (M28.5-01). Sideways here only when the item's start is out of
    // sight: to it, one indentation (its arrow) before it.
    QScrollBar* sideways = horizontalScrollBar();
    const int value = sideways->value();
    QTreeView::scrollTo(index, hint);
    sideways->setValue(value);
    const QRect rect = visualRect(index);
    if (!rect.isEmpty() && (rect.left() < 0 || rect.left() >= viewport()->width())) {
        sideways->setValue(value + rect.left() - indentation());
    }
}

DropAnswer FolderTreeView::DragOver(const QMimeData& payload, const QPoint& global)
{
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
    const QModelIndex target = DropIndexAt(items, drag_pos_);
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
    const QModelIndex target = DropIndexAt(items, viewport()->mapFromGlobal(global));
    const std::optional<VfsPath> folder =
        tree_model_ != nullptr ? tree_model_->PathOf(target) : std::nullopt;
    DragLeft();
    if (folder) {
        emit MoveRequested(items, *folder);
    }
}

QModelIndex FolderTreeView::DropIndexAt(const QList<VfsPath>& items, const QPoint& pos) const
{
    // Items of the file system, one operation at a time (as the thumbnails'
    // folders take them, M18.3).
    if (!move_enabled_ || tree_model_ == nullptr || items.isEmpty() ||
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
    if (reveal_.isEmpty()) {
        clearSelection();  // under none of the roots
        return;
    }
    ContinueReveal();
}

void FolderTreeView::keyPressEvent(QKeyEvent* event)
{
    // A name being edited: its editor's keys (Enter, which QLineEdit
    // passes on to its parent, ends the editing; it opens nothing).
    if (state() == QAbstractItemView::EditingState) {
        QTreeView::keyPressEvent(event);
        return;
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
    // F2 and Delete on its item, as in the thumbnails (設計重點 7.5).
    if (event->modifiers() == Qt::NoModifier && currentIndex().isValid()) {
        if (event->key() == Qt::Key_F2) {
            if (currentIndex().flags().testFlag(Qt::ItemIsEditable)) {
                edit(currentIndex());
            }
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

void FolderTreeView::ScrollSidewaysTo(const QModelIndex& index)
{
    // Once the column has its width for the items now shown: its start in
    // sight, one indentation before it, the start of the name too.
    QMetaObject::invokeMethod(
        this,
        [this, item = QPersistentModelIndex(index)] {
            if (!item.isValid()) {
                return;
            }
            const QRect rect = visualRect(item);
            if (rect.left() < 0 || rect.left() + indentation() > viewport()->width() / 2) {
                horizontalScrollBar()->setValue(horizontalScrollBar()->value() + rect.left() -
                                                indentation());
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
