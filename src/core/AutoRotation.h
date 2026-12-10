#pragma once

namespace tsuzuku {

// Which way the preview mode turns a page wider than high, shown alone, in a
// view higher than wide (viewer.preview_mode.auto_rotate; docs/milestones/
// M27-display-and-switching.md, 設計重點 3): not at all (the default, as in
// 1.2.0), a quarter clockwise, or a quarter counterclockwise.
enum class AutoRotation { None, Clockwise, Counterclockwise };

}  // namespace tsuzuku
