#pragma once

class QMimeData;
class QPoint;
class QWidget;

namespace tsuzuku {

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
    // The drag of data is at global, over the area: whether it would take it
    // there, shown there.
    virtual bool DragOver(const QMimeData& data, const QPoint& global) = 0;
    // The drag left the area, or ended elsewhere: what it showed hidden.
    virtual void DragLeft() = 0;
    // Let go at global, where DragOver() took it: done there, once the drag
    // is over (what it showed hidden too).
    virtual void Drop(const QMimeData& data, const QPoint& global) = 0;
};

}  // namespace tsuzuku
