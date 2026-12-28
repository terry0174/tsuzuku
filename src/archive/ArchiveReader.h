#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QtGlobal>

#include <chrono>
#include <functional>

#include "archive/FilenameDecoder.h"
#include "vfs/IVfsBackend.h"

namespace tsuzuku {

// A turn a reader takes while it decompresses an archive to list it (a solid
// RAR 5, a compressed TAR), and gives back after: ArchiveBackend has the
// archives other than the one being read take turns for it, as for their
// reads (docs/milestones/M18.5-memory.md, 工作項目 4). Without functions, no
// turn is taken.
struct ListingTurn {
    std::function<void()> take;
    std::function<void()> give_back;
    // Asked before the turn is taken and between the entries listed
    // (IVfsBackend::ListNames()): true ends the listing early, the archive
    // not opened (docs/milestones/M24-core-fixes.md). Without it, never.
    std::function<bool()> stop;
};

// How names that are not UTF-8 are decoded (docs/project_plan.md, 檔名編碼):
// archive.detect_filename_encoding and archive.fallback_filename_encoding.
struct ArchiveOptions {
    bool detect_name_encoding = true;
    // Used when detection is off, and preferred when it cannot tell.
    FilenameDecoder::Encoding fallback_name_encoding = FilenameDecoder::Encoding::ShiftJis;

    friend bool operator==(const ArchiveOptions&, const ArchiveOptions&) = default;
};

// One entry of an archive's index, as the archive stores it: the name is
// decoded but not cleaned (it may use '\' or start with '/'; ArchiveBackend
// makes the paths).
struct ArchiveEntry {
    QString name;
    QByteArray raw_name;  // the bytes as stored
    // The encoding the name was decoded with, and whether all of its bytes
    // could be: undecodable bytes are U+FFFD in name.
    FilenameDecoder::Encoding name_encoding = FilenameDecoder::Encoding::Utf8;
    bool name_complete = true;
    // The archive's name for it could not be read at all (libarchive could
    // not convert it): name stands in, by its place (M31.5, ARC-06).
    bool name_unreadable = false;
    bool folder = false;  // an entry for a folder (the name ends with '/' or '\')
    qint64 size = 0;      // uncompressed, as declared
    QDateTime modified;   // in UTC; invalid when unknown
    bool encrypted = false;
    quint16 method = 0;  // the compression method, numbered as in ZIP
};

// Reads one archive (docs/project_plan.md, 壓縮檔讀取器): the index made when it
// was opened, and the content of its entries. Not thread-safe: ArchiveBackend
// reads one archive on one thread at a time. Errors come with the archive's
// path and the entry's name; ArchiveBackend gives them its own paths.
class ArchiveReader {
public:
    virtual ~ArchiveReader() = default;

    // The format, for messages and logs, e.g. "ZIP".
    virtual QString GetFormat() const = 0;

    virtual const QList<ArchiveEntry>& GetEntries() const = 0;

    // The content of entries[index], unless it has more than max_size bytes
    // (VfsError::Kind::TooLarge, without reading it).
    virtual VfsData Read(qsizetype index, qint64 max_size) = 0;

    // The first size bytes of entries[index], or all of it when it is
    // shorter; decompressed only that far, so its checksum is not checked.
    virtual VfsData ReadHead(qsizetype index, qint64 size) = 0;

    // The encoding the names that are not UTF-8 were decoded with: detected,
    // or the ArchiveOptions' fallback.
    virtual FilenameDecoder::Encoding GetNameEncoding() const = 0;
    // Whether any name is not UTF-8, whatever it was decoded with: names in
    // Unicode or UTF-8 need no encoding to be chosen
    // (docs/milestones/M17-rar-7z.md, 以其他編碼重新開啟).
    virtual bool HasLegacyNames() const = 0;

    // Whether opening the archive again would cost much: a solid archive
    // decompressed part of the way would be decompressed from its start
    // (ArchiveBackend keeps the one being read open longer).
    virtual bool IsCostlyToReopen() const { return false; }

    // Whether reading keeps decompressors between entries (docs/milestones/
    // M18.5-memory.md, 工作項目 4): libarchive's passes, with a 7z's
    // dictionary of up to 256 MiB. ArchiveBackend lets go of them for the
    // archives other than the one being read. ZIP makes one for each entry
    // read and keeps none.
    virtual bool KeepsDecompressors() const { return false; }
    // How many it keeps now (tests).
    virtual int GetDecompressorCount() const { return 0; }
    // Lets go of them, keeping the index: the next read starts again from
    // the archive's start, a solid archive decompressing up to the entry
    // (unless the ArchiveDataCache has it).
    virtual void ReleaseDecompressors() {}
    // Lets go of those not used for idle, but the one that read the page
    // read last (Read(), not ReadHead()): once the double page's sizes are
    // read elsewhere, theirs goes (用完就放, the owner, 2026-11-27).
    virtual void ReleaseIdleDecompressors(std::chrono::milliseconds idle) { Q_UNUSED(idle); }
};

}  // namespace tsuzuku
