#pragma once

#include <QHash>
#include <QList>
#include <QMutex>
#include <QString>
#include <QTimer>

#include <chrono>
#include <memory>
#include <mutex>
#include <optional>

#include "archive/ArchiveReader.h"
#include "vfs/IVfsBackend.h"

namespace tsuzuku {

// Archives as folders (docs/project_plan.md, 後端與 Vfs): the paths in an archive
// become a tree of folders, so that the folders inside can be entered like
// any other (docs/milestones/M9-zip-cbz.md, 壓縮檔內的資料夾). The host of a path
// is the archive; its inner part is the path in the archive, "" for the root.
//
// The archives opened most recently stay open with their trees, so that
// turning pages and making thumbnails do not read the central directory
// each time; an archive whose size or date changed is opened again. Archives
// not used for a while are closed (by a timer of the thread that made the
// backend), so that they do not hold their drive. Thread-safe: one archive is
// read by one thread at a time, different archives at the same time.
//
// Decompressors (docs/milestones/M18.5-memory.md, 工作項目 4): only the
// archive being read (SetReading()) keeps them between reads, as a 7z's
// dictionary can be 256 MiB; the others (covers) let go of them after each
// read, and are read one at a time, whatever the number of threads, as are
// those decompressed to be listed (a solid RAR 5, a compressed TAR). What
// was decompressed (the solid archives' cache, ArchiveDataCache) is kept for
// the archive being read alone (M18.5-02): the others drop theirs once read
// or listed, and the one before when another is read.
class ArchiveBackend : public IVfsBackend {
public:
    static constexpr int kDefaultMaxOpen = 8;
    static constexpr std::chrono::milliseconds kDefaultMaxIdle{10'000};
    // For the archive being read, when opening it again costs much
    // (ArchiveReader::IsCostlyToReopen()): a page is read longer than
    // kDefaultMaxIdle.
    static constexpr std::chrono::milliseconds kDefaultReadingMaxIdle{600'000};
    // Limits of an archive's tree (docs/milestones/M22-critical-fixes.md):
    // an entry whose name is longer, or whose path has more parts, is left
    // out, and so is one needing folders beyond kMaxFoldersSize, which
    // counts the characters of the folders' paths and kFolderSize more for
    // each folder.
    static constexpr qsizetype kMaxNameLength = 4096;
    static constexpr qsizetype kMaxPathParts = 128;
    static constexpr qsizetype kFolderSize = 64;
    static constexpr qsizetype kMaxFoldersSize = 16'000'000;

    explicit ArchiveBackend(const ArchiveOptions& options = {}, int max_open = kDefaultMaxOpen,
                            std::chrono::milliseconds max_idle = kDefaultMaxIdle,
                            std::chrono::milliseconds reading_max_idle = kDefaultReadingMaxIdle);
    ~ArchiveBackend() override;
    ArchiveBackend(const ArchiveBackend&) = delete;
    ArchiveBackend& operator=(const ArchiveBackend&) = delete;

    VfsListing List(const VfsPath& container) override;
    // As List(), opening the archive asks stop between its entries when it is
    // decompressed to be listed (a compressed TAR, a solid RAR 5): a cover's
    // listing ends when its folder is left (docs/milestones/
    // M24-core-fixes.md, M21-R1). Stopped, the archive is not opened.
    VfsListing ListNames(const VfsPath& container, const StopRequested& stop) override;
    VfsData Read(const VfsPath& path, qint64 max_size) override;
    VfsData ReadHead(const VfsPath& path, qint64 size) override;

    // How names that are not UTF-8 are decoded. The open archives are closed:
    // their names, and so their paths, may change.
    void SetOptions(const ArchiveOptions& options);
    ArchiveOptions GetOptions() const;

    // What is known of the names of an archive, from when it was opened last
    // (docs/milestones/M17-rar-7z.md, 以其他編碼重新開啟).
    struct NameEncoding {
        // SetNameEncoding()'s; nothing for the options'.
        std::optional<FilenameDecoder::Encoding> chosen;
        // The one the options give, detected or the fallback: unknown until
        // opened with the options.
        std::optional<FilenameDecoder::Encoding> automatic;
        // Whether any name is not UTF-8 (ArchiveReader::HasLegacyNames()):
        // unknown until opened.
        std::optional<bool> legacy_names;
    };
    // The encoding of the names of the archive at host that are not UTF-8,
    // for this run of the program; nothing for the options'. The archive is
    // closed: its names, and so its paths, may change.
    void SetNameEncoding(const QString& host, std::optional<FilenameDecoder::Encoding> encoding);
    NameEncoding GetNameEncoding(const QString& host) const;

    // The host of the location shown: the archive being read, when it is in
    // one (a folder: none is). Only that archive keeps its decompressors
    // between reads; the one before lets go of them, now or when the read in
    // progress ends.
    void SetReading(const QString& host);
    QString GetReading() const;

    // Closes the archives not used for longer than max_idle (the timer calls
    // it); archives being read by a thread stay open. The archive being
    // read, when opening it again costs much, is closed after
    // reading_max_idle instead: a solid one read part of the way would be
    // decompressed again from its start for the next page (M17's review).
    // It lets go of the decompressor it did not use for max_idle, but the
    // one of the page read last (the double page's sizes read: 用完就放).
    void CloseIdle();
    // Closes the open archives at paths, or in folders at paths, that no
    // thread is reading, and drops what they decompressed: before a file
    // operation renames, moves or deletes them or their folders, which
    // Windows refuses while a file in a folder is open (docs/milestones/
    // M24-core-fixes.md). One being read meanwhile stays open. paths:
    // absolute, with either separator.
    void CloseUnder(const QStringList& paths);

    // While a file operation renames, moves or deletes archives or their
    // folders (docs/milestones/M25-fixes-and-release.md, M24-R5): the
    // archives at paths, or in folders at paths, cannot be opened (Busy) until
    // the hold is destroyed. Those open that no thread reads are closed at
    // once (CloseUnder()); one being opened, decompressed to be listed, is
    // asked to stop; one being read is closed when its read ends, which
    // WaitUntilClosed() waits for. The backend must outlive its holds.
    class Hold {
    public:
        ~Hold();
        Hold(const Hold&) = delete;
        Hold& operator=(const Hold&) = delete;
        // Waits until none of the archives held is open or being opened, at
        // most timeout (0: only asks): false when one still is. Any thread.
        bool WaitUntilClosed(std::chrono::milliseconds timeout) const;

    private:
        friend class ArchiveBackend;
        Hold(ArchiveBackend& backend, quint64 id, QStringList items);
        ArchiveBackend& backend_;
        const quint64 id_;
        const QStringList items_;  // clean, '/' separators
    };
    // paths: absolute, with either separator.
    std::shared_ptr<Hold> HoldOff(const QStringList& paths);
    // Whether the archive at host is held off now (HoldOff()).
    bool IsHeldOff(const QString& host) const;

    // How many archives are open, for tests.
    int GetOpenCount() const;
    // How many decompressors the open archives keep, for tests (with no
    // archive being read by a thread).
    int GetDecompressorCount() const;
    // The most reads of archives other than the one being read that kept
    // decompressors, and listings of those decompressed to be listed, at
    // once, for tests: one, as they take turns.
    int GetPeakOtherReads() const;

private:
    struct Archive;

    // The archive at host, opened or from the open ones; nothing, with the
    // reason in *error, when it cannot be read, or opening it was stopped.
    std::shared_ptr<Archive> Get(const QString& host, VfsError* error,
                                 const StopRequested& stop = {});
    // List() and ListNames().
    VfsListing ListIn(const VfsPath& container, const StopRequested& stop);

    // Read() (size: the most it may have), or ReadHead() (size: how much of
    // its start) when head.
    VfsData ReadEntry(const VfsPath& path, qint64 size, bool head);
    // The options for the archive at host: SetNameEncoding()'s encoding, or
    // options_. The mutex is held.
    ArchiveOptions OptionsFor(const QString& host) const;
    // Whether host is the archive being read.
    bool IsReading(const QString& host) const;
    // Whether host is held off (HoldOff()). The mutex is held.
    bool IsHeldOffLocked(const QString& host) const;
    // Whether an archive at items, or in folders at items, is open or being
    // opened, or out of the open ones and read still.
    bool IsAnyOpenAt(const QStringList& items) const;
    // archives taken out of open_, perhaps read still (retired_). The mutex
    // is held.
    void RetireLocked(const QList<std::shared_ptr<Archive>>& archives);
    // A hold destroyed.
    void EndHold(quint64 id);
    // The turn of the archives other than the one being read (others_), to
    // read one or to list one decompressed to be listed, counted.
    void TakeTurn();
    void GiveBackTurn();

    ArchiveOptions options_;
    quint64 options_generation_ = 0;  // counts SetOptions()
    const int max_open_;
    const std::chrono::milliseconds max_idle_;
    const std::chrono::milliseconds reading_max_idle_;
    // Guards options_, options_generation_, names_, open_, reading_, the
    // counts of other reads, the archives' last use, holds_ and opening_.
    mutable QMutex mutex_;
    QHash<QString, NameEncoding> names_;    // by host
    QList<std::shared_ptr<Archive>> open_;  // the most recently used first
    QString reading_;                       // SetReading()'s
    QHash<quint64, QStringList> holds_;     // HoldOff()'s items, by the hold's id
    quint64 last_hold_ = 0;
    QHash<QString, int> opening_;  // the hosts being opened (Get()), by how many threads
    // Taken out of open_ (or never in it) while another thread may still
    // read them: a hold waits for them too (IsAnyOpenAt(); M31.5, VFS-05).
    mutable QList<std::weak_ptr<Archive>> retired_;
    // Taken by the reads of archives other than the one being read that keep
    // decompressors, and by their listings that decompress: one at a time.
    // Before an archive's reading mutex.
    std::mutex others_;
    int other_reads_ = 0;
    int peak_other_reads_ = 0;
    QTimer idle_timer_;
};

}  // namespace tsuzuku
