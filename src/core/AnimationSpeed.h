#pragma once

#include <algorithm>
#include <array>
#include <iterator>

namespace tsuzuku {

// The playback speeds of animations (docs/milestones/M12-animation.md, 播放速度):
// viewer.preview_mode.animation_speed, ] and [, the menu. From 0.25 to 2.5, a
// quarter apart (M12-01).
inline constexpr std::array<double, 10> kAnimationSpeeds{0.25, 0.5,  0.75, 1.0,  1.25,
                                                         1.5,  1.75, 2.0,  2.25, 2.5};

// The speed steps speeds faster than speed, or slower when steps is negative,
// staying at the ends; from a speed between two, the next one up or down.
inline double StepAnimationSpeed(double speed, int steps)
{
    const auto at = std::lower_bound(kAnimationSpeeds.begin(), kAnimationSpeeds.end(), speed);
    auto index = static_cast<int>(std::distance(kAnimationSpeeds.begin(), at));
    const bool between = at == kAnimationSpeeds.end() || *at != speed;
    if (between && steps > 0) {
        --index;  // the next one up is at index itself
    }
    const int last = static_cast<int>(kAnimationSpeeds.size()) - 1;
    return kAnimationSpeeds[static_cast<std::size_t>(std::clamp(index + steps, 0, last))];
}

}  // namespace tsuzuku
