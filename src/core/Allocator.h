#pragma once

namespace tsuzuku {

// Sets up the C library's allocator for the program; call first in main().
//
// Linux (glibc): blocks of at least 128 KiB stay mapped on their own, given
// back to the system as soon as they are freed. By default glibc raises that
// size to the largest such block freed so far (up to 32 MiB), and the free
// memory it keeps before giving any back to twice that: after a decoded page
// of 15 MiB, the scaled pages and thumbnails came from the threads' heaps and
// stayed there when freed. After 20 rounds of the memory check's soak
// scenario the program used 252 MiB at rest instead of 25 (docs/milestones/
// M19.5-quality.md). Elsewhere nothing: Windows gives large blocks back as
// they are freed.
void TuneAllocator();

}  // namespace tsuzuku
