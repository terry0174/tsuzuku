#pragma once

#include <QList>
#include <QTreeView>

#include "vfs/VfsPath.h"

namespace tsuzuku {

class FolderTreeModel;

// The folder tree in its panel (docs/milestones/M28.5-left-bar.md, 設計重點
// 6, 7): its items opened by a click or Enter, the arrows and the keys only
// moving and expanding (↑↓ →←); a location revealed, each level down to it
// listed in turn, then selected and scrolled to.
class FolderTreeView : public QTreeView {
    Q_OBJECT

public:
    explicit FolderTreeView(QWidget* parent = nullptr);

    // The model is a FolderTreeModel.
    void setModel(QAbstractItemModel* model) override;
    // Expands down to location (its archive, in one), listing each level as
    // it goes, then selects its item and scrolls to it; the folders open
    // stay open (設計重點 6.1). Not under a root, or a level on the way not
    // found (hidden, gone): it stops there. Another location asked for
    // meanwhile takes its place.
    void Reveal(const VfsPath& location);
    // Whether Reveal() waits for a level to be listed.
    bool IsRevealing() const { return !reveal_.isEmpty(); }

signals:
    // An item clicked (by_mouse) or Enter pressed on it: to be opened.
    void OpenRequested(const QModelIndex& index, bool by_mouse);
    // Delete pressed on an item: to be deleted (設計重點 7.5, 9.2).
    void DeleteRequested(const QModelIndex& index);

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void ContinueReveal();
    // The tree scrolled sideways so that the item's start is in sight.
    void ScrollSidewaysTo(const QModelIndex& index);

    FolderTreeModel* tree_model_ = nullptr;
    QList<VfsPath> reveal_;                    // the levels still to go down, the location last
    Qt::MouseButton released_ = Qt::NoButton;  // the button let go, while it is
};

}  // namespace tsuzuku
