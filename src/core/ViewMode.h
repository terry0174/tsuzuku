#pragma once

namespace tsuzuku {

// The window's three modes (docs/project_plan.md 1-3): the thumbnails, the
// preview of a page, and the reading mode's pages one under another. What
// opening an image shows (viewer.open_image_mode, M14-08).
enum class ViewMode { Thumbnail, Preview, Reading };

}  // namespace tsuzuku
