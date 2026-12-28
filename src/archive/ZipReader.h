#pragma once

#include <QByteArray>
#include <QFileInfo>
#include <QString>

#include <memory>
#include <optional>

#include "archive/ArchiveReader.h"

struct zip;

namespace tsuzuku {

// ZIP archives (.zip, .cbz) with libzip (docs/project_plan.md, ZipReader).
// Opening reads the central directory into the index; any entry can then be
// read directly. Names that are not UTF-8 are decoded in the encoding
// FilenameDecoder::Detect() finds for the archive, or in the fallback.
//
// On Windows the file is opened so that it can still be renamed, moved or
// deleted while open (FILE_SHARE_DELETE): libzip's own opening does not allow
// that. Reading continues from the handle after such a change.
class ZipReader : public ArchiveReader {
public:
    // At most this many entries: an index larger than any comic book.
    static constexpr qsizetype kMaxEntries = 100'000;

    // What libzip's ZIP_ER_MEMORY is, reading an entry compressed with method
    // (docs/milestones/M18.5-memory.md, 工作項目 6): TooLarge for XZ, whose
    // window over the limit of vcpkg-ports/libzip it is too (LZMA's is
    // invalid data to libzip); OutOfMemory for the others.
    static VfsError::Kind KindOfMemoryError(quint16 method);
    // The kind of an error opening an archive: libzip's code (ZIP_ER_*) and
    // the system's (errno) where it has one.
    static VfsError::Kind KindOfOpenError(int zip_error, int system_error);

    // The archive at path on the file system; nothing, with the reason in
    // *error, when it cannot be opened. With a QFileInfo the caller has
    // looked at already, the disk is not looked at again.
    static std::unique_ptr<ZipReader> Open(const QString& path, const ArchiveOptions& options,
                                           VfsError* error);
    static std::unique_ptr<ZipReader> Open(const QFileInfo& file, const ArchiveOptions& options,
                                           VfsError* error);

    // An archive in memory, for tests and fuzzing. Errors name path.
    static std::unique_ptr<ZipReader> Open(const QByteArray& bytes, const QString& path,
                                           const ArchiveOptions& options, VfsError* error);

    ~ZipReader() override;
    ZipReader(const ZipReader&) = delete;
    ZipReader& operator=(const ZipReader&) = delete;

    QString GetFormat() const override;
    const QList<ArchiveEntry>& GetEntries() const override { return entries_; }
    VfsData Read(qsizetype index, qint64 max_size) override;
    VfsData ReadHead(qsizetype index, qint64 size) override;

    // Every entry's name_encoding is this one or Utf8.
    FilenameDecoder::Encoding GetNameEncoding() const override { return name_encoding_; }
    bool HasLegacyNames() const override { return legacy_names_; }

private:
    ZipReader(zip* archive, QByteArray buffer, QString path);

    // Reads the index; false (with *error) when the archive has too many entries.
    bool ReadIndex(const ArchiveOptions& options, VfsError* error);

    // Why entries[index] cannot be read at all, without reading it: not
    // there, a folder, encrypted, or compressed by an unsupported method.
    std::optional<VfsError> CannotRead(qsizetype index) const;

    zip* archive_;
    QByteArray buffer_;  // the archive in memory, if opened from memory
    QString path_;
    QList<ArchiveEntry> entries_;
    FilenameDecoder::Encoding name_encoding_ = FilenameDecoder::Encoding::ShiftJis;
    bool legacy_names_ = false;
};

}  // namespace tsuzuku
