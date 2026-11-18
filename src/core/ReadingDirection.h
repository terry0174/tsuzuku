#pragma once

namespace tsuzuku {

// Which way the pages of a book go (viewer.reading_direction): right to left
// for manga. It decides which arrow key and which half of the page turn to the
// next page, and where a page that scrolls sideways starts
// (docs/milestones/M7-preview-mode.md, 翻頁的方向).
enum class ReadingDirection { RightToLeft, LeftToRight };

}  // namespace tsuzuku
