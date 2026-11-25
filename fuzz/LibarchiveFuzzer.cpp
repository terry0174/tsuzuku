// RAR, 7z and TAR archives (docs/milestones/M17-rar-7z.md, 工作項目 1): the
// index with the names' encoding, then the entries in order, as
// ArchiveBackend reads them, and the first again: libarchive starts from the
// beginning. Comic archives come from the internet: any bytes must be safe to
// open.

#include <QByteArray>

#include <algorithm>

#include "FuzzSupport.h"
#include "archive/ArchiveFactory.h"
#include "archive/LibarchiveReader.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    using namespace tsuzuku;
    const QByteArray bytes = FuzzInput(data, size).toByteArray();
    const ArchiveFormat format = SniffArchiveFormat(bytes);
    if (format != ArchiveFormat::Rar && format != ArchiveFormat::SevenZip &&
        format != ArchiveFormat::Tar) {
        return 0;  // fuzz_zip's
    }
    VfsError error;
    const std::unique_ptr<LibarchiveReader> reader =
        LibarchiveReader::Open(bytes, QStringLiteral("fuzz"), format, ArchiveOptions{}, &error);
    if (!reader) {
        return 0;
    }
    // A few entries, each up to a few megabytes: enough to reach every
    // decompressor without the fuzzer spending its time in one.
    const qsizetype count = std::min<qsizetype>(reader->GetEntries().size(), 16);
    for (qsizetype index = 0; index < count; ++index) {
        reader->Read(index, qint64(4) << 20);
    }
    if (count > 0) {
        reader->ReadHead(0, 64);
    }
    return 0;
}
