#include "ui/FolderTreeView.h"

#include <QHeaderView>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QScrollBar>

#include "ui/FolderTreeModel.h"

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
    // A click on an item (not on its arrow, which QTreeView takes) opens it
    // (設計重點 7): the left button's.
    connect(this, &QAbstractItemView::clicked, this, [this](const QModelIndex& index) {
        if (released_ == Qt::LeftButton) {
            emit OpenRequested(index, true);
        }
    });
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

void FolderTreeView::mouseReleaseEvent(QMouseEvent* event)
{
    released_ = event->button();
    QTreeView::mouseReleaseEvent(event);  // clicked() comes from it
    released_ = Qt::NoButton;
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
            // Not in its parent (hidden, gone): as far as it goes.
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
        expand(index);
        reveal_.removeFirst();
    }
}

}  // namespace tsuzuku
