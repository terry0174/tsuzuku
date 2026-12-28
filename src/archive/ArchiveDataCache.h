#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QString>
#include <QtGlobal>

#include <list>
#include <map>
#include <optional>
#include <utility>

#include "archive/ArchiveReader.h"

namespace tsuzuku {

// What reading archives sequentially cost, kept between reads and between
// readers (docs/milestones/M17-rar-7z.md, solid 壓縮檔): the content of the
// entries of solid archives, decompressed on the way to the one read, and
// the indexes of the archives libarchive lists by reading them through. An
// archive closed while idle (ArchiveBackend) and opened again neither lists
// nor decompresses again what is kept.
//
// The contents of all the archives share one limit, kDefaultMaxBytes. Over
// it, the contents of the other archives go first, those of the archive read
// least recently first; then those of the archive read last, the farthest
// from where it is read first. An entry larger than a quarter of the limit
// is not kept. Archives are keyed by KeyOf(): their path, size and time, so
// that a changed file is not read from the cache. Thread-safe.
class ArchiveDataCache {
public:
    static constexpr qint64 kDefaultMaxBytes = qint64(256) << 20;
    static constexpr int kMaxIndexes = 32;
    // The indexes kept, in bytes (BytesOf()): their names can be long
    // (M31.5, ARC-05).
    static constexpr qint64 kDefaultMaxIndexBytes = qint64(64) << 20;

    // What listing an archive gave: its entries and, for each, its position
    // in the archive's order (libarchive's), with the encoding of the names
    // that are not UTF-8 and whether there are any.
    struct Index {
        QList<ArchiveEntry> entries;
        QList<int> positions;
        FilenameDecoder::Encoding name_encoding = FilenameDecoder::Encoding::ShiftJis;
        bool legacy_names = false;
        bool solid = false;
        bool solid_known = true;  // false: a 7z not probed yet (LibarchiveReader)
    };

    static ArchiveDataCache& Instance();

    // The key of the archive file at path: its path, size and time.
    static QString KeyOf(const QString& path, qint64 size, qint64 modified_ms);

    // The content of the entry at position in the archive. When it is kept
    // and read_there, the archive is the one read last, read at position;
    // else where it is read stays (a page's head read for the double page's
    // sizes, away from the page shown).
    std::optional<QByteArray> Find(const QString& archive, int position, bool read_there = true);
    bool Contains(const QString& archive, int position) const;
    // Where the archive is read (Insert(), Find()), while any of it is kept:
    // for a reader opened again, which did not read it yet.
    std::optional<int> ReadingOf(const QString& archive) const;
    // Keeps bytes, the content of the entry at position, reading the archive
    // at reading: the entry read, which is position itself or further on
    // when position was on the way to it. The archive is then the one read
    // last. Not kept when larger than a quarter of the limit, or when it is
    // the farthest from reading and there is no room. Not read (decompressed
    // to list the archive, for its cover): an archive kept moves nowhere,
    // and a new one is the one read least recently, whose contents go
    // first, before those of the archive being read.
    void Insert(const QString& archive, int position, const QByteArray& bytes, int reading,
                bool read = true);
    // Drops what is kept of archive (one that could not be listed).
    void Remove(const QString& archive);
    // Drops the contents kept of the archive file at path (its absolute
    // path), whatever its size and time: one no longer being read
    // (ArchiveBackend, M18.5-02). Its index stays.
    void RemoveFile(const QString& path);

    // The index of the archive listed with options (as a string: the names
    // depend on them). The least recently used go first, past kMaxIndexes or
    // their limit in bytes (kDefaultMaxIndexBytes); one larger than a
    // quarter of it is not kept.
    std::optional<Index> FindIndex(const QString& archive, const QString& options);
    void InsertIndex(const QString& archive, const QString& options, Index index);
    // What index takes, about: its entries and their names.
    static qint64 BytesOf(const Index& index);

    qint64 GetBytes() const;
    qint64 GetMaxBytes() const;
    // Memory low (MemoryWatch; docs/milestones/M19-linux-cross-platform.md,
    // 系統記憶體不足時): the contents go, read from the archive again when
    // needed, and none is kept until it is not low; the indexes within a
    // sixteenth of their limit stay, the large ones go (M31.5, ARC-05).
    void SetLowMemory(bool low);
    // For tests: another limit (contents go as the class comment says), or
    // nothing kept.
    void SetMaxBytes(qint64 bytes);
    // For tests: another limit of the indexes' bytes.
    void SetMaxIndexBytes(qint64 bytes);
    void Clear();

private:
    ArchiveDataCache() = default;

    // The contents kept of one archive; never none.
    struct Archive {
        QString key;
        int reading = 0;                     // the position it is read at
        std::map<int, QByteArray> contents;  // by position
    };
    using ArchiveList = std::list<Archive>;

    // Drops contents, as the class comment says, until the total is at most
    // max.
    void Trim(qint64 max);
    // The limit of the indexes' bytes: lower while memory is low.
    qint64 IndexLimit() const;
    // Drops the indexes larger than a quarter of max, then the least recently
    // used until they are at most kMaxIndexes and max bytes.
    void TrimIndexes(qint64 max);

    mutable QMutex mutex_;
    qint64 max_bytes_ = kDefaultMaxBytes;
    qint64 max_index_bytes_ = kDefaultMaxIndexBytes;
    bool low_memory_ = false;
    qint64 bytes_ = 0;
    ArchiveList archives_;  // the one read last first
    QHash<QString, ArchiveList::iterator> by_key_;
    struct KeptIndex {
        QString key;
        Index index;
        qint64 bytes = 0;  // BytesOf(index)
    };
    std::list<KeptIndex> indexes_;  // the most recently used first
    qint64 index_bytes_ = 0;
};

}  // namespace tsuzuku
