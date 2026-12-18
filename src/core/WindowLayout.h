#pragma once

namespace tsuzuku {

// The bars of the window's layout in the preview and the reading modes
// (docs/milestones/M28-layout.md, 設計重點 1): the top one (the menu bar, the
// toolbar and the bookmarks bar) and the bottom one (the page slider and the
// status bar). The thumbnail mode shows them always.
enum class LayoutBar { Top, Bottom };

// How a bar shows: always (固定顯示), or hidden until the mouse is at its
// place (自動隱藏).
enum class BarMode { Shown, AutoHide };

}  // namespace tsuzuku
