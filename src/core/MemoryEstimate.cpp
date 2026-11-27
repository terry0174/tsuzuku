#include "core/MemoryEstimate.h"

#include <algorithm>

#include "core/Settings.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <sys/sysctl.h>
#include <sys/types.h>
#else
#include <unistd.h>
#endif

namespace tsuzuku {

MemoryEstimate MemoryEstimate::Of(const Settings& settings)
{
    return Of(settings.GetThumbnailMemoryLimitMb(), settings.GetPageMemoryLimitMb(),
              settings.GetArchiveMemoryLimitMb(), settings.GetDecodeMemoryLimitMb(),
              settings.GetMaxImageMegapixels());
}

MemoryEstimate MemoryEstimate::Of(int thumbnail_mb, int page_mb, int archive_mb, int decode_mb,
                                  int megapixels)
{
    const qint64 page = qint64(page_mb) << 20;
    const qint64 decode = qint64(decode_mb) << 20;
    // One image at the pixel limit, decoded alone beyond the budget, and once
    // shown, the page shown, which alone may be past the page cache's limit
    // (工作項目 2, 5).
    const qint64 image = qint64(megapixels) * 1'000'000 * 4;
    const qint64 large = std::max<qint64>(image - decode, 0) + std::max<qint64>(image - page, 0);

    MemoryEstimate estimate;
    const auto add = [&estimate](Part part, qint64 bytes, bool occasional) {
        estimate.items.append(Item{part, occasional ? 0 : bytes, bytes, occasional});
        estimate.usual += occasional ? 0 : bytes;
        estimate.most += bytes;
    };
    add(Part::Program, kProgramBytes, false);
    add(Part::ThumbnailCache, qint64(thumbnail_mb) << 20, false);
    add(Part::PageCache, page, false);
    add(Part::ArchiveCache, qint64(archive_mb) << 20, true);
    add(Part::Decoding, decode, true);
    add(Part::Decompression, kDecompressionBytes, true);
    add(Part::LargeImages, large, true);
    return estimate;
}

qint64 MemoryEstimate::GetComputerMemory()
{
#ifdef Q_OS_WIN
    // Installed: 16 GB, not the 15.9 the system keeps the rest of for itself.
    ULONGLONG kilobytes = 0;
    if (GetPhysicallyInstalledSystemMemory(&kilobytes) && kilobytes > 0) {
        return qint64(kilobytes) * 1024;
    }
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof status;
    return GlobalMemoryStatusEx(&status) ? qint64(status.ullTotalPhys) : 0;
#elif defined(Q_OS_MACOS)
    int64_t bytes = 0;
    size_t size = sizeof bytes;
    return sysctlbyname("hw.memsize", &bytes, &size, nullptr, 0) == 0 ? qint64(bytes) : 0;
#else
    const long pages = sysconf(_SC_PHYS_PAGES);
    const long page_size = sysconf(_SC_PAGESIZE);
    return pages > 0 && page_size > 0 ? qint64(pages) * page_size : 0;
#endif
}

}  // namespace tsuzuku
