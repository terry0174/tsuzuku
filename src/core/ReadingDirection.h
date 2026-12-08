#pragma once

namespace tsuzuku {

// Which way the pages of a book go (viewer.reading_direction): right to left
// for manga. It is the order of the content: where a page that scrolls
// sideways starts, and in the double page (M13) which side two pages go on.
// The keys turn the pages the same way whichever it is
// (docs/milestones/M7-preview-mode.md, 翻頁的方向), unless the arrow keys
// follow it (ArrowKeyTurn); the clicks by default do (M26-05).
enum class ReadingDirection { RightToLeft, LeftToRight };

// Which way the preview mode's → and ← turn the pages (viewer.arrow_keys;
// M26.5, M26-10): → the next page (the default, as since 1.0), ← the next
// page, or by the reading direction (right to left: ← the next page). They
// are its "Turn Page Right" and "Turn Page Left", whatever their keys; the
// reading mode's → and ← are the next and the previous page.
enum class ArrowKeyTurn { RightNext, LeftNext, ByReadingDirection };

}  // namespace tsuzuku
