#include <QFont>
#include <QTest>

#include "ui/DebugOverlay.h"

namespace tsuzuku {

namespace {

constexpr qint64 kMegabyte = qint64(1) << 20;

// A page loaded and drawn, scaled down for the screen.
DebugOverlay::Info PageInfo()
{
    DebugOverlay::Info info;
    info.name = QStringLiteral("0001.jpg");
    info.image_size = QSize(1600, 2400);
    info.format = QStringLiteral("JPEG");
    info.decoder = QStringLiteral("libjpeg-turbo 3.2.1");
    info.read_ms = 3.14;
    info.decode_ms = 12.36;
    info.scale_ms = 4.0;
    info.scaled = true;
    info.turn_ms = 64.4;
    info.source = DebugOverlay::Source::Read;
    return info;
}

}  // namespace

class TestDebugOverlay : public QObject {
    Q_OBJECT

private slots:
    void setInfo_page_showsItsNameSizeFormatAndTimes();
    void setInfo_fromTheCache_saysSo();
    void setInfo_notDrawnYet_hasNoTurnTime();
    void setInfo_notScaled_saysSo();
    void setInfo_decodedSmaller_saysAtWhatSize();
    void setInfo_interpolation_isNamedWithTheScaling();
    void setInfo_partScaled_givesItsSize();
    void setInfo_scaledAsDrawn_saysWithWhat();
    void setInfo_failedPage_saysWhy();
    void setInfo_animation_showsItsFrameFramesAndWaits();
    void setInfo_animationDecodedWhilePlaying_saysSo();
    void setInfo_animationFramesDecodedAtOnce_saysHowMany();
    void setInfo_noPage_showsNothing();
    void setInfo_preload_showsEachPageAroundThePageShown();
    void setInfo_preloadOff_saysSo();
    void setInfo_caches_showWhatTheyUseOfTheirLimits();
    void setInfo_longerLine_growsToFitIt();
    void setInfo_doublePage_bothPagesThenTheTurnWithWhereEachCameFrom();
    void setInfo_doublePageAnimations_aLineForEachInTheOrderOfThePages();
    void setInfo_sizesRead_sayHowManyOfThePages();
    void setReadingInfo_thePageTheColumnAndEachPageInView();
    void setReadingInfo_noPages_showsNothing();
    void mouse_goesThroughToThePage();
};

void TestDebugOverlay::setInfo_page_showsItsNameSizeFormatAndTimes()
{
    // docs/milestones/M8-cache-and-timing.md, 圖 1: the page, its times, the
    // turn, the preloading; the caches when known.
    DebugOverlay overlay;
    overlay.SetInfo(PageInfo());
    QCOMPARE(overlay.GetLines(),
             (QStringList{QStringLiteral("0001.jpg  1600 × 2400  JPEG · libjpeg-turbo 3.2.1"),
                          QStringLiteral("Read 3.1 ms  Decode 12.4 ms  Scale 4.0 ms"),
                          QStringLiteral("Turn 64 ms (read)"), QStringLiteral("Preload off")}));
}

void TestDebugOverlay::setInfo_fromTheCache_saysSo()
{
    DebugOverlay::Info info = PageInfo();
    info.turn_ms = 8.0;
    info.source = DebugOverlay::Source::Cache;
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(2), QStringLiteral("Turn 8 ms (cache)"));
}

void TestDebugOverlay::setInfo_notDrawnYet_hasNoTurnTime()
{
    DebugOverlay::Info info = PageInfo();
    info.turn_ms.reset();
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(2), QStringLiteral("Turn —"));
}

void TestDebugOverlay::setInfo_notScaled_saysSo()
{
    // At 100% or more the page is drawn from the whole image.
    DebugOverlay::Info info = PageInfo();
    info.scaled = false;
    info.scale_ms = 0.0;
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(1), QStringLiteral("Read 3.1 ms  Decode 12.4 ms  Not scaled"));
}

void TestDebugOverlay::setInfo_decodedSmaller_saysAtWhatSize()
{
    // 圖 1, 2: decoded smaller to begin with (M8, 縮小解碼).
    DebugOverlay::Info info = PageInfo();
    info.decoded_size = QSize(800, 1200);
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(1),
             QStringLiteral("Read 3.1 ms  Decode at 800 × 1200 12.4 ms  Scale 4.0 ms"));
}

void TestDebugOverlay::setInfo_interpolation_isNamedWithTheScaling()
{
    // docs/milestones/M11-interpolation.md, 效能: to compare them.
    DebugOverlay::Info info = PageInfo();
    info.interpolation = QStringLiteral("Lanczos");
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(1),
             QStringLiteral("Read 3.1 ms  Decode 12.4 ms  Scale (Lanczos) 4.0 ms"));
}

void TestDebugOverlay::setInfo_partScaled_givesItsSize()
{
    // 放大時的繪製: the part in view of a page enlarged beyond the view.
    DebugOverlay::Info info = PageInfo();
    info.interpolation = QStringLiteral("Auto: Bicubic");
    info.scaled_part = QSize(1920, 1350);
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(
        overlay.GetLines().at(1),
        QStringLiteral("Read 3.1 ms  Decode 12.4 ms  Scale (Auto: Bicubic, 1920 × 1350) 4.0 ms"));
}

void TestDebugOverlay::setInfo_scaledAsDrawn_saysWithWhat()
{
    // Nearest neighbour and bilinear enlarge as the page is drawn.
    DebugOverlay::Info info = PageInfo();
    info.scaled = false;
    info.interpolation = QStringLiteral("Nearest Neighbor");
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(1),
             QStringLiteral("Read 3.1 ms  Decode 12.4 ms  Scaled as drawn (Nearest Neighbor)"));
}

void TestDebugOverlay::setInfo_animation_showsItsFrameFramesAndWaits()
{
    // docs/milestones/M12-animation.md, 效能: after the turn, the frame shown,
    // how its frames are kept and what they take, the last frame's times and
    // the waits for frames.
    DebugOverlay::Info info = PageInfo();
    DebugOverlay::Animation animation;
    animation.frame = 2;
    animation.frame_count = 24;
    animation.keep_all = true;
    animation.bytes = 18 * kMegabyte;
    animation.decoded = 24;
    animation.decode_ms = 4.24;
    animation.scale_ms = 1.06;
    animation.waits = 2;
    animation.waited_ms = 350.4;
    info.animation = animation;
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().size(), 5);
    QCOMPARE(overlay.GetLines().at(3), QStringLiteral("Animation 3 / 24  All kept 18.0 MB  Decode "
                                                      "4.2 ms  Scale 1.1 ms  Waits 2 (350 ms)"));

    // Its frames from the page cache, none decoded: no times.
    animation.from_cache = true;
    animation.decoded = 0;
    animation.waits = 0;
    animation.waited_ms = 0.0;
    info.animation = animation;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(3),
             QStringLiteral("Animation 3 / 24  All kept 18.0 MB  From the cache  Waits 0 (0 ms)"));
}

void TestDebugOverlay::setInfo_animationDecodedWhilePlaying_saysSo()
{
    DebugOverlay::Info info = PageInfo();
    DebugOverlay::Animation animation;
    animation.frame = 0;
    animation.frame_count = 300;
    animation.keep_all = false;
    animation.bytes = 512 * 1024;
    animation.decoded = 1;
    animation.decode_ms = 12.0;
    info.animation = animation;
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(3),
             QStringLiteral("Animation 1 / 300  Decoded while playing 0.5 MB  Decode 12.0 ms  "
                            "Scale 0.0 ms  Waits 0 (0 ms)"));
}

void TestDebugOverlay::setInfo_animationFramesDecodedAtOnce_saysHowMany()
{
    // docs/milestones/M12-animation.md, 同時解碼: the time of one frame, and
    // how many are decoded at once.
    DebugOverlay::Info info = PageInfo();
    DebugOverlay::Animation animation;
    animation.frame = 9;
    animation.frame_count = 304;
    animation.keep_all = false;
    animation.bytes = 207 * kMegabyte;
    animation.decoded = 60;
    animation.decode_ms = 42.4;
    animation.scale_ms = 3.8;
    animation.frames_at_once = 4;
    info.animation = animation;
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(3),
             QStringLiteral("Animation 10 / 304  Decoded while playing 207.0 MB  Decode 42.4 ms "
                            "(4 at once)  Scale 3.8 ms  Waits 0 (0 ms)"));
}

void TestDebugOverlay::setInfo_failedPage_saysWhy()
{
    DebugOverlay::Info info;
    info.name = QStringLiteral("004.jpg");
    info.error = QStringLiteral("The image data is damaged");
    info.read_ms = 1.0;
    info.turn_ms = 20.0;
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(0), QStringLiteral("004.jpg"));
    QCOMPARE(overlay.GetLines().at(1), QStringLiteral("Failed: The image data is damaged"));
    QCOMPARE(overlay.GetLines().at(2), QStringLiteral("Turn 20 ms (read)"));
}

void TestDebugOverlay::setInfo_noPage_showsNothing()
{
    DebugOverlay overlay;
    overlay.SetInfo(PageInfo());
    overlay.SetInfo(DebugOverlay::Info{});
    QVERIFY(overlay.GetLines().isEmpty());
}

void TestDebugOverlay::setInfo_preload_showsEachPageAroundThePageShown()
{
    // Before the bar, the pages before it, the nearest last; after it, those
    // after it. Those past the first or last page are not there.
    DebugOverlay::Info info = PageInfo();
    info.preload_pages = 3;
    info.preload = {{1, DebugOverlay::PreloadState::Cached},
                    {-1, DebugOverlay::PreloadState::Cached},
                    {2, DebugOverlay::PreloadState::Loading},
                    {-2, DebugOverlay::PreloadState::Loading},
                    {3, DebugOverlay::PreloadState::Failed}};
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(3), QStringLiteral("Preload  −2 …  −1 ✓  |  +1 ✓  +2 …  +3 ✗"));

    info.preload = {{1, DebugOverlay::PreloadState::Cached}};  // the first page
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(3), QStringLiteral("Preload  |  +1 ✓"));
}

void TestDebugOverlay::setInfo_preloadOff_saysSo()
{
    DebugOverlay::Info info = PageInfo();
    info.preload_pages = 0;
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(3), QStringLiteral("Preload off"));
}

void TestDebugOverlay::setInfo_caches_showWhatTheyUseOfTheirLimits()
{
    DebugOverlay::Info info = PageInfo();
    info.page_cache = DebugOverlay::CacheUsage{38 * kMegabyte + kMegabyte / 3, 256 * kMegabyte, 7};
    info.thumbnail_cache = DebugOverlay::CacheUsage{62 * kMegabyte, 128 * kMegabyte, -1};
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().size(), 5);
    QCOMPARE(overlay.GetLines().at(4),
             QStringLiteral("Page cache 38 / 256 MB (7 pages)  Thumbnail cache 62 / 128 MB"));

    info.page_cache->count = 1;
    info.thumbnail_cache.reset();
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().at(4), QStringLiteral("Page cache 38 / 256 MB (1 page)"));
}

void TestDebugOverlay::setInfo_longerLine_growsToFitIt()
{
    DebugOverlay overlay;
    overlay.SetInfo(PageInfo());
    const QSize before = overlay.size();
    QVERIFY(!before.isEmpty());
    DebugOverlay::Info info = PageInfo();
    info.name = QStringLiteral("a page with a much longer name than the others.jpg");
    overlay.SetInfo(info);
    QVERIFY(overlay.width() > before.width());
    QCOMPARE(overlay.height(), before.height());
    // Larger with a larger font (the interface's size).
    QFont font = overlay.font();
    font.setPointSizeF(font.pointSizeF() * 2);
    overlay.setFont(font);
    QVERIFY(overlay.height() > before.height());
}

void TestDebugOverlay::setInfo_doublePage_bothPagesThenTheTurnWithWhereEachCameFrom()
{
    // docs/milestones/M13-double-page.md: the double page's two, each with
    // its lines, in their order; the turn of both, and where each came from.
    DebugOverlay::Info info = PageInfo();
    DebugOverlay::Page second;
    second.name = QStringLiteral("0002.jpg");
    second.image_size = QSize(1600, 2400);
    second.format = QStringLiteral("JPEG");
    second.decoder = QStringLiteral("libjpeg-turbo 3.2.1");
    second.read_ms = 2.0;
    second.decode_ms = 11.0;
    second.scale_ms = 3.0;
    second.scaled = true;
    info.second = second;
    info.second_source = DebugOverlay::Source::Cache;
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(
        overlay.GetLines(),
        (QStringList{QStringLiteral("0001.jpg  1600 × 2400  JPEG · libjpeg-turbo 3.2.1"),
                     QStringLiteral("Read 3.1 ms  Decode 12.4 ms  Scale 4.0 ms"),
                     QStringLiteral("0002.jpg  1600 × 2400  JPEG · libjpeg-turbo 3.2.1"),
                     QStringLiteral("Read 2.0 ms  Decode 11.0 ms  Scale 3.0 ms"),
                     QStringLiteral("Turn 64 ms (read, cache)"), QStringLiteral("Preload off")}));
}

void TestDebugOverlay::setInfo_doublePageAnimations_aLineForEachInTheOrderOfThePages()
{
    DebugOverlay::Info info = PageInfo();
    DebugOverlay::Animation first;
    first.frame = 2;
    first.frame_count = 24;
    first.bytes = 2 * kMegabyte;
    info.animation = first;
    DebugOverlay::Page second;
    second.name = QStringLiteral("0002.gif");
    second.read_ms = 1.0;
    DebugOverlay::Animation other;
    other.frame = 9;
    other.frame_count = 30;
    other.keep_all = false;
    other.bytes = 3 * kMegabyte;
    second.animation = other;
    info.second = second;
    info.second_source = DebugOverlay::Source::Read;
    DebugOverlay overlay;
    overlay.SetInfo(info);
    const QStringList lines = overlay.GetLines();
    QCOMPARE(lines.value(4), QStringLiteral("Turn 64 ms (read, read)"));
    QCOMPARE(lines.value(5), QStringLiteral("Animation 3 / 24  All kept 2.0 MB  Waits 0 (0 ms)"));
    QCOMPARE(lines.value(6),
             QStringLiteral("Animation 10 / 30  Decoded while playing 3.0 MB  Waits 0 (0 ms)"));
}

void TestDebugOverlay::setInfo_sizesRead_sayHowManyOfThePages()
{
    // The double page reads the sizes of all the pages (3.3-2): how many
    // are known, before the pages around.
    DebugOverlay::Info info = PageInfo();
    info.sizes_read = DebugOverlay::SizesRead{120, 180};
    DebugOverlay overlay;
    overlay.SetInfo(info);
    QCOMPARE(overlay.GetLines().value(3), QStringLiteral("Sizes read 120 / 180"));
    QCOMPARE(overlay.GetLines().value(4), QStringLiteral("Preload off"));
}

void TestDebugOverlay::mouse_goesThroughToThePage()
{
    // Clicking on it turns the page as anywhere else.
    DebugOverlay overlay;
    QVERIFY(overlay.testAttribute(Qt::WA_TransparentForMouseEvents));
}

void TestDebugOverlay::setReadingInfo_thePageTheColumnAndEachPageInView()
{
    // The reading mode's (docs/milestones/M14-reading-mode.md, 測試的做法):
    // the page at the middle and the column, the frames drawn while the view
    // moves, each page in view and where it came from, the sizes read, the
    // pages preloaded and the cache.
    DebugOverlay overlay;
    DebugOverlay::ReadingInfo info;
    info.current = 11;
    info.page_count = 180;
    info.width_percent = 80;
    info.column_width = 1280;
    info.scroll = 12345;
    info.max_scroll = 99999;
    info.frames_per_second = 58;
    DebugOverlay::ReadingPage cached;
    cached.index = 10;
    cached.source = DebugOverlay::Source::Cache;
    cached.scaled = true;
    cached.scale_ms = 3.0;
    DebugOverlay::ReadingPage read;
    read.index = 11;
    read.read_ms = 2.5;
    read.decode_ms = 30.0;
    read.bands = 2;
    read.band_count = 5;
    DebugOverlay::ReadingPage loading;
    loading.index = 12;
    loading.loading = true;
    DebugOverlay::ReadingPage failed;
    failed.index = 13;
    failed.failed = true;
    info.pages = {cached, read, loading, failed};
    info.sizes_read = DebugOverlay::SizesRead{150, 180};
    info.preload_pages = 3;
    info.page_cache = DebugOverlay::CacheUsage{qint64(120) << 20, qint64(256) << 20, 34};
    overlay.SetReadingInfo(info);
    QCOMPARE(
        overlay.GetLines(),
        (QStringList{QStringLiteral("Page 12 / 180  Width 80% (1280 px)  Scroll 12345 / 99999"),
                     QStringLiteral("Frames 58 / s"), QStringLiteral("11  cache  Scale 3.0 ms"),
                     QStringLiteral("12  Read 2.5 ms  Decode 30.0 ms  Bands 2 / 5"),
                     QStringLiteral("13  …"), QStringLiteral("14  Failed"),
                     QStringLiteral("Sizes read 150 / 180"), QStringLiteral("Preload 3"),
                     QStringLiteral("Page cache 120 / 256 MB (34 pages)")}));
    QVERIFY(overlay.sizeHint().width() > 0);

    // Still: no frames; nothing preloaded; drawn from the image.
    info.frames_per_second = 0;
    info.preload_pages = 0;
    read.bands = 0;
    read.band_count = 0;
    info.pages = {read};
    info.page_cache.reset();
    overlay.SetReadingInfo(info);
    QCOMPARE(
        overlay.GetLines(),
        (QStringList{QStringLiteral("Page 12 / 180  Width 80% (1280 px)  Scroll 12345 / 99999"),
                     QStringLiteral("Frames —"),
                     QStringLiteral("12  Read 2.5 ms  Decode 30.0 ms  Not scaled"),
                     QStringLiteral("Sizes read 150 / 180"), QStringLiteral("Preload off")}));
}

void TestDebugOverlay::setReadingInfo_noPages_showsNothing()
{
    DebugOverlay overlay;
    overlay.SetReadingInfo(DebugOverlay::ReadingInfo{});
    QVERIFY(overlay.GetLines().isEmpty());
    QCOMPARE(overlay.sizeHint(), QSize(0, 0));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestDebugOverlay)
#include "test_DebugOverlay.moc"
