#pragma once

namespace tsuzuku {

// Sets the font size of the whole program (ui.font_size; docs/project_plan.md,
// 外觀): point_size in points, or 0 for the system's size. 0 changes nothing
// unless a size was set before. Widgets that already exist follow the change
// through the event loop; layouts that depend on the font (the thumbnail grid)
// adjust themselves.
void ApplyFontSize(int point_size);

}  // namespace tsuzuku
