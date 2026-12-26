#include <QBuffer>
#include <QColor>
#include <QImage>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTest>

#include <algorithm>
#include <memory>

#include "../image/TestImages.h"
#include "../vfs/FakeBackend.h"
#include "image/ImageLoader.h"
#include "image/ThumbnailService.h"
#include "ui/PageSliderPreview.h"
#include "utils/TaskScheduler.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

class TestPageSliderPreview : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void targetSizeFor_viewHeight_isAThumbnailStepWithinAQuarter_data();
    void targetSizeFor_viewHeight_isAThumbnailStepWithinAQuarter();
    void setTarget_middle_isInTheMiddleWithAsManyPagesOnEitherSide();
    void places_targetLargerThanTheOthers_byAThird();
    void places_width_decidesHowManyWholeThumbnailsFit();
    void placeAt_thumbnailOrItsNumber_itsPlaceNotTheEmptyOnes();
    void setClickable_aPlaceLitAndClicked();
    void setClickable_draggedAcross_theThumbnailsFollowAPlaceAtATime();
    void setClickable_pressedWhereThereIsNoPlace_emptyClickedUnlessDragged();
    void setTarget_nearTheEnds_leavesThePlacesBeyondEmpty();
    void places_rightToLeftLayout_stillGoLeftToRight();
    void sizeHint_isAsHighAsTheTargetAndItsNumber();
    void setTarget_asksTheServiceForThePlacesOnly();
    void thumbnailMade_isDrawn();
    void thumbnailFailed_drawsTheIconOfWhy();
    void thumbnailOnlyInTheCloud_drawsTheCloud();
    void shownAgain_whatIsOnlyInTheCloudIsCheckedAgain();
    void thumbnailTooLarge_drawsTheIconOfTheLimit();
    void setSpreads_eachPlaceIsASpreadAsWideAsTwoPages();
    void pageRects_eachSlotAsHighAsTheOtherInTheReadingDirection();
    void pageRects_pageAlone_asHighAsThePagesWider();
    void spreadsDrawn_pagesSideBySideTheBlankPageWhiteOnTheDarkStrip();
    void setSpreads_asksTheServiceForThePagesOfThePlaces();
    void setSpreads_none_eachPlaceIsAPageAgain();

private:
    // The pages of folder, as the preview mode has them.
    QList<VfsNode> Pages(const QString& folder) const
    {
        return vfs_->List(VfsPath{folder, QString()}).nodes;
    }
    // Shows the strip at width, not on the screen, for the pages of folder
    // with target in the middle.
    void ShowWith(int width, const QString& folder, int target);
    // The spreads of spreads_folder_, as the double page pairs its pages
    // when right to left: 1 | 2 3 | 4 5 | 6 (wide) | 7 and a blank page | 8.
    static QList<Spread> SpreadsOfTheSpreadsFolder()
    {
        return {Spread{0, 1, -1}, Spread{1, 2, -1}, Spread{3, 2, -1},
                Spread{5, 1, -1}, Spread{6, 1, 1},  Spread{7, 1, -1}};
    }
    // The colour of page index of spreads_folder_: each its own.
    static QColor ColourOfPage(int index) { return QColor::fromHsv(index * 40, 255, 200); }
    // Whether the place (in the order of GetPlaces()) has a pixel of colour
    // in grab, the strip's.
    bool PlaceHas(const QImage& grab, int place, const QColor& colour) const
    {
        // The place in the grab's physical pixels.
        const QRectF logical = strip_->GetPlaceRect(place);
        const qreal scale = grab.devicePixelRatio();
        const QRect rect(QRectF(logical.topLeft() * scale, logical.size() * scale).toRect());
        for (int y = rect.top(); y <= rect.bottom(); ++y) {
            for (int x = rect.left(); x <= rect.right(); ++x) {
                if (grab.pixelColor(x, y) == colour) {
                    return true;
                }
            }
        }
        return false;
    }

    // 300 pages whose files are missing (their thumbnails fail at once), and
    // 9 real images; and 8 pages of 30 x 40 but the sixth, of 56 x 40, each
    // of its own colour; and a page of a format without a decoder (HEIC)
    // before a damaged one.
    const QString many_ = QStringLiteral("D:/many");
    const QString failing_ = QStringLiteral("D:/failing");
    const QString pictures_ = QStringLiteral("D:/pictures");
    const QString spreads_folder_ = QStringLiteral("D:/spreads");
    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ImageLoader> loader_;
    std::unique_ptr<TaskScheduler> scheduler_;
    std::unique_ptr<ThumbnailService> service_;
    std::unique_ptr<PageSliderPreview> strip_;
};

void TestPageSliderPreview::init()
{
    backend_ = std::make_unique<FakeBackend>();
    QList<FakeBackend::Entry> pages;
    for (int i = 1; i <= 300; ++i) {
        pages.append({QStringLiteral("%1.jpg").arg(i, 3, 10, QLatin1Char('0'))});
    }
    backend_->AddFolder(many_, pages);
    QList<FakeBackend::Entry> pictures;
    for (int i = 1; i <= 9; ++i) {
        const QString name = QStringLiteral("%1.png").arg(i, 2, 10, QLatin1Char('0'));
        pictures.append({name});
        backend_->AddFile(pictures_ + u'/' + name, ReadTestImage(QStringLiteral("png/rgb.png")));
    }
    backend_->AddFolder(pictures_, pictures);
    QList<FakeBackend::Entry> spread_pages;
    for (int i = 0; i < 8; ++i) {
        const QString name = QStringLiteral("%1.png").arg(i + 1, 2, 10, QLatin1Char('0'));
        spread_pages.append({name});
        QImage image(i == 5 ? QSize(56, 40) : QSize(30, 40), QImage::Format_RGB32);
        image.fill(ColourOfPage(i));
        QByteArray bytes;
        QBuffer buffer(&bytes);
        buffer.open(QIODevice::WriteOnly);
        QVERIFY(image.save(&buffer, "PNG"));
        backend_->AddFile(spreads_folder_ + u'/' + name, bytes);
    }
    backend_->AddFolder(spreads_folder_, spread_pages);
    backend_->AddFile(failing_ + QStringLiteral("/01.jpg"),
                      ReadTestImage(QStringLiteral("other/heic-header.heic")));
    backend_->AddFile(failing_ + QStringLiteral("/02.jpg"),
                      ReadTestImage(QStringLiteral("broken/jpeg-corrupt.jpg")));
    backend_->AddFolder(failing_, {{QStringLiteral("01.jpg")}, {QStringLiteral("02.jpg")}});
    vfs_ = std::make_unique<Vfs>(*backend_);
    loader_ = std::make_unique<ImageLoader>(*vfs_);
    scheduler_ = std::make_unique<TaskScheduler>(2);
    service_ = std::make_unique<ThumbnailService>(*vfs_, *loader_, *scheduler_);
    strip_ = std::make_unique<PageSliderPreview>();
    strip_->SetThumbnailService(service_.get());
    strip_->setAttribute(Qt::WA_DontShowOnScreen);
}

void TestPageSliderPreview::cleanup()
{
    strip_.reset();
    service_.reset();
    scheduler_.reset();  // waits for the tasks, which use the loader
    loader_.reset();
    vfs_.reset();
    backend_.reset();
}

void TestPageSliderPreview::ShowWith(int width, const QString& folder, int target)
{
    strip_->SetTargetSize(PageSliderPreview::kMinTargetSize);
    strip_->resize(width, strip_->sizeHint().height());
    strip_->SetPages(Pages(folder), target);
    strip_->show();
}

void TestPageSliderPreview::targetSizeFor_viewHeight_isAThumbnailStepWithinAQuarter_data()
{
    // M7-R2: a step of the thumbnail size, so that the thumbnails made for
    // one size of the window serve the others of the same step, and the
    // thumbnail mode's of that size too.
    QTest::addColumn<int>("view_height");
    QTest::addColumn<int>("size");
    QTest::newRow("small view: the smallest") << 300 << 128;
    QTest::newRow("a quarter on a step") << 640 << 160;
    QTest::newRow("a quarter between steps") << 760 << 160;
    QTest::newRow("a quarter") << 800 << 200;
    QTest::newRow("large view: the largest") << 1400 << 200;
}

void TestPageSliderPreview::targetSizeFor_viewHeight_isAThumbnailStepWithinAQuarter()
{
    QFETCH(int, view_height);
    QFETCH(int, size);
    QCOMPARE(PageSliderPreview::TargetSizeFor(view_height), size);
}

void TestPageSliderPreview::setTarget_middle_isInTheMiddleWithAsManyPagesOnEitherSide()
{
    ShowWith(1000, many_, 0);
    strip_->SetTarget(94);  // page 95
    QCOMPARE(strip_->GetTarget(), 94);
    const QList<int> places = strip_->GetPlaces();
    QVERIFY(places.size() >= 3);
    QCOMPARE(places.size() % 2, 1);
    const int middle = int(places.size() / 2);
    QCOMPARE(places.at(middle), 94);
    for (int place = 0; place < places.size(); ++place) {
        QCOMPARE(places.at(place), 94 - middle + place);  // the numbers go up to the right
    }
    // The target's in the middle of the width.
    const QRect target = strip_->GetPlaceRect(middle);
    QVERIFY(std::abs(target.center().x() - strip_->width() / 2) <= 1);
}

void TestPageSliderPreview::places_targetLargerThanTheOthers_byAThird()
{
    ShowWith(1000, many_, 94);
    const int middle = int(strip_->GetPlaces().size() / 2);
    const QRect target = strip_->GetPlaceRect(middle);
    const QRect side = strip_->GetPlaceRect(middle + 1);
    QCOMPARE(target.height(), PageSliderPreview::kMinTargetSize);
    QCOMPARE(side.height(), PageSliderPreview::kMinTargetSize * 2 / 3);
    QCOMPARE(side.center().y(), target.center().y());  // level with it
    QVERIFY(side.left() > target.right());
    QVERIFY(strip_->GetPlaceRect(middle - 1).right() < target.left());
}

void TestPageSliderPreview::places_width_decidesHowManyWholeThumbnailsFit()
{
    ShowWith(1000, many_, 150);
    const qsizetype wide = strip_->GetPlaces().size();
    strip_->resize(500, strip_->height());
    const qsizetype narrow = strip_->GetPlaces().size();
    QVERIFY(narrow < wide);
    QVERIFY(narrow >= 3);
    // Only whole thumbnails, and as many as fit: there is no room for one
    // more on either side.
    const int last = int(narrow - 1);
    const QRect first = strip_->GetPlaceRect(0);
    QVERIFY(first.left() >= 0);
    QVERIFY(strip_->GetPlaceRect(last).right() < strip_->width());
    QVERIFY(first.left() < 2 * first.width());
    // Too narrow for anything but the target.
    strip_->resize(PageSliderPreview::kMinTargetSize, strip_->height());
    QCOMPARE(strip_->GetPlaces(), QList<int>{150});
}

// docs/milestones/M29.5-tree-jump-redo.md, 設計重點 1: what a click goes to
// while the keys operate the page slider.
void TestPageSliderPreview::placeAt_thumbnailOrItsNumber_itsPlaceNotTheEmptyOnes()
{
    ShowWith(1000, many_, 0);  // the first page: the places on its left empty
    const int middle = int(strip_->GetPlaces().size() / 2);
    QVERIFY(middle > 0);
    const QRect target = strip_->GetPlaceRect(middle);
    QCOMPARE(strip_->PlaceAt(target.center()), middle);
    const QRect next = strip_->GetPlaceRect(middle + 1);
    QCOMPARE(strip_->PlaceAt(next.center()), middle + 1);
    // Its number, under the target's thumbnail as all the numbers.
    QCOMPARE(strip_->PlaceAt(QPoint(next.center().x(), target.bottom() + 8)), middle + 1);
    // An empty place; above the thumbnails.
    QCOMPARE(strip_->PlaceAt(strip_->GetPlaceRect(middle - 1).center()), -1);
    QCOMPARE(strip_->PlaceAt(QPoint(target.center().x(), 1)), -1);
}

void TestPageSliderPreview::setClickable_aPlaceLitAndClicked()
{
    ShowWith(1000, many_, 10);
    // As the slider is dragged: the mouse goes through.
    QVERIFY(strip_->testAttribute(Qt::WA_TransparentForMouseEvents));
    strip_->SetClickable(true);
    QVERIFY(!strip_->testAttribute(Qt::WA_TransparentForMouseEvents));
    const int middle = int(strip_->GetPlaces().size() / 2);
    const QPoint on = strip_->GetPlaceRect(middle - 1).center();
    // Through its window, as the system's: for a widget, QTest moves the
    // cursor instead.
    QTest::mouseMove(strip_->windowHandle(), on);
    QCOMPARE(strip_->GetHoveredPlace(), middle - 1);
    QCOMPARE(strip_->cursor().shape(), Qt::PointingHandCursor);
    QSignalSpy clicked(strip_.get(), &PageSliderPreview::PlaceClicked);
    QTest::mouseClick(strip_.get(), Qt::LeftButton, {}, on);
    QCOMPARE(clicked.count(), 1);
    QCOMPARE(clicked.first().first().toInt(), 9);  // the page before the target
    // Not a place: nothing.
    QTest::mouseClick(strip_.get(), Qt::LeftButton, {}, QPoint(on.x(), 1));
    QCOMPARE(clicked.count(), 1);
    strip_->SetClickable(false);
    QVERIFY(strip_->testAttribute(Qt::WA_TransparentForMouseEvents));
    QCOMPARE(strip_->GetHoveredPlace(), -1);
}

void TestPageSliderPreview::setClickable_draggedAcross_theThumbnailsFollowAPlaceAtATime()
{
    // Pressed and dragged across (docs/milestones/M29.5-tree-jump-redo.md,
    // M29.5-01): a place for each side place's width and gap, leftwards the
    // next pages to the middle, with a closed hand; let go, nothing clicked.
    ShowWith(1000, many_, 10);
    strip_->SetClickable(true);
    QSignalSpy dragged(strip_.get(), &PageSliderPreview::TargetDragged);
    QSignalSpy clicked(strip_.get(), &PageSliderPreview::PlaceClicked);
    QSignalSpy empty(strip_.get(), &PageSliderPreview::EmptyClicked);
    // The owner sets the target, as the page slider's handle moves.
    connect(strip_.get(), &PageSliderPreview::TargetDragged, strip_.get(),
            &PageSliderPreview::SetTarget);
    const int middle = int(strip_->GetPlaces().size() / 2);
    const int step =
        strip_->GetPlaceRect(middle + 2).left() - strip_->GetPlaceRect(middle + 1).left();
    QVERIFY(step > 0);
    const QPoint start = strip_->GetPlaceRect(middle).center();
    QTest::mousePress(strip_.get(), Qt::LeftButton, {}, start);
    // Less than the distance of a drag: still a press.
    QTest::mouseMove(strip_.get(), start - QPoint(2, 0));
    QCOMPARE(dragged.count(), 0);
    QTest::mouseMove(strip_.get(), start - QPoint(2 * step + step / 4, 0));
    QCOMPARE(strip_->cursor().shape(), Qt::ClosedHandCursor);
    QVERIFY(!dragged.isEmpty());
    QCOMPARE(dragged.last().first().toInt(), 12);
    QCOMPARE(strip_->GetPlaces().at(middle), 12);
    // Back past where it was pressed: the pages before.
    QTest::mouseMove(strip_.get(), start + QPoint(3 * step, 0));
    QCOMPARE(dragged.last().first().toInt(), 7);
    // Out of them, on: still the drag's.
    QTest::mouseMove(strip_.get(), QPoint(start.x() + 4 * step, strip_->height() + 40));
    QCOMPARE(dragged.last().first().toInt(), 6);
    QTest::mouseRelease(strip_.get(), Qt::LeftButton, {}, strip_->GetPlaceRect(middle).center());
    QCOMPARE(clicked.count(), 0);
    QCOMPARE(empty.count(), 0);
    QCOMPARE(strip_->GetPlaces().at(middle), 6);
    QCOMPARE(strip_->cursor().shape(), Qt::PointingHandCursor);  // over a place again
    // Not past the first page.
    QTest::mousePress(strip_.get(), Qt::LeftButton, {}, start);
    QTest::mouseMove(strip_.get(), start + QPoint(20 * step, 0));
    QTest::mouseRelease(strip_.get(), Qt::LeftButton, {}, start + QPoint(20 * step, 0));
    QCOMPARE(dragged.last().first().toInt(), 0);
    QCOMPARE(clicked.count(), 0);
}

void TestPageSliderPreview::setClickable_pressedWhereThereIsNoPlace_emptyClickedUnlessDragged()
{
    ShowWith(1000, many_, 0);  // the places before the first page empty
    strip_->SetClickable(true);
    QSignalSpy clicked(strip_.get(), &PageSliderPreview::PlaceClicked);
    QSignalSpy empty(strip_.get(), &PageSliderPreview::EmptyClicked);
    const int middle = int(strip_->GetPlaces().size() / 2);
    QCOMPARE(strip_->GetPlaces().at(middle - 1), -1);
    const QPoint none = strip_->GetPlaceRect(middle - 1).center();
    QTest::mouseClick(strip_.get(), Qt::LeftButton, {}, none);
    QCOMPARE(empty.count(), 1);
    QCOMPARE(clicked.count(), 0);
    // A place: clicked, not empty.
    QTest::mouseClick(strip_.get(), Qt::LeftButton, {}, strip_->GetPlaceRect(middle + 1).center());
    QCOMPARE(clicked.count(), 1);
    QCOMPARE(empty.count(), 1);
    // Pressed where there is none, then dragged: a drag, nothing clicked.
    QTest::mousePress(strip_.get(), Qt::LeftButton, {}, none);
    QTest::mouseMove(strip_.get(), none - QPoint(60, 0));
    QTest::mouseRelease(strip_.get(), Qt::LeftButton, {}, none - QPoint(60, 0));
    QCOMPARE(empty.count(), 1);
    QCOMPARE(clicked.count(), 1);
}

void TestPageSliderPreview::setTarget_nearTheEnds_leavesThePlacesBeyondEmpty()
{
    ShowWith(1000, many_, 10);
    strip_->SetTarget(0);
    QList<int> places = strip_->GetPlaces();
    const int middle = int(places.size() / 2);
    QCOMPARE(places.at(middle), 0);
    for (int place = 0; place < middle; ++place) {
        QCOMPARE(places.at(place), -1);
    }
    QCOMPARE(places.at(middle + 1), 1);

    strip_->SetTarget(299);
    places = strip_->GetPlaces();
    QCOMPARE(places.at(middle), 299);
    QCOMPARE(places.at(middle - 1), 298);
    for (int place = middle + 1; place < places.size(); ++place) {
        QCOMPARE(places.at(place), -1);
    }
    // Out of range: the nearest page.
    strip_->SetTarget(500);
    QCOMPARE(strip_->GetTarget(), 299);
}

void TestPageSliderPreview::places_rightToLeftLayout_stillGoLeftToRight()
{
    // As the page slider: whatever the reading direction or the language.
    strip_->setLayoutDirection(Qt::RightToLeft);
    ShowWith(1000, many_, 94);
    const QList<int> places = strip_->GetPlaces();
    QVERIFY(std::is_sorted(places.cbegin(), places.cend()));
    const int middle = int(places.size() / 2);
    QVERIFY(strip_->GetPlaceRect(middle + 1).left() > strip_->GetPlaceRect(middle).right());
}

void TestPageSliderPreview::sizeHint_isAsHighAsTheTargetAndItsNumber()
{
    strip_->SetTargetSize(200);
    const int height = strip_->sizeHint().height();
    QVERIFY(height > 200 + strip_->fontMetrics().height());
    QVERIFY(height < 200 + 3 * strip_->fontMetrics().height() + 32);
    strip_->SetTargetSize(PageSliderPreview::kMaxTargetSize);
    QCOMPARE(strip_->sizeHint().height(), height + PageSliderPreview::kMaxTargetSize - 200);
    // Within the limits.
    strip_->SetTargetSize(1000);
    QCOMPARE(strip_->GetTargetSize(), PageSliderPreview::kMaxTargetSize);
}

void TestPageSliderPreview::setTarget_asksTheServiceForThePlacesOnly()
{
    // The pages of many_ fail at once: what was asked for is known by the
    // results.
    const QList<VfsNode> pages = Pages(many_);
    QSignalSpy changed(service_.get(), &ThumbnailService::ThumbnailChanged);
    ShowWith(1000, many_, 150);
    const QList<int> places = strip_->GetPlaces();
    QTRY_COMPARE(changed.count(), int(places.size()));
    const QSize box = strip_->GetThumbnailBox();
    QCOMPARE(box, QSize(qRound(PageSliderPreview::kMinTargetSize * strip_->devicePixelRatioF()),
                        qRound(PageSliderPreview::kMinTargetSize * strip_->devicePixelRatioF())));
    for (const int page : places) {
        QVERIFY2(service_->Find(pages.at(page), box) != nullptr, qPrintable(pages.at(page).name));
    }
    QVERIFY(service_->Find(pages.at(places.first() - 1), box) == nullptr);
    QVERIFY(service_->Find(pages.at(places.last() + 1), box) == nullptr);

    // On by a page: the one that comes in on the right.
    strip_->SetTarget(151);
    QTRY_COMPARE(changed.count(), int(places.size()) + 1);
    QVERIFY(service_->Find(pages.at(places.last() + 1), box) != nullptr);
}

void TestPageSliderPreview::thumbnailMade_isDrawn()
{
    // The 64 x 48 test image: its four quarters in the middle of the target.
    QSignalSpy changed(service_.get(), &ThumbnailService::ThumbnailChanged);
    ShowWith(1000, pictures_, 4);
    const QList<int> places = strip_->GetPlaces();
    const int shown =
        int(std::count_if(places.cbegin(), places.cend(), [](int page) { return page >= 0; }));
    QCOMPARE(shown, 9);  // the places beyond the ends are empty
    QTRY_COMPARE(changed.count(), shown);
    // In its physical pixels, not enlarged, in the middle of the target.
    const QImage grab = strip_->grab().toImage();
    const QRectF target = strip_->GetPlaceRect(int(places.size() / 2));
    const QPoint corner = (target.center() * grab.devicePixelRatio()).toPoint() - QPoint(32, 24);
    const QImage reference = LoadReference(QStringLiteral("reference/pattern-rgb.png"));
    // Each quarter, a little inside it.
    for (const QPoint point : {QPoint(16, 12), QPoint(48, 12), QPoint(16, 36), QPoint(48, 36)}) {
        QCOMPARE(grab.pixelColor(corner + point).rgb(), reference.pixelColor(point).rgb());
    }
}

void TestPageSliderPreview::thumbnailFailed_drawsTheIconOfWhy()
{
    // A page not supported has its own icon, not the error icon
    // (docs/milestones/M17-rar-7z.md, M17-02).
    const QColor unsupported(0xBF, 0x88, 0x03);
    const QColor error(0xF8, 0x51, 0x49);
    QSignalSpy changed(service_.get(), &ThumbnailService::ThumbnailChanged);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    ShowWith(1000, failing_, 0);
    QTRY_COMPARE(changed.count(), 2);
    const QImage grab = strip_->grab().toImage();
    const auto has = [this, &grab](int place, const QColor& colour) {
        // The place in the grab's physical pixels.
        const QRectF logical = strip_->GetPlaceRect(place);
        const qreal scale = grab.devicePixelRatio();
        const QRect rect(QRectF(logical.topLeft() * scale, logical.size() * scale).toRect());
        for (int y = rect.top(); y <= rect.bottom(); ++y) {
            for (int x = rect.left(); x <= rect.right(); ++x) {
                if (grab.pixelColor(x, y) == colour) {
                    return true;
                }
            }
        }
        return false;
    };
    const int middle = int(strip_->GetPlaces().size() / 2);  // page 1, then page 2
    QVERIFY(has(middle, unsupported));
    QVERIFY(!has(middle, error));
    QVERIFY(has(middle + 1, error));
    QVERIFY(!has(middle + 1, unsupported));
}

void TestPageSliderPreview::thumbnailOnlyInTheCloud_drawsTheCloud()
{
    // A page only in the cloud is not read, and has not failed
    // (docs/milestones/M25-fixes-and-release.md, M25-01): the cloud, as the
    // thumbnail mode marks it (cloud.svg's fill), not the error icon.
    const QColor cloud(0x7C, 0xC4, 0xF4);
    const QColor error(0xF8, 0x51, 0x49);
    backend_->SetOnlyInTheCloud(pictures_ + QStringLiteral("/02.png"));
    ShowWith(1000, pictures_, 0);
    const QList<VfsNode> pages = Pages(pictures_);
    const QList<int> places = strip_->GetPlaces();
    const QSize box = strip_->GetThumbnailBox();
    QTRY_VERIFY(std::all_of(places.cbegin(), places.cend(), [this, &pages, box](int page) {
        return page < 0 || service_->Find(pages.at(page), box) != nullptr;
    }));
    QVERIFY(service_->Find(pages.at(1), box)->only_in_the_cloud);
    const QImage grab = strip_->grab().toImage();
    const int middle = int(places.size() / 2);  // page 1, then page 2
    QVERIFY(PlaceHas(grab, middle + 1, cloud));
    QVERIFY(!PlaceHas(grab, middle + 1, error));
    QVERIFY(!PlaceHas(grab, middle, cloud));  // page 1 is not in the cloud
}

void TestPageSliderPreview::shownAgain_whatIsOnlyInTheCloudIsCheckedAgain()
{
    // Each drag (M25-01): a page shown since the last one was downloaded, and
    // has its thumbnail now, not the cloud it had.
    backend_->SetOnlyInTheCloud(pictures_ + QStringLiteral("/02.png"));
    ShowWith(1000, pictures_, 0);
    const VfsNode page = Pages(pictures_).at(1);
    const QSize box = strip_->GetThumbnailBox();
    QTRY_VERIFY(service_->Find(page, box) != nullptr);
    QVERIFY(service_->Find(page, box)->only_in_the_cloud);

    strip_->hide();  // the drag ends; the page is shown, and so downloaded
    backend_->SetLocal(pictures_ + QStringLiteral("/02.png"));
    strip_->show();  // the next drag
    QTRY_VERIFY(service_->Find(page, box) != nullptr && !service_->Find(page, box)->image.isNull());
}

void TestPageSliderPreview::thumbnailTooLarge_drawsTheIconOfTheLimit()
{
    // More pixels than the limit of the settings (docs/milestones/
    // M25-fixes-and-release.md, M25-02, the owner): expected, the limit's
    // icon (its blue), not the error icon.
    const QColor too_large(0x37, 0x94, 0xFF);
    const QColor error(0xF8, 0x51, 0x49);
    loader_->SetMaxPixels(64 * 48 - 1);  // the pictures are 64 x 48
    ShowWith(1000, pictures_, 0);
    const QList<VfsNode> pages = Pages(pictures_);
    const QList<int> places = strip_->GetPlaces();
    const QSize box = strip_->GetThumbnailBox();
    QTRY_VERIFY(std::all_of(places.cbegin(), places.cend(), [this, &pages, box](int page) {
        return page < 0 || service_->Find(pages.at(page), box) != nullptr;
    }));
    const QImage grab = strip_->grab().toImage();
    const int middle = int(places.size() / 2);  // the target, page 1, then page 2
    for (const int place : {middle, middle + 1}) {
        QVERIFY(PlaceHas(grab, place, too_large));
        QVERIFY(!PlaceHas(grab, place, error));
    }
}

void TestPageSliderPreview::setSpreads_eachPlaceIsASpreadAsWideAsTwoPages()
{
    // The double page (M13, 圖 7): a place for each spread, as the page
    // slider has a position for each.
    strip_->SetSpreads(SpreadsOfTheSpreadsFolder(), ReadingDirection::RightToLeft);
    ShowWith(1400, spreads_folder_, 2);  // pages 4-5
    const QList<int> places = strip_->GetPlaces();
    const int middle = int(places.size() / 2);
    QCOMPARE(places.at(middle), 2);
    for (int place = 0; place < places.size(); ++place) {
        const int spread = 2 - middle + place;
        QCOMPARE(places.at(place), spread >= 0 && spread < 6 ? spread : -1);
    }
    // Each as wide as two pages of 3:4.
    const int target_size = PageSliderPreview::kMinTargetSize;
    const int side_size = target_size * 2 / 3;
    QCOMPARE(strip_->GetPlaceRect(middle).size(), QSize(2 * (target_size * 3 / 4), target_size));
    QCOMPARE(strip_->GetPlaceRect(middle + 1).size(), QSize(2 * (side_size * 3 / 4), side_size));
    QCOMPARE(strip_->sizeHint().width(), 2 * (target_size * 3 / 4) + 16);
    // The pages side by side have the thumbnail mode's thumbnails (they serve
    // both); a page alone, as large as the target's place: a wide page is as
    // high as the pages.
    const qreal ratio = strip_->devicePixelRatioF();
    const int box = qRound(target_size * ratio);
    QCOMPARE(strip_->GetThumbnailBox(), QSize(box, box));
    QCOMPARE(strip_->GetAloneThumbnailBox(), QSize(qRound(2 * (target_size * 3 / 4) * ratio), box));
    // Under each, its pages' numbers, the blank page not counted.
    QCOMPARE(strip_->GetPlaceText(middle), QString::fromUtf8("4–5"));
    QCOMPARE(strip_->GetPlaceText(middle - 1), QString::fromUtf8("2–3"));
    QCOMPARE(strip_->GetPlaceText(middle - 2), QStringLiteral("1"));
    QCOMPARE(strip_->GetPlaceText(middle + 2), QStringLiteral("7"));
    QCOMPARE(strip_->GetPlaceText(middle - 3), QString());  // beyond the first
    // Out of range: the nearest spread.
    strip_->SetTarget(10);
    QCOMPARE(strip_->GetTarget(), 5);
}

void TestPageSliderPreview::pageRects_eachSlotAsHighAsTheOtherInTheReadingDirection()
{
    strip_->SetSpreads(SpreadsOfTheSpreadsFolder(), ReadingDirection::RightToLeft);
    ShowWith(1000, spreads_folder_, 1);  // pages 2-3
    const int middle = int(strip_->GetPlaces().size() / 2);
    const QRect place = strip_->GetPlaceRect(middle);
    // Right to left: the first on the right, touching the second; as high
    // as the place, filling it (two pages of 3:4).
    QList<QRectF> rects = strip_->GetPageRects(middle);
    QCOMPARE(rects.size(), 2);
    QCOMPARE(rects.at(0).height(), double(place.height()));
    QCOMPARE(rects.at(1).height(), double(place.height()));
    QCOMPARE(rects.at(1).right(), rects.at(0).left());
    QCOMPARE(rects.at(1).left(), double(place.left()));
    QCOMPARE(rects.at(0).right(), double(place.left() + place.width()));
    QCOMPARE(rects.at(0).top(), double(place.top()));
    // Left to right: the first on the left.
    strip_->SetSpreads(SpreadsOfTheSpreadsFolder(), ReadingDirection::LeftToRight);
    rects = strip_->GetPageRects(middle);
    QCOMPARE(rects.size(), 2);
    QCOMPARE(rects.at(0).left(), double(place.left()));
    QCOMPARE(rects.at(0).right(), rects.at(1).left());
    // None for a place beyond the pages.
    strip_->SetTarget(0);
    QVERIFY(strip_->GetPageRects(middle - 1).isEmpty());
}

void TestPageSliderPreview::pageRects_pageAlone_asHighAsThePagesWider()
{
    // The wide page (56 x 40) alone: as high as the pages, wider, once its
    // thumbnail tells its shape; the cover alone, as high, as wide as a page.
    QSignalSpy changed(service_.get(), &ThumbnailService::ThumbnailChanged);
    strip_->SetSpreads(SpreadsOfTheSpreadsFolder(), ReadingDirection::RightToLeft);
    ShowWith(1400, spreads_folder_, 3);
    QTRY_COMPARE(changed.count(), 8);  // all of them fit
    const int middle = int(strip_->GetPlaces().size() / 2);
    const QRect target = strip_->GetPlaceRect(middle);
    const QList<QRectF> wide = strip_->GetPageRects(middle);
    QCOMPARE(wide.size(), 1);
    QCOMPARE(wide.at(0).height(), double(target.height()));
    QCOMPARE(wide.at(0).width(), target.height() * 56.0 / 40.0);
    QCOMPARE(wide.at(0).center().x(), QRectF(target).center().x());  // in the middle
    const QRect cover_place = strip_->GetPlaceRect(middle - 3);
    const QList<QRectF> cover = strip_->GetPageRects(middle - 3);
    QCOMPARE(cover.size(), 1);
    QCOMPARE(cover.at(0).height(), double(cover_place.height()));
    QCOMPARE(cover.at(0).width(), cover_place.height() * 30.0 / 40.0);
    // The pages alone have their thumbnails for the larger box; those side
    // by side, the thumbnail mode's.
    const QList<VfsNode> pages = Pages(spreads_folder_);
    const QSize alone = strip_->GetAloneThumbnailBox();
    const QSize square = strip_->GetThumbnailBox();
    QCOMPARE(service_->Find(pages.at(5), alone)->image.size(), QSize(56, 40));
    QVERIFY(service_->Find(pages.at(5), square) == nullptr);
    QVERIFY(service_->Find(pages.at(0), alone) != nullptr);
    QVERIFY(service_->Find(pages.at(1), square) != nullptr);
    QVERIFY(service_->Find(pages.at(1), alone) == nullptr);
    QVERIFY(service_->Find(pages.at(6), square) != nullptr);  // beside the blank page
}

void TestPageSliderPreview::spreadsDrawn_pagesSideBySideTheBlankPageWhiteOnTheDarkStrip()
{
    // Page 7 and the blank page after it, right to left: page 7 on the
    // right, the blank page on the left, as wide. The blank page as the
    // page shows it (docs/milestones/M30-startup-history.md, M30-22; M30-19):
    // white on the strip of the dark theme (until one is applied), black on
    // a light one (ColorsOfPages()).
    QSignalSpy changed(service_.get(), &ThumbnailService::ThumbnailChanged);
    strip_->SetSpreads(SpreadsOfTheSpreadsFolder(), ReadingDirection::RightToLeft);
    ShowWith(1400, spreads_folder_, 4);
    QTRY_COMPARE(changed.count(), 8);
    const int middle = int(strip_->GetPlaces().size() / 2);
    const QList<QRectF> blank = strip_->GetPageRects(middle);
    QCOMPARE(blank.size(), 2);
    QCOMPARE(blank.at(1).size(), blank.at(0).size());
    QCOMPARE(blank.at(1).right(), blank.at(0).left());
    const QImage grab = strip_->grab().toImage();
    const auto colour_at = [&grab](const QRectF& rect) {
        return grab.pixelColor((rect.center() * grab.devicePixelRatio()).toPoint()).rgb();
    };
    QCOMPARE(colour_at(blank.at(0)), ColourOfPage(6).rgb());
    QCOMPARE(colour_at(blank.at(1)), QColor(Qt::white).rgb());
    // Pages 2 and 3 three places before: 2 on the right.
    const QList<QRectF> pair = strip_->GetPageRects(middle - 3);
    QCOMPARE(pair.size(), 2);
    QCOMPARE(colour_at(pair.at(0)), ColourOfPage(1).rgb());
    QCOMPARE(colour_at(pair.at(1)), ColourOfPage(2).rgb());
    QVERIFY(pair.at(0).left() > pair.at(1).left());
}

void TestPageSliderPreview::setSpreads_asksTheServiceForThePagesOfThePlaces()
{
    // The 300 pages of many_ two by two: the pages of the places shown, for
    // the box of the spreads; they fail at once, so what was asked for is
    // known by the results.
    QList<Spread> spreads;
    for (int page = 0; page < 300; page += 2) {
        spreads.append(Spread{page, 2, -1});
    }
    const QList<VfsNode> pages = Pages(many_);
    QSignalSpy changed(service_.get(), &ThumbnailService::ThumbnailChanged);
    strip_->SetSpreads(spreads, ReadingDirection::RightToLeft);
    ShowWith(1000, many_, 75);  // pages 151-152
    const QList<int> places = strip_->GetPlaces();
    QTRY_COMPARE(changed.count(), 2 * int(places.size()));
    const QSize box = strip_->GetThumbnailBox();
    for (const int spread : places) {
        QVERIFY(service_->Find(pages.at(2 * spread), box) != nullptr);
        QVERIFY(service_->Find(pages.at(2 * spread + 1), box) != nullptr);
    }
    QVERIFY(service_->Find(pages.at(2 * places.first() - 1), box) == nullptr);
    QVERIFY(service_->Find(pages.at(2 * places.last() + 2), box) == nullptr);
}

void TestPageSliderPreview::setSpreads_none_eachPlaceIsAPageAgain()
{
    strip_->SetSpreads(SpreadsOfTheSpreadsFolder(), ReadingDirection::RightToLeft);
    ShowWith(1000, spreads_folder_, 1);
    strip_->SetSpreads({}, ReadingDirection::RightToLeft);
    const QList<int> places = strip_->GetPlaces();
    const int middle = int(places.size() / 2);
    QCOMPARE(places.at(middle), 1);  // page 2
    QCOMPARE(places.at(middle + 6), 7);
    QCOMPARE(strip_->GetPlaceRect(middle).width(), PageSliderPreview::kMinTargetSize * 3 / 4);
    QCOMPARE(strip_->GetPlaceText(middle), QStringLiteral("2"));
    QVERIFY(strip_->GetPageRects(middle).isEmpty());
    const QSize box = strip_->GetThumbnailBox();
    QCOMPARE(box.width(), box.height());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestPageSliderPreview)
#include "test_PageSliderPreview.moc"
