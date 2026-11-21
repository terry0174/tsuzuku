#pragma once

#include <QString>

namespace tsuzuku {

// A playback speed of animations as the menus, the settings, the toasts and
// the status bar show it, e.g. "1.5×" (docs/milestones/M12-animation.md,
// 播放速度): with a decimal point, as the other numbers of the interface.
inline QString AnimationSpeedText(double speed)
{
    return QString::number(speed) + QChar(0x00D7);
}

}  // namespace tsuzuku
