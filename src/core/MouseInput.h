#pragma once

namespace tsuzuku {

// Where the mouse does an action chosen for the preview and the reading mode
// (docs/project_plan.md, 滑鼠操作; M26): a double click, the middle and the
// right button, and the side buttons, back and forward.
enum class MouseInput { DoubleClick, MiddleClick, RightClick, BackButton, ForwardButton };

// How a click on the page turns pages in the preview mode (M26), whatever the
// reading direction: the right half to the next page and the left half to the
// one before (the default, as before M26), the other way around, the whole page
// to the next, or no page.
enum class ClickLayout { RightHalfNext, LeftHalfNext, AnywhereNext, None };

}  // namespace tsuzuku
