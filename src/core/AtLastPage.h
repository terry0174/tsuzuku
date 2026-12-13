#pragma once

namespace tsuzuku {

// What turning on from the last page of a folder does in the preview mode
// (viewer.preview_mode.at_last_page; docs/milestones/M7-preview-mode.md,
// 翻頁與前往下一個資料夾): go to the next folder with images, at its first
// page (the default); back to the first page; or stay on the last page.
// Turning back from the first page goes to the previous folder when going to
// the next folder, at the page PreviousFolderPage says; otherwise the first
// page stays.
enum class AtLastPage { NextFolder, FirstPage, Stay };

// Where turning back from the first page opens the previous folder
// (viewer.preview_mode.previous_folder_page; docs/milestones/
// M27-display-and-switching.md, M27-01): at its first page (the default, as
// M7-03 had it), or at its last, the last spread in the double page. Going to
// the previous folder otherwise (Alt+Up, the tool bar, the menus) is at its
// first page still.
enum class PreviousFolderPage { FirstPage, LastPage };

}  // namespace tsuzuku
