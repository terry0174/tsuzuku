#include "archive/ZipReader.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTimeZone>

#include <zip.h>

#include <algorithm>
#include <limits>
#include <utility>

#include "archive/SharedFile.h"
#include "diagnostics/LogCategories.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#endif

namespace tsuzuku {

namespace {

QString MessageOf(zip_error_t* error)
{
    return QString::fromUtf8(zip_error_strerror(error));
}

// Why an archive could not be opened.
VfsError::Kind KindOfOpenError(zip_error_t* error)
{
    return ZipReader::KindOfOpenError(zip_error_code_zip(error), zip_error_code_system(error));
}

// Why an entry compressed with method could not be read.
VfsError::Kind KindOfReadError(zip_error_t* error, quint16 method)
{
    switch (zip_error_code_zip(error)) {
        case ZIP_ER_COMPNOTSUPP:
            return VfsError::Kind::UnsupportedMethod;
        case ZIP_ER_ENCRNOTSUPP:
        case ZIP_ER_NOPASSWD:
        case ZIP_ER_WRONGPASSWD:
            return VfsError::Kind::Encrypted;
        case ZIP_ER_MEMORY:  // also an XZ window over the limit (vcpkg-ports/libzip)
            return ZipReader::KindOfMemoryError(method);
        case ZIP_ER_CRC:
        case ZIP_ER_INCONS:
        case ZIP_ER_COMPRESSED_DATA:
        case ZIP_ER_DATA_LENGTH:
        case ZIP_ER_ZLIB:
        case ZIP_ER_EOF:
        case ZIP_ER_SEEK:
            return VfsError::Kind::DataCorrupt;
        default:
            break;
    }
    return VfsError::Kind::Other;
}

// The name of a compression method, for messages.
QString MethodName(quint16 method)
{
    const char* name = nullptr;
    switch (method) {
        case 0:
            name = "Stored";
            break;
        case 1:
            name = "Shrink";
            break;
        case 2:
        case 3:
        case 4:
        case 5:
            name = "Reduce";
            break;
        case 6:
            name = "Implode";
            break;
        case 8:
            name = "Deflate";
            break;
        case 9:
            name = "Deflate64";
            break;
        case 12:
            name = "BZIP2";
            break;
        case 14:
            name = "LZMA";
            break;
        case 93:
            name = "Zstandard";
            break;
        case 95:
            name = "XZ";
            break;
        case 96:
            name = "JPEG";
            break;
        case 97:
            name = "WavPack";
            break;
        case 98:
            name = "PPMd";
            break;
        default:
            return QStringLiteral("method %1").arg(method);
    }
    return QStringLiteral("%1 (method %2)").arg(QLatin1StringView(name)).arg(method);
}

QString EncryptionName(quint16 method)
{
    switch (method) {
        case ZIP_EM_TRAD_PKWARE:
            return QStringLiteral("ZipCrypto");
        case ZIP_EM_AES_128:
            return QStringLiteral("AES-128");
        case ZIP_EM_AES_192:
            return QStringLiteral("AES-192");
        case ZIP_EM_AES_256:
            return QStringLiteral("AES-256");
        default:
            break;
    }
    return QStringLiteral("encryption method %1").arg(method);
}

// The detail of VfsError::Kind::Encrypted: the format first, as
// LibarchiveReader gives "RAR" and "7z", for the message to name it
// (docs/milestones/M17-rar-7z.md, 加密的 ZIP、RAR、7z); then what is known.
QString EncryptedDetail(const QString& what)
{
    return QStringLiteral("ZIP (%1)").arg(what);
}

// The detail of a read error of kind: libzip's message.
QString DetailOf(VfsError::Kind kind, zip_error_t* error)
{
    return kind == VfsError::Kind::Encrypted ? EncryptedDetail(MessageOf(error)) : MessageOf(error);
}

#ifdef Q_OS_WIN

// A source for libzip that does not keep others from renaming or deleting
// the file (SharedFile). The source owns the handle from then on.
zip_source_t* OpenFileSource(const QString& path, VfsError* error)
{
    const std::optional<void*> opened = OpenSharedFile(path, error);
    if (!opened) {
        return nullptr;
    }
    const HANDLE handle = *opened;
    zip_error_t zip_error;
    zip_error_init(&zip_error);
    zip_source_t* source = zip_source_win32handle_create(handle, 0, ZIP_LENGTH_TO_END, &zip_error);
    if (source == nullptr) {
        CloseHandle(handle);
        error->kind = VfsError::Kind::Other;
        error->detail = MessageOf(&zip_error);
    }
    zip_error_fini(&zip_error);
    return source;
}

#else

// Other systems let files that are open be renamed and deleted.
zip_source_t* OpenFileSource(const QString& path, VfsError* error)
{
    zip_error_t zip_error;
    zip_error_init(&zip_error);
    zip_source_t* source = zip_source_file_create(QFile::encodeName(path).constData(), 0,
                                                  ZIP_LENGTH_TO_END, &zip_error);
    if (source == nullptr) {
        error->kind = KindOfOpenError(&zip_error);
        error->detail = MessageOf(&zip_error);
    }
    zip_error_fini(&zip_error);
    return source;
}

#endif

// Opens the archive from source, which it then owns; frees it on failure.
zip_t* OpenArchive(zip_source_t* source, VfsError* error)
{
    zip_error_t zip_error;
    zip_error_init(&zip_error);
    // Without ZIP_CHECKCONS: it reads every local header at once, which is
    // slow for large archives; each entry's is checked when it is read.
    zip_t* archive = zip_open_from_source(source, ZIP_RDONLY, &zip_error);
    if (archive == nullptr) {
        zip_source_free(source);
        error->kind = KindOfOpenError(&zip_error);
        error->detail = MessageOf(&zip_error);
    }
    zip_error_fini(&zip_error);
    return archive;
}

}  // namespace

VfsError::Kind ZipReader::KindOfOpenError(int zip_error, int system_error)
{
    switch (zip_error) {
        case ZIP_ER_NOENT:
            return VfsError::Kind::NotFound;
        case ZIP_ER_OPEN:
#ifndef Q_OS_WIN
            if (system_error == EACCES || system_error == EPERM) {
                return VfsError::Kind::AccessDenied;
            }
            if (system_error == ENOENT) {
                return VfsError::Kind::NotFound;
            }
#endif
            return VfsError::Kind::Other;
        case ZIP_ER_NOZIP:
        case ZIP_ER_INCONS:
        case ZIP_ER_TRUNCATED_ZIP:
        case ZIP_ER_MULTIDISK:
        case ZIP_ER_SEEK:
        case ZIP_ER_EOF:
            return VfsError::Kind::Corrupt;
        case ZIP_ER_MEMORY:
            // Not kept as a cover's failure, as an image's memory running out
            // is not (M31.5, ARC 的觀察 a).
            return VfsError::Kind::OutOfMemory;
        default:
            break;
    }
    Q_UNUSED(system_error);  // Windows: its own codes, not errno
    return VfsError::Kind::Other;
}

VfsError::Kind ZipReader::KindOfMemoryError(quint16 method)
{
    return method == ZIP_CM_XZ ? VfsError::Kind::TooLarge : VfsError::Kind::OutOfMemory;
}

std::unique_ptr<ZipReader> ZipReader::Open(const QString& path, const ArchiveOptions& options,
                                           VfsError* error)
{
    return Open(QFileInfo(path), options, error);
}

std::unique_ptr<ZipReader> ZipReader::Open(const QFileInfo& file, const ArchiveOptions& options,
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
    zip_source_t* source = OpenFileSource(path, error);
    if (source == nullptr) {
        return nullptr;
    }
    zip_t* archive = OpenArchive(source, error);
    if (archive == nullptr) {
        return nullptr;
    }
    std::unique_ptr<ZipReader> reader(new ZipReader(archive, QByteArray(), path));
    if (!reader->ReadIndex(options, error)) {
        return nullptr;
    }
    qCDebug(lcArchive).noquote() << QStringLiteral("Opened %1: %2 entries in %3 ms")
                                        .arg(QDir::toNativeSeparators(path),
                                             QString::number(reader->entries_.size()),
                                             QString::number(timer.elapsed()));
    return reader;
}

std::unique_ptr<ZipReader> ZipReader::Open(const QByteArray& bytes, const QString& path,
                                           const ArchiveOptions& options, VfsError* error)
{
    *error = VfsError{VfsError::Kind::Other, VfsPath{path, QString()}, QString()};
    zip_error_t zip_error;
    zip_error_init(&zip_error);
    // libzip reads the bytes in place: the reader keeps them.
    zip_source_t* source =
        zip_source_buffer_create(bytes.constData(), zip_uint64_t(bytes.size()), 0, &zip_error);
    if (source == nullptr) {
        error->detail = MessageOf(&zip_error);
        zip_error_fini(&zip_error);
        return nullptr;
    }
    zip_error_fini(&zip_error);
    zip_t* archive = OpenArchive(source, error);
    if (archive == nullptr) {
        return nullptr;
    }
    std::unique_ptr<ZipReader> reader(new ZipReader(archive, bytes, path));
    if (!reader->ReadIndex(options, error)) {
        return nullptr;
    }
    return reader;
}

ZipReader::ZipReader(zip* archive, QByteArray buffer, QString path)
    : archive_(archive), buffer_(std::move(buffer)), path_(std::move(path))
{
}

ZipReader::~ZipReader()
{
    zip_discard(archive_);  // read only: nothing to write
}

QString ZipReader::GetFormat() const
{
    return QStringLiteral("ZIP");
}

bool ZipReader::ReadIndex(const ArchiveOptions& options, VfsError* error)
{
    const zip_int64_t count = zip_get_num_entries(archive_, 0);
    if (count > kMaxEntries) {
        error->kind = VfsError::Kind::TooLarge;
        error->detail = QStringLiteral("%1 entries, more than %2").arg(count).arg(kMaxEntries);
        return false;
    }
    entries_.reserve(count);
    QList<QByteArray> legacy_names;
    for (zip_int64_t index = 0; index < count; ++index) {
        zip_stat_t stat;
        zip_stat_init(&stat);
        ArchiveEntry entry;
        if (zip_stat_index(archive_, zip_uint64_t(index), ZIP_FL_ENC_RAW, &stat) == 0) {
            if ((stat.valid & ZIP_STAT_NAME) != 0 && stat.name != nullptr) {
                entry.raw_name = QByteArray(stat.name);
            }
            if ((stat.valid & ZIP_STAT_SIZE) != 0) {
                entry.size = stat.size > zip_uint64_t(std::numeric_limits<qint64>::max())
                                 ? std::numeric_limits<qint64>::max()
                                 : qint64(stat.size);
            }
            if ((stat.valid & ZIP_STAT_MTIME) != 0 && stat.mtime > 0) {
                entry.modified = QDateTime::fromSecsSinceEpoch(stat.mtime, QTimeZone::UTC);
            }
            if ((stat.valid & ZIP_STAT_COMP_METHOD) != 0) {
                entry.method = stat.comp_method;
            }
            entry.encrypted = (stat.valid & ZIP_STAT_ENCRYPTION_METHOD) != 0 &&
                              stat.encryption_method != ZIP_EM_NONE;
        }
        if (!FilenameDecoder::IsUtf8(entry.raw_name)) {
            legacy_names.append(entry.raw_name);
        }
        entries_.append(entry);
    }

    // Names in UTF-8 (by the flag, the Info-ZIP Unicode Path field that libzip
    // applies, or by being valid UTF-8) are taken as they are; the others are
    // decoded in the encoding the archive's names suggest.
    legacy_names_ = !legacy_names.isEmpty();
    name_encoding_ = options.fallback_name_encoding;
    if (options.detect_name_encoding && !legacy_names.isEmpty()) {
        name_encoding_ = FilenameDecoder::Detect(legacy_names, options.fallback_name_encoding);
    }
    const FilenameDecoder utf8(FilenameDecoder::Encoding::Utf8);
    const FilenameDecoder legacy(name_encoding_);
    for (ArchiveEntry& entry : entries_) {
        const bool is_utf8 = FilenameDecoder::IsUtf8(entry.raw_name);
        const FilenameDecoder& decoder = is_utf8 ? utf8 : legacy;
        entry.name_encoding = decoder.GetEncoding();
        entry.name = decoder.Decode(entry.raw_name, &entry.name_complete);
        // After decoding: 0x5C is a trail byte in Shift-JIS, Big5 and GBK.
        entry.folder = entry.name.endsWith(u'/') || entry.name.endsWith(u'\\');
    }
    if (!legacy_names.isEmpty()) {
        qCDebug(lcArchive).noquote()
            << QStringLiteral("%1 names of %2 are not UTF-8: read as %3")
                   .arg(QString::number(legacy_names.size()), QDir::toNativeSeparators(path_),
                        FilenameDecoder::DisplayNameOf(name_encoding_));
    }
    return true;
}

std::optional<VfsError> ZipReader::CannotRead(qsizetype index) const
{
    if (index < 0 || index >= entries_.size()) {
        return VfsError{VfsError::Kind::NotFound, VfsPath{path_, QString()}, QString()};
    }
    const ArchiveEntry& entry = entries_[index];
    const VfsPath path{path_, entry.name};
    if (entry.folder) {
        return VfsError{VfsError::Kind::NotAFile, path, QString()};
    }
    if (entry.encrypted) {
        zip_stat_t stat;
        zip_stat_init(&stat);
        zip_stat_index(archive_, zip_uint64_t(index), 0, &stat);
        return VfsError{VfsError::Kind::Encrypted, path,
                        EncryptedDetail(EncryptionName(stat.encryption_method))};
    }
    if (zip_compression_method_supported(entry.method, 0) == 0) {
        return VfsError{VfsError::Kind::UnsupportedMethod, path, MethodName(entry.method)};
    }
    return std::nullopt;
}

VfsData ZipReader::Read(qsizetype index, qint64 max_size)
{
    if (std::optional<VfsError> error = CannotRead(index)) {
        return VfsData{{}, std::move(error)};
    }
    const ArchiveEntry& entry = entries_[index];
    const VfsPath path{path_, entry.name};
    const auto failure = [&path](VfsError::Kind kind, const QString& detail) {
        return VfsData{{}, VfsError{kind, path, detail}};
    };
    // The declared size first: a small entry cannot claim gigabytes.
    if (entry.size > max_size) {
        return failure(VfsError::Kind::TooLarge,
                       QStringLiteral("%1 bytes, more than %2").arg(entry.size).arg(max_size));
    }

    // Allocated first (M31.5, ARC-07): memory running out (std::bad_alloc,
    // caught above) leaves no entry open, whose file would stay open.
    QByteArray bytes(entry.size, Qt::Uninitialized);
    zip_file_t* file = zip_fopen_index(archive_, zip_uint64_t(index), 0);
    if (file == nullptr) {
        zip_error_t* error = zip_get_error(archive_);
        const VfsError::Kind kind = KindOfReadError(error, entry.method);
        const VfsData data = failure(kind, DetailOf(kind, error));
        zip_error_clear(archive_);
        return data;
    }
    qint64 total = 0;
    zip_int64_t count = 0;
    while (total < entry.size &&
           (count = zip_fread(file, bytes.data() + total, zip_uint64_t(entry.size - total))) > 0) {
        total += count;
    }
    // One byte more: the data must end here, where libzip checks the CRC.
    char extra = 0;
    if (count >= 0) {
        count = zip_fread(file, &extra, 1);
    }
    VfsData data;
    if (count < 0) {
        zip_error_t* error = zip_file_get_error(file);
        const VfsError::Kind kind = KindOfReadError(error, entry.method);
        data = failure(kind, DetailOf(kind, error));
    } else if (count > 0 || total < entry.size) {
        data = failure(
            VfsError::Kind::DataCorrupt,
            QStringLiteral("%1 bytes, but %2 declared")
                .arg(count > 0 ? QStringLiteral("more than %1").arg(total) : QString::number(total))
                .arg(entry.size));
    } else {
        data.bytes = std::move(bytes);
    }
    zip_fclose(file);
    return data;
}

VfsData ZipReader::ReadHead(qsizetype index, qint64 size)
{
    if (std::optional<VfsError> error = CannotRead(index)) {
        return VfsData{{}, std::move(error)};
    }
    const ArchiveEntry& entry = entries_[index];
    const VfsPath path{path_, entry.name};
    zip_file_t* file = zip_fopen_index(archive_, zip_uint64_t(index), 0);
    if (file == nullptr) {
        zip_error_t* error = zip_get_error(archive_);
        const VfsError::Kind kind = KindOfReadError(error, entry.method);
        const VfsData data{{}, VfsError{kind, path, DetailOf(kind, error)}};
        zip_error_clear(archive_);
        return data;
    }
    // Up to the declared size: a shorter result is the whole entry.
    const qint64 wanted = std::clamp<qint64>(size, 0, entry.size);
    QByteArray bytes(wanted, Qt::Uninitialized);
    qint64 total = 0;
    zip_int64_t count = 0;
    while (total < wanted &&
           (count = zip_fread(file, bytes.data() + total, zip_uint64_t(wanted - total))) > 0) {
        total += count;
    }
    VfsData data;
    if (count < 0) {
        zip_error_t* error = zip_file_get_error(file);
        data.error = VfsError{KindOfReadError(error, entry.method), path, MessageOf(error)};
    } else {
        bytes.truncate(total);
        data.bytes = std::move(bytes);
    }
    zip_fclose(file);
    return data;
}

}  // namespace tsuzuku
