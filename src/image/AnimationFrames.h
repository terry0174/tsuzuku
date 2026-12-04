#pragma once

#include <QImage>
#include <QList>
#include <QSize>

#include <optional>

#include "core/Interpolation.h"
#include "diagnostics/LoadError.h"

namespace tsuzuku {

// How the frames of an animation are drawn (docs/milestones/M12-animation.md,
// 播放): scaled beforehand to size (the page as shown, turned) with
// interpolation (resolved for the direction), turned by quarter_turns
// quarters clockwise, for a screen of device_pixel_ratio, and drawn 1:1; or,
// with size empty, as decoded (upright), turned and scaled as they are
// painted.
struct FrameTarget {
    QSize size;
    int quarter_turns = 0;
    Interpolation interpolation = Interpolation::Bilinear;
    qreal device_pixel_ratio = 1.0;

    friend bool operator==(const FrameTarget&, const FrameTarget&) = default;
};

// A frame ready to draw for its target, and how long it is shown as the file
// says.
struct PreparedFrame {
    QImage image;
    int delay_ms = 0;
};

// The frames of an animation kept while its page is not shown, in the page
// cache (docs/milestones/M12-animation.md, 記憶體與快取): those prepared for
// target, from the first; all of them when complete.
struct KeptFrames {
    FrameTarget target;
    QList<PreparedFrame> frames;
    int frame_count = 0;  // of the animation
    int plays = 0;        // as the file says
    bool complete = false;
    // A frame found damaged (AnimationPlayer::Damaged()): the frames end
    // before it, and it is told again when the animation is shown again
    // (docs/milestones/M24-core-fixes.md, M24-01).
    std::optional<LoadError> damage;

    qint64 GetBytes() const
    {
        qint64 bytes = 0;
        for (const PreparedFrame& frame : frames) {
            bytes += frame.image.sizeInBytes();
        }
        return bytes;
    }
};

}  // namespace tsuzuku
