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

double PullMeter::GetShift(double past, double view_height)
{
    const double shift =
        std::min(std::abs(past) * kFollowRatio, std::max(view_height, 0.0) * kMaxShiftRatio);
    return past < 0.0 ? -shift : shift;
}

}  // namespace tsuzuku
