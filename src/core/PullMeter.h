#pragma once

#include <QtGlobal>

namespace tsuzuku {

// How far the reading mode's pages are pulled on past their end (or start)
// to go to the next (previous) folder (docs/milestones/
// M27-display-and-switching.md, 設計重點 7.5): from the scrolling there,
// input by input. The panel moves the pages and springs them back; times are
// in milliseconds, of any one clock.
class PullMeter {
public:
    // Inputs closer together than this are one run: a wheel turned on, a key
    // held down, a touchpad's swipe with its inertia.
    static constexpr qint64 kRunGapMs = 100;
    // The scrolling, in logical pixels, that pulls it full: about three steps
    // of the wheel. A run pulls at most half of it.
    static constexpr double kFullPull = 300.0;
    // No input for this long: it springs back.
    static constexpr qint64 kSpringBackMs = 500;
    // How far the pages are moved when it is full, of the view's height.
    static constexpr double kMaxShiftRatio = 0.2;

    // An input that scrolled the pages, at now: its run got them to the end,
    // if it did, so the rest of it pulls nothing. Pulled, it springs back at
    // once.
    void Scrolled(qint64 now);
    // An input that would scroll on past the end, at now: direction 1 down,
    // past the end, -1 up, past the start; by amount (logical pixels). It
    // pulls if its run began there, after a pause (not the run that got
    // there), at most half of kFullPull in a run. Pulled the other way, it
    // springs back at once, and the rest of the run pulls nothing. Whether it
    // is full: time to go to the folder (then Reset()).
    bool Pull(int direction, double amount, qint64 now);
    // Nothing pulled: sprung back, or gone to the folder. The rest of the
    // run pulls nothing.
    void Reset();

    // Whether an input at now would begin a run: none came for kRunGapMs
    // before it, or none ever.
    bool IsPaused(qint64 now) const { return !any_input_ || now - last_input_ >= kRunGapMs; }
    // Whether it is pulled and had no input for kSpringBackMs before now:
    // time to spring back (Reset()).
    bool IsDueToSpringBack(qint64 now) const;
    // 0 not pulled, to 1 full.
    double GetProgress() const { return pulled_ / kFullPull; }
    // 1 pulled down past the end, -1 up past the start, 0 not pulled.
    int GetDirection() const { return direction_; }
    // How far the pages are moved, in a view view_height high: further as it
    // is pulled, less at each step (harder to pull on), view_height ×
    // kMaxShiftRatio when full.
    double GetShift(double view_height) const;

private:
    // An input at now; whether it begins a run (the last one was a pause
    // before, or there was none).
    bool BeginsRun(qint64 now);

    bool any_input_ = false;
    qint64 last_input_ = 0;
    bool run_pulls_ = false;   // the run of the last input
    double run_pulled_ = 0.0;  // by it
    double pulled_ = 0.0;      // 0 to kFullPull
    int direction_ = 0;
};

}  // namespace tsuzuku
