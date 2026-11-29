#include <QJsonArray>
#include <QJsonDocument>
#include <QRect>
#include <QTest>

#include <algorithm>
#include <vector>

#include "ViewerBench.h"

namespace tsuzuku::viewer_bench {

namespace {

// Pixels as the desktop's: B, G, R and an unused byte.
struct Pixels {
    int width = 0;
    int height = 0;
    std::vector<uchar> bytes;

    Pixels(int width_, int height_, int gray = 255)
        : width(width_), height(height_), bytes(static_cast<size_t>(width_) * height_ * 4, 0xFF)
    {
        Fill(QRect(0, 0, width, height), gray);
    }

    uchar* At(int x, int y) { return bytes.data() + (static_cast<size_t>(y) * width + x) * 4; }

    void Set(int x, int y, int gray)
    {
        uchar* pixel = At(x, y);
        pixel[0] = pixel[1] = pixel[2] = static_cast<uchar>(gray);
    }

    void Fill(const QRect& rect, int gray)
    {
        for (int y = rect.top(); y <= rect.bottom(); ++y) {
            for (int x = rect.left(); x <= rect.right(); ++x) {
                Set(x, y, gray);
            }
        }
    }

    Signature Of() const { return SignatureOf(bytes.data(), width, height, width * 4); }
};

// A page of 480 x 1080 (12 x 27 cells; blocks of 120, 4 x 9): a dark panel on
// the left or on the right, on white.
Pixels Page(bool dark_left)
{
    Pixels page(480, 1080);
    page.Fill(dark_left ? QRect(0, 0, 240, 1080) : QRect(240, 0, 240, 1080), 80);
    return page;
}

// The same page drawn again a little differently: every pixel off by a few
// levels, as with another filter or its dots placed differently.
Pixels Redrawn(Pixels page)
{
    for (int y = 0; y < page.height; ++y) {
        for (int x = 0; x < page.width; ++x) {
            const int offset = ((x + y) % 3 - 1) * 3;
            page.Set(x, y, std::clamp(page.At(x, y)[0] + offset, 0, 255));
        }
    }
    return page;
}

// The page with a small mark in a corner (a page number): one cell.
Pixels WithMark(Pixels page)
{
    page.Fill(QRect(440, 1040, 30, 30), 0);
    return page;
}

std::optional<Options> Parse(const QStringList& arguments)
{
    QString error;
    std::optional<Options> options = ParseArguments(arguments, &error);
    if (!options) {
        qInfo("%s", qPrintable(error));
    }
    return options;
}

QString FromUtf16(const QByteArray& bytes)
{
    return QString::fromUtf16(reinterpret_cast<const char16_t*>(bytes.constData() + 2),
                              (bytes.size() - 2) / 2);
}

QByteArray Utf16(const QString& text)
{
    QByteArray bytes("\xFF\xFE", 2);
    bytes.append(reinterpret_cast<const char*>(text.utf16()), text.size() * 2);
    return bytes;
}

}  // namespace

class TestViewerBench : public QObject {
    Q_OBJECT

private slots:
    // --- Frames

    void signatureOf_sameImage_isTheSame()
    {
        const Signature a = Page(true).Of();
        const Signature b = Page(true).Of();
        QCOMPARE(a.columns, 12);
        QCOMPARE(a.rows, 27);
        QCOMPARE(a.block_pixels, 120);
        QCOMPARE(a.block_columns, 4);
        QCOMPARE(a.block_rows, 9);
        QCOMPARE(ChangedShare(a, b), 0.0);
        QCOMPARE(ChangedBlocks(a, b, 0), 0);
    }

    void signatureOf_onePixel_changesItsCell()
    {
        Pixels page = Page(true);
        const Signature before = page.Of();
        page.Set(100, 50, 3);
        const Signature after = page.Of();
        QCOMPARE(ChangedShare(before, after), 1.0 / (12 * 27));
        QVERIFY(after.hashes[1 * 12 + 2] != before.hashes[1 * 12 + 2]);  // row 1, column 2
    }

    void signatureOf_unusedByte_isIgnored()
    {
        Pixels pixels(80, 40);
        const Signature before = pixels.Of();
        pixels.At(3, 3)[3] = 7;  // the desktop's fourth byte holds anything
        pixels.At(4, 3)[3] = 9;
        QCOMPARE(ChangedShare(before, pixels.Of()), 0.0);
    }

    void signatureOf_partCells_coverTheEdges()
    {
        Pixels pixels(100, 50);  // cells of 40, 40 and 20 by 40 and 10
        const Signature before = pixels.Of();
        QCOMPARE(before.columns, 3);
        QCOMPARE(before.rows, 2);
        pixels.Set(99, 49, 0);
        const Signature after = pixels.Of();
        QCOMPARE(ChangedShare(before, after), 1.0 / 6);
        QVERIFY(after.hashes[5] != before.hashes[5]);
    }

    void signatureOf_brightness_isTheMeanOfEachBlock()
    {
        Pixels pixels(120, 1080, 200);  // a column of 9 blocks of 120
        pixels.Fill(QRect(0, 0, 120, 60), 100);
        const Signature signature = pixels.Of();
        QCOMPARE(signature.brightness.size(), size_t(9));
        QCOMPARE(signature.brightness[0], 150.0);
        QCOMPARE(signature.brightness[1], 200.0);
    }

    void signatureOf_screens_haveNineBlocksDown()
    {
        QCOMPARE(Pixels(16, 2160).Of().block_pixels, 240);
        QCOMPARE(Pixels(16, 1440).Of().block_pixels, 160);
        QCOMPARE(Pixels(16, 1200).Of().block_pixels, 120);
        QCOMPARE(Pixels(16, 100).Of().block_pixels, 40);  // at least a cell
    }

    void isSame_smallMark_isTheSamePage()
    {
        const Signature page = Page(true).Of();
        const Signature marked = WithMark(Page(true)).Of();
        QVERIFY(ChangedShare(page, marked) > 0);
        QVERIFY(IsSame(page, marked, Thresholds()));
        QVERIFY(!IsOtherPage(page, marked, Thresholds()));
    }

    void isOtherPage_redrawn_isTheSamePage()
    {
        const Signature page = Page(true).Of();
        const Signature redrawn = Redrawn(Page(true)).Of();
        QVERIFY(!IsSame(page, redrawn, Thresholds()));  // every cell changed
        QVERIFY(!IsOtherPage(page, redrawn, Thresholds()));
    }

    void isOtherPage_panelsElsewhere_isAnotherPage()
    {
        const Signature left = Page(true).Of();
        const Signature right = Page(false).Of();
        QCOMPARE(ChangedBlocks(left, right, 10), 36);
        QVERIFY(IsOtherPage(left, right, Thresholds()));
        QVERIFY(!IsSame(left, right, Thresholds()));
    }

    void isOtherPage_otherSize_isAnotherPage()
    {
        const Signature small = Pixels(240, 240).Of();
        const Signature large = Page(true).Of();
        QVERIFY(IsOtherPage(small, large, Thresholds()));
        QCOMPARE(ChangedShare(small, large), 1.0);
    }

    void changedCells_cellsThatDiffer_areInTheBox()
    {
        Pixels page = Page(true);
        const Signature before = page.Of();
        page.Set(100, 50, 3);   // cell (2, 1)
        page.Set(300, 500, 3);  // cell (7, 12)
        QCOMPARE(ChangedCells(before, page.Of()), QRect(80, 40, 240, 480));
        QVERIFY(ChangedCells(before, before).isEmpty());
        QVERIFY(ChangedCells(before, Pixels(240, 240).Of()).isEmpty());  // another size
    }

    void changedCells_partCell_endsAtTheEdge()
    {
        Pixels pixels(100, 50);
        const Signature before = pixels.Of();
        pixels.Set(99, 49, 0);
        QCOMPARE(ChangedCells(before, pixels.Of()), QRect(80, 40, 20, 10));
    }

    // --- Waiting for a viewer to finish drawing

    void screenWatch_changeThenQuiet_isDrawnAtTheChange()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 5000, true});
        watch.Add(30, Page(false).Of());
        QVERIFY(!watch.IsFinished(529));
        QVERIFY(watch.IsFinished(530));
        const WatchResult result = watch.Result(530);
        QCOMPARE(result.outcome, WatchResult::Outcome::Done);
        QCOMPARE(result.first_change_ms, qint64(30));
        QCOMPARE(result.done_ms, qint64(30));
        QCOMPARE(result.frames, 1);
    }

    void screenWatch_drawnInTwoSteps_isDrawnAtTheSecond()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 5000, true});
        watch.Add(20, Redrawn(Page(false)).Of());  // first coarsely
        watch.Add(80, Page(false).Of());           // then as it stays
        QVERIFY(!watch.IsFinished(579));
        QVERIFY(watch.IsFinished(580));
        const WatchResult result = watch.Result(580);
        QCOMPARE(result.outcome, WatchResult::Outcome::Done);
        QCOMPARE(result.first_change_ms, qint64(20));
        QCOMPARE(result.done_ms, qint64(80));
    }

    void screenWatch_markAfterThePage_isDrawnAtThePage()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 5000, true});
        watch.Add(30, Page(false).Of());
        watch.Add(200, WithMark(Page(false)).Of());  // a page number, later
        QVERIFY(watch.IsFinished(530));              // small changes do not keep it waiting
        QCOMPARE(watch.Result(530).done_ms, qint64(30));
    }

    void screenWatch_onlySmallChanges_endsAtTheTimeoutUnchanged()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 3000, false});
        watch.Add(100, WithMark(Page(true)).Of());
        QVERIFY(!watch.IsFinished(2999));
        QVERIFY(watch.IsFinished(3000));
        const WatchResult result = watch.Result(3000);
        QCOMPARE(result.outcome, WatchResult::Outcome::NoChange);
        QCOMPARE(result.first_change_ms, qint64(-1));
        QCOMPARE(result.done_ms, qint64(-1));
    }

    void screenWatch_samePageRedrawn_waitsForAnotherPage()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 3000, true});
        watch.Add(40, Redrawn(Page(true)).Of());
        QVERIFY(!watch.IsFinished(2999));
        const WatchResult result = watch.Result(3000);
        QCOMPARE(result.outcome, WatchResult::Outcome::TimedOut);
        QCOMPARE(result.first_change_ms, qint64(40));
    }

    void screenWatch_noPageNeeded_anyChangeIsEnough()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 3000, false});
        watch.Add(40, Redrawn(Page(true)).Of());
        QVERIFY(watch.IsFinished(540));
        QCOMPARE(watch.Result(540).outcome, WatchResult::Outcome::Done);
    }

    void screenWatch_notReady_keepsWaiting()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 3000, false});
        watch.Add(40, Page(false).Of());
        QVERIFY(!watch.IsFinished(1000, false));
        QVERIFY(watch.IsFinished(1000, true));
        QCOMPARE(watch.Result(1000, false).outcome, WatchResult::Outcome::TimedOut);
        QVERIFY(watch.IsFinished(3000, false));
    }

    void screenWatch_keepsChanging_timesOut()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 3000, true});
        for (qint64 ms = 0; ms < 3000; ms += 400) {
            watch.Add(ms, Page((ms / 400) % 2 != 0).Of());
        }
        QVERIFY(!watch.IsFinished(2999));
        QCOMPARE(watch.Result(3000).outcome, WatchResult::Outcome::TimedOut);
    }

    void screenWatch_keepsChanging_tellsWhenAndWhere()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 3000, true});
        for (qint64 ms = 0; ms < 3000; ms += 400) {
            watch.Add(ms, Page((ms / 400) % 2 == 0).Of());  // back and forth
        }
        const WatchResult result = watch.Result(3000);
        QCOMPARE(result.outcome, WatchResult::Outcome::TimedOut);
        QCOMPARE(result.frames, 8);
        QCOMPARE(result.changed_ms, qint64(2800));
        QCOMPARE(result.changing, QRect(0, 0, 480, 1080));  // the frames of 2000-2800
        QCOMPARE(result.changed_share, 1.0);
        QCOMPARE(result.changed_blocks, 36);
        QCOMPARE(DescribeFailure(result),
                 QStringLiteral("the last change at 2800 ms (8 frames); the end against before: "
                                "100 % of the cells, 36 blocks; changing in the last second at "
                                "x 0-100 %, y 0-100 %"));
    }

    void screenWatch_markInACorner_tellsWhere()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 3000, true});
        watch.Add(100, WithMark(Page(true)).Of());  // a message in the corner, no page
        watch.Add(2500, Page(true).Of());           // and gone
        const WatchResult result = watch.Result(3000);
        QCOMPARE(result.outcome, WatchResult::Outcome::NoChange);
        QCOMPARE(result.changing, QRect(440, 1040, 40, 40));
        QCOMPARE(DescribeFailure(result),
                 QStringLiteral("nothing changed; the end against before: 0 % of the cells, 0 "
                                "blocks; changing in the last second at x 91-100 %, y 96-100 %"));
    }

    void describeFrames_frames_tellHowFarFromTheEndEachWas()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 3000, true});
        watch.Add(40, Redrawn(Page(false)).Of());   // drawn coarsely: every cell to change
        watch.Add(90, WithMark(Page(false)).Of());  // and a mark that goes
        watch.Add(120, Page(false).Of());
        const WatchResult result = watch.Result(700);
        QCOMPARE(result.frame_changes.size(), 3);
        QCOMPARE(DescribeFrames(result), QStringLiteral("40:100 90:0 120:0"));
        QCOMPARE(
            DescribeFrames(ScreenWatch(Page(true).Of(), Thresholds(), WatchSettings()).Result(100)),
            QString());
    }

    void describeFailure_drawn_saysWhen()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 3000, true});
        watch.Add(30, Page(false).Of());
        QCOMPARE(DescribeFailure(watch.Result(600)), QStringLiteral("drawn in 30 ms"));
    }

    void screenWatch_frameBeforeTheAction_isTheScreenBefore()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 3000, true});
        watch.Add(-5, Page(false).Of());  // shown just before the key
        watch.Add(50, Page(true).Of());
        const WatchResult result = watch.Result(600);
        QCOMPARE(result.outcome, WatchResult::Outcome::Done);
        QCOMPARE(result.first_change_ms, qint64(50));
    }

    void screenWatch_backAsBefore_isNotDone()
    {
        ScreenWatch watch(Page(true).Of(), Thresholds(), WatchSettings{500, 3000, false});
        watch.Add(20, Page(false).Of());
        watch.Add(60, Page(true).Of());
        QVERIFY(!watch.IsFinished(1000));
        QCOMPARE(watch.Result(3000).outcome, WatchResult::Outcome::TimedOut);
    }

    void pageCounter_pagesAndRedraws_countsThePages()
    {
        PageCounter counter(Page(true).Of(), Thresholds());
        counter.Add(Redrawn(Page(true)).Of());
        counter.Add(Page(false).Of());
        counter.Add(Redrawn(Page(false)).Of());
        counter.Add(WithMark(Page(false)).Of());
        counter.Add(Page(true).Of());
        QCOMPARE(counter.GetCount(), 2);
    }

    void pageTable_screens_findTheirPages()
    {
        PageTable pages;
        Pixels third(480, 1080);
        third.Fill(QRect(0, 400, 480, 300), 40);
        pages.Add(Page(true).Of());
        pages.Add(Page(false).Of());
        pages.Add(third.Of());
        QCOMPARE(pages.GetSize(), 3);
        QCOMPARE(pages.Find(Page(true).Of(), Thresholds()), std::optional<int>(0));
        QCOMPARE(pages.Find(third.Of(), Thresholds()), std::optional<int>(2));
        // A message over a page is still that page.
        QCOMPARE(pages.Find(WithMark(Page(false)).Of(), Thresholds()), std::optional<int>(1));
        // Every cell different: none of them.
        QCOMPARE(pages.Find(Redrawn(Page(true)).Of(), Thresholds()), std::optional<int>());
        QCOMPARE(PageTable().Find(Page(true).Of(), Thresholds()), std::optional<int>());
    }

    void pageTable_messageOverAPage_isStillThatPage()
    {
        PageTable pages;
        pages.Add(Page(true).Of());
        pages.Add(Page(false).Of());
        Pixels message = Page(false);
        message.Fill(QRect(200, 400, 160, 160), 0);  // 16 cells of 324: 4.9 %
        QCOMPARE(pages.Find(message.Of(), Thresholds()), std::optional<int>(1));
        Pixels larger = Page(false);
        larger.Fill(QRect(200, 400, 240, 240), 0);  // 36 cells: 11 %, more than a message
        QCOMPARE(pages.Find(larger.Of(), Thresholds()), std::optional<int>());
    }

    void describeBox_box_isInPercentOfTheScreen()
    {
        QCOMPARE(DescribeBox(QRect(480, 270, 960, 540), 1920, 1080),
                 QStringLiteral("x 25-75 %, y 25-75 %"));
        QCOMPARE(DescribeBox(QRect(), 1920, 1080), QStringLiteral("nowhere"));
    }

    void pageTable_twoAlike_findsTheCloser()
    {
        PageTable pages;
        pages.Add(Page(true).Of());
        pages.Add(WithMark(Page(true)).Of());
        QCOMPARE(pages.Find(WithMark(Page(true)).Of(), Thresholds()), std::optional<int>(1));
        QCOMPARE(pages.Find(Page(true).Of(), Thresholds()), std::optional<int>(0));
    }

    void pageFromTitle_honeyviewsTitle_isItsPage()
    {
        QCOMPARE(PageFromTitle(QStringLiteral("1000-images \u2029> 0005.jpg [5/1000] - Honeyview")),
                 std::optional<int>(5));
        QCOMPARE(PageFromTitle(QStringLiteral("1000-images > 0005.jpg [5,6/1000] - Honeyview")),
                 std::optional<int>(5));
        QCOMPARE(PageFromTitle(QStringLiteral("archive-pages.zip > 1000.jpg [1000/1000]")),
                 std::optional<int>(1000));
    }

    void pageFromTitle_noPage_isNothing()
    {
        QCOMPARE(PageFromTitle(QStringLiteral("1000-images - Tsuzuku")), std::optional<int>());
        QCOMPARE(PageFromTitle(QStringLiteral("MangaMeeyaCE v2.4Beta")), std::optional<int>());
        QCOMPARE(PageFromTitle(QString()), std::optional<int>());
    }

    // --- Statistics

    void statsOf_tenValues_hasTheMedianAndP90()
    {
        const Stats stats = StatsOf({10, 1, 9, 2, 8, 3, 7, 4, 6, 5});
        QCOMPARE(stats.count, 10);
        QCOMPARE(stats.median, 5.5);
        QCOMPARE(stats.p90, 9.0);
        QCOMPARE(stats.minimum, 1.0);
        QCOMPARE(stats.maximum, 10.0);
    }

    void statsOf_oddCount_hasTheMiddleValue()
    {
        const Stats stats = StatsOf({30, 10, 20});
        QCOMPARE(stats.median, 20.0);
        QCOMPARE(stats.p90, 30.0);
    }

    void statsOf_hundredValues_p90IsThe90th()
    {
        QList<double> values;
        for (int i = 100; i >= 1; --i) {
            values.append(i);
        }
        QCOMPARE(StatsOf(values).p90, 90.0);
    }

    void statsOf_nothing_isEmpty()
    {
        const Stats stats = StatsOf({});
        QCOMPARE(stats.count, 0);
        QCOMPARE(stats.median, 0.0);
    }

    // --- Holding a key

    void repeatDelayMs_settings_areQuartersOfASecond()
    {
        QCOMPARE(RepeatDelayMs(0), 250);
        QCOMPARE(RepeatDelayMs(1), 500);
        QCOMPARE(RepeatDelayMs(3), 1000);
        QCOMPARE(RepeatDelayMs(9), 1000);
    }

    void repeatIntervalMs_settings_areAbout2Point5To30ASecond()
    {
        QCOMPARE(RepeatIntervalMs(0), 400.0);
        QVERIFY(std::abs(RepeatIntervalMs(31) - 1000.0 / 30) < 1e-9);
    }

    void repeatTimes_delayAndInterval_listTheKeyDowns()
    {
        QCOMPARE(RepeatTimes(500, 100, 800), (QList<qint64>{0, 500, 600, 700}));
        QCOMPARE(RepeatTimes(250, 33.3, 340), (QList<qint64>{0, 250, 283, 317}));
        QCOMPARE(RepeatTimes(500, 100, 0), QList<qint64>());
    }

    // --- The viewers' settings

    void withIniValue_utf16_keepsTheEncodingAndLines()
    {
        const QByteArray file = Utf16(
            QStringLiteral(";MangaMeeyaCE\r\n\r\n[ViewMode]\r\nOpenViewMode=0\r\nPageMode=2\r\n\r\n"
                           "[ThumbnailMode]\r\nColumn=2\r\n"));
        const QByteArray changed = WithIniValue(file, QStringLiteral("ViewMode"),
                                                QStringLiteral("PageMode"), QStringLiteral("0"));
        QVERIFY(changed.startsWith("\xFF\xFE"));
        QCOMPARE(FromUtf16(changed),
                 QStringLiteral(";MangaMeeyaCE\r\n\r\n[ViewMode]\r\nOpenViewMode=0\r\nPageMode=0"
                                "\r\n\r\n[ThumbnailMode]\r\nColumn=2\r\n"));
    }

    void withIniValue_missingKey_isAddedToTheSection()
    {
        const QByteArray file("[A]\nx=1\n\n[B]\ny=2\n");
        QCOMPARE(WithIniValue(file, QStringLiteral("a"), QStringLiteral("z"), QStringLiteral("3")),
                 QByteArray("[A]\nx=1\nz=3\n\n[B]\ny=2\n"));
    }

    void withIniValue_missingSection_isAddedAtTheEnd()
    {
        QCOMPARE(WithIniValue(QByteArray("[A]\nx=1\n"), QStringLiteral("C"), QStringLiteral("z"),
                              QStringLiteral("3")),
                 QByteArray("[A]\nx=1\n[C]\nz=3\n"));
        QCOMPARE(WithIniValue(QByteArray(), QStringLiteral("C"), QStringLiteral("z"),
                              QStringLiteral("3")),
                 QByteArray("[C]\nz=3\n"));
    }

    void withIniValue_spacedEntry_staysSpaced()
    {
        const QByteArray file("\xEF\xBB\xBF[setting]\r\nbIsFirst = 0\r\nmaximizeStatus = 1\r\n");
        QCOMPARE(WithIniValue(file, QStringLiteral("SETTING"), QStringLiteral("MaximizeStatus"),
                              QStringLiteral("0")),
                 QByteArray("\xEF\xBB\xBF[setting]\r\nbIsFirst = 0\r\nmaximizeStatus = 0\r\n"));
    }

    void withIniValue_keyInAnotherSection_isNotChanged()
    {
        const QByteArray file("[A]\nPageMode=2\n[B]\nPageMode=2\n");
        QCOMPARE(WithIniValue(file, QStringLiteral("B"), QStringLiteral("PageMode"),
                              QStringLiteral("0")),
                 QByteArray("[A]\nPageMode=2\n[B]\nPageMode=0\n"));
    }

    void iniFromValues_values_areWrittenAsHoneyviewDoes()
    {
        const QByteArray file = IniFromValues(
            QStringLiteral("setting"),
            {{QStringLiteral("bIsFirst"), QStringLiteral("0")},
             {QStringLiteral("langFileName"), QStringLiteral("Traditional_Chinese.ini")},
             {QStringLiteral("nColor"), QStringLiteral("-1")}});
        QVERIFY(file.startsWith("\xFF\xFE"));
        QCOMPARE(FromUtf16(file), QStringLiteral("[setting]\r\nbIsFirst = 0\r\nlangFileName = "
                                                 "Traditional_Chinese.ini\r\nnColor = -1\r\n"));
        // Read again as it is written.
        QCOMPARE(FromUtf16(WithIniValue(file, QStringLiteral("setting"), QStringLiteral("bIsFirst"),
                                        QStringLiteral("1")))
                     .section(QStringLiteral("\r\n"), 1, 1),
                 QStringLiteral("bIsFirst = 1"));
    }

    void withJsonValue_dottedKey_isSetAmongTheOthers()
    {
        const QByteArray file(R"({"viewer": {"sort": {"key": "name"}}, "ui": {"theme": "dark"}})");
        const QJsonObject root =
            QJsonDocument::fromJson(WithJsonValue(file, QStringLiteral("viewer.open_folder_mode"),
                                                  QStringLiteral("thumbnail")))
                .object();
        const QJsonObject viewer = root.value(QStringLiteral("viewer")).toObject();
        QCOMPARE(viewer.value(QStringLiteral("open_folder_mode")).toString(),
                 QStringLiteral("thumbnail"));
        QCOMPARE(
            viewer.value(QStringLiteral("sort")).toObject().value(QStringLiteral("key")).toString(),
            QStringLiteral("name"));
        QCOMPARE(
            root.value(QStringLiteral("ui")).toObject().value(QStringLiteral("theme")).toString(),
            QStringLiteral("dark"));
    }

    void withJsonValue_noFile_hasOnlyTheValue()
    {
        const QJsonObject root =
            QJsonDocument::fromJson(WithJsonValue(QByteArray(),
                                                  QStringLiteral("viewer.open_folder_mode"),
                                                  QStringLiteral("preview")))
                .object();
        const QJsonObject expected{
            {QStringLiteral("viewer"),
             QJsonObject{{QStringLiteral("open_folder_mode"), QStringLiteral("preview")}}}};
        QVERIFY(root == expected);
    }

    // --- Options

    void parseArguments_foldersAndData_areRead()
    {
        const auto options =
            Parse({QStringLiteral("--data"), QStringLiteral("T:/test"),
                   QStringLiteral("--mangameeya"), QStringLiteral("D:/MangaMeeya CE"),
                   QStringLiteral("--honeyview"), QStringLiteral("D:/HoneyviewPortable")});
        QVERIFY(options.has_value());
        QCOMPARE(options->data, QStringLiteral("T:/test"));
        QCOMPARE(options->mangameeya, QStringLiteral("D:/MangaMeeya CE"));
        QCOMPARE(options->honeyview, QStringList{QStringLiteral("D:/HoneyviewPortable")});
        QVERIFY(options->tsuzuku.isEmpty());
        QVERIFY(options->work.isEmpty());
        QCOMPARE(options->tests,
                 (QList<Test>{Test::Open, Test::Turn, Test::Hold, Test::Last, Test::Thumbnails}));
        QCOMPARE(options->turns, 100);
        QCOMPARE(options->repeat, 5);
        QCOMPARE(options->holds, 3);
        QCOMPARE(options->hold_s, 3);
        QCOMPARE(options->start_s, 10);
        QVERIFY(!options->prepare_only);
        QVERIFY(!options->verbose_log);
        QVERIFY(!options->help);
    }

    void parseArguments_verboseLog_isRead()
    {
        const auto options =
            Parse({QStringLiteral("--data"), QStringLiteral("t"), QStringLiteral("--verbose-log")});
        QVERIFY(options.has_value());
        QVERIFY(options->verbose_log);
    }

    void parseArguments_twoHoneyviews_areBoth()
    {
        const auto options =
            Parse({QStringLiteral("--honeyview"), QStringLiteral("D:/HoneyviewPortable"),
                   QStringLiteral("--data"), QStringLiteral("t"), QStringLiteral("--honeyview"),
                   QStringLiteral("C:/Program Files/Honeyview")});
        QVERIFY(options.has_value());
        QCOMPARE(options->honeyview, (QStringList{QStringLiteral("D:/HoneyviewPortable"),
                                                  QStringLiteral("C:/Program Files/Honeyview")}));
    }

    void parseArguments_withoutData_isWrong()
    {
        QVERIFY(!Parse({QStringLiteral("--mangameeya"), QStringLiteral("D:/m")}).has_value());
    }

    void parseArguments_help_needsNothingElse()
    {
        const auto options = Parse({QStringLiteral("--help")});
        QVERIFY(options.has_value());
        QVERIFY(options->help);
    }

    void parseArguments_quick_hasFewerRunsUnlessGiven()
    {
        auto options =
            Parse({QStringLiteral("--data"), QStringLiteral("t"), QStringLiteral("--quick")});
        QVERIFY(options.has_value());
        QCOMPARE(options->turns, 20);
        QCOMPARE(options->repeat, 2);
        QCOMPARE(options->holds, 1);
        QCOMPARE(options->hold_s, 1);
        options = Parse({QStringLiteral("--turns"), QStringLiteral("30"), QStringLiteral("--quick"),
                         QStringLiteral("--data"), QStringLiteral("t")});
        QVERIFY(options.has_value());
        QCOMPARE(options->turns, 30);
        QCOMPARE(options->repeat, 2);
    }

    void parseArguments_tests_areInTheOrderGiven()
    {
        const auto options = Parse({QStringLiteral("--data"), QStringLiteral("t"),
                                    QStringLiteral("--tests"), QStringLiteral("last,open,last")});
        QVERIFY(options.has_value());
        QCOMPARE(options->tests, (QList<Test>{Test::Last, Test::Open}));
    }

    void parseArguments_wrongValues_areWrong()
    {
        QVERIFY(!Parse({QStringLiteral("--data"), QStringLiteral("t"), QStringLiteral("--tests"),
                        QStringLiteral("open,flip")})
                     .has_value());
        QVERIFY(!Parse({QStringLiteral("--data"), QStringLiteral("t"), QStringLiteral("--turns"),
                        QStringLiteral("0")})
                     .has_value());
        QVERIFY(!Parse({QStringLiteral("--data"), QStringLiteral("t"), QStringLiteral("--fast")})
                     .has_value());
        QVERIFY(!Parse({QStringLiteral("--data"), QStringLiteral("t"), QStringLiteral("extra")})
                     .has_value());
        QVERIFY(!Parse({QStringLiteral("--data")}).has_value());
    }

    void parseArguments_noWaitAndPrepareOnly_areRead()
    {
        const auto options =
            Parse({QStringLiteral("--data"), QStringLiteral("t"), QStringLiteral("--start-s"),
                   QStringLiteral("0"), QStringLiteral("--prepare-only")});
        QVERIFY(options.has_value());
        QCOMPARE(options->start_s, 0);
        QVERIFY(options->prepare_only);
    }

    void estimatedMinutes_quick_isShorter()
    {
        const auto full = Parse({QStringLiteral("--data"), QStringLiteral("t")});
        const auto quick =
            Parse({QStringLiteral("--data"), QStringLiteral("t"), QStringLiteral("--quick")});
        QVERIFY(full.has_value() && quick.has_value());
        QVERIFY(EstimatedMinutes(*quick, 3) < EstimatedMinutes(*full, 3));
        QVERIFY(EstimatedMinutes(*full, 1) < EstimatedMinutes(*full, 3));
        QVERIFY(EstimatedMinutes(*quick, 1) >= 1);
    }

    // --- The report

    void formatSummary_measurements_listMediansAndNotes()
    {
        Measurement turn;
        turn.viewer = Viewer::Honeyview;
        turn.name = QStringLiteral("Honeyview 5.53");
        turn.data = Data::Zip;
        turn.test = Test::Turn;
        turn.first_ms = {10, 20, 30};
        turn.done_ms = {15, 25, 35};
        turn.failures = 1;
        turn.notes = {QStringLiteral("Home did not show the first page"),
                      QStringLiteral("no window within 30 s"),
                      QStringLiteral("Home did not show the first page")};
        turn.peak_commit_mb = 400;
        turn.end_commit_mb = 300;
        turn.peak_working_set_mb = 350;
        turn.end_working_set_mb = 250;
        Measurement hold;
        hold.test = Test::Hold;
        hold.pages = {200, 210};
        hold.advanced = {76, -1, 70};
        hold.after_ms = {100, 300};
        hold.key_downs = 290;
        const QStringList lines = FormatSummary({turn, hold});
        const QString text = lines.join(QLatin1Char('\n'));
        QVERIFY2(lines.size() == 8, qPrintable(text));
        // The medians and p90s under their heads.
        QCOMPARE(lines.at(1),
                 QString(37, QLatin1Char(' ')) + QStringLiteral("median   p90     median   p90"));
        QVERIFY2(lines.at(2).startsWith(QStringLiteral("Honeyview 5.53   zip    turn      4")),
                 qPrintable(text));
        QCOMPARE(lines.at(2).mid(37, 12), QStringLiteral("    20    30"));
        QCOMPARE(lines.at(2).mid(37 + 17, 12), QStringLiteral("    25    35"));
        QVERIFY2(lines.at(2).contains(QStringLiteral("400 at most, 300 after turning")),
                 qPrintable(text));
        QVERIFY2(lines.at(2).contains(QStringLiteral("1 of 4 runs did not finish")),
                 qPrintable(text));
        QVERIFY2(lines.at(3).startsWith(QStringLiteral("Tsuzuku          folder hold      2")),
                 qPrintable(text));
        QVERIFY2(lines.at(3).contains(QStringLiteral(
                     "went on 73 pages for 290 key-downs, showed 205; settled 200 ms after")),
                 qPrintable(text));
        QVERIFY2(text.endsWith(QStringLiteral("\n\nNotes:\n"
                                              "Honeyview 5.53 zip turn: Home did not show the "
                                              "first page (2 times)\n"
                                              "Honeyview 5.53 zip turn: no window within 30 s")),
                 qPrintable(text));
    }

    void toJson_measurement_hasEachRunAndItsStatistics()
    {
        Measurement last;
        last.viewer = Viewer::MangaMeeya;
        last.test = Test::Last;
        last.done_ms = {100, 300, 200};
        const QJsonObject json =
            ToJson({last}, QJsonObject{{QStringLiteral("screen"), QStringLiteral("3840x2160")}});
        QCOMPARE(json.value(QStringLiteral("environment"))
                     .toObject()
                     .value(QStringLiteral("screen"))
                     .toString(),
                 QStringLiteral("3840x2160"));
        const QJsonObject measurement =
            json.value(QStringLiteral("measurements")).toArray().at(0).toObject();
        QCOMPARE(measurement.value(QStringLiteral("viewer")).toString(),
                 QStringLiteral("MangaMeeyaCE"));
        QCOMPARE(measurement.value(QStringLiteral("data")).toString(), QStringLiteral("folder"));
        QCOMPARE(measurement.value(QStringLiteral("test")).toString(), QStringLiteral("last"));
        QCOMPARE(measurement.value(QStringLiteral("done_ms")).toArray().size(), 3);
        QCOMPARE(measurement.value(QStringLiteral("done"))
                     .toObject()
                     .value(QStringLiteral("median"))
                     .toDouble(),
                 200.0);
        QVERIFY(!measurement.contains(QStringLiteral("memory_mib")));
        QVERIFY(!measurement.contains(QStringLiteral("pages")));
    }

    void toJson_hold_hasThePagesShownAndReached()
    {
        Measurement hold;
        hold.test = Test::Hold;
        hold.name = QStringLiteral("Honeyview 5.32");
        hold.pages = {30, 31};
        hold.advanced = {76, -1};
        const QJsonObject measurement = ToJson({hold}, QJsonObject())
                                            .value(QStringLiteral("measurements"))
                                            .toArray()
                                            .at(0)
                                            .toObject();
        QCOMPARE(measurement.value(QStringLiteral("viewer")).toString(),
                 QStringLiteral("Honeyview 5.32"));
        QCOMPARE(measurement.value(QStringLiteral("pages")).toArray().size(), 2);
        QCOMPARE(measurement.value(QStringLiteral("advanced")).toArray().at(0).toInt(), 76);
        QCOMPARE(measurement.value(QStringLiteral("advanced")).toArray().at(1).toInt(), -1);
    }
};

}  // namespace tsuzuku::viewer_bench

QTEST_GUILESS_MAIN(tsuzuku::viewer_bench::TestViewerBench)
#include "test_ViewerBench.moc"
