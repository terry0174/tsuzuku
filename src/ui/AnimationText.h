#pragma once

#include <QCoreApplication>
#include <QString>

#include "diagnostics/LoadError.h"
#include "ui/ErrorText.h"

namespace tsuzuku {

// A playback speed of animations as the menus, the settings, the toasts and
// the status bar show it, e.g. "1.5×" (docs/milestones/M12-animation.md,
// 播放速度): with a decimal point, as the other numbers of the interface.
inline QString AnimationSpeedText(double speed)
{
    return QString::number(speed) + QChar(0x00D7);
}

// What a toast says of an animation that cannot be played whole
// (AnimationPlayer::Damaged(), docs/milestones/M24-core-fixes.md, M24-01):
// why it could not be opened, or the frame damaged and what plays.
inline QString AnimationDamageText(const LoadError& error, int frames_played)
{
    if (frames_played < 0) {
        return QCoreApplication::translate("AnimationText", "The animation cannot be played: %1")
            .arg(ReasonText(error));
    }
    if (frames_played < 2) {
        return QCoreApplication::translate("AnimationText",
                                           "Frame %1 of the animation is damaged: it cannot be "
                                           "played")
            .arg(frames_played + 1);
    }
    return QCoreApplication::translate("AnimationText",
                                       "Frame %1 of the animation is damaged: only the %2 frames "
                                       "before it play")
        .arg(frames_played + 1)
        .arg(frames_played);
}

}  // namespace tsuzuku
