#include "core/Allocator.h"

#include <cstdlib>  // with glibc, defines __GLIBC__

#if defined(__GLIBC__)
#include <malloc.h>
#endif

namespace tsuzuku {

void TuneAllocator()
{
#if defined(__GLIBC__)
    // glibc's first sizes; setting either turns the raising off (mallopt(3)).
    constexpr int kDefault = 128 * 1024;
    mallopt(M_MMAP_THRESHOLD, kDefault);
    mallopt(M_TRIM_THRESHOLD, kDefault);
#endif
}

}  // namespace tsuzuku
