#include "core/PullMeter.h"

#include <algorithm>

namespace tsuzuku {

void PullMeter::Scrolled(qint64 now)
{
    BeginsRun(now);
    Reset();
}

bool PullMeter::Pull(int direction, double amount, qint64 now)
{
    const bool begins_run = BeginsRun(now);
    direction = direction < 0 ? -1 : 1;
    if (direction_ != 0 && direction != direction_) {
        Reset();  // the other way: back at once
        return false;
    }
    if (begins_run) {
        run_pulls_ = true;
        run_pulled_ = 0.0;
    }
    if (run_pulls_ && amount > 0) {
        const double pull = std::min(amount, kFullPull / 2 - run_pulled_);
        run_pulled_ += pull;
        pulled_ = std::min(pulled_ + pull, kFullPull);
        if (pulled_ > 0) {
            direction_ = direction;
        }
    }
    return pulled_ >= kFullPull;
}

void PullMeter::Reset()
{
    pulled_ = 0.0;
    direction_ = 0;
    run_pulls_ = false;
}

bool PullMeter::IsDueToSpringBack(qint64 now) const
{
    return pulled_ > 0 && now - last_input_ >= kSpringBackMs;
}

double PullMeter::GetShift(double view_height) const
{
    // p (3 - p) / 2: from 1.5 times as fast as the pull at first to half as
    // fast when full.
    const double progress = GetProgress();
    return view_height * kMaxShiftRatio * progress * (3.0 - progress) / 2.0;
}

bool PullMeter::BeginsRun(qint64 now)
{
    const bool begins = !any_input_ || now - last_input_ >= kRunGapMs;
    any_input_ = true;
    last_input_ = now;
    return begins;
}

}  // namespace tsuzuku
