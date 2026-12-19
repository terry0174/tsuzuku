#pragma once

namespace tsuzuku {

// The bars of the window's layout in the preview and the reading modes
// (docs/milestones/M28-layout.md, 設計重點 1): the top one (the menu bar, the
// toolbar and the bookmarks bar), the bottom one (the page slider and the
// status bar) and the left one (the icon bar, docs/milestones/
// M28.5-left-bar.md, 設計重點 2). The thumbnail mode shows them always.
enum class LayoutBar { Top, Bottom, Left };

// How a bar shows: always (固定顯示), or hidden until the mouse is at its
// place (自動隱藏).
enum class BarMode { Shown, AutoHide };

// The panels of the left bar (docs/milestones/M28.5-left-bar.md, 設計重點 3):
// none open, or the folder tree.
enum class LeftPanel { None, FolderTree };

}  // namespace tsuzuku
