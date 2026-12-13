#pragma once

namespace tsuzuku {

// How far a drag pulls the reading mode's pages on past their end (or before
// their start), to go on to the next (previous) folder or back to the first
// page (docs/milestones/M27-display-and-switching.md, 設計重點 7; M27-02: by
// dragging the pages only, no longer by scrolling): from the distance
// dragged past it, in a view of a height, in pixels of any one kind. Past
// is above 0 dragged past the end (the pages up), below 0 before the start.
class PullMeter {
public:
    // Full when dragged past by this part of the view's height.
    static constexpr double kFullRatio = 0.25;
    // The pages follow the drag past it at this part of its speed (harder to
    // pull than to scroll), at most this part of the view's height.
    static constexpr double kFollowRatio = 0.5;
    static constexpr double kMaxShiftRatio = 0.2;

    // 0 not pulled, to 1 full (and further).
    static double GetProgress(double past, double view_height);
    static bool IsFull(double past, double view_height);
    // How far the pages are moved, the way of past.
    static double GetShift(double past, double view_height);
};

}  // namespace tsuzuku
