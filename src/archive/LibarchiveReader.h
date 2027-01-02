#pragma once

#include <QByteArray>
#include <QFileInfo>
#include <QList>
#include <QString>

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <utility>

#include "archive/ArchiveFactory.h"
#include "archive/ArchiveReader.h"

struct archive;

namespace tsuzuku {

// RAR (RAR 1.5 to 4, RAR 5), 7z and TAR archives with libarchive
// (docs/project_plan.md, LibarchiveReader; docs/milestones/M17-rar-7z.md).
//
// libarchive reads an archive from its start to its end: opening goes
// through every header into the index; reading an entry goes on from where
// a pass stopped when the entry is further on, and starts a pass again from
// the beginning otherwise. There are two passes, used in turn: reading in
// two places, the page shown and the double page's sizes from the first
// page, does not start again each time. Non-solid archives skip what is in
// between. In a solid archive (solid 7z, solid RAR 5, compressed TAR) the
// entries before have to be decompressed anyway: they are read into the
// ArchiveDataCache, so that going back reads them from memory. The index is
// kept there too: an archive opened again is not listed again.
//
// Whether a 7z is solid is found out when an entry other than the first is
// read: from where libarchive seeks for the data of its first two files and
// of its last two (two in one block: solid; a solid 7z can have several
// blocks), stopped before anything is decompressed. A 7z
// that is not solid, once a pass read data, decodes its blocks on in order:
// going further than the next entry starts a pass again, which goes straight
// to it.
//
// Names: 7z, RAR 5 and pax's TAR entries store them in Unicode, and RAR 4
// beside its others (read in UTF-8: libarchive narrows them in Windows' C
// locale to Latin-1, as if they were bytes). TAR's are taken entry by entry
// (after a pax header libarchive says pax for every later entry,
// docs/milestones/M24-core-fixes.md). The other names that are not UTF-8
// (RAR 4's without a Unicode name, TAR's stored as bytes) are decoded as
// ZIP's are: in the encoding FilenameDecoder::Detect() finds, or the
// fallback.
//
// Encrypted entries are listed and cannot be read (VfsError::Kind::Encrypted,
// the format in the detail); an archive with encrypted names cannot be
// opened (the same). libarchive decrypts none of them.
//
// An archive cut short (an unfinished download) lists the entries before
// the cut; the one cut is damaged when read. For a solid RAR 5 and a
// compressed TAR, decompressed to be listed, so does one damaged on the way.
//
// A dictionary larger than 256 MiB (7z, xz: vcpkg-ports/libarchive) is
// refused before it is allocated: VfsError::Kind::TooLarge. Memory libarchive
// cannot get is VfsError::Kind::OutOfMemory (KindOfMemoryError()).
//
// On Windows the file is opened so that it can still be renamed, moved or
// deleted while open (SharedFile), as ZIP archives are.
class LibarchiveReader : public ArchiveReader {
public:
    // At most this many entries, as ZipReader.
    static constexpr qsizetype kMaxEntries = 100'000;
    // And names of at most this many bytes in all: those of a compressed
    // TAR are not limited by its size (docs/milestones/M22-critical-fixes.md).
    static constexpr qsizetype kMaxNamesSize = 32 * 1024 * 1024;
    // Listing an archive decompressed to be listed (a compressed TAR, a solid
    // RAR 5) decompresses at most the larger of kMinListingBytes and
    // kListingBytesPerByte times its size: a small file can decompress to
    // terabytes (docs/milestones/M31-bug-fixes.md).
    static constexpr qint64 kMinListingBytes = qint64(1) << 30;
    static constexpr qint64 kListingBytesPerByte = 100;
    // For tests: that limit, instead of the one above (0: the one above).
    static void SetListingBudgetForTesting(qint64 bytes);
    // For tests: reads of a file from position from up to to fail, as those
    // of a failing disk would, and a read that gets to from reads up to it;
    // from below 0: none.
    static void FailReadsForTesting(qint64 from, qint64 to);

    // The archive at file, of format (Rar, SevenZip or Tar); nothing, with
    // the reason in *error, when it cannot be opened. turn: taken while it is
    // decompressed to be listed.
    static std::unique_ptr<LibarchiveReader> Open(const QFileInfo& file, ArchiveFormat format,
                                                  const ArchiveOptions& options, VfsError* error,
                                                  const ListingTurn& turn = {});
    // An archive in memory, for tests and fuzzing. Errors name path; nothing
    // is kept in the ArchiveDataCache for it, and a 7z is taken as solid.
    static std::unique_ptr<LibarchiveReader> Open(const QByteArray& bytes, const QString& path,
                                                  ArchiveFormat format,
                                                  const ArchiveOptions& options, VfsError* error);

    ~LibarchiveReader() override;
    LibarchiveReader(const LibarchiveReader&) = delete;
    LibarchiveReader& operator=(const LibarchiveReader&) = delete;

    QString GetFormat() const override;
    const QList<ArchiveEntry>& GetEntries() const override { return entries_; }
    VfsData Read(qsizetype index, qint64 max_size) override;
    VfsData ReadHead(qsizetype index, qint64 size) override;

    FilenameDecoder::Encoding GetNameEncoding() const override { return name_encoding_; }
    bool HasLegacyNames() const override { return legacy_names_; }
    // What libarchive's ENOMEM is, as its message tells (docs/milestones/
    // M18.5-memory.md, 工作項目 6): TooLarge for the limits of
    // vcpkg-ports/libarchive (a 7z's dictionary or PPMd memory over 256 MiB,
    // an xz stream over its memory limit), OutOfMemory for memory that could
    // not be allocated.
    static VfsError::Kind KindOfMemoryError(const QString& message);

    // Solid, with a pass that decompressed data: going on from there is cheap,
    // starting again is not.
    bool IsCostlyToReopen() const override;
    // Each pass keeps libarchive's reader, and its decompressor once it read
    // data: the passes open count.
    bool KeepsDecompressors() const override { return true; }
    int GetDecompressorCount() const override;
    void ReleaseDecompressors() override;
    void ReleaseIdleDecompressors(std::chrono::milliseconds idle) override;
    // Whether the entries before one have to be decompressed to read it: a 7z
    // is taken as solid until found out.
    bool IsSolid() const { return solid_; }
    // How many times a pass started from the archive's start, its listing
    // included (tests): reading on does not start again.
    int GetPassCount() const { return pass_count_; }

private:
    class Source;
    struct Pass;

    LibarchiveReader(std::unique_ptr<Source> source, QString path, QString cache_key,
                     QString options_key, ArchiveFormat format);

    // Lists the archive into the index; false, with *error, when it cannot
    // be listed. In turn when it is decompressed to be listed.
    bool ReadIndex(const ArchiveOptions& options, VfsError* error, const ListingTurn& turn = {});
    // A new libarchive reader for the format, not opened yet.
    archive* NewArchive() const;
    // The pass used last.
    Pass& Current() { return *passes_[current_]; }
    // Starts the current pass from the archive's beginning; false, with
    // *error.
    bool StartPass(VfsError* error);
    void EndPass() { End(Current()); }
    // Frees libarchive's reader of pass, with its decompressor.
    static void End(Pass& pass);
    // Goes on to the header at position with the pass that gets there
    // passing fewest entries, or starts the one used least recently again;
    // in a solid archive the entries in between are read into the cache for
    // reading at reading. False, with *error.
    bool MoveTo(int position, int reading, VfsError* error);
    // The content of the entry the current pass is at: at most max_size
    // bytes, or only the first head bytes when head is not negative.
    VfsData ReadCurrent(qsizetype index, qint64 max_size, qint64 head);
    // The whole content of entries[index], from the cache or a pass. head:
    // read for ReadHead(), which keeps the cache around where reading_ is.
    VfsData ReadWhole(qsizetype index, qint64 max_size, bool head);
    // Finds out whether a 7z is solid (the class comment), and keeps it
    // with the index.
    void ProbeSolid();
    // Where libarchive seeks in the file to read the data at position, in a
    // pass of its own stopped there; nothing when it does not.
    std::optional<qint64> DataOffsetOf(int position);
    // Why entries[index] cannot be read at all: not there, a folder, or
    // encrypted.
    std::optional<VfsError> CannotRead(qsizetype index) const;
    VfsError ErrorOf(VfsError::Kind kind, qsizetype index) const;
    bool Caches() const { return solid_ && !cache_key_.isEmpty(); }

    std::unique_ptr<Source> source_;
    QString path_;
    QString cache_key_;    // ArchiveDataCache's; empty in memory
    QString options_key_;  // the index's in it
    ArchiveFormat format_;
    // Shared with the index in the ArchiveDataCache: read through at(), not
    // operator[], which would copy them (and leave a reference into the copy
    // the cache holds, which another thread can drop).
    QList<ArchiveEntry> entries_;
    QList<int> positions_;  // each entry's position in libarchive's order
    FilenameDecoder::Encoding name_encoding_ = FilenameDecoder::Encoding::ShiftJis;
    bool legacy_names_ = false;
    bool solid_ = false;
    bool solid_known_ = true;  // false for a 7z until ProbeSolid()
    // A TAR: whether it is compressed, once a pass found out (StartPass()).
    std::optional<bool> compressed_tar_;
    std::array<std::unique_ptr<Pass>, 2> passes_;
    int current_ = 0;  // passes_'s, used last
    // passes_'s that read the page read last (Read(), not ReadHead()): kept
    // by ReleaseIdleDecompressors(); -1 before any.
    int page_pass_ = -1;
    int pass_count_ = 0;
    int reading_ = -1;  // the entry Read() read last: the page shown
    // The entries found damaged (VfsError::Kind::DataCorrupt), by position:
    // read again (the preloading asks again), they fail at once instead of
    // decompressing a solid archive from its start (M17's review).
    std::map<int, VfsError> damaged_;
    // The whole entry ReadHead() decompressed last in a solid archive, by
    // position: a Read() of it just after takes it (ReadWhole()).
    std::optional<std::pair<int, QByteArray>> last_head_;
};

}  // namespace tsuzuku
