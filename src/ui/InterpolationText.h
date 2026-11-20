#pragma once

#include <QString>

#include <array>

#include "core/Interpolation.h"

namespace tsuzuku {

// The interpolations in the order of the menu, of I and of the settings
// (docs/milestones/M11-interpolation.md, 圖 1).
inline constexpr std::array<Interpolation, 5> kInterpolations{
    Interpolation::Auto, Interpolation::NearestNeighbor, Interpolation::Bilinear,
    Interpolation::Bicubic, Interpolation::Lanczos};

// The interpolation after interpolation in that order, the first after the
// last (I).
Interpolation NextInterpolation(Interpolation interpolation);

// The name of interpolation alone: the notice when it is switched, the debug
// overlay.
QString InterpolationName(Interpolation interpolation);
// Its name with how fast and how good it is (選項的標註): the settings' list.
QString InterpolationLabel(Interpolation interpolation);
// The same with its key, for the menu.
QString InterpolationMenuText(Interpolation interpolation);

}  // namespace tsuzuku
