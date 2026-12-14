#include "core/PullMeter.h"

#include <algorithm>
#include <cmath>

namespace tsuzuku {

double PullMeter::GetProgress(double past, double view_height)
{
    const double full = view_height * kFullRatio;
    if (full <= 0.0) {
        return 0.0;  // no view: nothing to pull
    }
    return std::min(std::abs(past) / full, 1.0);
}

bool PullMeter::IsFull(double past, double view_height)
{
    const double full = view_height * kFullRatio;
    return full > 0.0 && std::abs(past) >= full;
}

double PullMeter::GetMaxShift(double view_height)
{
    return std::max(view_height, 0.0) * kFullRatio * kThereRatio;
}

double PullMeter::GetFollow(double max_shift, double view_height)
{
    const double there = GetMaxShift(view_height);
    return there > 0.0 ? std::clamp(std::max(max_shift, 0.0) / there, kFollowRatio, 1.0)
                       : kFollowRatio;
}

double PullMeter::GetShift(double past, double max_shift, double view_height)
{
    const double most = std::max(max_shift, 0.0);
    const double shift = std::min(std::abs(past) * GetFollow(most, view_height), most);
    return past < 0.0 ? -shift : shift;
}

double PullMeter::GetTurn(double past, double max_shift, double view_height)
{
    const double full = view_height * kFullRatio;
    if (full <= 0.0) {
        return 0.0;
    }
    // Dragged past by there, the pages moved max_shift (GetShift()).
    const double there = std::max(max_shift, 0.0) / GetFollow(max_shift, view_height);
    if (there >= full) {
        return IsFull(past, view_height) ? 1.0 : 0.0;
    }
    return std::clamp((std::abs(past) - there) / (full - there), 0.0, 1.0);
}

}  // namespace tsuzuku
