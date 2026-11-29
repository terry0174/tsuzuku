#include <QDateTime>
#include <QImage>
#include <QTest>
#include <QThread>
#include <QTimeZone>

#include <atomic>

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

// A page whose pixels tell the thread they are freed on (g_freed_on): its
// scaled image's buffer, which the cache holds alone.
std::atomic<bool> g_freed{false};
std::atomic<Qt::HANDLE> g_freed_on{nullptr};

LoadedPage PageFreedOnSomeThread(int number)
{
    g_freed = false;
    g_freed_on = nullptr;
    constexpr int kSide = 64;
    auto* bytes = new uchar[kSide * kSide * 4]();
    LoadedPage page = PageOf(number);
    page.scaled = QImage(
        bytes, kSide, kSide, kSide * 4, QImage::Format_RGB32,
        [](void* info) {
            delete[] static_cast<uchar*>(info);
            g_freed_on = QThread::currentThreadId();
            g_freed = true;
        },
        bytes);
    return page;
}

// Room for count pages of kPageBytes, not one more.
qint64 RoomFor(int count)
{
    return count * ImageCache::BytesOf(PageOf(0)) + kPageBytes / 2;
}

// The frames of an animation, count of them, each as large as a page.
KeptFrames FramesOf(int count)
{
    KeptFrames frames;
    frames.target.size = QSize(256, 256);
    frames.frame_count = count;
    frames.complete = true;
    for (int i = 0; i < count; ++i) {
        QImage image(256, 256, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::black);
        frames.frames.append(PreparedFrame{image, 100});
    }
    return frames;
}

}  // namespace

class TestImageCache : public QObject {
    Q_OBJECT

private slots:
    void keyFor_node_isItsPathSizeAndDate();
    void bytesOf_page_countsItsImages();
    void bytesOf_animation_countsItsFile();
    void estimateOf_animation_leavesItsFileOut();
    void insert_find_givesThePageBack();
    void insert_overTheLimit_dropsTheLeastRecentlyUsed();
    void find_pageUsedAgain_isTheMostRecentlyUsed();
    void peek_doesNotUseThePage();
    void insert_sameKey_replacesThePage();
    void find_changedFile_isNotThePageBefore();
    void setKept_pagesKept_stayPastTheLimit();
    void setKept_pageShownAloneOverTheLimit_staysUntilNotKept();
    void setKept_preloadedPastTheLimit_theFarthestGoFirst();
    void setKept_pageShownPastTheLimit_thePreloadedGo();
    void setShownBytes_pagesShownHoldMore_otherPagesMakeRoom();
    void setMaxBytes_smaller_dropsAtOnce();
    void retain_otherKeys_areDropped();
    void retain_pagesLetGo_areFreedOnAnotherThread();
    void clear_dropsEveryPage();
    void clear_pagesLetGo_areFreedOnAnotherThread();
    void insert_failureOfTheFile_isKept();
    void insert_failureThatMayPass_isNotKept_data();
    void insert_failureThatMayPass_isNotKept();
    void setFrames_pageInTheCache_countsTheirBytes();
    void setFrames_pageNotInTheCache_isIgnored();
    void takeFrames_givesThemBackAndFreesTheirBytes();
    void insert_samePageAgain_dropsItsFrames();
    void trim_pastTheLimit_dropsFramesBeforePages();
    void trim_framesOfAPageKept_goBeforeOtherPages();
    void setReserved_animationPlaying_countsWithThePages();
    void getKeptBytes_pagesKept_countsThemWithoutFrames();
    void setLowMemory_low_onlyThePagesKeptStay();
    void insert_lowMemory_keepsOnlyPagesKept();
    void setLowMemory_lowNoLonger_keepsPagesAgain();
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

void TestImageCache::bytesOf_animation_countsItsFile()
{
    // An animation keeps its file to be played from (docs/milestones/
    // M17-rar-7z.md, M12-R5): it takes room too.
    LoadedPage page = PageOf(1);
    const qint64 without = ImageCache::BytesOf(page);
    page.image->file = QByteArray(100'000, 'x');
    QCOMPARE(ImageCache::BytesOf(page), without + 100'000);
}

void TestImageCache::estimateOf_animation_leavesItsFileOut()
{
    // Another page of the book is taken to be as large as this one, but
    // not with this one's file (M17's review: a large animation's file cut
    // the preloading).
    LoadedPage page = PageOf(1);
    QCOMPARE(ImageCache::EstimateOf(page), ImageCache::BytesOf(page));
    page.image->file = QByteArray(100'000, 'x');
    QCOMPARE(ImageCache::EstimateOf(page), ImageCache::BytesOf(page) - 100'000);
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

void TestImageCache::setKept_preloadedPastTheLimit_theFarthestGoFirst()
{
    // docs/milestones/M18.5-memory.md, 工作項目 5: only the pages shown stay
    // past the limit. The pages preloaded stay before the others, but within
    // it: the farthest go first, fewer preloaded.
    ImageCache cache(RoomFor(3));
    cache.SetKept({KeyOf(1)}, {KeyOf(2), KeyOf(3), KeyOf(4)});
    for (const int number : {1, 2, 3, 4}) {
        cache.Insert(KeyOf(number), PageOf(number));
    }
    QVERIFY(cache.Contains(KeyOf(1)));
    QVERIFY(cache.Contains(KeyOf(2)));
    QVERIFY(cache.Contains(KeyOf(3)));
    QVERIFY(!cache.Contains(KeyOf(4)));  // the farthest
    QVERIFY(cache.GetBytes() <= cache.GetMaxBytes());
    QCOMPARE(cache.GetKeptMissing(), 0);  // not awaited any more
    // The other pages go before them.
    cache.Insert(KeyOf(5), PageOf(5));
    QVERIFY(!cache.Contains(KeyOf(5)));
    QVERIFY(cache.Contains(KeyOf(3)));
}

void TestImageCache::setKept_pageShownPastTheLimit_thePreloadedGo()
{
    // A page shown larger than the whole cache (a huge image at 100%): none
    // preloaded stays beside it (M18.5: they stayed, up to 620 MB in 256).
    ImageCache cache(RoomFor(2));
    cache.SetKept({KeyOf(1)}, {KeyOf(2)});
    cache.Insert(KeyOf(2), PageOf(2));
    cache.Insert(KeyOf(1), PageOf(1, QSize(1024, 1024)));
    QVERIFY(cache.Contains(KeyOf(1)));
    QVERIFY(!cache.Contains(KeyOf(2)));
    QCOMPARE(cache.GetKeptMissing(), 0);
}

void TestImageCache::setShownBytes_pagesShownHoldMore_otherPagesMakeRoom()
{
    // What the pages shown hold besides what is kept for them (the whole
    // image of a page kept scaled down, read again to show it at 100%)
    // counts with the pages, never dropped: the others make room for it.
    const qint64 page = ImageCache::BytesOf(PageOf(0));
    ImageCache cache(RoomFor(3));
    for (const int number : {1, 2, 3}) {
        cache.Insert(KeyOf(number), PageOf(number));
    }
    cache.SetKept({KeyOf(3)});
    cache.SetShownBytes(page);
    QCOMPARE(cache.GetShownBytes(), page);
    QVERIFY(!cache.Contains(KeyOf(1)));  // the least recently used
    QVERIFY(cache.Contains(KeyOf(2)));
    QCOMPARE(cache.GetBytes(), 3 * page);
    cache.SetShownBytes(0);
    QCOMPARE(cache.GetBytes(), 2 * page);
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

void TestImageCache::retain_pagesLetGo_areFreedOnAnotherThread()
{
    // Another book listed: the pages of the one before go at once from the
    // cache and its count, but freeing them, about 25 ms for a full cache of
    // 256 MB, is not done on this thread, which the interface would wait for
    // (M18.5-R3, measured in M19.5).
    ImageCache cache;
    cache.Insert(KeyOf(1), PageFreedOnSomeThread(1));
    cache.Insert(KeyOf(2), PageOf(2));
    cache.Retain({KeyOf(2)});
    QCOMPARE(cache.GetCount(), 1);
    QCOMPARE(cache.GetBytes(), ImageCache::BytesOf(PageOf(2)));
    QTRY_VERIFY(g_freed.load());
    QVERIFY(g_freed_on.load() != QThread::currentThreadId());
    // Counted as being freed until it is (for the memory check).
    QTRY_COMPARE(cache.GetFreeingBytes(), qint64(0));
}

void TestImageCache::clear_pagesLetGo_areFreedOnAnotherThread()
{
    // Refreshing: the same.
    ImageCache cache;
    cache.Insert(KeyOf(1), PageFreedOnSomeThread(1));
    cache.Clear();
    QCOMPARE(cache.GetCount(), 0);
    QCOMPARE(cache.GetBytes(), qint64(0));
    QTRY_VERIFY(g_freed.load());
    QVERIFY(g_freed_on.load() != QThread::currentThreadId());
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

void TestImageCache::setFrames_pageInTheCache_countsTheirBytes()
{
    // The frames of an animation whose page is not shown, with its page
    // (docs/milestones/M12-animation.md, 記憶體與快取).
    ImageCache cache(RoomFor(10));
    cache.Insert(KeyOf(1), PageOf(1));
    const qint64 page = cache.GetBytes();
    cache.SetFrames(KeyOf(1), FramesOf(3));
    QVERIFY(cache.HasFrames(KeyOf(1)));
    QCOMPARE(cache.GetBytes(), page + 3 * kPageBytes);
    QVERIFY(cache.Contains(KeyOf(1)));
}

void TestImageCache::setFrames_pageNotInTheCache_isIgnored()
{
    ImageCache cache(RoomFor(10));
    cache.SetFrames(KeyOf(1), FramesOf(3));
    QVERIFY(!cache.HasFrames(KeyOf(1)));
    QCOMPARE(cache.GetBytes(), qint64(0));
}

void TestImageCache::takeFrames_givesThemBackAndFreesTheirBytes()
{
    ImageCache cache(RoomFor(10));
    cache.Insert(KeyOf(1), PageOf(1));
    const qint64 page = cache.GetBytes();
    cache.SetFrames(KeyOf(1), FramesOf(3));
    const std::optional<KeptFrames> frames = cache.TakeFrames(KeyOf(1));
    QVERIFY(frames);
    QCOMPARE(frames->frames.size(), 3);
    QVERIFY(!cache.HasFrames(KeyOf(1)));
    QCOMPARE(cache.GetBytes(), page);
    QVERIFY(!cache.TakeFrames(KeyOf(1)));
    QVERIFY(cache.Contains(KeyOf(1)));  // the page stays
}

void TestImageCache::insert_samePageAgain_dropsItsFrames()
{
    // The page read again (another size): its frames were for the page before.
    ImageCache cache(RoomFor(10));
    cache.Insert(KeyOf(1), PageOf(1));
    cache.SetFrames(KeyOf(1), FramesOf(3));
    cache.Insert(KeyOf(1), PageOf(1, QSize(128, 128)));
    QVERIFY(!cache.HasFrames(KeyOf(1)));
    QCOMPARE(cache.GetBytes(), ImageCache::BytesOf(PageOf(1, QSize(128, 128))));
}

void TestImageCache::trim_pastTheLimit_dropsFramesBeforePages()
{
    // Past the limit, the frames of animations go first, the least recently
    // used first; their pages stay, shown at once when turned back to.
    ImageCache cache(RoomFor(8));
    cache.Insert(KeyOf(1), PageOf(1));
    cache.SetFrames(KeyOf(1), FramesOf(2));
    cache.Insert(KeyOf(2), PageOf(2));
    cache.SetFrames(KeyOf(2), FramesOf(2));
    cache.Insert(KeyOf(3), PageOf(3));
    cache.Insert(KeyOf(4), PageOf(4));  // 4 pages and 4 frames: full
    QVERIFY(cache.HasFrames(KeyOf(1)) && cache.HasFrames(KeyOf(2)));
    cache.Insert(KeyOf(5), PageOf(5));
    QVERIFY(!cache.HasFrames(KeyOf(1)));
    QVERIFY(cache.HasFrames(KeyOf(2)));
    QCOMPARE(cache.GetCount(), 5);
    cache.Insert(KeyOf(6), PageOf(6));
    cache.Insert(KeyOf(7), PageOf(7));
    QVERIFY(!cache.HasFrames(KeyOf(2)));
    QCOMPARE(cache.GetCount(), 7);
    cache.Insert(KeyOf(8), PageOf(8));
    cache.Insert(KeyOf(9), PageOf(9));
    QVERIFY(!cache.Contains(KeyOf(1)));  // then the pages, as before
    QVERIFY(cache.GetBytes() <= RoomFor(8));
}

void TestImageCache::trim_framesOfAPageKept_goBeforeOtherPages()
{
    // A page preloaded stays past the limit, but its frames do not: they go
    // before any page.
    ImageCache cache(RoomFor(4));
    cache.Insert(KeyOf(1), PageOf(1));
    cache.Insert(KeyOf(2), PageOf(2));
    cache.SetFrames(KeyOf(2), FramesOf(2));
    cache.SetKept({KeyOf(2)});
    cache.Insert(KeyOf(3), PageOf(3));
    QVERIFY(!cache.HasFrames(KeyOf(2)));
    QVERIFY(cache.Contains(KeyOf(1)));
    QVERIFY(cache.Contains(KeyOf(2)));
}

void TestImageCache::setReserved_animationPlaying_countsWithThePages()
{
    // The frames of the animation playing are counted with the pages: the
    // pages not kept go, the frames of others first; the pages kept stay.
    ImageCache cache(RoomFor(6));
    for (int i = 1; i <= 4; ++i) {
        cache.Insert(KeyOf(i), PageOf(i));
    }
    cache.SetFrames(KeyOf(1), FramesOf(1));
    cache.SetKept({KeyOf(3), KeyOf(4)});
    cache.SetReserved(2 * kPageBytes);
    QCOMPARE(cache.GetReserved(), 2 * kPageBytes);
    QVERIFY(!cache.HasFrames(KeyOf(1)));
    QVERIFY(cache.Contains(KeyOf(1)));
    cache.SetReserved(4 * kPageBytes);
    QVERIFY(!cache.Contains(KeyOf(1)));
    QVERIFY(!cache.Contains(KeyOf(2)));
    QVERIFY(cache.Contains(KeyOf(3)) && cache.Contains(KeyOf(4)));
    QCOMPARE(cache.GetBytes(), 2 * ImageCache::BytesOf(PageOf(3)) + 4 * kPageBytes);
}

void TestImageCache::getKeptBytes_pagesKept_countsThemWithoutFrames()
{
    // What the pages kept take, and how many of them are not loaded yet: the
    // room left for an animation (docs/milestones/M12-animation.md).
    ImageCache cache(RoomFor(10));
    cache.Insert(KeyOf(1), PageOf(1));
    cache.Insert(KeyOf(2), PageOf(2));
    cache.SetFrames(KeyOf(2), FramesOf(2));
    cache.SetKept({KeyOf(1), KeyOf(2), KeyOf(3)});
    QCOMPARE(cache.GetKeptBytes(), 2 * ImageCache::BytesOf(PageOf(1)));
    QCOMPARE(cache.GetKeptMissing(), 1);
}

void TestImageCache::setLowMemory_low_onlyThePagesKeptStay()
{
    // The system low on memory (MemoryWatch; docs/milestones/
    // M19-linux-cross-platform.md, 系統記憶體不足時): within the limit, the
    // pages not kept and the frames go at once; the page shown and those
    // preloaded stay.
    ImageCache cache(RoomFor(10));
    for (int i = 1; i <= 4; ++i) {
        cache.Insert(KeyOf(i), PageOf(i));
    }
    cache.SetFrames(KeyOf(2), FramesOf(1));
    cache.SetKept({KeyOf(1)}, {KeyOf(2)});
    cache.SetLowMemory(true);
    QVERIFY(cache.Contains(KeyOf(1)));
    QVERIFY(cache.Contains(KeyOf(2)));
    QVERIFY(!cache.HasFrames(KeyOf(2)));
    QVERIFY(!cache.Contains(KeyOf(3)));
    QVERIFY(!cache.Contains(KeyOf(4)));
    QCOMPARE(cache.GetBytes(), 2 * ImageCache::BytesOf(PageOf(1)));
}

void TestImageCache::insert_lowMemory_keepsOnlyPagesKept()
{
    // While memory is low the cache does not grow: a page not kept is not
    // kept; one preloaded is.
    ImageCache cache(RoomFor(10));
    cache.SetKept({KeyOf(1)}, {KeyOf(2)});
    cache.SetLowMemory(true);
    cache.Insert(KeyOf(1), PageOf(1));
    cache.Insert(KeyOf(2), PageOf(2));
    cache.Insert(KeyOf(3), PageOf(3));
    QVERIFY(cache.Contains(KeyOf(1)));
    QVERIFY(cache.Contains(KeyOf(2)));
    QVERIFY(!cache.Contains(KeyOf(3)));
}

void TestImageCache::setLowMemory_lowNoLonger_keepsPagesAgain()
{
    ImageCache cache(RoomFor(10));
    cache.SetLowMemory(true);
    cache.Insert(KeyOf(1), PageOf(1));
    QVERIFY(!cache.Contains(KeyOf(1)));
    cache.SetLowMemory(false);
    cache.Insert(KeyOf(1), PageOf(1));
    cache.Insert(KeyOf(2), PageOf(2));
    QVERIFY(cache.Contains(KeyOf(1)));
    QVERIFY(cache.Contains(KeyOf(2)));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestImageCache)
#include "test_ImageCache.moc"
