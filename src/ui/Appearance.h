#pragma once

namespace tsuzuku {

// Sets the font size of the whole program (ui.font_size; docs/project_plan.md,
// 外觀): point_size in points, or 0 for the system's size. Widgets that already
// exist follow it too; layouts that depend on the font (the thumbnail grid)
// adjust themselves.
void ApplyFontSize(int point_size);

}  // namespace tsuzuku
