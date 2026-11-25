#include "archive/LibarchiveReader.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTimeZone>

// Before archive.h, which includes it on Windows without NOMINMAX.
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <cerrno>
#include <utility>

#include "archive/ArchiveDataCache.h"
#include "archive/SharedFile.h"
#include "diagnostics/LogCategories.h"

namespace tsuzuku {

namespace {

constexpr int kBlockSize = 64 * 1024;  // read from the file, and decompressed, at a time
// libarchive's kOtherError, private to it.
constexpr int kOtherError = -1;

// The kind of a failure libarchive reported: too large when the archive asks
// for more memory than there is, or than allowed (vcpkg-ports/libarchive:
// dictionaries up to 256 MiB); otherwise as given.
VfsError::Kind FailureOf(archive* a, VfsError::Kind otherwise)
{
    return archive_errno(a) == ENOMEM ? VfsError::Kind::TooLarge : otherwise;
}

QString ErrorString(archive* a)
{
    const char* message = archive_error_string(a);
    return message != nullptr ? QString::fromUtf8(message) : QString();
}

// Formats whose names are Unicode: 7z and RAR 5 (RAR 4 stores Unicode names
// beside others; TAR stores bytes).
bool HasUnicodeNames(int format)
{
    const int base = format & ARCHIVE_FORMAT_BASE_MASK;
    return base == ARCHIVE_FORMAT_7ZIP || base == ARCHIVE_FORMAT_RAR_V5;
}

QString OptionsKey(const ArchiveOptions& options)
{
    return QStringLiteral("%1/%2")
        .arg(options.detect_name_encoding ? 1 : 0)
        .arg(FilenameDecoder::NameOf(options.fallback_name_encoding));
}

}  // namespace

// The archive's bytes for libarchive: the file, opened as SharedFile opens
// archives, read from its start for each pass; or bytes in memory.
class LibarchiveReader::Source {
public:
    static std::unique_ptr<Source> OpenFile(const QString& path, VfsError* error)
    {
        auto source = std::make_unique<Source>();
#ifdef Q_OS_WIN
        const std::optional<void*> handle = OpenSharedFile(path, error);
        if (!handle) {
            return nullptr;
        }
        source->handle_ = *handle;
#else
        source->file_.setFileName(path);
        if (!source->file_.open(QIODevice::ReadOnly)) {
            error->kind = source->file_.error() == QFileDevice::PermissionsError
                              ? VfsError::Kind::AccessDenied
                          : QFile::exists(path) ? VfsError::Kind::Other
                                                : VfsError::Kind::NotFound;
            error->detail = source->file_.errorString();
            return nullptr;
        }
#endif
        return source;
    }

    static std::unique_ptr<Source> InMemory(QByteArray bytes)
    {
        auto source = std::make_unique<Source>();
        source->memory_ = std::move(bytes);
        source->in_memory_ = true;
        return source;
    }

    Source() = default;
    ~Source()
    {
#ifdef Q_OS_WIN
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
#endif
    }
    Source(const Source&) = delete;
    Source& operator=(const Source&) = delete;

    // The first size bytes (all of a shorter archive).
    QByteArray ReadStart(qsizetype size)
    {
        if (in_memory_) {
            return memory_.left(size);
        }
        QByteArray start;
        if (Rewind()) {
            start.resize(size);
#ifdef Q_OS_WIN
            DWORD read = 0;
            if (!ReadFile(handle_, start.data(), DWORD(size), &read, nullptr)) {
                read = 0;
            }
            start.truncate(qsizetype(read));
#else
            start.truncate(std::max<qint64>(file_.read(start.data(), size), 0));
#endif
        }
        return start;
    }

    // Gives a, made by archive_read_new(), the archive from its start.
    int Open(archive* a)
    {
        if (in_memory_) {
            return archive_read_open_memory(a, memory_.constData(), std::size_t(memory_.size()));
        }
        if (!Rewind()) {
            archive_set_error(a, kOtherError, "Cannot seek in the file");
            return ARCHIVE_FATAL;
        }
        archive_read_set_read_callback(a, &Source::ReadBlock);
        archive_read_set_seek_callback(a, &Source::Seek);
        archive_read_set_skip_callback(a, &Source::Skip);
        archive_read_set_callback_data(a, this);
        return archive_read_open1(a);
    }

private:
    bool Rewind()
    {
#ifdef Q_OS_WIN
        LARGE_INTEGER start{};
        return SetFilePointerEx(handle_, start, nullptr, FILE_BEGIN) != 0;
#else
        return file_.seek(0);
#endif
    }

    static la_ssize_t ReadBlock(archive* a, void* data, const void** buffer)
    {
        auto* source = static_cast<Source*>(data);
        source->block_.resize(kBlockSize);
#ifdef Q_OS_WIN
        DWORD read = 0;
        if (!ReadFile(source->handle_, source->block_.data(), DWORD(kBlockSize), &read, nullptr)) {
            archive_set_error(a, int(GetLastError()), "Cannot read the file");
            return ARCHIVE_FATAL;
        }
        *buffer = source->block_.constData();
        return la_ssize_t(read);
#else
        const qint64 read = source->file_.read(source->block_.data(), kBlockSize);
        if (read < 0) {
            archive_set_error(a, kOtherError, "Cannot read the file");
            return ARCHIVE_FATAL;
        }
        *buffer = source->block_.constData();
        return la_ssize_t(read);
#endif
    }

    static la_int64_t Seek(archive* a, void* data, la_int64_t offset, int whence)
    {
        auto* source = static_cast<Source*>(data);
#ifdef Q_OS_WIN
        LARGE_INTEGER distance{};
        distance.QuadPart = offset;
        LARGE_INTEGER moved{};
        const DWORD method = whence == SEEK_CUR   ? FILE_CURRENT
                             : whence == SEEK_END ? FILE_END
                                                  : FILE_BEGIN;
        if (!SetFilePointerEx(source->handle_, distance, &moved, method)) {
            archive_set_error(a, int(GetLastError()), "Cannot seek in the file");
            return ARCHIVE_FATAL;
        }
        return moved.QuadPart;
#else
        qint64 position = offset;
        if (whence == SEEK_CUR) {
            position += source->file_.pos();
        } else if (whence == SEEK_END) {
            position += source->file_.size();
        }
        if (position < 0 || !source->file_.seek(position)) {
            archive_set_error(a, kOtherError, "Cannot seek in the file");
            return ARCHIVE_FATAL;
        }
        return position;
#endif
    }

    static la_int64_t Skip(archive* a, void* data, la_int64_t request)
    {
        return Seek(a, data, request, SEEK_CUR) < 0 ? 0 : request;
    }

    QByteArray memory_;
    bool in_memory_ = false;
#ifdef Q_OS_WIN
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
    QFile file_;
#endif
    QByteArray block_;  // what libarchive was given last
};

std::unique_ptr<LibarchiveReader> LibarchiveReader::Open(const QFileInfo& file,
                                                         ArchiveFormat format,
                                                         const ArchiveOptions& options,
                                                         VfsError* error)
{
    const QString path = file.filePath();
    *error = VfsError{VfsError::Kind::Other, VfsPath{path, QString()}, QString()};
    if (file.isDir()) {
        error->kind = VfsError::Kind::NotAFile;
        return nullptr;
    }
    QElapsedTimer timer;
    timer.start();
    std::unique_ptr<Source> source = Source::OpenFile(path, error);
    if (!source) {
        return nullptr;
    }
    const QString key =
        ArchiveDataCache::KeyOf(file.absoluteFilePath(), file.size(),
                                file.lastModified(QTimeZone::UTC).toMSecsSinceEpoch());
    std::unique_ptr<LibarchiveReader> reader(
        new LibarchiveReader(std::move(source), path, key, format));
    // Listed before: some archives decompress all of themselves to be listed.
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    if (std::optional<ArchiveDataCache::Index> index = cache.FindIndex(key, OptionsKey(options))) {
        reader->entries_ = std::move(index->entries);
        reader->positions_ = std::move(index->positions);
        reader->name_encoding_ = index->name_encoding;
        reader->legacy_names_ = index->legacy_names;
        reader->solid_ = index->solid;
        return reader;
    }
    if (!reader->ReadIndex(options, error)) {
        return nullptr;
    }
    cache.InsertIndex(
        key, OptionsKey(options),
        ArchiveDataCache::Index{reader->entries_, reader->positions_, reader->name_encoding_,
                                reader->legacy_names_, reader->solid_});
    qCDebug(lcArchive).noquote() << QStringLiteral("Opened %1 (%2%3): %4 entries in %5 ms")
                                        .arg(QDir::toNativeSeparators(path), reader->GetFormat(),
                                             reader->solid_ ? QStringLiteral(", solid") : QString())
                                        .arg(reader->entries_.size())
                                        .arg(timer.elapsed());
    return reader;
}

std::unique_ptr<LibarchiveReader> LibarchiveReader::Open(const QByteArray& bytes,
                                                         const QString& path, ArchiveFormat format,
                                                         const ArchiveOptions& options,
                                                         VfsError* error)
{
    *error = VfsError{VfsError::Kind::Other, VfsPath{path, QString()}, QString()};
    std::unique_ptr<LibarchiveReader> reader(
        new LibarchiveReader(Source::InMemory(bytes), path, QString(), format));
    if (!reader->ReadIndex(options, error)) {
        return nullptr;
    }
    return reader;
}

LibarchiveReader::LibarchiveReader(std::unique_ptr<Source> source, QString path, QString cache_key,
                                   ArchiveFormat format)
    : source_(std::move(source)),
      path_(std::move(path)),
      cache_key_(std::move(cache_key)),
      format_(format)
{
}

LibarchiveReader::~LibarchiveReader()
{
    EndPass();
}

QString LibarchiveReader::GetFormat() const
{
    return ArchiveFormatName(format_);
}

bool LibarchiveReader::StartPass(VfsError* error)
{
    EndPass();
    archive* a = archive_read_new();
    switch (format_) {
        case ArchiveFormat::Rar:
            archive_read_support_format_rar(a);
            archive_read_support_format_rar5(a);
            break;
        case ArchiveFormat::SevenZip:
            archive_read_support_format_7zip(a);
            break;
        case ArchiveFormat::Tar:
            // The compressions built in, not those that run other programs.
            archive_read_support_format_tar(a);
            archive_read_support_filter_gzip(a);
            archive_read_support_filter_bzip2(a);
            archive_read_support_filter_xz(a);
            archive_read_support_filter_lzma(a);
            archive_read_support_filter_zstd(a);
            break;
        case ArchiveFormat::Zip:
        case ArchiveFormat::Unknown:
            break;
    }
    if (source_->Open(a) != ARCHIVE_OK) {
        error->kind = FailureOf(a, VfsError::Kind::Corrupt);
        error->detail = ErrorString(a);
        archive_read_free(a);
        return false;
    }
    pass_ = a;
    cursor_ = -1;
    ++passes_;
    return true;
}

void LibarchiveReader::EndPass()
{
    if (pass_ != nullptr) {
        archive_read_free(pass_);
        pass_ = nullptr;
    }
    cursor_ = -1;
}

bool LibarchiveReader::ReadIndex(const ArchiveOptions& options, VfsError* error)
{
    // Solid: 7z, and RAR 5 by its main header; a compressed TAR is one
    // stream. RAR 5 decompresses what it skips, and so does a compressed
    // TAR: their entries are read into the cache while listing instead.
    const std::optional<RarHeaderInfo> rar =
        format_ == ArchiveFormat::Rar ? SniffRarHeader(source_->ReadStart(kArchiveHeaderSize))
                                      : std::nullopt;
    if (!StartPass(error)) {
        return false;
    }
    bool listing_reads = false;
    switch (format_) {
        case ArchiveFormat::SevenZip:
            solid_ = true;  // 7-Zip's default; 7z skips without decompressing
            break;
        case ArchiveFormat::Rar:
            solid_ = rar && rar->version == 5 && rar->solid;
            listing_reads = solid_;
            break;
        case ArchiveFormat::Tar:
            solid_ = archive_filter_code(pass_, 0) != ARCHIVE_FILTER_NONE;
            listing_reads = solid_;
            break;
        case ArchiveFormat::Zip:
        case ArchiveFormat::Unknown:
            break;
    }
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    QList<QByteArray> legacy_names;
    QList<qsizetype> to_decode;  // the entries whose names are bytes to decode
    archive_entry* entry = nullptr;
    int position = -1;
    while (true) {
        const int result = archive_read_next_header(pass_, &entry);
        if (result == ARCHIVE_EOF) {
            break;
        }
        if (result < ARCHIVE_WARN) {
            // Encrypted names, or a damaged archive.
            const bool encrypted = archive_read_has_encrypted_entries(pass_) == 1;
            error->kind =
                encrypted ? VfsError::Kind::Encrypted : FailureOf(pass_, VfsError::Kind::Corrupt);
            error->detail = encrypted ? GetFormat() : ErrorString(pass_);
            EndPass();
            return false;
        }
        cursor_ = ++position;
        const auto type = archive_entry_filetype(entry);
        const bool folder = type == AE_IFDIR;
        if (!folder && (type != AE_IFREG || archive_entry_hardlink(entry) != nullptr)) {
            continue;  // links and devices: no pages
        }
        if (entries_.size() >= kMaxEntries) {
            error->kind = VfsError::Kind::TooLarge;
            error->detail = QStringLiteral("more than %1 entries").arg(kMaxEntries);
            EndPass();
            return false;
        }
        ArchiveEntry item;
        const wchar_t* wide = archive_entry_pathname_w(entry);
        const char* bytes = archive_entry_pathname(entry);
        const QString unicode = wide != nullptr ? QString::fromWCharArray(wide) : QString();
        // Bytes as stored, unless the format or the name itself is Unicode
        // (beyond the 256 characters the bytes would read as).
        const bool stored_bytes = bytes != nullptr && !HasUnicodeNames(archive_format(pass_)) &&
                                  std::none_of(unicode.cbegin(), unicode.cend(),
                                               [](QChar c) { return c.unicode() > 0xFF; });
        if (stored_bytes) {
            item.raw_name = QByteArray(bytes);
            if (!FilenameDecoder::IsUtf8(item.raw_name)) {
                legacy_names.append(item.raw_name);
            }
            to_decode.append(entries_.size());
        } else {
            item.name = unicode;
            item.raw_name = unicode.toUtf8();
        }
        item.folder = folder;
        // A damaged header can give a negative size: unknown, as none.
        item.size =
            archive_entry_size_is_set(entry) ? std::max<qint64>(archive_entry_size(entry), 0) : 0;
        if (archive_entry_mtime_is_set(entry)) {
            item.modified =
                QDateTime::fromSecsSinceEpoch(archive_entry_mtime(entry), QTimeZone::UTC);
        }
        item.encrypted = archive_entry_is_data_encrypted(entry) != 0;
        if (listing_reads && !cache_key_.isEmpty() && !folder && !item.encrypted &&
            item.size <= cache.GetMaxBytes() / 4) {
            // Decompressed anyway to go on: kept.
            entries_.append(item);
            positions_.append(position);
            const VfsData data = ReadCurrent(entries_.size() - 1, item.size, -1);
            if (pass_ == nullptr) {
                // The pass could not go on: the archive cannot be listed.
                error->kind = data.error && data.error->kind == VfsError::Kind::TooLarge
                                  ? VfsError::Kind::TooLarge
                                  : VfsError::Kind::Corrupt;
                error->detail = data.error ? data.error->detail : QString();
                return false;
            }
            if (!data.error) {
                // Reading starts at the beginning, usually: kept first.
                cache.Insert(cache_key_, position, data.bytes, 0);
            }
            continue;
        }
        entries_.append(item);
        positions_.append(position);
    }
    EndPass();
    if (position < 0 && format_ == ArchiveFormat::Rar) {
        // libarchive ends a RAR 5 at a header cut short; WinRAR writes no
        // archive without entries: damaged, not empty.
        error->kind = VfsError::Kind::Corrupt;
        error->detail = QStringLiteral("no entries");
        return false;
    }

    // As ZipReader::ReadIndex(): the names that are not UTF-8 in the
    // encoding they suggest, or the fallback.
    legacy_names_ = !legacy_names.isEmpty();
    name_encoding_ = options.fallback_name_encoding;
    if (options.detect_name_encoding && !legacy_names.isEmpty()) {
        name_encoding_ = FilenameDecoder::Detect(legacy_names, options.fallback_name_encoding);
    }
    const FilenameDecoder utf8(FilenameDecoder::Encoding::Utf8);
    const FilenameDecoder legacy(name_encoding_);
    for (const qsizetype index : std::as_const(to_decode)) {
        ArchiveEntry& item = entries_[index];
        const FilenameDecoder& decoder = FilenameDecoder::IsUtf8(item.raw_name) ? utf8 : legacy;
        item.name_encoding = decoder.GetEncoding();
        item.name = decoder.Decode(item.raw_name, &item.name_complete);
    }
    if (!legacy_names.isEmpty()) {
        qCDebug(lcArchive).noquote() << QStringLiteral("%1 names of %2 are not UTF-8: read as %3")
                                            .arg(legacy_names.size())
                                            .arg(QDir::toNativeSeparators(path_))
                                            .arg(FilenameDecoder::DisplayNameOf(name_encoding_));
    }
    return true;
}

bool LibarchiveReader::MoveTo(int position, VfsError* error)
{
    if (pass_ == nullptr || position <= cursor_) {
        if (!StartPass(error)) {
            return false;
        }
    }
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    archive_entry* entry = nullptr;
    while (cursor_ < position) {
        const int result = archive_read_next_header(pass_, &entry);
        if (result == ARCHIVE_EOF || result < ARCHIVE_WARN) {
            error->kind = result == ARCHIVE_EOF ? VfsError::Kind::Corrupt
                                                : FailureOf(pass_, VfsError::Kind::Corrupt);
            error->detail = result == ARCHIVE_EOF ? QStringLiteral("the archive ends early")
                                                  : ErrorString(pass_);
            EndPass();
            return false;
        }
        ++cursor_;
        if (cursor_ == position || !Caches()) {
            continue;  // a non-solid archive skips what is in between
        }
        // Decompressed anyway on the way: kept (docs/milestones/M17-rar-7z.md,
        // solid 壓縮檔).
        const auto it = std::lower_bound(positions_.cbegin(), positions_.cend(), cursor_);
        if (it == positions_.cend() || *it != cursor_) {
            continue;  // a link: not listed
        }
        const qsizetype index = it - positions_.cbegin();
        const ArchiveEntry& item = entries_[index];
        if (item.folder || item.encrypted || item.size > cache.GetMaxBytes() / 4 ||
            cache.Contains(cache_key_, cursor_)) {
            continue;
        }
        const int at = cursor_;
        const VfsData data = ReadCurrent(index, item.size, -1);
        if (pass_ == nullptr) {
            *error = data.error.value_or(VfsError{VfsError::Kind::Corrupt, {}, QString()});
            return false;
        }
        if (!data.error) {
            cache.Insert(cache_key_, at, data.bytes, position);
        }
    }
    return true;
}

VfsData LibarchiveReader::ReadCurrent(qsizetype index, qint64 max_size, qint64 head)
{
    const ArchiveEntry& item = entries_[index];
    QByteArray bytes;
    bytes.reserve(head >= 0 ? std::min(head, item.size) : std::min(item.size, max_size));
    QByteArray block(kBlockSize, Qt::Uninitialized);
    // One byte more than max_size: more tells that it is too large.
    const qint64 limit = head >= 0 ? head : max_size + 1;
    while (bytes.size() < limit) {
        const la_ssize_t read = archive_read_data(
            pass_, block.data(), std::size_t(std::min<qint64>(limit - bytes.size(), kBlockSize)));
        if (read == 0) {
            break;
        }
        if (read < 0) {
            VfsError error = ErrorOf(item.encrypted ? VfsError::Kind::Encrypted
                                                    : FailureOf(pass_, VfsError::Kind::DataCorrupt),
                                     index);
            error.detail = ErrorString(pass_);
            if (read == ARCHIVE_FATAL) {
                EndPass();  // the pass cannot go on
            }
            return VfsData{{}, error};
        }
        bytes.append(block.constData(), read);
    }
    if (head < 0) {
        if (bytes.size() > max_size) {
            VfsError error = ErrorOf(VfsError::Kind::TooLarge, index);
            error.detail = QStringLiteral("more than %1 bytes").arg(max_size);
            return VfsData{{}, error};
        }
        if (item.size > 0 && bytes.size() != item.size) {
            VfsError error = ErrorOf(VfsError::Kind::DataCorrupt, index);
            error.detail =
                QStringLiteral("%1 bytes, but %2 declared").arg(bytes.size()).arg(item.size);
            return VfsData{{}, error};
        }
    }
    return VfsData{std::move(bytes), std::nullopt};
}

std::optional<VfsError> LibarchiveReader::CannotRead(qsizetype index) const
{
    if (index < 0 || index >= entries_.size()) {
        return VfsError{VfsError::Kind::NotFound, VfsPath{path_, QString()}, QString()};
    }
    const ArchiveEntry& item = entries_[index];
    if (item.folder) {
        return ErrorOf(VfsError::Kind::NotAFile, index);
    }
    if (item.encrypted) {
        VfsError error = ErrorOf(VfsError::Kind::Encrypted, index);
        error.detail = GetFormat();  // libarchive decrypts no RAR, 7z
        return error;
    }
    return std::nullopt;
}

VfsError LibarchiveReader::ErrorOf(VfsError::Kind kind, qsizetype index) const
{
    return VfsError{kind, VfsPath{path_, entries_[index].name}, QString()};
}

VfsData LibarchiveReader::Read(qsizetype index, qint64 max_size)
{
    if (std::optional<VfsError> error = CannotRead(index)) {
        return VfsData{{}, std::move(error)};
    }
    const ArchiveEntry& item = entries_[index];
    // The declared size first: a small entry cannot claim gigabytes.
    if (item.size > max_size) {
        VfsError error = ErrorOf(VfsError::Kind::TooLarge, index);
        error.detail = QStringLiteral("%1 bytes, more than %2").arg(item.size).arg(max_size);
        return VfsData{{}, error};
    }
    const int position = positions_[index];
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    if (Caches()) {
        if (std::optional<QByteArray> kept = cache.Find(cache_key_, position)) {
            return VfsData{std::move(*kept), std::nullopt};
        }
    }
    VfsError error = ErrorOf(VfsError::Kind::Other, index);
    if (!MoveTo(position, &error)) {
        error.path = VfsPath{path_, item.name};
        return VfsData{{}, error};
    }
    VfsData data = ReadCurrent(index, max_size, -1);
    if (!data.error && Caches()) {
        cache.Insert(cache_key_, position, data.bytes, position);
    }
    return data;
}

VfsData LibarchiveReader::ReadHead(qsizetype index, qint64 size)
{
    if (std::optional<VfsError> error = CannotRead(index)) {
        return VfsData{{}, std::move(error)};
    }
    const ArchiveEntry& item = entries_[index];
    const int position = positions_[index];
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    if (Caches()) {
        // The whole entry, kept: reading it is next, and it is on the way.
        if (std::optional<QByteArray> kept = cache.Find(cache_key_, position)) {
            return VfsData{kept->left(size), std::nullopt};
        }
        if (item.size <= cache.GetMaxBytes() / 4) {
            VfsData data = Read(index, item.size);
            if (!data.error) {
                data.bytes.truncate(size);
            }
            return data;
        }
    }
    VfsError error = ErrorOf(VfsError::Kind::Other, index);
    if (!MoveTo(position, &error)) {
        error.path = VfsPath{path_, item.name};
        return VfsData{{}, error};
    }
    return ReadCurrent(index, item.size, std::max<qint64>(size, 0));
}

}  // namespace tsuzuku
