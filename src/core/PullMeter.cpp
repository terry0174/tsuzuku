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

double PullMeter::GetShift(double past, double max_shift, double view_height)
{
    const double most = std::max(max_shift, 0.0);
    const double there = std::max(view_height, 0.0) * kFullRatio * kThereRatio;
    const double follow = there > 0.0 ? std::clamp(most / there, kFollowRatio, 1.0) : kFollowRatio;
    const double shift = std::min(std::abs(past) * follow, most);
    return past < 0.0 ? -shift : shift;
}

}  // namespace tsuzuku
