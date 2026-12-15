#pragma once

namespace tsuzuku {

// How far a drag pulls on past the reading mode's end (or before its start),
// to go on to the next (previous) folder or back to the first page
// (docs/milestones/M27-display-and-switching.md, 設計重點 7; M27-02: by
// dragging the pages only, no longer by scrolling): from the distance
// dragged past it, in a view of a height, in pixels of any one kind. Past
// is above 0 dragged past the end (the pages up), below 0 before the start.
// The pages stay; a layer over them comes in from the view's edge (M27-10;
// they followed the drag before, what it showed below them).
class PullMeter {
public:
    // Full when dragged past by this part of the view's height (M27-10: an
    // eighth; a quarter before).
    static constexpr double kFullRatio = 0.125;
    // The text of the block pulled faded out by this part of full: gone
    // before the layer comes over it (M27-10).
    static constexpr double kFadeRatio = 0.2;

    // 0 not pulled, to 1 full (and further).
    static double GetProgress(double past, double view_height);
    static bool IsFull(double past, double view_height);
    // How far the layer has come in at progress, 0 to 1 of its way: quickly
    // at first, slower on (an ease-out, 1 - (1 - p)^2), there when full.
    static double GetEntry(double progress);
    // How far the text of the block pulled has faded out at progress, 0 to
    // 1: gone by kFadeRatio.
    static double GetFade(double progress);
};

}  // namespace tsuzuku
