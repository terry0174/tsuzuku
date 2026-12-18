#pragma once

namespace tsuzuku {

// The two layouts of the window, by what it is used for
// (docs/milestones/M28-layout.md, 設計重點 1): browsing (the thumbnail mode)
// and viewing (the preview and the reading modes).
enum class LayoutPurpose { Browse, View };

// The bars of a layout: the top one (the menu bar, the toolbar and the
// bookmarks bar) and the bottom one (the page slider and the status bar).
enum class LayoutBar { Top, Bottom };

// How a bar of a layout shows: always (固定顯示), or hidden until the mouse
// is at its place (自動隱藏).
enum class BarMode { Shown, AutoHide };

}  // namespace tsuzuku
