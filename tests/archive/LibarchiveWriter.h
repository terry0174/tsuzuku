#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <archive.h>
#include <archive_entry.h>

#include <string>

namespace tsuzuku::test {

// An entry of an archive written by WriteLibarchive(). Every member has a
// default, so that designated initializers can leave any of them out.
struct LibarchiveEntry {
    // The name as TAR stores it, bytes in any encoding; when empty, name.
    QByteArray raw_name{};
    QString name{};  // in Unicode, as 7z stores it
    QByteArray data{};
    bool folder = false;
};

enum class LibarchiveFormat {
    SevenZip,  // solid: libarchive writes every entry into one block
    Tar,       // GNU tar: the names as they are
    TarGzip,   // the same, compressed with gzip
    TarLzma,   // the same, compressed with lzma (LZMA_Alone: no magic number)
    TarBzip2,  // the same, compressed with bzip2
    TarXz,     // the same, compressed with xz
    TarZstd,   // the same, compressed with zstd
    TarPax,    // pax: names that are not ASCII in UTF-8 (as tar.exe of Windows)
    Ustar,     // POSIX ustar: the names as they are, no pax headers
};

// An archive in memory, written by libarchive (docs/milestones/M17-rar-7z.md):
// RAR cannot be written, 7z and TAR can.
inline QByteArray WriteLibarchive(LibarchiveFormat format, const QList<LibarchiveEntry>& entries)
{
    qsizetype room = 1 << 20;
    for (const LibarchiveEntry& entry : entries) {
        room += entry.data.size() + 4096;
    }
    QByteArray buffer(room, Qt::Uninitialized);
    std::size_t used = 0;
    archive* a = archive_write_new();
    switch (format) {
        case LibarchiveFormat::SevenZip:
            archive_write_set_format_7zip(a);
            break;
        case LibarchiveFormat::Tar:
            archive_write_set_format_gnutar(a);
            break;
        case LibarchiveFormat::TarGzip:
            archive_write_set_format_gnutar(a);
            archive_write_add_filter_gzip(a);
            break;
        case LibarchiveFormat::TarLzma:
            archive_write_set_format_gnutar(a);
            archive_write_add_filter_lzma(a);
            break;
        case LibarchiveFormat::TarBzip2:
            archive_write_set_format_gnutar(a);
            archive_write_add_filter_bzip2(a);
            break;
        case LibarchiveFormat::TarXz:
            archive_write_set_format_gnutar(a);
            archive_write_add_filter_xz(a);
            break;
        case LibarchiveFormat::TarZstd:
            archive_write_set_format_gnutar(a);
            archive_write_add_filter_zstd(a);
            break;
        case LibarchiveFormat::TarPax:
            archive_write_set_format_pax_restricted(a);
            break;
        case LibarchiveFormat::Ustar:
            archive_write_set_format_ustar(a);
            break;
    }
    archive_write_open_memory(a, buffer.data(), std::size_t(buffer.size()), &used);
    for (const LibarchiveEntry& item : entries) {
        archive_entry* entry = archive_entry_new();
        if (!item.raw_name.isEmpty()) {
            archive_entry_copy_pathname(entry, item.raw_name.constData());
        } else {
            const std::wstring wide = item.name.toStdWString();
            archive_entry_copy_pathname_w(entry, wide.c_str());
        }
        archive_entry_set_filetype(entry, item.folder ? AE_IFDIR : AE_IFREG);
        archive_entry_set_perm(entry, 0644);
        archive_entry_set_size(entry, item.folder ? 0 : item.data.size());
        archive_entry_set_mtime(entry, 1'700'000'000, 0);
        archive_write_header(a, entry);
        if (!item.folder && !item.data.isEmpty()) {
            archive_write_data(a, item.data.constData(), std::size_t(item.data.size()));
        }
        archive_entry_free(entry);
    }
    archive_write_close(a);
    archive_write_free(a);
    buffer.truncate(qsizetype(used));
    return buffer;
}

// bytes compressed with gzip as one stream (libarchive's raw format): a TAR
// written by hand, as a .tar.gz.
inline QByteArray Gzip(const QByteArray& bytes)
{
    QByteArray buffer(bytes.size() + (1 << 20), Qt::Uninitialized);
    std::size_t used = 0;
    archive* a = archive_write_new();
    archive_write_set_format_raw(a);
    archive_write_add_filter_gzip(a);
    archive_write_open_memory(a, buffer.data(), std::size_t(buffer.size()), &used);
    archive_entry* entry = archive_entry_new();
    archive_entry_copy_pathname(entry, "data");
    archive_entry_set_filetype(entry, AE_IFREG);
    archive_entry_set_size(entry, bytes.size());
    archive_write_header(a, entry);
    for (qsizetype written = 0; written < bytes.size();) {
        const la_ssize_t wrote =
            archive_write_data(a, bytes.constData() + written, std::size_t(bytes.size() - written));
        if (wrote <= 0) {
            break;
        }
        written += qsizetype(wrote);
    }
    archive_entry_free(entry);
    archive_write_close(a);
    archive_write_free(a);
    buffer.truncate(qsizetype(used));
    return buffer;
}

}  // namespace tsuzuku::test
