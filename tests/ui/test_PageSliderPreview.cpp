#include <QImage>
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
    void setTarget_nearTheEnds_leavesThePlacesBeyondEmpty();
    void places_rightToLeftLayout_stillGoLeftToRight();
    void sizeHint_isAsHighAsTheTargetAndItsNumber();
    void setTarget_asksTheServiceForThePlacesOnly();
    void thumbnailMade_isDrawn();

private:
    // The pages of folder, as the preview mode has them.
    QList<VfsNode> Pages(const QString& folder) const
    {
        return vfs_->List(VfsPath{folder, QString()}).nodes;
    }
    // Shows the strip at width, not on the screen, for the pages of folder
    // with target in the middle.
    void ShowWith(int width, const QString& folder, int target);

    // 300 pages whose files are missing (their thumbnails fail at once), and
    // 9 real images.
    const QString many_ = QStringLiteral("D:/many");
    const QString pictures_ = QStringLiteral("D:/pictures");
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

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestPageSliderPreview)
#include "test_PageSliderPreview.moc"
