#include "archive/LibarchiveReader.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QScopeGuard>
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
#include <atomic>
#include <cerrno>
#include <clocale>
#include <functional>
#include <utility>

#include "archive/ArchiveDataCache.h"
#include "archive/SharedFile.h"
#include "diagnostics/LogCategories.h"

namespace tsuzuku {

namespace {

constexpr int kBlockSize = 64 * 1024;  // read from the file, and decompressed, at a time

// LibarchiveReader::SetListingBudgetForTesting(); 0: not set.
std::atomic<qint64> listing_budget_for_testing{0};
// FailReadsForTesting(): the reads that fail, from up to to (from below 0: none).
std::atomic<qint64> fail_reads_from_for_testing{-1};
std::atomic<qint64> fail_reads_to_for_testing{-1};
// libarchive's kOtherError, private to it.
constexpr int kOtherError = -1;

// The file could not be read (a disk, a network drive): not damaged, and
// tried again when read again (docs/milestones/M31-bug-fixes.md).
void SetReadFailed(VfsError* error)
{
    error->kind = VfsError::Kind::Other;
    error->detail = QStringLiteral("Cannot read the file");
}

// The kind of a failure libarchive reported: too large when the archive asks
// for more memory than there is, or than allowed (vcpkg-ports/libarchive:
// dictionaries up to 256 MiB); otherwise as given.
QString ErrorString(archive* a)
{
    const char* message = archive_error_string(a);
    return message != nullptr ? QString::fromUtf8(message) : QString();
}

VfsError::Kind FailureOf(archive* a, VfsError::Kind otherwise)
{
    return archive_errno(a) == ENOMEM ? LibarchiveReader::KindOfMemoryError(ErrorString(a))
                                      : otherwise;
}

// archive_read_next_header() with errno cleared: libarchive ends the process
// (exit(1)) when it cannot convert a name while errno is ENOMEM, as an
// allocation that failed before on the thread may have left it. RAR 5's names
// beyond Latin-1 cannot be converted in Windows' C locale (M17's review).
int NextHeader(archive* a, archive_entry** entry)
{
    errno = 0;
    return archive_read_next_header(a, entry);
}

// The compressions of a TAR, those built in, not those that run other
// programs.
void SupportTarFilters(archive* a)
{
    archive_read_support_filter_gzip(a);
    archive_read_support_filter_bzip2(a);
    archive_read_support_filter_xz(a);
    archive_read_support_filter_lzma(a);
    archive_read_support_filter_zstd(a);
}

// A compressed TAR's stream for libarchive's TAR reader, decompressed by a
// raw reader of its own (docs/milestones/M33.5-bug-fixes.md): all that is
// decompressed comes through Read(), asked to stop and counted, what the
// TAR reader goes past by itself too. The raw reader's block stays as it is
// until the next read, by when the TAR reader is done with it.
struct TarFeed {
    archive* outer = nullptr;                     // the raw reader
    const std::function<bool()>* stop = nullptr;  // while listing
    qint64 budget = 0;                            // while listing; 0: none
    qint64 given = 0;                             // the bytes decompressed
    bool stopped = false;
    bool over_budget = false;

    static la_ssize_t Read(archive* inner, void* data, const void** buffer)
    {
        auto* feed = static_cast<TarFeed*>(data);
        if (feed->stop != nullptr && *feed->stop && (*feed->stop)()) {
            feed->stopped = true;
            archive_set_error(inner, kOtherError, "listing stopped");
            return ARCHIVE_FATAL;
        }
        const void* block = nullptr;
        std::size_t size = 0;
        la_int64_t offset = 0;
        const int result = archive_read_data_block(feed->outer, &block, &size, &offset);
        if (result == ARCHIVE_EOF || (result >= ARCHIVE_WARN && size == 0)) {
            return 0;
        }
        if (result < ARCHIVE_WARN) {
            // As the decompressor tells it: a read that failed, a damaged
            // stream, a dictionary over the limit (ENOMEM).
            archive_set_error(inner, archive_errno(feed->outer), "%s",
                              ErrorString(feed->outer).toUtf8().constData());
            return ARCHIVE_FATAL;
        }
        feed->given += qint64(size);
        if (feed->budget > 0 && feed->given > feed->budget) {
            feed->over_budget = true;
            archive_set_error(inner, kOtherError, "decompresses beyond the limit");
            return ARCHIVE_FATAL;
        }
        *buffer = block;
        return la_ssize_t(size);
    }
};

// While it lasts (on), libarchive converts names on this thread in UTF-8:
// on Windows it converts in the thread's locale, and it started in the C
// locale, which narrows é to the byte E9 and widens stored bytes one by one
// (M17's review). Elsewhere the locale is the environment's
// (QCoreApplication sets it), UTF-8 on today's systems: nothing changes.
// Only around a call: libarchive converts what it reads in the locale it
// started in.
class Utf8Names {
public:
    explicit Utf8Names(bool on = true)
    {
#ifdef Q_OS_WIN
        if (on) {
            previous_ = _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
            const char* current = setlocale(LC_CTYPE, nullptr);
            saved_ = current != nullptr ? QByteArray(current) : QByteArrayLiteral("C");
            set_ = setlocale(LC_CTYPE, ".UTF-8") != nullptr;
        }
#else
        Q_UNUSED(on);
#endif
    }
    ~Utf8Names()
    {
#ifdef Q_OS_WIN
        if (set_) {
            setlocale(LC_CTYPE, saved_.constData());
        }
        if (previous_ != -1) {
            _configthreadlocale(previous_);
        }
#endif
    }
    Utf8Names(const Utf8Names&) = delete;
    Utf8Names& operator=(const Utf8Names&) = delete;

private:
#ifdef Q_OS_WIN
    int previous_ = -1;
    QByteArray saved_;
    bool set_ = false;
#endif
};

// The bytes of a name of a format that stores bytes (RAR 4, TAR): as stored,
// or for the Unicode names among them (RAR 4's) UTF-8; nothing when they
// cannot be had. In UTF-8 (utf8, for RAR 4) a Unicode name comes whole, and
// stored bytes stay as they are (Utf8Names).
std::optional<QByteArray> NameBytes(archive_entry* entry, bool utf8)
{
    const Utf8Names names(utf8);
    errno = 0;  // as NextHeader()
    const char* bytes = archive_entry_pathname(entry);
    if (bytes == nullptr) {
        return std::nullopt;
    }
    return QByteArray(bytes);
}

// A TAR entry's name in Unicode, as libarchive holds it: pax's names (UTF-8
// in their header), and bytes that are UTF-8; nothing for other bytes, which
// are decoded as in other formats that store bytes. Entry by entry: after a
// pax header libarchive reports pax as the format of every later entry, the
// ustar ones too, whose names are bytes (git archive writes a pax global
// header first: docs/milestones/M24-core-fixes.md). Not the bytes of pax's
// names: libarchive narrows them while reading the header, in the C locale.
std::optional<QString> TarUnicodeName(archive_entry* entry)
{
    const Utf8Names names;
    errno = 0;  // as NextHeader()
    const wchar_t* wide = archive_entry_pathname_w(entry);
    if (wide == nullptr) {
        return std::nullopt;
    }
    return QString::fromWCharArray(wide);
}

// Formats whose names are Unicode: 7z and RAR 5. RAR 4 stores Unicode names
// beside others (NameBytes()); TAR each its own way (TarUnicodeName()).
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
// archives, or bytes in memory. Each pass reads the file at a position of
// its own (Cursor), so that two passes read on in turn.
class LibarchiveReader::Source {
public:
    // What one pass reads: libarchive's callbacks get it.
    struct Cursor {
        Source* source = nullptr;
        qint64 position = 0;
        // For ProbeSolid(): the next seek is noted, and it and what follows
        // fail.
        bool stop_at_seek = false;
        std::optional<qint64> seeked;
        QByteArray block;  // what libarchive was given last
        // The file could not be read: what libarchive tells then (a damaged
        // or cut short archive) is not so (docs/milestones/M31-bug-fixes.md).
        bool read_failed = false;
    };

    static std::unique_ptr<Source> OpenFile(const QString& path, VfsError* error)
    {
        auto source = std::make_unique<Source>();
#ifdef Q_OS_WIN
        const std::optional<void*> handle = OpenSharedFile(path, error);
        if (!handle) {
            return nullptr;
        }
        source->handle_ = *handle;
        LARGE_INTEGER size{};
        source->size_ = GetFileSizeEx(source->handle_, &size) ? size.QuadPart : 0;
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
        source->size_ = source->file_.size();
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

    bool IsInMemory() const { return in_memory_; }
    qint64 GetSize() const { return in_memory_ ? memory_.size() : size_; }

    // The first size bytes (all of a shorter archive).
    QByteArray ReadStart(qsizetype size)
    {
        if (in_memory_) {
            return memory_.left(size);
        }
        QByteArray start(size, Qt::Uninitialized);
        start.truncate(std::max<qint64>(ReadAt(0, start.data(), size), 0));
        return start;
    }

    // Gives a, made by NewArchive(), the archive from its start, read
    // through cursor.
    int Open(archive* a, Cursor* cursor)
    {
        if (in_memory_) {
            return archive_read_open_memory(a, memory_.constData(), std::size_t(memory_.size()));
        }
        cursor->source = this;
        cursor->position = 0;
        cursor->read_failed = false;
        archive_read_set_read_callback(a, &Source::ReadBlock);
        archive_read_set_seek_callback(a, &Source::Seek);
        archive_read_set_skip_callback(a, &Source::Skip);
        archive_read_set_callback_data(a, cursor);
        return archive_read_open1(a);
    }

private:
    // Up to size bytes at position into data: how many there were; -1 when
    // they cannot be read.
    qint64 ReadAt(qint64 position, char* data, qint64 size)
    {
#ifdef Q_OS_WIN
        OVERLAPPED at{};
        at.Offset = DWORD(quint64(position) & 0xFFFFFFFFU);
        at.OffsetHigh = DWORD(quint64(position) >> 32);
        DWORD read = 0;
        if (!ReadFile(handle_, data, DWORD(size), &read, &at)) {
            return GetLastError() == ERROR_HANDLE_EOF ? 0 : -1;
        }
        return qint64(read);
#else
        if (!file_.seek(position)) {
            return -1;
        }
        return file_.read(data, size);
#endif
    }

    static la_ssize_t ReadBlock(archive* a, void* data, const void** buffer)
    {
        auto* cursor = static_cast<Cursor*>(data);
        if (cursor->seeked && cursor->stop_at_seek) {
            archive_set_error(a, kOtherError, "Stopped for the probe");
            return ARCHIVE_FATAL;
        }
        cursor->block.resize(kBlockSize);
        const qint64 fail_from = fail_reads_from_for_testing.load();
        const bool failing = fail_from >= 0 && cursor->position < fail_reads_to_for_testing.load();
        // A read that gets to where reads fail reads up to there.
        const qint64 size = failing && cursor->position < fail_from
                                ? std::min<qint64>(kBlockSize, fail_from - cursor->position)
                                : kBlockSize;
        const qint64 read =
            failing && cursor->position >= fail_from
                ? -1
                : cursor->source->ReadAt(cursor->position, cursor->block.data(), size);
        if (read < 0) {
            cursor->read_failed = true;
            archive_set_error(a, kOtherError, "Cannot read the file");
            return ARCHIVE_FATAL;
        }
        cursor->position += read;
        *buffer = cursor->block.constData();
        return la_ssize_t(read);
    }

    static la_int64_t Seek(archive* a, void* data, la_int64_t offset, int whence)
    {
        auto* cursor = static_cast<Cursor*>(data);
        qint64 position = offset;
        if (whence == SEEK_CUR) {
            position += cursor->position;
        } else if (whence == SEEK_END) {
            position += cursor->source->size_;
        }
        if (position < 0) {
            archive_set_error(a, kOtherError, "Cannot seek in the file");
            return ARCHIVE_FATAL;
        }
        cursor->position = position;
        // libarchive asks for the size first (SEEK_END): the seek to the data
        // is the one after.
        if (cursor->stop_at_seek && whence != SEEK_END) {
            cursor->seeked = position;
            archive_set_error(a, kOtherError, "Stopped for the probe");
            return ARCHIVE_FATAL;
        }
        return position;
    }

    static la_int64_t Skip(archive* a, void* data, la_int64_t request)
    {
        return Seek(a, data, request, SEEK_CUR) < 0 ? 0 : request;
    }

    QByteArray memory_;
    bool in_memory_ = false;
    qint64 size_ = 0;
#ifdef Q_OS_WIN
    HANDLE handle_ = INVALID_HANDLE_VALUE;
#else
    QFile file_;
#endif
};

// A pass through the archive: libarchive reading it, at cursor, the position
// of the header read last (-1 before any).
struct LibarchiveReader::Pass {
    archive* handle = nullptr;
    Source::Cursor input;
    // A compressed TAR: handle reads what feed's raw reader decompresses.
    TarFeed feed;
    int cursor = -1;
    bool read_data = false;                      // a 7z decodes its blocks on in order since
    std::chrono::steady_clock::time_point used;  // when it read last
};

std::unique_ptr<LibarchiveReader> LibarchiveReader::Open(const QFileInfo& file,
                                                         ArchiveFormat format,
                                                         const ArchiveOptions& options,
                                                         VfsError* error, const ListingTurn& turn)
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
        new LibarchiveReader(std::move(source), path, key, OptionsKey(options), format));
    // Listed before: some archives decompress all of themselves to be listed.
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    if (std::optional<ArchiveDataCache::Index> index = cache.FindIndex(key, OptionsKey(options))) {
        reader->entries_ = std::move(index->entries);
        reader->positions_ = std::move(index->positions);
        reader->name_encoding_ = index->name_encoding;
        reader->legacy_names_ = index->legacy_names;
        reader->solid_ = index->solid;
        reader->solid_known_ = index->solid_known;
        // Opened again: read where it was read, until a page is read. Not the
        // place of a head read for the double page, which would push the
        // pages near that out of the cache (M17's review).
        reader->reading_ = cache.ReadingOf(key).value_or(-1);
        return reader;
    }
    if (!reader->ReadIndex(options, error, turn)) {
        return nullptr;
    }
    cache.InsertIndex(
        key, OptionsKey(options),
        ArchiveDataCache::Index{reader->entries_, reader->positions_, reader->name_encoding_,
                                reader->legacy_names_, reader->solid_, reader->solid_known_});
    qCDebug(lcArchive).noquote() << QStringLiteral("Opened %1 (%2%3): %4 entries in %5 ms")
                                        .arg(QDir::toNativeSeparators(path), reader->GetFormat(),
                                             reader->solid_ ? QStringLiteral(", solid") : QString(),
                                             QString::number(reader->entries_.size()),
                                             QString::number(timer.elapsed()));
    return reader;
}

std::unique_ptr<LibarchiveReader> LibarchiveReader::Open(const QByteArray& bytes,
                                                         const QString& path, ArchiveFormat format,
                                                         const ArchiveOptions& options,
                                                         VfsError* error)
{
    *error = VfsError{VfsError::Kind::Other, VfsPath{path, QString()}, QString()};
    std::unique_ptr<LibarchiveReader> reader(
        new LibarchiveReader(Source::InMemory(bytes), path, QString(), QString(), format));
    if (!reader->ReadIndex(options, error)) {
        return nullptr;
    }
    reader->solid_known_ = true;  // not probed in memory: as solid
    return reader;
}

LibarchiveReader::LibarchiveReader(std::unique_ptr<Source> source, QString path, QString cache_key,
                                   QString options_key, ArchiveFormat format)
    : source_(std::move(source)),
      path_(std::move(path)),
      cache_key_(std::move(cache_key)),
      options_key_(std::move(options_key)),
      format_(format),
      passes_{std::make_unique<Pass>(), std::make_unique<Pass>()}
{
}

LibarchiveReader::~LibarchiveReader()
{
    for (const std::unique_ptr<Pass>& pass : passes_) {
        End(*pass);
    }
}

QString LibarchiveReader::GetFormat() const
{
    return ArchiveFormatName(format_);
}

VfsError::Kind LibarchiveReader::KindOfMemoryError(const QString& message)
{
    // The overlay's messages (vcpkg-ports/libarchive), and liblzma's
    // LZMA_MEMLIMIT_ERROR as libarchive words it ("Cannot allocate memory"
    // is LZMA_MEM_ERROR).
    if (message.contains(QLatin1String("larger than 256 MiB")) ||
        message.contains(QLatin1String("larger than 64 MiB")) ||
        message.contains(QLatin1String("more than 100000 entries")) ||
        message == QLatin1String("Lzma library error: Out of memory")) {
        return VfsError::Kind::TooLarge;
    }
    return VfsError::Kind::OutOfMemory;
}

bool LibarchiveReader::IsCostlyToReopen() const
{
    return solid_ && std::any_of(passes_.cbegin(), passes_.cend(), [](const auto& pass) {
               return pass->handle != nullptr && pass->read_data;
           });
}

int LibarchiveReader::GetDecompressorCount() const
{
    return int(std::count_if(passes_.cbegin(), passes_.cend(),
                             [](const auto& pass) { return pass->handle != nullptr; }));
}

void LibarchiveReader::ReleaseDecompressors()
{
    for (const std::unique_ptr<Pass>& pass : passes_) {
        End(*pass);
    }
}

void LibarchiveReader::ReleaseIdleDecompressors(std::chrono::milliseconds idle)
{
    const auto now = std::chrono::steady_clock::now();
    for (int index = 0; index < int(passes_.size()); ++index) {
        Pass& pass = *passes_[index];
        if (index != page_pass_ && pass.handle != nullptr && now - pass.used >= idle) {
            End(pass);
        }
    }
}

archive* LibarchiveReader::NewArchive() const
{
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
            archive_read_support_format_tar(a);
            SupportTarFilters(a);
            break;
        case ArchiveFormat::Zip:
        case ArchiveFormat::Unknown:
            break;
    }
    return a;
}

bool LibarchiveReader::StartPass(VfsError* error)
{
    EndPass();
    Pass& pass = Current();
    pass.feed = TarFeed{};
    // What libarchive tells, a read that failed told so.
    const auto fail = [error, &pass](archive* a) {
        error->kind = FailureOf(a, VfsError::Kind::Corrupt);
        error->detail = ErrorString(a);
        if (pass.input.read_failed) {
            SetReadFailed(error);
        }
        archive_read_free(a);
        return false;
    };
    if (format_ == ArchiveFormat::Tar && compressed_tar_.value_or(true)) {
        // Decompressed by a raw reader, read by a TAR reader through it
        // (TarFeed). Not compressed: read as it is (below), seeking past
        // the data.
        archive* outer = archive_read_new();
        archive_read_support_format_raw(outer);
        SupportTarFilters(outer);
        archive_entry* entry = nullptr;
        if (source_->Open(outer, &pass.input) != ARCHIVE_OK ||
            NextHeader(outer, &entry) < ARCHIVE_WARN) {
            return fail(outer);
        }
        compressed_tar_ = archive_filter_code(outer, 0) != ARCHIVE_FILTER_NONE;
        if (*compressed_tar_) {
            archive* inner = archive_read_new();
            archive_read_support_format_tar(inner);
            pass.feed.outer = outer;
            archive_read_set_read_callback(inner, &TarFeed::Read);
            archive_read_set_callback_data(inner, &pass.feed);
            if (archive_read_open1(inner) != ARCHIVE_OK) {
                fail(inner);
                End(pass);  // the raw reader
                return false;
            }
            pass.handle = inner;
            ++pass_count_;
            return true;
        }
        archive_read_free(outer);
    }
    archive* a = NewArchive();
    if (source_->Open(a, &pass.input) != ARCHIVE_OK) {
        return fail(a);
    }
    pass.handle = a;
    ++pass_count_;
    return true;
}

void LibarchiveReader::End(Pass& pass)
{
    if (pass.handle != nullptr) {
        archive_read_free(pass.handle);
        pass.handle = nullptr;
    }
    // After the TAR reader, which reads through it. Whether it stopped or
    // went over the budget stays, to tell why the pass ended.
    if (pass.feed.outer != nullptr) {
        archive_read_free(pass.feed.outer);
        pass.feed.outer = nullptr;
    }
    pass.cursor = -1;
    pass.read_data = false;
}

void LibarchiveReader::SetListingBudgetForTesting(qint64 bytes)
{
    listing_budget_for_testing.store(bytes);
}

void LibarchiveReader::FailReadsForTesting(qint64 from, qint64 to)
{
    fail_reads_to_for_testing.store(to);
    fail_reads_from_for_testing.store(from);
}

bool LibarchiveReader::ReadIndex(const ArchiveOptions& options, VfsError* error,
                                 const ListingTurn& turn)
{
    // Solid: 7z, and RAR 5 by its main header; a compressed TAR is one
    // stream. RAR 5 decompresses what it skips, and so does a compressed
    // TAR: their entries are read into the cache while listing instead.
    const std::optional<RarHeaderInfo> rar =
        format_ == ArchiveFormat::Rar ? SniffRarHeader(source_->ReadStart(kArchiveHeaderSize))
                                      : std::nullopt;
    // Once, here: GCC's optimizer took the header as maybe not set further
    // on (-Wmaybe-uninitialized, M19's Linux release build).
    const bool solid_rar5 = rar && rar->version == 5 && rar->solid;
    // Decompressed to be listed, in turn: a solid RAR 5, and a TAR if it is
    // compressed, which it tells only once opened (opening decompresses its
    // start already).
    const bool in_turn =
        (format_ == ArchiveFormat::Tar || solid_rar5) && turn.take && turn.give_back;
    // Asked to stop (a cover's listing, the folder left): not opened.
    const auto stopped = [&turn, error] {
        if (!turn.stop || !turn.stop()) {
            return false;
        }
        error->kind = VfsError::Kind::Other;
        error->detail = QStringLiteral("listing stopped");
        return true;
    };
    if (stopped()) {
        return false;
    }
    if (in_turn) {
        turn.take();
    }
    const auto give_back = qScopeGuard([&turn, in_turn] {
        if (in_turn) {
            turn.give_back();
        }
    });
    if (!StartPass(error)) {
        return false;
    }
    Pass& pass = Current();
    bool listing_reads = false;
    switch (format_) {
        case ArchiveFormat::SevenZip:
            // 7-Zip's default; found out when needed (ProbeSolid()).
            solid_ = true;
            solid_known_ = false;
            break;
        case ArchiveFormat::Rar:
            solid_ = solid_rar5;
            listing_reads = solid_;
            break;
        case ArchiveFormat::Tar:
            solid_ = pass.feed.outer != nullptr;
            listing_reads = solid_;
            break;
        case ArchiveFormat::Zip:
        case ArchiveFormat::Unknown:
            break;
    }
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    const qint64 testing_budget = listing_budget_for_testing.load();
    const qint64 budget =
        testing_budget > 0 ? testing_budget
                           : std::max(kMinListingBytes, kListingBytesPerByte * source_->GetSize());
    qint64 decompressed = 0;  // while listing, up to budget
    const auto over_budget = [&decompressed, budget, error] {
        if (decompressed <= budget) {
            return false;
        }
        error->kind = VfsError::Kind::TooLarge;
        error->detail = QStringLiteral("decompresses to more than %1 bytes").arg(budget);
        return true;
    };
    // A compressed TAR counts all it decompresses, and is asked to stop in
    // it (TarFeed); a solid RAR 5 its entries, below (drain).
    const bool fed = pass.feed.outer != nullptr;
    pass.feed.stop = turn.stop ? &turn.stop : nullptr;
    pass.feed.budget = budget;
    const auto unfeed = qScopeGuard([&pass] {
        pass.feed.stop = nullptr;
        pass.feed.budget = 0;
    });
    // The compressed TAR's pass ended asked to stop, or over the budget.
    const auto fed_failure = [&pass, budget, error] {
        if (pass.feed.stopped) {
            error->kind = VfsError::Kind::Other;
            error->detail = QStringLiteral("listing stopped");
            return true;
        }
        if (pass.feed.over_budget) {
            error->kind = VfsError::Kind::TooLarge;
            error->detail = QStringLiteral("decompresses to more than %1 bytes").arg(budget);
            return true;
        }
        return false;
    };
    // Not listed after all: what the listing kept is of no use.
    const auto fail = [this, &cache] {
        EndPass();
        if (!cache_key_.isEmpty()) {
            cache.Remove(cache_key_);
        }
        return false;
    };
    // The current entry, not kept, decompressed to go on: in blocks, asked to
    // stop after each, instead of in one go while libarchive skips it, which
    // cannot be stopped (docs/milestones/M31-bug-fixes.md). Damaged, it ends
    // early: the next header tells. False: stopped, or over the budget.
    const auto drain = [&] {
        QByteArray block(kBlockSize, Qt::Uninitialized);
        while (true) {
            const la_ssize_t read =
                archive_read_data(pass.handle, block.data(), static_cast<size_t>(block.size()));
            if (read <= 0) {
                return true;
            }
            decompressed += read;
            if (over_budget() || stopped()) {
                return false;
            }
        }
    };
    QList<QByteArray> legacy_names;
    QList<qsizetype> to_decode;  // the entries whose names are bytes to decode
    bool backslashes = false;    // RAR 4's: their separators are '\' as stored
    archive_entry* entry = nullptr;
    int position = -1;
    qsizetype names_size = 0;  // up to kMaxNamesSize
    while (true) {
        if (stopped()) {
            return fail();
        }
        const int result = NextHeader(pass.handle, &entry);
        if (result == ARCHIVE_EOF && pass.input.read_failed) {
            // A RAR's readers tell the end where a read failed
            // (docs/milestones/M33.5-bug-fixes.md): as below.
            SetReadFailed(error);
            return fail();
        }
        if (result == ARCHIVE_EOF) {
            break;
        }
        if (result < ARCHIVE_WARN && fed_failure()) {
            return fail();
        }
        if (result < ARCHIVE_WARN && pass.input.read_failed) {
            // Not where it ends: not listed in part, and listed again when
            // opened again.
            SetReadFailed(error);
            return fail();
        }
        if (result < ARCHIVE_WARN) {
            // Encrypted names (libarchive marks the header it could not read
            // so), or a damaged archive, which entries with only their
            // content encrypted before do not make the first.
            const bool encrypted =
                entry != nullptr && archive_entry_is_metadata_encrypted(entry) != 0;
            error->kind = encrypted ? VfsError::Kind::Encrypted
                                    : FailureOf(pass.handle, VfsError::Kind::Corrupt);
            error->detail = encrypted ? GetFormat() : ErrorString(pass.handle);
            if (listing_reads && error->kind == VfsError::Kind::Corrupt && !entries_.isEmpty()) {
                // A stream decompressed to be listed ends here, cut short or
                // damaged: what is before is listed (as below).
                qCInfo(lcArchive).noquote()
                    << QStringLiteral("%1 ends after entry %2: %3")
                           .arg(QDir::toNativeSeparators(path_), QString::number(entries_.size()),
                                error->detail);
                break;
            }
            return fail();
        }
        pass.cursor = ++position;
        // Every header: links and devices too (docs/milestones/M31-bug-fixes.md).
        if (position >= kMaxEntries) {
            error->kind = VfsError::Kind::TooLarge;
            error->detail = QStringLiteral("more than %1 entries").arg(kMaxEntries);
            return fail();
        }
        if (result == ARCHIVE_RETRY) {
            // A damaged header (a TAR's checksum): libarchive looks for the
            // next one block by block (docs/milestones/M33.5-bug-fixes.md).
            continue;
        }
        const auto type = archive_entry_filetype(entry);
        const bool folder = type == AE_IFDIR;
        if (!folder && (type != AE_IFREG || archive_entry_hardlink(entry) != nullptr)) {
            if (listing_reads && !fed && !drain()) {
                return fail();
            }
            continue;  // links and devices: no pages
        }
        ArchiveEntry item;
        const int entry_format = archive_format(pass.handle);
        const int base_format = entry_format & ARCHIVE_FORMAT_BASE_MASK;
        const bool rar4 = base_format == ARCHIVE_FORMAT_RAR;
        QString unicode;
        std::optional<QByteArray> bytes;
        if (base_format == ARCHIVE_FORMAT_TAR) {
            // Unicode as libarchive holds it, or bytes to decode.
            if (std::optional<QString> name = TarUnicodeName(entry)) {
                unicode = *name;
            } else {
                bytes = NameBytes(entry, false);
            }
        } else {
            const wchar_t* wide = archive_entry_pathname_w(entry);
            unicode = wide != nullptr ? QString::fromWCharArray(wide) : QString();
            // Bytes only where the format stores bytes: converting a Unicode
            // name to them can fail, which with errno at ENOMEM ends the
            // process (NextHeader()).
            if (!HasUnicodeNames(entry_format)) {
                bytes = NameBytes(entry, rar4);
            }
        }
        // Bytes as stored (or UTF-8), unless the name itself is Unicode
        // beyond what the bytes could be had in.
        const bool stored_bytes = bytes && std::none_of(unicode.cbegin(), unicode.cend(),
                                                        [](QChar c) { return c.unicode() > 0xFF; });
        if (stored_bytes) {
            item.raw_name = *bytes;
            if (rar4) {
                // libarchive turns RAR 4's separators ('\') into '/', and the
                // second bytes of double-byte characters with them (表 is 95 5C
                // in Shift-JIS): back as stored, to be decoded; the separators
                // '/' again after. A Windows name has no '/'.
                item.raw_name.replace('/', '\\');
                backslashes = true;
            }
            if (!FilenameDecoder::IsUtf8(item.raw_name)) {
                legacy_names.append(item.raw_name);
            }
            to_decode.append(entries_.size());
        } else if (unicode.isEmpty() && !folder) {
            // No name to be had: libarchive could not convert it (a RAR 4
            // name marked Unicode that is not UTF-8). One by its place stands
            // in, marked for the error list (M31.5, ARC-06: left out).
            item.name = QStringLiteral("\uFFFD %1").arg(entries_.size() + 1);
            item.name_unreadable = true;
            item.raw_name = item.name.toUtf8();
        } else {
            // Composed: libarchive decomposes what it converts on macOS (NFD).
            item.name = unicode.normalized(QString::NormalizationForm_C);
            item.raw_name = item.name.toUtf8();
        }
        names_size += item.raw_name.size();
        if (names_size > kMaxNamesSize) {
            error->kind = VfsError::Kind::TooLarge;
            error->detail = QStringLiteral("names of more than %1 bytes").arg(kMaxNamesSize);
            return fail();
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
            if (!fed) {
                decompressed += data.bytes.size();
                if (over_budget()) {
                    return fail();
                }
            }
            if (pass.handle == nullptr && fed_failure()) {
                return fail();
            }
            if (pass.handle == nullptr && pass.input.read_failed) {
                // Not where it ends: not listed in part (as above).
                SetReadFailed(error);
                return fail();
            }
            if (pass.handle == nullptr) {
                // The pass could not go on. Too large, or memory ran out: the
                // archive cannot be listed, and is tried again when opened
                // again (M18.5's review). libarchive tells memory running out
                // only for a RAR 5's filters; for its window, and in a
                // compressed TAR's decompressor, it tells a damaged or cut
                // short archive (docs/milestones/M18.5-memory.md, 實作時的
                // 決定 47). Otherwise the stream ends here, cut short (an
                // unfinished download) or damaged: what is before is listed,
                // as in an archive that is not solid, and this entry is
                // damaged (M17's review: the archive could not be opened).
                if (data.error && (data.error->kind == VfsError::Kind::TooLarge ||
                                   data.error->kind == VfsError::Kind::OutOfMemory)) {
                    error->kind = data.error->kind;
                    error->detail = data.error->detail;
                    return fail();
                }
                if (data.error) {
                    damaged_.insert_or_assign(position, *data.error);
                }
                qCInfo(lcArchive).noquote()
                    << QStringLiteral("%1 ends at entry %2: %3")
                           .arg(QDir::toNativeSeparators(path_), QString::number(entries_.size()),
                                data.error ? data.error->detail : QString());
                break;
            }
            if (!data.error) {
                // Reading starts at the beginning, usually: kept first. Not
                // read yet (listed for its cover, maybe): behind the archive
                // being read, whose pages stay (M17's review).
                cache.Insert(cache_key_, position, data.bytes, 0, false);
            }
            continue;
        }
        entries_.append(item);
        positions_.append(position);
        if (listing_reads && !fed && !folder && !drain()) {
            return fail();
        }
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
        // Composed, as Unicode names: archives made on macOS can store them
        // decomposed.
        item.name = decoder.Decode(item.raw_name, &item.name_complete)
                        .normalized(QString::NormalizationForm_C);
        if (backslashes) {
            item.name.replace(u'\\', u'/');
        }
    }
    if (!legacy_names.isEmpty()) {
        qCDebug(lcArchive).noquote()
            << QStringLiteral("%1 names of %2 are not UTF-8: read as %3")
                   .arg(QString::number(legacy_names.size()), QDir::toNativeSeparators(path_),
                        FilenameDecoder::DisplayNameOf(name_encoding_));
    }
    return true;
}

bool LibarchiveReader::MoveTo(int position, int reading, VfsError* error)
{
    if (!solid_known_ && position > 0) {
        ProbeSolid();
    }
    // Whether a pass gets to position going on: a 7z that is not solid,
    // once it read data, decodes every block on the way.
    const auto reaches = [this, position](const Pass& pass) {
        return pass.handle != nullptr && pass.cursor < position &&
               !(format_ == ArchiveFormat::SevenZip && !solid_ && pass.read_data &&
                 position > pass.cursor + 1);
    };
    const Pass& other = *passes_[1 - current_];
    if (reaches(other) && (!reaches(Current()) || other.cursor > Current().cursor)) {
        current_ = 1 - current_;
    } else if (!reaches(Current())) {
        current_ = 1 - current_;  // the one used least recently starts again
        if (!StartPass(error)) {
            return false;
        }
    }
    Pass& pass = Current();
    pass.used = std::chrono::steady_clock::now();
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    archive_entry* entry = nullptr;
    while (pass.cursor < position) {
        const int result = NextHeader(pass.handle, &entry);
        if (result == ARCHIVE_EOF || result < ARCHIVE_WARN) {
            error->kind = result == ARCHIVE_EOF ? VfsError::Kind::Corrupt
                                                : FailureOf(pass.handle, VfsError::Kind::Corrupt);
            error->detail = result == ARCHIVE_EOF ? QStringLiteral("the archive ends early")
                                                  : ErrorString(pass.handle);
            if (pass.input.read_failed) {
                SetReadFailed(error);  // a RAR's readers tell the end where it failed
            }
            EndPass();
            return false;
        }
        ++pass.cursor;
        if (pass.cursor == position || !Caches()) {
            continue;  // a non-solid archive skips what is in between
        }
        // Decompressed anyway on the way: kept (docs/milestones/M17-rar-7z.md,
        // solid 壓縮檔).
        const auto it = std::lower_bound(positions_.cbegin(), positions_.cend(), pass.cursor);
        if (it == positions_.cend() || *it != pass.cursor) {
            continue;  // a link: not listed
        }
        const qsizetype index = it - positions_.cbegin();
        const ArchiveEntry& item = entries_.at(index);
        if (item.folder || item.encrypted || item.size > cache.GetMaxBytes() / 4 ||
            cache.Contains(cache_key_, pass.cursor)) {
            continue;
        }
        const int at = pass.cursor;
        const VfsData data = ReadCurrent(index, item.size, -1);
        if (data.error && data.error->kind == VfsError::Kind::DataCorrupt) {
            damaged_.insert_or_assign(at, *data.error);
        }
        if (pass.handle == nullptr) {
            *error = data.error.value_or(VfsError{VfsError::Kind::Corrupt, {}, QString()});
            return false;
        }
        if (!data.error) {
            cache.Insert(cache_key_, at, data.bytes, reading);
        }
    }
    return true;
}

void LibarchiveReader::ProbeSolid()
{
    solid_known_ = true;
    if (source_->IsInMemory()) {
        return;  // taken as solid
    }
    // Solid when a block holds two files: the first two files or the last
    // two in one block. Not the first and the last: a solid 7z can have
    // several blocks (7-Zip's -mx1, a block size, files added; M17's review).
    QList<int> files;
    for (qsizetype index = 0; index < entries_.size(); ++index) {
        const ArchiveEntry& item = entries_.at(index);
        if (!item.folder && !item.encrypted && item.size > 0) {
            files.append(positions_.at(index));
        }
    }
    if (files.size() < 2) {
        return;  // one file: solid or not, the same
    }
    // Not found out (no seek seen): taken as one block, as solid, which is
    // never slow going back.
    const auto one_block = [this](int a, int b) {
        const std::optional<qint64> at_a = DataOffsetOf(a);
        const std::optional<qint64> at_b = DataOffsetOf(b);
        return !(at_a && at_b && *at_a != *at_b);
    };
    const qsizetype count = files.size();
    solid_ = one_block(files.at(0), files.at(1)) ||
             (count > 2 && one_block(files.at(count - 2), files.at(count - 1)));
    qCDebug(lcArchive).noquote() << QStringLiteral("%1 is %2solid")
                                        .arg(QDir::toNativeSeparators(path_),
                                             solid_ ? QString() : QStringLiteral("not "));
    if (!cache_key_.isEmpty()) {
        // Kept with the index: opened again, the archive is not probed again.
        ArchiveDataCache::Instance().InsertIndex(
            cache_key_, options_key_,
            ArchiveDataCache::Index{entries_, positions_, name_encoding_, legacy_names_, solid_,
                                    solid_known_});
    }
}

std::optional<qint64> LibarchiveReader::DataOffsetOf(int position)
{
    // In a pass of its own, in which nothing was read: 7z decodes nothing
    // before it seeks to the block of the entry read (libarchive's list mode).
    Source::Cursor input;
    archive* a = NewArchive();
    std::optional<qint64> offset;
    if (source_->Open(a, &input) == ARCHIVE_OK) {
        archive_entry* entry = nullptr;
        int cursor = -1;
        while (cursor < position) {
            const int result = NextHeader(a, &entry);
            if (result != ARCHIVE_OK && result != ARCHIVE_WARN) {
                break;
            }
            ++cursor;
        }
        if (cursor == position) {
            input.stop_at_seek = true;
            char byte = 0;
            archive_read_data(a, &byte, 1);  // fails at the seek, as it should
            offset = input.seeked;
        }
    }
    archive_read_free(a);
    return offset;
}

VfsData LibarchiveReader::ReadCurrent(qsizetype index, qint64 max_size, qint64 head)
{
    const ArchiveEntry& item = entries_.at(index);
    Pass& pass = Current();
    pass.read_data = true;
    QByteArray bytes;
    bytes.reserve(head >= 0 ? std::min(head, item.size) : std::min(item.size, max_size));
    QByteArray block(kBlockSize, Qt::Uninitialized);
    // One byte more than max_size: more tells that it is too large.
    const qint64 limit = head >= 0 ? head : max_size + 1;
    while (bytes.size() < limit) {
        const la_ssize_t read =
            archive_read_data(pass.handle, block.data(),
                              std::size_t(std::min<qint64>(limit - bytes.size(), kBlockSize)));
        if (read == 0) {
            break;
        }
        if (read < 0) {
            VfsError error =
                ErrorOf(item.encrypted ? VfsError::Kind::Encrypted
                                       : FailureOf(pass.handle, VfsError::Kind::DataCorrupt),
                        index);
            error.detail = ErrorString(pass.handle);
            if (pass.input.read_failed) {
                SetReadFailed(&error);  // not damaged: not kept as such
            }
            if (read == ARCHIVE_FATAL || pass.input.read_failed) {
                EndPass();  // the pass cannot go on, or read what failed
            }
            return VfsData{{}, error};
        }
        bytes.append(block.constData(), read);
    }
    if (pass.input.read_failed) {
        // A RAR 5's compressed data ends where a read failed
        // (docs/milestones/M33.5-bug-fixes.md): not damaged, tried again.
        VfsError error = ErrorOf(VfsError::Kind::Other, index);
        SetReadFailed(&error);
        EndPass();
        return VfsData{{}, error};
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
    return ReadWhole(index, max_size, false);
}

VfsData LibarchiveReader::ReadWhole(qsizetype index, qint64 max_size, bool head)
{
    const ArchiveEntry& item = entries_.at(index);
    // The declared size first: a small entry cannot claim gigabytes.
    if (item.size > max_size) {
        VfsError error = ErrorOf(VfsError::Kind::TooLarge, index);
        error.detail = QStringLiteral("%1 bytes, more than %2").arg(item.size).arg(max_size);
        return VfsData{{}, error};
    }
    const int position = positions_.at(index);
    if (!head) {
        // Just after its head (ReadHead()): what that decompressed, without
        // a pass going there again nor moving where the archive is read.
        std::optional<std::pair<int, QByteArray>> last_head = std::exchange(last_head_, {});
        if (last_head && last_head->first == position) {
            return VfsData{std::move(last_head->second), std::nullopt};
        }
    }
    // Where the archive is read, for what the cache keeps: here; for a head
    // (the double page's sizes from the first page), where the page shown is.
    if (!head) {
        reading_ = position;
    }
    const int reading = reading_ >= 0 ? reading_ : position;
    if (const auto damaged = damaged_.find(position); damaged != damaged_.end()) {
        return VfsData{{}, damaged->second};  // not decompressed from the start again
    }
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    if (Caches()) {
        if (std::optional<QByteArray> kept = cache.Find(cache_key_, position, !head)) {
            return VfsData{std::move(*kept), std::nullopt};
        }
    }
    VfsError error = ErrorOf(VfsError::Kind::Other, index);
    if (!MoveTo(position, reading, &error)) {
        error.path = VfsPath{path_, item.name};
        return VfsData{{}, error};
    }
    if (!head) {
        page_pass_ = current_;
    }
    VfsData data = ReadCurrent(index, max_size, -1);
    if (data.error && data.error->kind == VfsError::Kind::DataCorrupt) {
        damaged_.insert_or_assign(position, *data.error);
    } else if (!data.error && Caches()) {
        cache.Insert(cache_key_, position, data.bytes, reading);
    }
    return data;
}

VfsData LibarchiveReader::ReadHead(qsizetype index, qint64 size)
{
    if (std::optional<VfsError> error = CannotRead(index)) {
        return VfsData{{}, std::move(error)};
    }
    const ArchiveEntry& item = entries_.at(index);
    // In a solid archive the whole entry, kept: reading it is next when its
    // page is to be shown, and it is on the way.
    if (Caches() && item.size <= ArchiveDataCache::Instance().GetMaxBytes() / 4) {
        VfsData data = ReadWhole(index, item.size, true);
        if (!data.error) {
            // Kept here too, as the cache may not keep it (far from where it
            // is read): when the head does not tell the page's size, the
            // whole page is read next (ImageLoader; M17's review).
            last_head_ = std::make_pair(positions_.at(index), data.bytes);
            data.bytes.truncate(size);
        }
        return data;
    }
    VfsError error = ErrorOf(VfsError::Kind::Other, index);
    if (!MoveTo(positions_.at(index), reading_ >= 0 ? reading_ : positions_.at(index), &error)) {
        error.path = VfsPath{path_, item.name};
        return VfsData{{}, error};
    }
    return ReadCurrent(index, item.size, std::max<qint64>(size, 0));
}

}  // namespace tsuzuku
