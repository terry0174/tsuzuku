#pragma once

namespace tsuzuku {

// How the preview mode scales its pages (viewer.preview_mode.interpolation;
// docs/milestones/M11-interpolation.md, 五種選項), in the order of the menu
// and of I. Auto (the default) shrinks as Bilinear does and enlarges as
// Bicubic does. NearestNeighbor and Bilinear shrink with Qt and enlarge as the
// page is drawn; Bicubic (Catmull-Rom) and Lanczos (3 lobes) are computed in
// the background with stb_image_resize2.
enum class Interpolation { Auto, NearestNeighbor, Bilinear, Bicubic, Lanczos };

}  // namespace tsuzuku
