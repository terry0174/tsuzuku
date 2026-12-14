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
    // pull than to scroll), as far as the reading mode lets them: until
    // what it shows is in view, its icon whole (M27-08; its progress bar
    // before, M27-05). Faster where they would not get there by this part
    // of full (the view short, the font large), as fast as the drag at most;
    // the rest of the pull fills the icon (M27-09; turned a book's page,
    // M27-08; three quarters before, the bar in view before it was full).
    static constexpr double kFollowRatio = 0.5;
    static constexpr double kThereRatio = 0.5;

    // 0 not pulled, to 1 full (and further).
    static double GetProgress(double past, double view_height);
    static bool IsFull(double past, double view_height);
    // How far the pages are moved at most: as far as the drag by kThereRatio
    // of full, there in time (M27-08).
    static double GetMaxShift(double view_height);
    // How far the pages are moved, the way of past: at most max_shift.
    static double GetShift(double past, double max_shift, double view_height);
    // How far the icon is filled, 0 to 1 (M27-09; how far a book's page was
    // turned, M27-08): from the pages moved max_shift (the icon shown then)
    // to full.
    static double GetFill(double past, double max_shift, double view_height);

private:
    // How fast the pages follow the drag to get max_shift by kThereRatio of
    // full.
    static double GetFollow(double max_shift, double view_height);
};

}  // namespace tsuzuku
