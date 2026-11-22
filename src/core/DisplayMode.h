#pragma once

namespace tsuzuku {

// How the preview fits a page to its viewport (viewer.preview_mode.
// display_mode; docs/milestones/M7-preview-mode.md, 顯示方式與縮放). Original
// size shows a pixel of the image on a pixel of the screen; the fitting ones
// scale the page to the width, the height or the whole of the viewport,
// enlarging small pages; the custom scale shows every page at the scale set
// (docs/milestones/M14-reading-mode.md, 預覽模式的指定比例).
enum class DisplayMode { OriginalSize, FitWidth, FitHeight, FitWindow, CustomScale };

}  // namespace tsuzuku
