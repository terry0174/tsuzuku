#pragma once

#include <QList>
#include <QtGlobal>

namespace tsuzuku {

class Settings;

// What the program is expected to take with the settings, for the statistics
// on the settings' Memory section (docs/milestones/M18.5-memory.md, 設定畫面,
// 各部分怎麼算): each part usually (after reading a while: the caches full,
// which happens fast) and at most (every part at its limit at once, which
// seldom happens but is never passed), in bytes.
struct MemoryEstimate {
    enum class Part {
        Program,         // fixed: the windows, the lists, what is drawn
        ThumbnailCache,  // cache.thumbnail_memory_limit_mb
        PageCache,       // cache.memory_limit_mb
        ArchiveCache,    // cache.archive_memory_limit_mb: solid archives only
        Decoding,        // performance.decode_memory_limit_mb
        Decompression,   // one decompressor: its dictionary, 256 MiB at most
        LargeImages,     // one image at the pixel limit, beyond the budget and the cache
    };
    struct Item {
        Part part = Part::Program;
        qint64 usual = 0;
        qint64 most = 0;
        // Taken only in some cases (solid archives, large images, archives
        // with large dictionaries): not usually, at most only. Hatched.
        bool occasional = false;
    };

    // The program itself, rounded up to a power of 2 (the owner: rather more
    // than less); measured, 18 to 58 MB.
    static constexpr qint64 kProgramBytes = qint64(64) << 20;
    // The largest dictionary a decompressor gets (vcpkg-ports/libarchive).
    static constexpr qint64 kDecompressionBytes = qint64(256) << 20;

    QList<Item> items;  // the usual parts, then the occasional ones
    qint64 usual = 0;
    qint64 most = 0;

    static MemoryEstimate Of(const Settings& settings);
    // The same from the values: the caches' and the decoding's limits in MB
    // (MiB), the pixel limit in megapixels.
    static MemoryEstimate Of(int thumbnail_mb, int page_mb, int archive_mb, int decode_mb,
                             int megapixels);

    // The computer's memory, in bytes: on Windows what is installed, as the
    // system's settings show it; elsewhere what the system can use. 0 when
    // it cannot be told.
    static qint64 GetComputerMemory();
};

}  // namespace tsuzuku
