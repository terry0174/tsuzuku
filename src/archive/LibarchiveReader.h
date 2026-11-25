#pragma once

#include <QByteArray>
#include <QFileInfo>
#include <QList>
#include <QString>

#include <memory>

#include "archive/ArchiveFactory.h"
#include "archive/ArchiveReader.h"

struct archive;

namespace tsuzuku {

// RAR (RAR 1.5 to 4, RAR 5), 7z and TAR archives with libarchive
// (docs/project_plan.md, LibarchiveReader; docs/milestones/M17-rar-7z.md).
//
// libarchive reads an archive from its start to its end: opening goes
// through every header into the index; reading an entry goes on from where
// the last read stopped when the entry is further on, and starts again from
// the beginning otherwise. Non-solid archives skip what is in between. In a
// solid archive (7z, solid RAR 5, compressed TAR) the entries before have to
// be decompressed anyway: they are read into the ArchiveDataCache, so that
// going back reads them from memory. The index is kept there too: an archive
// opened again is not listed again.
//
// Names: 7z and RAR 5 store them in Unicode. The other names that are not
// UTF-8 (RAR 4 without its Unicode names, TAR) are decoded as ZIP's are: in
// the encoding FilenameDecoder::Detect() finds, or the fallback.
//
// Encrypted entries are listed and cannot be read (VfsError::Kind::Encrypted,
// the format in the detail); an archive with encrypted names cannot be
// opened (the same). libarchive decrypts none of them.
//
// A dictionary larger than 256 MiB (7z, xz: vcpkg-ports/libarchive) is
// refused before it is allocated: VfsError::Kind::TooLarge, as is memory
// libarchive cannot get.
//
// On Windows the file is opened so that it can still be renamed, moved or
// deleted while open (SharedFile), as ZIP archives are.
class LibarchiveReader : public ArchiveReader {
public:
    // At most this many entries, as ZipReader.
    static constexpr qsizetype kMaxEntries = 100'000;

    // The archive at file, of format (Rar, SevenZip or Tar); nothing, with
    // the reason in *error, when it cannot be opened.
    static std::unique_ptr<LibarchiveReader> Open(const QFileInfo& file, ArchiveFormat format,
                                                  const ArchiveOptions& options, VfsError* error);
    // An archive in memory, for tests and fuzzing. Errors name path; nothing
    // is kept in the ArchiveDataCache for it.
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

    // The encoding of the names that are not UTF-8 (detected, or the
    // fallback), as ZipReader::GetNameEncoding().
    FilenameDecoder::Encoding GetNameEncoding() const { return name_encoding_; }
    // Whether the entries before one have to be decompressed to read it.
    bool IsSolid() const { return solid_; }
    // How many times the archive was read from its start, its listing
    // included (tests): reading on does not start again.
    int GetPassCount() const { return passes_; }

private:
    class Source;

    LibarchiveReader(std::unique_ptr<Source> source, QString path, QString cache_key,
                     ArchiveFormat format);

    // Lists the archive into the index; false, with *error, when it cannot
    // be listed.
    bool ReadIndex(const ArchiveOptions& options, VfsError* error);
    // Starts reading the archive from its beginning; false, with *error.
    bool StartPass(VfsError* error);
    void EndPass();
    // Goes on to the header at position, reading the entries in between
    // into the cache in a solid archive; false, with *error.
    bool MoveTo(int position, VfsError* error);
    // The content of the entry the pass is at: at most max_size bytes, or
    // only the first head bytes when head is not negative.
    VfsData ReadCurrent(qsizetype index, qint64 max_size, qint64 head);
    // Why entries[index] cannot be read at all: not there, a folder, or
    // encrypted.
    std::optional<VfsError> CannotRead(qsizetype index) const;
    VfsError ErrorOf(VfsError::Kind kind, qsizetype index) const;
    bool Caches() const { return solid_ && !cache_key_.isEmpty(); }

    std::unique_ptr<Source> source_;
    QString path_;
    QString cache_key_;  // ArchiveDataCache's; empty in memory
    ArchiveFormat format_;
    QList<ArchiveEntry> entries_;
    QList<int> positions_;  // each entry's position in libarchive's order
    FilenameDecoder::Encoding name_encoding_ = FilenameDecoder::Encoding::ShiftJis;
    bool solid_ = false;
    archive* pass_ = nullptr;  // reading the archive, at cursor_
    int cursor_ = -1;          // the position of the header read last; -1 before any
    int passes_ = 0;
};

}  // namespace tsuzuku
