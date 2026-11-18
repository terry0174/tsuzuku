#pragma once

namespace tsuzuku {

// What turning on from the last page of a folder does in the preview mode
// (viewer.preview_mode.at_last_page; docs/milestones/M7-preview-mode.md,
// 翻頁與前往下一個資料夾): go to the next folder with images, at its first
// page (the default); back to the first page; or stay on the last page.
// Turning back from the first page goes to the previous folder, at its first
// page too, when going to the next folder; otherwise the first page stays.
enum class AtLastPage { NextFolder, FirstPage, Stay };

}  // namespace tsuzuku
