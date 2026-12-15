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

double PullMeter::GetEntry(double progress)
{
    const double left = 1.0 - std::clamp(progress, 0.0, 1.0);
    return 1.0 - left * left;
}

double PullMeter::GetFade(double progress)
{
    return std::clamp(progress / kFadeRatio, 0.0, 1.0);
}

}  // namespace tsuzuku
