#include "core/MemoryEstimate.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>

#include <algorithm>

#include "core/Settings.h"
#include "core/SystemMemory.h"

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

qint64 MemoryEstimate::LinuxComputerMemory(qint64 total, std::optional<qint64> online,
                                           std::optional<qint64> limit)
{
    constexpr qint64 kGiB = qint64(1) << 30;
    const qint64 seen = std::max(total, online.value_or(0));
    const qint64 installed = (seen + kGiB - 1) / kGiB * kGiB;
    return limit && *limit < installed ? *limit : installed;
}

std::optional<qint64> MemoryEstimate::OnlineMemory(const QString& memory_dir)
{
    // Small files of the system (sysfs): read whole.
    const auto read = [](const QString& path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
    };
    const QDir dir(memory_dir);
    bool ok = false;
    const qint64 block = read(dir.filePath(QStringLiteral("block_size_bytes"))).toLongLong(&ok, 16);
    if (!ok || block <= 0) {
        return std::nullopt;
    }
    static const QRegularExpression kBlock(QStringLiteral("^memory\\d+$"));
    qint64 blocks = 0;
    for (const QString& name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (kBlock.match(name).hasMatch() &&
            read(dir.filePath(name + QStringLiteral("/online"))) == "1") {
            ++blocks;
        }
    }
    return blocks > 0 ? std::optional<qint64>(blocks * block) : std::nullopt;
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
    // What the system can use, less than installed (the kernel keeps some):
    // the size installed, within a container's limit (M31.5, 現況 2.17).
    const long pages = sysconf(_SC_PHYS_PAGES);
    const long page_size = sysconf(_SC_PAGESIZE);
    if (pages <= 0 || page_size <= 0) {
        return 0;
    }
    return LinuxComputerMemory(qint64(pages) * page_size,
                               OnlineMemory(QStringLiteral("/sys/devices/system/memory")),
                               SystemMemory::QueryCgroupLimit());
#endif
}

}  // namespace tsuzuku
