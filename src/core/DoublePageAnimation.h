#pragma once

namespace tsuzuku {

// What the double page does when both pages of a spread are animations
// (viewer.preview_mode.animation_double_page; docs/milestones/M13-double-page.md,
// 雙頁時的動畫): play both at once (the default); play them in the reading
// order, one round each in turn; or show each animation alone, as a spread is.
enum class DoublePageAnimation { PlayBoth, InOrder, Single };

}  // namespace tsuzuku
