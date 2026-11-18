#pragma once

namespace tsuzuku {

// Which way the pages of a book go (viewer.reading_direction): right to left
// for manga. It is the order of the content only: where a page that scrolls
// sideways starts, and in the double page (M13) which side two pages go on.
// The keys and the clicks turn the pages the same way whichever it is
// (docs/milestones/M7-preview-mode.md, 翻頁的方向).
enum class ReadingDirection { RightToLeft, LeftToRight };

}  // namespace tsuzuku
