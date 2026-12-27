#pragma once

#include <optional>

#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QList>
#include <QPersistentModelIndex>
#include <QPixmap>
#include <QTimer>
#include <QTreeView>

#include "core/NameFilter.h"
#include "ui/DropTarget.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

class FolderTreeModel;
class OverlayScrollBar;

// The folder tree in its panel (docs/milestones/M28.5-left-bar.md, 設計重點
// 6, 7): its items opened by a double click or Enter, a click, the arrows
// and the keys only selecting, moving and expanding (↑↓ →←); a location
// revealed, each level down to it listed in turn, then selected and
// scrolled to. The thumbnails' items dragged onto its folders are moved
// there (設計重點 9.4～9.6): the program's own drag (M18.3), as onto the
// thumbnails' folders. Its own items are dragged so too (設計重點 9.9,
// M28.5-19): the window starts the drag.
class FolderTreeView : public QTreeView, public IDropTarget {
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
    // Its items not drawn but the loading look (an arc turning beside
    // "Loading…", in its middle), its scroll bars hidden, until the reveal
    // going on is done, kLeastLoadingMs at least, or kHoldPaintMs have
    // passed: the tree opened, it shows at the location at once with its
    // scroll bars, not the levels on the way to it first
    // (docs/milestones/M28.5-left-bar.md, 設計重點 5.7). None going on, it
    // draws as ever. Long enough for a deep location through a hidden folder
    // as the program starts, about half a second (M28.5-14: 0.3 s was not),
    // and for a slow disk; a drive that does not answer, drawn after it.
    void HoldPaintWhileRevealing();
    // So for the next reveal, unless the tree is drawn before it: the panel
    // shown with no location open yet (pinned and open at the start, the
    // location opened next), and not with its drives seen meanwhile (code
    // review: they went blank as a location was opened later).
    void HoldPaintAtNextReveal();
    bool IsPaintHeld() const { return paint_held_; }
    static constexpr int kHoldPaintMs = 2000;
    // The least the loading look shows (M28.5-15): there sooner, the tree
    // waits for it, not flashed; input shows it at once. 0.3 s since the
    // tree got there sooner (docs/milestones/M29.5-tree-jump-redo.md,
    // M29.5-06; 0.4 s before).
    static constexpr int kLeastLoadingMs = 300;
    // Whether items can be moved into its folders now: not while another
    // file operation runs (one at a time).
    void SetMoveEnabled(bool enabled);
    // Down and up as QTreeView's; sideways only when the item's start is out
    // of sight (docs/milestones/M28.5-left-bar.md, 設計重點 7.6).
    void scrollTo(const QModelIndex& index, ScrollHint hint = EnsureVisible) override;

    // Find (docs/milestones/M29.5-tree-jump-redo.md, 設計重點 2): among the
    // folders seen, their levels expanded (not the "Loading…" rows), one
    // whose name matches filter, as the thumbnails' search matches: the
    // next after the current item (from the top without one), the current
    // one first too when from_current; backwards the one before (from the
    // bottom). Past the last (the first), from the other end again:
    // wrapped. None matching: an invalid index.
    struct Found {
        QModelIndex index;
        bool wrapped = false;
    };
    Found Find(const NameFilter& filter, bool forward, bool from_current) const;
    // How many of the rows seen (the levels expanded) filter matches, as
    // Find() goes, and which of them is the current one (from 1; 0 when it
    // is not one of them): the find bar's count (docs/milestones/
    // M29.5-tree-jump-redo.md, M29.5-03).
    struct FindCount {
        int current = 0;
        int total = 0;
    };
    FindCount CountMatches(const NameFilter& filter) const;
    // The parts of the names seen that filter matches shown behind their
    // text, in the theme's find_match, stronger on the selected row
    // (M29.5-03); none for an empty filter. Meanwhile FindRowsChanged().
    void SetFindHighlight(const NameFilter& filter);
    const NameFilter& GetFindHighlight() const { return find_highlight_; }
    // The parts of index's name as shown (shown: shortened in the middle, or
    // the name) that the find highlights: none on a row that is not enabled
    // ("Loading…"), none across the "…" of a name shortened (docs/
    // milestones/M31-bug-fixes.md).
    QList<std::pair<int, int>> FindPartsShown(const QModelIndex& index, const QString& shown) const;

    // A drag of items (the thumbnails', or its own, M28.5-19) over a folder
    // or a drive: framed, it takes them; an archive, their own folder, one
    // of them or a folder in one, and items not movable (the drives, the
    // location and the folders holding it): the forbidden cursor (M18.3-02);
    // the empty space, the arrow. A folder with items under the drag a
    // moment is expanded, as File Explorer's; near the top and the bottom,
    // the tree scrolls.
    QWidget* GetDropArea() const override { return viewport(); }
    DropAnswer DragOver(const QMimeData& payload, const QPoint& global) override;
    void DragLeft() override;
    void Drop(const QMimeData& payload, const QPoint& global) override;
    // Let go where refused: MoveRefused().
    void DropRefused(const QMimeData& payload, const QPoint& global) override;
    // How long a folder is under a drag before it is expanded.
    static constexpr int kExpandDelayMs = 1000;
    // The most a name counts in the column's width: as many CJK characters
    // (docs/milestones/M28.5-left-bar.md, 設計重點 4.5).
    static constexpr int kMostNameChars = 30;

signals:
    // An item double-clicked (by_mouse) or Enter pressed on it: to be
    // opened.
    void OpenRequested(const QModelIndex& index, bool by_mouse);
    // Delete pressed on an item: to be deleted (設計重點 7.5, 9.2).
    void DeleteRequested(const QModelIndex& index);
    // F2 pressed on an item: its name to be edited, when it can be (not the
    // location or a folder holding it, M28.5-18).
    void RenameRequested(const QModelIndex& index);
    // The thumbnails' items let go over a folder: to be moved into it.
    void MoveRequested(const QList<tsuzuku::VfsPath>& items, const tsuzuku::VfsPath& folder);
    // Items let go over it where they were refused (the window tells why
    // when it is the location, M28.5-19).
    void MoveRefused(const QList<tsuzuku::VfsPath>& items);
    // An item pressed with the left button and moved far enough (M28.5-19):
    // a drag of it to start, its row as seen the image, the mouse at global.
    // Until the button is let go, the mouse is the drag's; moved less, the
    // items it goes over are not selected.
    void DragRequested(const QModelIndex& index, const QPixmap& image, const QPoint& global);
    // While a find highlight is set (SetFindHighlight()): the rows seen,
    // their names or the current one may have changed (expanded, collapsed,
    // listed, renamed, another selected), the count with them. Once, after
    // all those at a time.
    void FindRowsChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    // Held, nothing seen (the loading look; at the location already too,
    // M28.5-15): a click, the wheel or the menu shows the tree and does
    // nothing else; so do the keys (keyPressEvent()) and a drag (DragOver())
    // (code review).
    bool viewportEvent(QEvent* event) override;
    void updateGeometries() override;
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    // The rows seen changing: FindRowsChanged() while a highlight is set.
    void currentChanged(const QModelIndex& current, const QModelIndex& previous) override;
    void dataChanged(const QModelIndex& top_left, const QModelIndex& bottom_right,
                     const QList<int>& roles = QList<int>()) override;
    void rowsInserted(const QModelIndex& parent, int start, int end) override;
    void rowsAboutToBeRemoved(const QModelIndex& parent, int start, int end) override;
    void reset() override;
    void doItemsLayout() override;
    // The folder a drag would go into, framed.
    void drawRow(QPainter* painter, const QStyleOptionViewItem& option,
                 const QModelIndex& index) const override;

private:
    void ContinueReveal();
    // Drawn again with its scroll bars (HoldPaintWhileRevealing()).
    void ReleasePaint();
    // So once the loading look has shown kLeastLoadingMs.
    void ReleasePaintSoon();
    // Input while held: the tree drawn; whether nothing of it was seen, the
    // input to do nothing else.
    bool TakeUnseenInput();
    // The loading look, in place of the items.
    void PaintLoading();
    // The folder at pos items can go into; none where they cannot, and when
    // they are not movable (ThumbnailModel::IsMovable()).
    QModelIndex DropIndexAt(const QList<VfsPath>& items, bool movable, const QPoint& pos) const;
    void SetDropTarget(const QModelIndex& index);
    void ScrollForDrag();
    // The image of a drag of index: its row as seen.
    QPixmap DragImageOf(const QModelIndex& index) const;
    // How far the tree scrolls sideways (positive: to the right) for the item
    // to be seen (docs/milestones/M29.5-tree-jump-redo.md, 設計重點 4,
    // M29-17): its start out of sight at the left, to it, one indentation
    // (its arrow) before it; its name going on past the right, so that its
    // end is at the right, its arrow not out of sight at the left (a name
    // wider than the tree: its arrow at the left). Otherwise none. With its
    // items, those in sight under it (expanded: the location's) are seen as
    // far as their names go too.
    int SidewaysShiftTo(const QModelIndex& index, bool with_items = false) const;
    // After a press at pos: the item it made current scrolled sideways at
    // once, as far as SidewaysShiftTo() says, rather than after a double
    // click's time as Qt's delayed auto scroll does (docs/milestones/
    // M29.5-tree-jump-redo.md, M29.5-02). Not on its arrow.
    void ShiftSidewaysOnPress(const QPoint& pos);
    // The location gone to scrolled sideways to be seen with its items
    // (SidewaysShiftTo()), once the column has its width.
    void ScrollSidewaysTo(const QModelIndex& index);

    FolderTreeModel* tree_model_ = nullptr;
    QList<VfsPath> reveal_;  // the levels still to go down, the location last
    // A hidden folder on the way looked for while going down, once.
    std::optional<VfsPath> looked_up_;
    Qt::MouseButton double_clicked_ = Qt::NoButton;  // its button, while it is
    bool move_enabled_ = true;
    QPersistentModelIndex drop_target_;  // framed while a drag is over it
    QPersistentModelIndex hovered_;      // under the drag, expanded after a moment
    QPoint drag_pos_;                    // in the viewport
    QTimer expand_timer_;
    QTimer scroll_timer_;
    bool paint_held_ = false;
    bool hold_next_reveal_ = false;
    // Input taken while nothing was seen: a menu after it (the system's,
    // after its key or click: on Windows at the release, the tree maybe
    // drawn meanwhile) is not shown, until a key or click on the tree drawn.
    bool unseen_input_ = false;
    bool swallowed_press_ = false;  // its moves and release do nothing either
    // An item pressed with the left button (DragRequested() once moved far
    // enough), where.
    QPersistentModelIndex press_index_;
    QPoint press_pos_;
    bool drag_requested_ = false;  // DragRequested() until the button is let go
    // The sideways scroll the last press made (ShiftSidewaysOnPress()): its
    // release, the second press of a double-click within
    // pressed_shift_time_ and that one's release (shift_release_ until they
    // come) are taken where they were in the items.
    int pressed_shift_ = 0;
    QDeadlineTimer pressed_shift_time_;
    bool shift_release_ = false;
    // The item pressed then: what they are sent to stays on its row, in the
    // view (docs/milestones/M31-bug-fixes.md).
    QPersistentModelIndex pressed_index_;
    // Shifted sideways, it is scrolled into sight once no second click comes
    // (the shift stopped Qt's delayed scroll; docs/milestones/
    // M31-bug-fixes.md).
    QTimer scroll_in_timer_;
    QTimer hold_paint_timer_;
    QElapsedTimer held_for_;  // since the loading look showed
    QTimer least_timer_;      // the rest of kLeastLoadingMs, at the location
    QTimer loading_timer_;    // the loading look's arc turning
    int loading_angle_ = 0;
    // The reveal done while held, at the location: still in sight once the
    // scroll bars show.
    bool at_location_ = false;
    // The location gone to, until the tree is used (a key, the mouse, the
    // wheel, its scroll bars): its items listed later seen too (M29-17).
    QPersistentModelIndex revealed_;
    // Its scroll bars, over it (M29.5, 設計重點 6).
    OverlayScrollBar* vertical_bar_ = nullptr;
    OverlayScrollBar* horizontal_bar_ = nullptr;
    NameFilter find_highlight_;  // SetFindHighlight()
    QTimer find_rows_timer_;     // FindRowsChanged() once for many changes
};

}  // namespace tsuzuku
