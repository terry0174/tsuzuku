#pragma once

class QMimeData;
class QPoint;
class QWidget;

namespace tsuzuku {

// What a place would do with a drag over it, which the cursor shows
// (M18.3-02). Forbidden only where something cannot take it: over nothing
// for it (the items dragged themselves, the empty space, a widget taking no
// such drops) the arrow, or the drag would look as if it did not work at all.
enum class DropAnswer {
    None,    // nothing there for it: the arrow
    Refuse,  // something there that cannot take it: the forbidden cursor
    Take,    // it goes there: the move cursor
};

// A place where the program's own drags (the bookmarks bar's, M18-10) are let
// go, besides the bar, its menus and the widgets that take drops: the
// thumbnails' folders (docs/milestones/M18.3-thumbnail-drag.md). It is not a
// widget taking drops: the system's drags from other programs go on to the
// window there, which opens them (M3). Registered with
// BookmarkBar::AddDropTarget().
class IDropTarget {
public:
    virtual ~IDropTarget() = default;

    // The widget it covers: the drag is over it when it is under the mouse.
    virtual QWidget* GetDropArea() const = 0;
    // The drag of data is at global, over the area: what it would do with it
    // there, shown there.
    virtual DropAnswer DragOver(const QMimeData& data, const QPoint& global) = 0;
    // The drag left the area, or ended elsewhere: what it showed hidden.
    virtual void DragLeft() = 0;
    // Let go at global, where DragOver() took it (DropAnswer::Take): done
    // there, once the drag is over (what it showed hidden too).
    virtual void Drop(const QMimeData& data, const QPoint& global) = 0;
    // Let go at global, where DragOver() refused it (DropAnswer::Refuse),
    // once the drag is over (DragLeft() told): why, when there is something
    // to tell (the folder tree's items, docs/milestones/M28.5-left-bar.md,
    // M28.5-19). Nothing by default.
    virtual void DropRefused(const QMimeData& /*data*/, const QPoint& /*global*/) {}
};

}  // namespace tsuzuku
