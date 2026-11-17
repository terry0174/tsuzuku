#include "core/SettingSteps.h"

#include <algorithm>
#include <iterator>

namespace tsuzuku {

int NextStep(std::span<const int> steps, int value)
{
    const auto next = std::upper_bound(steps.begin(), steps.end(), value);
    return next != steps.end() ? *next : steps.back();
}

int PreviousStep(std::span<const int> steps, int value)
{
    const auto not_smaller = std::lower_bound(steps.begin(), steps.end(), value);
    return not_smaller != steps.begin() ? *std::prev(not_smaller) : steps.front();
}

int NearestStepIndex(std::span<const int> steps, int value)
{
    const auto upper = std::lower_bound(steps.begin(), steps.end(), value);
    if (upper == steps.begin()) {
        return 0;
    }
    if (upper == steps.end()) {
        return static_cast<int>(steps.size()) - 1;
    }
    const auto lower = std::prev(upper);
    const auto nearest = value - *lower <= *upper - value ? lower : upper;
    return static_cast<int>(std::distance(steps.begin(), nearest));
}

}  // namespace tsuzuku
