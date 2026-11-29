#pragma once

class QWidget;

namespace tsuzuku {

// Shows a top-level window without the system's animation of a window
// appearing: on Windows DWM's transition, about 0.2 s, while the window and
// its first page are ready sooner (docs/milestones/M19.5-quality.md, 決定 15:
// the owner chose it; MangaMeeyaCE and Honeyview appear at once). Its later
// transitions (minimizing, maximizing) are the system's, once it has been
// shown a while. Elsewhere, and for a window drawn in memory only
// (WA_DontShowOnScreen), as show().
void ShowWithoutAnimation(QWidget* window);

}  // namespace tsuzuku
