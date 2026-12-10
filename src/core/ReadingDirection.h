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
// page, or by the reading direction as a book's pages are turned (right to
// left: the left page over to the right, → the next page; M26.5-01). They
// are its "Turn Page Left to Right" and "Turn Page Right to Left", whatever
// their keys; the reading mode's → and ← are the next and the previous page.
enum class ArrowKeyTurn { RightNext, LeftNext, ByReadingDirection };

// Whether → ("Turn Page Left to Right") turns to the next page, with turn
// and the book's reading direction: the page turned over from the left to
// the right. The preview mode's, and the settings' picture of it (M26.5-03).
constexpr bool IsRightNext(ArrowKeyTurn turn, ReadingDirection direction)
{
    switch (turn) {
        case ArrowKeyTurn::RightNext:
            return true;
        case ArrowKeyTurn::LeftNext:
            return false;
        case ArrowKeyTurn::ByReadingDirection:
            break;
    }
    // As a book's pages are turned: right to left, the left page over to
    // the right (M26.5-01).
    return direction == ReadingDirection::RightToLeft;
}

}  // namespace tsuzuku
