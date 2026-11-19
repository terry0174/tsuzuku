#include <QDateTime>
#include <QImage>
#include <QTest>
#include <QTimeZone>

#include "image/ImageCache.h"
#include "vfs/VfsNode.h"

namespace tsuzuku {

namespace {

// A page scaled down to a 256 x 256 image: 256 KB.
constexpr qint64 kPageBytes = 256 * 256 * 4;

ImageCache::Key KeyOf(int number, qint64 size = 1000)
{
    return ImageCache::Key{VfsPath{QStringLiteral("D:/manga/%1.jpg").arg(number), QString()}, size,
                           QDateTime(QDate(2026, 11, 19), QTime(12, 0), QTimeZone::UTC)};
}

LoadedPage PageOf(int number, QSize scaled = QSize(256, 256))
{
    LoadedPage page;
    page.path = KeyOf(number).path;
    page.image = LoadedImage{};
    page.size = QSize(1600, 2400);
    page.scaled = QImage(scaled, QImage::Format_RGB32);
    page.scaled.fill(Qt::white);
    return page;
}

// Room for count pages of kPageBytes, not one more.
qint64 RoomFor(int count)
{
    return count * ImageCache::BytesOf(PageOf(0)) + kPageBytes / 2;
}

}  // namespace

class TestImageCache : public QObject {
    Q_OBJECT

private slots:
    void keyFor_node_isItsPathSizeAndDate();
    void bytesOf_page_countsItsImages();
    void insert_find_givesThePageBack();
    void insert_overTheLimit_dropsTheLeastRecentlyUsed();
    void find_pageUsedAgain_isTheMostRecentlyUsed();
    void peek_doesNotUseThePage();
    void insert_sameKey_replacesThePage();
    void find_changedFile_isNotThePageBefore();
    void setKept_pagesKept_stayPastTheLimit();
    void setKept_pageShownAloneOverTheLimit_staysUntilNotKept();
    void setMaxBytes_smaller_dropsAtOnce();
    void retain_otherKeys_areDropped();
    void clear_dropsEveryPage();
    void insert_failureOfTheFile_isKept();
    void insert_failureThatMayPass_isNotKept_data();
    void insert_failureThatMayPass_isNotKept();
};

void TestImageCache::keyFor_node_isItsPathSizeAndDate()
{
    VfsNode node;
    node.path = VfsPath{QStringLiteral("D:/manga/001.jpg"), QString()};
    node.size = 1234;
    node.modified = QDateTime(QDate(2026, 11, 19), QTime(9, 30), QTimeZone::UTC);
    const ImageCache::Key key = ImageCache::KeyFor(node);
    QCOMPARE(key.path, node.path);
    QCOMPARE(key.size, qint64(1234));
    QCOMPARE(key.modified, node.modified);
}

void TestImageCache::bytesOf_page_countsItsImages()
{
    // The scaled image, and the whole image when it is kept: a little more
    // for the rest.
    LoadedPage page = PageOf(1);
    QVERIFY(ImageCache::BytesOf(page) >= kPageBytes);
    QVERIFY(ImageCache::BytesOf(page) < kPageBytes + 4096);
    page.image->image = QImage(512, 512, QImage::Format_RGB32);
    QVERIFY(ImageCache::BytesOf(page) >= kPageBytes + 512 * 512 * 4);
}

void TestImageCache::insert_find_givesThePageBack()
{
    ImageCache cache;
    QCOMPARE(cache.GetMaxBytes(), ImageCache::kDefaultMaxBytes);
    QCOMPARE(cache.GetCount(), 0);
    QCOMPARE(cache.GetBytes(), qint64(0));
    QVERIFY(cache.Find(KeyOf(1)) == nullptr);
    cache.Insert(KeyOf(1), PageOf(1));
    const LoadedPage* page = cache.Find(KeyOf(1));
    QVERIFY(page != nullptr);
    QCOMPARE(page->path, KeyOf(1).path);
    QCOMPARE(page->scaled.size(), QSize(256, 256));
    QCOMPARE(cache.GetCount(), 1);
    QCOMPARE(cache.GetBytes(), ImageCache::BytesOf(PageOf(1)));
}

void TestImageCache::insert_overTheLimit_dropsTheLeastRecentlyUsed()
{
    // docs/milestones/M8-cache-and-timing.md, 快取的釋放.
    ImageCache cache(RoomFor(3));
    for (int number = 1; number <= 4; ++number) {
        cache.Insert(KeyOf(number), PageOf(number));
    }
    QCOMPARE(cache.GetCount(), 3);
    QVERIFY(!cache.Contains(KeyOf(1)));
    QVERIFY(cache.Contains(KeyOf(2)));
    QVERIFY(cache.Contains(KeyOf(4)));
    QVERIFY(cache.GetBytes() <= cache.GetMaxBytes());
}

void TestImageCache::find_pageUsedAgain_isTheMostRecentlyUsed()
{
    // Jumping back to a page read before makes it the most recently used.
    ImageCache cache(RoomFor(3));
    for (int number = 1; number <= 3; ++number) {
        cache.Insert(KeyOf(number), PageOf(number));
    }
    QVERIFY(cache.Find(KeyOf(1)) != nullptr);
    cache.Insert(KeyOf(4), PageOf(4));
    QVERIFY(cache.Contains(KeyOf(1)));
    QVERIFY(!cache.Contains(KeyOf(2)));
}

void TestImageCache::peek_doesNotUseThePage()
{
    ImageCache cache(RoomFor(3));
    for (int number = 1; number <= 3; ++number) {
        cache.Insert(KeyOf(number), PageOf(number));
    }
    QVERIFY(cache.Peek(KeyOf(1)) != nullptr);
    cache.Insert(KeyOf(4), PageOf(4));
    QVERIFY(!cache.Contains(KeyOf(1)));
}

void TestImageCache::insert_sameKey_replacesThePage()
{
    // Preloaded again for another size of the window.
    ImageCache cache;
    cache.Insert(KeyOf(1), PageOf(1));
    cache.Insert(KeyOf(1), PageOf(1, QSize(128, 128)));
    QCOMPARE(cache.GetCount(), 1);
    QCOMPARE(cache.Find(KeyOf(1))->scaled.size(), QSize(128, 128));
    QCOMPARE(cache.GetBytes(), ImageCache::BytesOf(PageOf(1, QSize(128, 128))));
}

void TestImageCache::find_changedFile_isNotThePageBefore()
{
    ImageCache cache;
    cache.Insert(KeyOf(1, 1000), PageOf(1));
    QVERIFY(cache.Find(KeyOf(1, 2000)) == nullptr);
}

void TestImageCache::setKept_pagesKept_stayPastTheLimit()
{
    // The page shown and the pages preloaded around it are not dropped; the
    // others go, the least recently used first.
    ImageCache cache(RoomFor(3));
    cache.Insert(KeyOf(1), PageOf(1));
    cache.Insert(KeyOf(2), PageOf(2));
    cache.SetKept({KeyOf(1), KeyOf(2)});
    cache.Insert(KeyOf(3), PageOf(3));
    cache.Insert(KeyOf(4), PageOf(4));
    QVERIFY(cache.Contains(KeyOf(1)));
    QVERIFY(cache.Contains(KeyOf(2)));
    QVERIFY(!cache.Contains(KeyOf(3)));
    QVERIFY(cache.Contains(KeyOf(4)));  // the most recent
    // Kept no longer: they go as the others do.
    cache.SetKept({KeyOf(4)});
    cache.Insert(KeyOf(5), PageOf(5));
    QVERIFY(!cache.Contains(KeyOf(1)));
    QVERIFY(cache.Contains(KeyOf(4)));
}

void TestImageCache::setKept_pageShownAloneOverTheLimit_staysUntilNotKept()
{
    // A page larger than the whole cache (a huge image at its original size)
    // stays while it is shown.
    ImageCache cache(RoomFor(1));
    cache.SetKept({KeyOf(1)});
    cache.Insert(KeyOf(1), PageOf(1, QSize(1024, 1024)));
    QVERIFY(cache.Contains(KeyOf(1)));
    QVERIFY(cache.GetBytes() > cache.GetMaxBytes());
    cache.SetKept({KeyOf(2)});
    QVERIFY(!cache.Contains(KeyOf(1)));
    QCOMPARE(cache.GetBytes(), qint64(0));
}

void TestImageCache::setMaxBytes_smaller_dropsAtOnce()
{
    // The settings changed (cache.memory_limit_mb).
    ImageCache cache(RoomFor(4));
    for (int number = 1; number <= 4; ++number) {
        cache.Insert(KeyOf(number), PageOf(number));
    }
    cache.SetMaxBytes(RoomFor(2));
    QCOMPARE(cache.GetMaxBytes(), RoomFor(2));
    QCOMPARE(cache.GetCount(), 2);
    QVERIFY(cache.Contains(KeyOf(3)));
    QVERIFY(cache.Contains(KeyOf(4)));
}

void TestImageCache::retain_otherKeys_areDropped()
{
    // The location listed again: the pages of another one, and those changed
    // or gone, go.
    ImageCache cache;
    for (int number = 1; number <= 3; ++number) {
        cache.Insert(KeyOf(number), PageOf(number));
    }
    cache.SetKept({KeyOf(1)});
    cache.Retain({KeyOf(2), KeyOf(3, 5000)});
    QCOMPARE(cache.GetCount(), 1);
    QVERIFY(cache.Contains(KeyOf(2)));
    QCOMPARE(cache.GetBytes(), ImageCache::BytesOf(PageOf(2)));
}

void TestImageCache::clear_dropsEveryPage()
{
    // Refreshing (F5).
    ImageCache cache;
    cache.Insert(KeyOf(1), PageOf(1));
    cache.Insert(KeyOf(2), PageOf(2));
    cache.SetKept({KeyOf(1)});
    cache.Clear();
    QCOMPARE(cache.GetCount(), 0);
    QCOMPARE(cache.GetBytes(), qint64(0));
    QVERIFY(cache.Find(KeyOf(1)) == nullptr);
}

void TestImageCache::insert_failureOfTheFile_isKept()
{
    // A broken file fails again however often it is read: not read again on
    // each turn.
    LoadedPage page;
    page.path = KeyOf(1).path;
    page.error = LoadError{};
    page.error->stage = LoadError::Stage::Decode;
    page.error->reason = LoadError::Reason::Corrupt;
    ImageCache cache;
    cache.Insert(KeyOf(1), page);
    QVERIFY(cache.Contains(KeyOf(1)));
}

void TestImageCache::insert_failureThatMayPass_isNotKept_data()
{
    QTest::addColumn<int>("stage");
    QTest::addColumn<int>("reason");
    QTest::newRow("not read") << static_cast<int>(LoadError::Stage::Read)
                              << static_cast<int>(LoadError::Reason::ReadFailed);
    QTest::newRow("memory ran out") << static_cast<int>(LoadError::Stage::Decode)
                                    << static_cast<int>(LoadError::Reason::OutOfMemory);
    QTest::newRow("an exception") << static_cast<int>(LoadError::Stage::Decode)
                                  << static_cast<int>(LoadError::Reason::Other);
}

void TestImageCache::insert_failureThatMayPass_isNotKept()
{
    // A file locked, a network drive gone for a moment, memory running out:
    // read again next time. What was kept for it goes too.
    QFETCH(int, stage);
    QFETCH(int, reason);
    LoadedPage page;
    page.path = KeyOf(1).path;
    page.error = LoadError{};
    page.error->stage = static_cast<LoadError::Stage>(stage);
    page.error->reason = static_cast<LoadError::Reason>(reason);
    ImageCache cache;
    cache.Insert(KeyOf(1), PageOf(1));
    cache.Insert(KeyOf(1), page);
    QVERIFY(!cache.Contains(KeyOf(1)));
    QCOMPARE(cache.GetBytes(), qint64(0));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestImageCache)
#include "test_ImageCache.moc"
