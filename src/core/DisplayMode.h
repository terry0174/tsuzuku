#pragma once

namespace tsuzuku {

// How the preview fits a page to its viewport (viewer.preview_mode.
// display_mode; docs/milestones/M7-preview-mode.md, 顯示方式與縮放). Original
// size shows a pixel of the image on a pixel of the screen; the others scale
// the page to the width, the height or the whole of the viewport, enlarging
// small pages. The double pages come in M13.
enum class DisplayMode { OriginalSize, FitWidth, FitHeight, FitWindow };

}  // namespace tsuzuku
