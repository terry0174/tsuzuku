// ZIP archives (docs/milestones/M9-zip-cbz.md, 工作項目 2): the index with the
// names' encoding, then the entries, as ArchiveBackend reads them. Comic
// archives come from the internet: any bytes must be safe to open.

#include <QByteArray>

#include <algorithm>

#include "FuzzSupport.h"
#include "archive/ZipReader.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    using namespace tsuzuku;
    const QByteArray bytes = FuzzInput(data, size).toByteArray();
    VfsError error;
    const std::unique_ptr<ZipReader> reader =
        ZipReader::Open(bytes, QStringLiteral("fuzz.zip"), ArchiveOptions{}, &error);
    if (!reader) {
        return 0;
    }
    // A few entries, each up to a few megabytes: enough to reach every
    // decompressor without the fuzzer spending its time in one.
    const qsizetype count = std::min<qsizetype>(reader->GetEntries().size(), 16);
    for (qsizetype index = 0; index < count; ++index) {
        reader->Read(index, qint64(4) << 20);
    }
    return 0;
}
