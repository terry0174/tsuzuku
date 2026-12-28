#include <QTest>

#include "archive/ArchiveDataCache.h"

namespace tsuzuku {

namespace {

constexpr qint64 kPage = 100;  // bytes; the tests' limit holds 4 pages

QByteArray Page(int position)
{
    return QByteArray(kPage, char('a' + position));
}

// An index of one entry, named with count characters.
ArchiveDataCache::Index IndexNamed(int count)
{
    ArchiveDataCache::Index index;
    ArchiveEntry entry;
    entry.name = QString(count, u'a');
    entry.raw_name = entry.name.toUtf8();
    index.entries.append(entry);
    index.positions.append(0);
    return index;
}

// The positions of archive kept, of those from 0 to 9.
QList<int> Kept(const QString& archive)
{
    QList<int> kept;
    for (int position = 0; position < 10; ++position) {
        if (ArchiveDataCache::Instance().Contains(archive, position)) {
            kept.append(position);
        }
    }
    return kept;
}

}  // namespace

// The contents of solid archives and the indexes of archives, kept between
// readers (docs/milestones/M17-rar-7z.md, solid 壓縮檔).
class TestArchiveDataCache : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void find_kept_givesTheContent();
    void find_otherArchiveOrPosition_isNothing();
    void insert_largerThanAQuarter_isNotKept();
    void insert_samePosition_replaces();
    void insert_overTheLimit_dropsTheFarthestFromWhereItIsRead();
    void insert_readElsewhere_dropsTheFarthestFromThere();
    void insert_theFarthestItself_isNotKept();
    void find_kept_isWhereTheArchiveIsRead();
    void find_notReadThere_staysWhereItIsRead();
    void readingOf_kept_isWhereTheArchiveIsRead();
    void insert_overTheLimit_dropsOtherArchivesFirst();
    void insert_notRead_goesBeforeTheArchiveRead();
    void remove_archive_dropsItsContents();
    void removeFile_pathWithPercentSigns_dropsItsContents();
    void find_otherArchive_isTheArchiveReadLast();
    void keyOf_otherSizeOrTime_isAnotherArchive();
    void findIndex_sameOptions_givesTheIndex();
    void insertIndex_overTheLimit_dropsTheLeastRecentlyUsed();
    void insertIndex_overTheBytes_dropsTheLeastRecentlyUsed();
    void insertIndex_largerThanAQuarter_isNotKept();
    void clear_kept_dropsEverything();
    void setLowMemory_low_dropsTheContentsNotTheIndexes();
    void setLowMemory_low_dropsTheLargeIndexes();
    void insert_lowMemory_keepsNothingUntilItIsNot();
};

void TestArchiveDataCache::init()
{
    ArchiveDataCache::Instance().Clear();
    ArchiveDataCache::Instance().SetMaxBytes(4 * kPage);
}

void TestArchiveDataCache::cleanup()
{
    ArchiveDataCache::Instance().SetLowMemory(false);
    ArchiveDataCache::Instance().Clear();
    ArchiveDataCache::Instance().SetMaxBytes(ArchiveDataCache::kDefaultMaxBytes);
    ArchiveDataCache::Instance().SetMaxIndexBytes(ArchiveDataCache::kDefaultMaxIndexBytes);
}

void TestArchiveDataCache::find_kept_givesTheContent()
{
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    cache.Insert(QStringLiteral("a"), 3, Page(3), 3);
    QCOMPARE(cache.Find(QStringLiteral("a"), 3).value_or(QByteArray()), Page(3));
    QVERIFY(cache.Contains(QStringLiteral("a"), 3));
    QCOMPARE(cache.GetBytes(), kPage);
}

void TestArchiveDataCache::find_otherArchiveOrPosition_isNothing()
{
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    cache.Insert(QStringLiteral("a"), 3, Page(3), 3);
    QVERIFY(!cache.Find(QStringLiteral("a"), 4));
    QVERIFY(!cache.Find(QStringLiteral("b"), 3));
    QVERIFY(!cache.Contains(QStringLiteral("b"), 3));
}

void TestArchiveDataCache::insert_largerThanAQuarter_isNotKept()
{
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    cache.Insert(QStringLiteral("a"), 0, QByteArray(kPage + 1, 'x'), 0);
    cache.Insert(QStringLiteral("a"), 1, QByteArray(kPage, 'x'), 1);  // a quarter: kept
    QCOMPARE(Kept(QStringLiteral("a")), (QList<int>{1}));
    QCOMPARE(cache.GetBytes(), kPage);
}

void TestArchiveDataCache::insert_samePosition_replaces()
{
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    cache.Insert(QStringLiteral("a"), 0, QByteArray("old"), 0);
    cache.Insert(QStringLiteral("a"), 0, QByteArray("newer"), 0);
    QCOMPARE(cache.Find(QStringLiteral("a"), 0).value_or(QByteArray()), QByteArray("newer"));
    QCOMPARE(cache.GetBytes(), 5);
}

void TestArchiveDataCache::insert_overTheLimit_dropsTheFarthestFromWhereItIsRead()
{
    // Reading the last page decompresses those before it: those just before
    // it stay.
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    for (int position = 0; position < 10; ++position) {
        cache.Insert(QStringLiteral("a"), position, Page(position), 9);
    }
    QCOMPARE(Kept(QStringLiteral("a")), (QList<int>{6, 7, 8, 9}));
    QCOMPARE(cache.GetBytes(), 4 * kPage);
}

void TestArchiveDataCache::insert_readElsewhere_dropsTheFarthestFromThere()
{
    // Going back to the first page: the last goes, not those read least
    // recently.
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    for (int position = 6; position < 10; ++position) {
        cache.Insert(QStringLiteral("a"), position, Page(position), 9);
    }
    cache.Insert(QStringLiteral("a"), 0, Page(0), 0);
    QCOMPARE(Kept(QStringLiteral("a")), (QList<int>{0, 6, 7, 8}));
}

void TestArchiveDataCache::insert_theFarthestItself_isNotKept()
{
    // On the way to the last page again: an early page would push out those
    // nearer to it.
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    for (int position = 6; position < 10; ++position) {
        cache.Insert(QStringLiteral("a"), position, Page(position), 9);
    }
    cache.Insert(QStringLiteral("a"), 2, Page(2), 9);
    QCOMPARE(Kept(QStringLiteral("a")), (QList<int>{6, 7, 8, 9}));
}

void TestArchiveDataCache::find_kept_isWhereTheArchiveIsRead()
{
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    for (int position = 6; position < 10; ++position) {
        cache.Insert(QStringLiteral("a"), position, Page(position), 9);
    }
    QVERIFY(cache.Find(QStringLiteral("a"), 6));
    cache.SetMaxBytes(3 * kPage);  // one page goes: the farthest from 6
    QCOMPARE(Kept(QStringLiteral("a")), (QList<int>{6, 7, 8}));
}

void TestArchiveDataCache::find_notReadThere_staysWhereItIsRead()
{
    // A page's head read for the double page's sizes, away from the page
    // shown: what is near the page shown stays.
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    for (int position = 6; position < 10; ++position) {
        cache.Insert(QStringLiteral("a"), position, Page(position), 9);
    }
    QCOMPARE(cache.Find(QStringLiteral("a"), 6, false).value_or(QByteArray()), Page(6));
    cache.SetMaxBytes(3 * kPage);  // one page goes: the farthest from 9
    QCOMPARE(Kept(QStringLiteral("a")), (QList<int>{7, 8, 9}));
}

void TestArchiveDataCache::readingOf_kept_isWhereTheArchiveIsRead()
{
    // For a reader opened again (LibarchiveReader), which read nothing yet.
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    QCOMPARE(cache.ReadingOf(QStringLiteral("a")), std::nullopt);
    cache.Insert(QStringLiteral("a"), 5, Page(5), 6);
    QCOMPARE(cache.ReadingOf(QStringLiteral("a")), std::optional<int>(6));
    QVERIFY(cache.Find(QStringLiteral("a"), 5));
    QCOMPARE(cache.ReadingOf(QStringLiteral("a")), std::optional<int>(5));
    cache.Clear();
    QCOMPARE(cache.ReadingOf(QStringLiteral("a")), std::nullopt);
}

void TestArchiveDataCache::insert_overTheLimit_dropsOtherArchivesFirst()
{
    // The other archives go first, the one read least recently first: an
    // archive closed for the next keeps nothing of its far pages over the
    // pages of the next.
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    cache.Insert(QStringLiteral("a"), 0, Page(0), 0);
    cache.Insert(QStringLiteral("b"), 0, Page(0), 0);
    cache.Insert(QStringLiteral("c"), 0, Page(0), 0);
    cache.Insert(QStringLiteral("c"), 1, Page(1), 0);
    cache.Insert(QStringLiteral("c"), 9, Page(9), 0);  // the farthest of c: kept still
    QCOMPARE(Kept(QStringLiteral("a")), QList<int>());
    QCOMPARE(Kept(QStringLiteral("b")), (QList<int>{0}));
    QCOMPARE(Kept(QStringLiteral("c")), (QList<int>{0, 1, 9}));
    cache.Insert(QStringLiteral("c"), 2, Page(2), 2);
    QCOMPARE(Kept(QStringLiteral("b")), QList<int>());
    QCOMPARE(Kept(QStringLiteral("c")), (QList<int>{0, 1, 2, 9}));
    cache.Insert(QStringLiteral("c"), 3, Page(3), 3);  // its own now: 9, the farthest from 3
    QCOMPARE(Kept(QStringLiteral("c")), (QList<int>{0, 1, 2, 3}));
}

void TestArchiveDataCache::insert_notRead_goesBeforeTheArchiveRead()
{
    // Decompressed to list an archive (for its cover): its contents go
    // first, the archive being read keeps its pages (M17's review).
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    for (int position = 3; position < 7; ++position) {
        cache.Insert(QStringLiteral("read"), position, Page(position), 6);
    }
    cache.Insert(QStringLiteral("listed"), 0, Page(0), 0, false);
    QCOMPARE(Kept(QStringLiteral("read")), (QList<int>{3, 4, 5, 6}));
    QCOMPARE(Kept(QStringLiteral("listed")), QList<int>());
    // Kept already: it moves nowhere, nor where it is read.
    cache.SetMaxBytes(6 * kPage);
    cache.Insert(QStringLiteral("listed"), 0, Page(0), 0, false);
    cache.Insert(QStringLiteral("listed"), 9, Page(9), 9, false);
    QCOMPARE(cache.ReadingOf(QStringLiteral("listed")), std::optional<int>(0));
    cache.Insert(QStringLiteral("listed"), 8, Page(8), 8, false);  // over: the listed go
    QCOMPARE(Kept(QStringLiteral("read")), (QList<int>{3, 4, 5, 6}));
    QCOMPARE(Kept(QStringLiteral("listed")), (QList<int>{0, 8}));
}

void TestArchiveDataCache::remove_archive_dropsItsContents()
{
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    cache.Insert(QStringLiteral("a"), 0, Page(0), 0);
    cache.Insert(QStringLiteral("b"), 0, Page(0), 0);
    cache.Insert(QStringLiteral("b"), 1, Page(1), 0);
    cache.Remove(QStringLiteral("b"));
    QCOMPARE(Kept(QStringLiteral("b")), QList<int>());
    QCOMPARE(cache.GetBytes(), kPage);
    QCOMPARE(Kept(QStringLiteral("a")), (QList<int>{0}));
    cache.Remove(QStringLiteral("c"));  // nothing of it: nothing happens
    QCOMPARE(cache.GetBytes(), kPage);
}

void TestArchiveDataCache::removeFile_pathWithPercentSigns_dropsItsContents()
{
    // KeyOf() starts with the path as it is, % signs and all, which
    // RemoveFile() looks for (docs/milestones/M24-core-fixes.md).
    const QString path = QStringLiteral("C:/漫畫/a%2Cb%1.7z");
    const QString key = ArchiveDataCache::KeyOf(path, 10, 20);
    QVERIFY2(key.startsWith(path + u'|'), qPrintable(key));
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    cache.Insert(key, 0, Page(0), 0);
    cache.RemoveFile(path);
    QCOMPARE(Kept(key), QList<int>());
    QCOMPARE(cache.GetBytes(), qint64(0));
}

void TestArchiveDataCache::find_otherArchive_isTheArchiveReadLast()
{
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    cache.Insert(QStringLiteral("a"), 0, Page(0), 0);
    cache.Insert(QStringLiteral("a"), 1, Page(1), 0);
    cache.Insert(QStringLiteral("b"), 0, Page(0), 0);
    cache.Insert(QStringLiteral("b"), 1, Page(1), 0);
    QVERIFY(cache.Find(QStringLiteral("a"), 0));  // read again: b is now read least recently
    cache.Insert(QStringLiteral("a"), 2, Page(2), 2);
    QCOMPARE(Kept(QStringLiteral("a")), (QList<int>{0, 1, 2}));
    QCOMPARE(Kept(QStringLiteral("b")), (QList<int>{0}));
}

void TestArchiveDataCache::keyOf_otherSizeOrTime_isAnotherArchive()
{
    const QString path = QStringLiteral("C:/漫畫/第01卷.7z");
    QCOMPARE(ArchiveDataCache::KeyOf(path, 10, 20), ArchiveDataCache::KeyOf(path, 10, 20));
    QVERIFY(ArchiveDataCache::KeyOf(path, 10, 20) != ArchiveDataCache::KeyOf(path, 11, 20));
    QVERIFY(ArchiveDataCache::KeyOf(path, 10, 20) != ArchiveDataCache::KeyOf(path, 10, 21));
    QVERIFY(ArchiveDataCache::KeyOf(path, 10, 20) !=
            ArchiveDataCache::KeyOf(QStringLiteral("C:/漫畫/第02卷.7z"), 10, 20));
}

void TestArchiveDataCache::findIndex_sameOptions_givesTheIndex()
{
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    ArchiveEntry entry;
    entry.name = QStringLiteral("001.jpg");
    ArchiveDataCache::Index index;
    index.entries.append(entry);
    index.positions.append(0);
    index.solid = true;
    cache.InsertIndex(QStringLiteral("a"), QStringLiteral("1/Shift-JIS"), index);
    const std::optional<ArchiveDataCache::Index> found =
        cache.FindIndex(QStringLiteral("a"), QStringLiteral("1/Shift-JIS"));
    QVERIFY(found);
    QCOMPARE(found->entries.size(), 1);
    QCOMPARE(found->entries[0].name, QStringLiteral("001.jpg"));
    QCOMPARE(found->positions, (QList<int>{0}));
    QVERIFY(found->solid);
    // The names depend on the options: listed again with others.
    QVERIFY(!cache.FindIndex(QStringLiteral("a"), QStringLiteral("0/Big5")));
    QVERIFY(!cache.FindIndex(QStringLiteral("b"), QStringLiteral("1/Shift-JIS")));
}

void TestArchiveDataCache::insertIndex_overTheLimit_dropsTheLeastRecentlyUsed()
{
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    const auto name = [](int number) {
        return QStringLiteral("a%1").arg(number);
    };
    for (int number = 0; number < ArchiveDataCache::kMaxIndexes; ++number) {
        cache.InsertIndex(name(number), QString(), ArchiveDataCache::Index{});
    }
    QVERIFY(cache.FindIndex(name(0), QString()));  // used again
    cache.InsertIndex(name(ArchiveDataCache::kMaxIndexes), QString(), ArchiveDataCache::Index{});
    QVERIFY(cache.FindIndex(name(0), QString()));
    QVERIFY(!cache.FindIndex(name(1), QString()));
    QVERIFY(cache.FindIndex(name(ArchiveDataCache::kMaxIndexes), QString()));
}

void TestArchiveDataCache::insertIndex_overTheBytes_dropsTheLeastRecentlyUsed()
{
    // Counted by their size too, as the contents are (M31.5, ARC-05: 32 with
    // long names could keep gigabytes): over the limit, the least recently
    // used go.
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    const ArchiveDataCache::Index index = IndexNamed(1000);
    cache.SetMaxIndexBytes(4 * ArchiveDataCache::BytesOf(index));
    for (int number = 0; number < 4; ++number) {
        cache.InsertIndex(QStringLiteral("a%1").arg(number), QString(), index);
    }
    QVERIFY(cache.FindIndex(QStringLiteral("a0"), QString()));  // used again
    cache.InsertIndex(QStringLiteral("a4"), QString(), index);
    QVERIFY(cache.FindIndex(QStringLiteral("a0"), QString()));
    QVERIFY(!cache.FindIndex(QStringLiteral("a1"), QString()));
    QVERIFY(cache.FindIndex(QStringLiteral("a2"), QString()));
    QVERIFY(cache.FindIndex(QStringLiteral("a4"), QString()));
}

void TestArchiveDataCache::insertIndex_largerThanAQuarter_isNotKept()
{
    // As a content larger than a quarter of the limit.
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    const ArchiveDataCache::Index index = IndexNamed(1000);
    cache.SetMaxIndexBytes(4 * ArchiveDataCache::BytesOf(index) - 1);
    cache.InsertIndex(QStringLiteral("a"), QString(), index);
    QVERIFY(!cache.FindIndex(QStringLiteral("a"), QString()));
    cache.InsertIndex(QStringLiteral("b"), QString(), ArchiveDataCache::Index{});
    QVERIFY(cache.FindIndex(QStringLiteral("b"), QString()));
}

void TestArchiveDataCache::clear_kept_dropsEverything()
{
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    cache.Insert(QStringLiteral("a"), 0, Page(0), 0);
    cache.InsertIndex(QStringLiteral("a"), QString(), ArchiveDataCache::Index{});
    cache.Clear();
    QCOMPARE(cache.GetBytes(), 0);
    QVERIFY(!cache.Find(QStringLiteral("a"), 0));
    QVERIFY(!cache.FindIndex(QStringLiteral("a"), QString()));
}

void TestArchiveDataCache::setLowMemory_low_dropsTheContentsNotTheIndexes()
{
    // The system low on memory (MemoryWatch; docs/milestones/
    // M19-linux-cross-platform.md, 系統記憶體不足時): the contents go, read
    // from the archive again when needed; the indexes, small, stay.
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    cache.Insert(QStringLiteral("a"), 0, Page(0), 0);
    cache.Insert(QStringLiteral("a"), 1, Page(1), 1);
    cache.InsertIndex(QStringLiteral("a"), QString(), ArchiveDataCache::Index{});
    cache.SetLowMemory(true);
    QCOMPARE(cache.GetBytes(), 0);
    QVERIFY(!cache.Contains(QStringLiteral("a"), 0));
    QVERIFY(!cache.Contains(QStringLiteral("a"), 1));
    QVERIFY(cache.FindIndex(QStringLiteral("a"), QString()));
}

void TestArchiveDataCache::setLowMemory_low_dropsTheLargeIndexes()
{
    // Memory low: the large indexes go too, and none is kept until it is not
    // (M31.5, ARC-05); the small ones stay.
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    const ArchiveDataCache::Index large = IndexNamed(2000);
    cache.SetMaxIndexBytes(8 * ArchiveDataCache::BytesOf(large));
    cache.InsertIndex(QStringLiteral("large"), QString(), large);
    cache.InsertIndex(QStringLiteral("small"), QString(), ArchiveDataCache::Index{});
    cache.SetLowMemory(true);
    QVERIFY(!cache.FindIndex(QStringLiteral("large"), QString()));
    QVERIFY(cache.FindIndex(QStringLiteral("small"), QString()));
    cache.InsertIndex(QStringLiteral("large"), QString(), large);
    QVERIFY(!cache.FindIndex(QStringLiteral("large"), QString()));
    cache.SetLowMemory(false);
    cache.InsertIndex(QStringLiteral("large"), QString(), large);
    QVERIFY(cache.FindIndex(QStringLiteral("large"), QString()));
}

void TestArchiveDataCache::insert_lowMemory_keepsNothingUntilItIsNot()
{
    ArchiveDataCache& cache = ArchiveDataCache::Instance();
    cache.SetLowMemory(true);
    cache.Insert(QStringLiteral("a"), 0, Page(0), 0);
    QVERIFY(!cache.Contains(QStringLiteral("a"), 0));
    cache.SetLowMemory(false);
    cache.Insert(QStringLiteral("a"), 0, Page(0), 0);
    QVERIFY(cache.Contains(QStringLiteral("a"), 0));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestArchiveDataCache)
#include "test_ArchiveDataCache.moc"
