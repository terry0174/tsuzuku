#pragma once

namespace tsuzuku {

// Where the mouse does an action chosen for the preview and the reading mode
// (docs/project_plan.md, 滑鼠操作; M26): a double click, the middle and the
// right button, and the side buttons, back and forward.
enum class MouseInput { DoubleClick, MiddleClick, RightClick, BackButton, ForwardButton };

// How a click on the page turns pages in the preview mode (M26): by the
// reading direction (the default, M26-05), the half the reading goes towards
// to the next page and the other half to the one before, so right to left the
// left half (before, the right half whatever the direction); the whole page to
// the next; or no page.
enum class ClickLayout { ByReadingDirection, AnywhereNext, None };

}  // namespace tsuzuku
