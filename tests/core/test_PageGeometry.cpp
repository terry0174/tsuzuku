#include <QImage>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QTest>
#include <QTransform>

#include <cmath>

#include "core/PageGeometry.h"

namespace tsuzuku {

namespace {

// A geometry with a viewport of viewport logical pixels at device_pixel_ratio,
// showing a page of page pixels.
PageGeometry Make(QSize viewport, QSize page, DisplayMode mode = DisplayMode::FitWindow,
                  ReadingDirection direction = ReadingDirection::RightToLeft,
                  qreal device_pixel_ratio = 1.0)
{
    PageGeometry geometry;
    geometry.SetReadingDirection(direction);
    geometry.SetViewport(viewport, device_pixel_ratio);
    geometry.SetDisplayMode(mode);
    geometry.SetPage(page);
    return geometry;
}

ReadingDirection Direction(bool right_to_left)
{
    return right_to_left ? ReadingDirection::RightToLeft : ReadingDirection::LeftToRight;
}

// Whether value is a whole number, but for rounding errors.
bool IsWhole(double value)
{
    return std::abs(value - std::round(value)) < 1e-9;
}

}  // namespace

class TestPageGeometry : public QObject {
    Q_OBJECT

private slots:
    void nextZoomStep_scales_giveTheStepAbove_data();
    void nextZoomStep_scales_giveTheStepAbove();
    void previousZoomStep_scales_giveTheStepBelow_data();
    void previousZoomStep_scales_giveTheStepBelow();
    void rotated_quarterTurns_swapOnOddTurns_data();
    void rotated_quarterTurns_swapOnOddTurns();
    void rotatedRect_quarterTurns_followTheImage_data();
    void rotatedRect_quarterTurns_followTheImage();

    void setPage_fitWindow_showsTheWholePage_data();
    void setPage_fitWindow_showsTheWholePage();
    void setPage_fitWidthTallPage_scrollsDownFromTheTop();
    void setPage_fitWidthWidePage_centred();
    void setPage_fitHeightWidePage_startsAtTheReadingStart_data();
    void setPage_fitHeightWidePage_startsAtTheReadingStart();
    void setPage_originalSizeLargePage_startsAtTheTopOfTheReadingStart_data();
    void setPage_originalSizeLargePage_startsAtTheTopOfTheReadingStart();
    void setPage_originalSizeOnHighDpi_onePixelPerPhysicalPixel();
    void setPage_fitWindowOnHighDpi_scaleCountsPhysicalPixels();
    void setPage_emptySize_noPage();
    void setPage_afterZoomAndRotation_backToTheDisplayMode();

    void getPageRect_fractionalDevicePixelRatio_onWholePhysicalPixels();
    void getMaxScroll_fitWidthAtFractionalDevicePixelRatio_noSidewaysScroll();
    void setScroll_outOfRange_clamped();
    void scrollToStart_afterScrolling_backToTheReadingStart();

    void zoomTo_offCentreAnchor_keepsThePointUnderTheAnchor();
    void zoomTo_beyondTheLimits_clamped();
    void zoomTo_pageSmallerThanTheViewport_centred();
    void zoomIn_fromAFitScale_stepsThroughTheZoomSteps();
    void zoomIn_aboveTheLargestStep_unchanged();
    void setDisplayMode_afterAManualZoom_fitsAgainFromTheStart();

    void rotate_fitWindow_fitsTheTurnedPage();
    void rotate_quarterTurns_addUp();
    void rotate_originalSizeScrolled_keepsThePointAtTheCentre();

    void setViewport_fitWindow_fitsAgain();
    void setViewport_zoomedIn_keepsTheScaleAndTheCentre();
    void setViewport_scrolledToTheTop_staysAtTheTop();
    void setViewport_scrolledToTheEnd_staysAtTheEnd();

    void getPartInView_pageAllInView_isTheWholePage();
    void getPartInView_fitWidthTallPage_followsTheScroll();
    void getPartInView_margin_reachesBeyondTheViewWithinThePage();
    void getPartInView_highDpi_countsPhysicalPixels();
    void getPartInView_turnedPage_isInTheTurnedPage();
    void getPartInView_noViewportOrPage_isEmpty();
};

void TestPageGeometry::nextZoomStep_scales_giveTheStepAbove_data()
{
    QTest::addColumn<double>("scale");
    QTest::addColumn<double>("expected");
    QTest::newRow("between steps") << 0.6 << 0.67;
    QTest::newRow("on a step") << 0.67 << 0.75;
    QTest::newRow("just below a step") << 0.669 << 0.75;
    QTest::newRow("below the smallest") << 0.03 << 0.1;
    QTest::newRow("at the largest") << 8.0 << 8.0;
    QTest::newRow("above the largest") << 15.0 << 15.0;
}

void TestPageGeometry::nextZoomStep_scales_giveTheStepAbove()
{
    QFETCH(double, scale);
    QFETCH(double, expected);
    QCOMPARE(PageGeometry::NextZoomStep(scale), expected);
}

void TestPageGeometry::previousZoomStep_scales_giveTheStepBelow_data()
{
    QTest::addColumn<double>("scale");
    QTest::addColumn<double>("expected");
    QTest::newRow("between steps") << 0.6 << 0.5;
    QTest::newRow("on a step") << 0.67 << 0.5;
    QTest::newRow("just above a step") << 0.671 << 0.5;
    QTest::newRow("above the largest") << 15.0 << 8.0;
    QTest::newRow("at the smallest") << 0.1 << 0.1;
    QTest::newRow("below the smallest") << 0.03 << 0.03;
}

void TestPageGeometry::previousZoomStep_scales_giveTheStepBelow()
{
    QFETCH(double, scale);
    QFETCH(double, expected);
    QCOMPARE(PageGeometry::PreviousZoomStep(scale), expected);
}

void TestPageGeometry::rotated_quarterTurns_swapOnOddTurns_data()
{
    QTest::addColumn<int>("turns");
    QTest::addColumn<QSize>("expected");
    QTest::newRow("none") << 0 << QSize(100, 200);
    QTest::newRow("a quarter") << 1 << QSize(200, 100);
    QTest::newRow("a half") << 2 << QSize(100, 200);
    QTest::newRow("three quarters") << 3 << QSize(200, 100);
    QTest::newRow("a quarter back") << -1 << QSize(200, 100);
    QTest::newRow("five quarters") << 5 << QSize(200, 100);
}

void TestPageGeometry::rotated_quarterTurns_swapOnOddTurns()
{
    QFETCH(int, turns);
    QFETCH(QSize, expected);
    QCOMPARE(PageGeometry::Rotated(QSize(100, 200), turns), expected);
}

void TestPageGeometry::rotatedRect_quarterTurns_followTheImage_data()
{
    QTest::addColumn<int>("turns");
    for (const int turns : {0, 1, 2, 3, -1, 5}) {
        QTest::addRow("%d", turns) << turns;
    }
}

void TestPageGeometry::rotatedRect_quarterTurns_followTheImage()
{
    // A part of an image goes where turning the image takes its pixels: the
    // part of a turned page in view is scaled from the upright image (docs/
    // milestones/M11-interpolation.md, 放大時的繪製).
    QFETCH(int, turns);
    const QSize size(7, 5);
    const QRect rect(1, 2, 3, 2);
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::black);
    for (int y = rect.top(); y <= rect.bottom(); ++y) {
        for (int x = rect.left(); x <= rect.right(); ++x) {
            image.setPixel(x, y, qRgb(255, 255, 255));
        }
    }
    // Turned as the page is (PageLoader): QTransform turns exactly only by
    // multiples of 90 degrees up to 270.
    const QImage turned = image.transformed(QTransform().rotate(90.0 * ((turns % 4 + 4) % 4)));
    QRect white;
    for (int y = 0; y < turned.height(); ++y) {
        for (int x = 0; x < turned.width(); ++x) {
            if (turned.pixel(x, y) == qRgb(255, 255, 255)) {
                white |= QRect(x, y, 1, 1);
            }
        }
    }
    QCOMPARE(turned.size(), PageGeometry::Rotated(size, turns));
    QCOMPARE(PageGeometry::Rotated(rect, size, turns), white);
}

void TestPageGeometry::setPage_fitWindow_showsTheWholePage_data()
{
    // In a viewport of 800×600.
    QTest::addColumn<QSize>("page");
    QTest::addColumn<double>("scale");
    QTest::addColumn<QRectF>("rect");
    QTest::newRow("tall") << QSize(1000, 2000) << 0.3 << QRectF(250, 0, 300, 600);
    QTest::newRow("wide") << QSize(2000, 1000) << 0.4 << QRectF(0, 100, 800, 400);
    QTest::newRow("small, enlarged") << QSize(100, 50) << 8.0 << QRectF(0, 100, 800, 400);
}

void TestPageGeometry::setPage_fitWindow_showsTheWholePage()
{
    QFETCH(QSize, page);
    QFETCH(double, scale);
    QFETCH(QRectF, rect);
    const PageGeometry geometry = Make(QSize(800, 600), page);
    QVERIFY(geometry.HasPage());
    QCOMPARE(geometry.GetScale(), scale);
    QCOMPARE(geometry.GetPageRect(), rect);
    QCOMPARE(geometry.GetMaxScroll(), QPointF(0, 0));
    QVERIFY(!geometry.IsZoomedManually());
}

void TestPageGeometry::setPage_fitWidthTallPage_scrollsDownFromTheTop()
{
    const PageGeometry geometry = Make(QSize(800, 600), QSize(1000, 4000), DisplayMode::FitWidth);
    QCOMPARE(geometry.GetScale(), 0.8);
    QCOMPARE(geometry.GetScaledSize(), QSize(800, 3200));
    QCOMPARE(geometry.GetMaxScroll(), QPointF(0, 2600));
    QCOMPARE(geometry.GetScroll(), QPointF(0, 0));
    QCOMPARE(geometry.GetPageRect(), QRectF(0, 0, 800, 3200));
}

void TestPageGeometry::setPage_fitWidthWidePage_centred()
{
    const PageGeometry geometry = Make(QSize(800, 600), QSize(2000, 500), DisplayMode::FitWidth);
    QCOMPARE(geometry.GetScale(), 0.4);
    QCOMPARE(geometry.GetPageRect(), QRectF(0, 200, 800, 200));
    QCOMPARE(geometry.GetMaxScroll(), QPointF(0, 0));
}

void TestPageGeometry::setPage_fitHeightWidePage_startsAtTheReadingStart_data()
{
    QTest::addColumn<bool>("right_to_left");
    QTest::addColumn<QPointF>("scroll");
    QTest::newRow("right to left") << true << QPointF(1600, 0);
    QTest::newRow("left to right") << false << QPointF(0, 0);
}

void TestPageGeometry::setPage_fitHeightWidePage_startsAtTheReadingStart()
{
    QFETCH(bool, right_to_left);
    QFETCH(QPointF, scroll);
    const PageGeometry geometry =
        Make(QSize(800, 600), QSize(4000, 1000), DisplayMode::FitHeight, Direction(right_to_left));
    QCOMPARE(geometry.GetScale(), 0.6);
    QCOMPARE(geometry.GetMaxScroll(), QPointF(1600, 0));
    QCOMPARE(geometry.GetScroll(), scroll);
    QCOMPARE(geometry.GetPageRect(), QRectF(-scroll.x(), 0, 2400, 600));
}

void TestPageGeometry::setPage_originalSizeLargePage_startsAtTheTopOfTheReadingStart_data()
{
    QTest::addColumn<bool>("right_to_left");
    QTest::addColumn<QPointF>("scroll");
    QTest::newRow("right to left") << true << QPointF(1200, 0);
    QTest::newRow("left to right") << false << QPointF(0, 0);
}

void TestPageGeometry::setPage_originalSizeLargePage_startsAtTheTopOfTheReadingStart()
{
    QFETCH(bool, right_to_left);
    QFETCH(QPointF, scroll);
    const PageGeometry geometry = Make(QSize(800, 600), QSize(2000, 1500),
                                       DisplayMode::OriginalSize, Direction(right_to_left));
    QCOMPARE(geometry.GetScale(), 1.0);
    QCOMPARE(geometry.GetMaxScroll(), QPointF(1200, 900));
    QCOMPARE(geometry.GetScroll(), scroll);
}

void TestPageGeometry::setPage_originalSizeOnHighDpi_onePixelPerPhysicalPixel()
{
    // A screen scaled to 150%: 800×600 logical pixels are 1200×900 physical ones.
    const PageGeometry geometry = Make(QSize(800, 600), QSize(1200, 900), DisplayMode::OriginalSize,
                                       ReadingDirection::RightToLeft, 1.5);
    QCOMPARE(geometry.GetScale(), 1.0);
    QCOMPARE(geometry.GetScaledSize(), QSize(1200, 900));
    QCOMPARE(geometry.GetPageSize(), QSizeF(800, 600));
    QCOMPARE(geometry.GetPageRect(), QRectF(0, 0, 800, 600));
    QCOMPARE(geometry.GetMaxScroll(), QPointF(0, 0));
}

void TestPageGeometry::setPage_fitWindowOnHighDpi_scaleCountsPhysicalPixels()
{
    const PageGeometry geometry = Make(QSize(800, 600), QSize(2400, 1800), DisplayMode::FitWindow,
                                       ReadingDirection::RightToLeft, 1.5);
    // The viewport has 1200×900 physical pixels: the page is at 50%, not 33%.
    QCOMPARE(geometry.GetScale(), 0.5);
    QCOMPARE(geometry.GetScaledSize(), QSize(1200, 900));
    QCOMPARE(geometry.GetPageSize(), QSizeF(800, 600));
}

void TestPageGeometry::setPage_emptySize_noPage()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize());
    QVERIFY(!geometry.HasPage());
    QVERIFY(geometry.GetScaledSize().isEmpty());
    QVERIFY(geometry.GetPageRect().isNull());
    QCOMPARE(geometry.GetMaxScroll(), QPointF(0, 0));

    geometry.ZoomIn(QPointF(400, 300));
    geometry.Rotate(1);
    QVERIFY(!geometry.IsZoomedManually());
    QCOMPARE(geometry.GetRotation(), 0);
}

void TestPageGeometry::setPage_afterZoomAndRotation_backToTheDisplayMode()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize(1000, 2000));
    geometry.ZoomIn(QPointF(400, 300));
    geometry.Rotate(1);
    QVERIFY(geometry.IsZoomedManually());
    QCOMPARE(geometry.GetRotation(), 1);

    geometry.SetPage(QSize(2000, 1000));
    QVERIFY(!geometry.IsZoomedManually());
    QCOMPARE(geometry.GetRotation(), 0);
    QCOMPARE(geometry.GetScale(), 0.4);
}

void TestPageGeometry::getPageRect_fractionalDevicePixelRatio_onWholePhysicalPixels()
{
    // 1001×801 logical pixels at 125% are 1251.25×1001.25 physical ones: the
    // page centred in them would start half a pixel off.
    const qreal ratio = 1.25;
    PageGeometry geometry = Make(QSize(1001, 801), QSize(500, 300), DisplayMode::OriginalSize,
                                 ReadingDirection::LeftToRight, ratio);
    QRectF rect = geometry.GetPageRect();
    QVERIFY2(IsWhole(rect.x() * ratio), qPrintable(QString::number(rect.x() * ratio)));
    QVERIFY2(IsWhole(rect.y() * ratio), qPrintable(QString::number(rect.y() * ratio)));
    QCOMPARE(rect.size(), QSizeF(500 / ratio, 300 / ratio));

    geometry.SetPage(QSize(3000, 3000));
    geometry.SetScroll(QPointF(10.3, 7.7));
    rect = geometry.GetPageRect();
    QVERIFY2(IsWhole(rect.x() * ratio), qPrintable(QString::number(rect.x() * ratio)));
    QVERIFY2(IsWhole(rect.y() * ratio), qPrintable(QString::number(rect.y() * ratio)));
}

void TestPageGeometry::getMaxScroll_fitWidthAtFractionalDevicePixelRatio_noSidewaysScroll()
{
    // 1001 logical pixels at 150% are 1501.5 physical ones: the page is 1501
    // wide, and does not scroll sideways by half a pixel.
    const PageGeometry geometry = Make(QSize(1001, 700), QSize(1000, 5000), DisplayMode::FitWidth,
                                       ReadingDirection::RightToLeft, 1.5);
    QCOMPARE(geometry.GetScaledSize().width(), 1501);
    QCOMPARE(geometry.GetMaxScroll().x(), 0.0);
    QVERIFY(geometry.GetMaxScroll().y() > 0);
}

void TestPageGeometry::setScroll_outOfRange_clamped()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize(2000, 1500), DisplayMode::OriginalSize);
    geometry.SetScroll(QPointF(-50, 5000));
    QCOMPARE(geometry.GetScroll(), QPointF(0, 900));
    geometry.SetScroll(QPointF(5000, -1));
    QCOMPARE(geometry.GetScroll(), QPointF(1200, 0));
}

void TestPageGeometry::scrollToStart_afterScrolling_backToTheReadingStart()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize(2000, 1500), DisplayMode::OriginalSize,
                                 ReadingDirection::RightToLeft);
    geometry.SetScroll(QPointF(300, 400));
    geometry.ScrollToStart();
    QCOMPARE(geometry.GetScroll(), QPointF(1200, 0));

    geometry.SetReadingDirection(ReadingDirection::LeftToRight);
    QCOMPARE(geometry.GetScroll(), QPointF(1200, 0));  // the page does not move
    geometry.ScrollToStart();
    QCOMPARE(geometry.GetScroll(), QPointF(0, 0));
}

void TestPageGeometry::zoomTo_offCentreAnchor_keepsThePointUnderTheAnchor()
{
    PageGeometry geometry = Make(QSize(100, 100), QSize(400, 400), DisplayMode::OriginalSize,
                                 ReadingDirection::LeftToRight);
    geometry.SetScroll(QPointF(100, 100));  // the point 120, 180 of the page is at 20, 80
    geometry.ZoomTo(2.0, QPointF(20, 80));
    QVERIFY(geometry.IsZoomedManually());
    QCOMPARE(geometry.GetScale(), 2.0);
    QCOMPARE(geometry.GetScroll(), QPointF(220, 280));  // that point is now at 240, 360
}

void TestPageGeometry::zoomTo_beyondTheLimits_clamped()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize(1000, 1000));
    geometry.ZoomTo(20.0, QPointF(400, 300));
    QCOMPARE(geometry.GetScale(), PageGeometry::kMaxScale);
    geometry.ZoomTo(0.01, QPointF(400, 300));
    QCOMPARE(geometry.GetScale(), PageGeometry::kMinScale);
}

void TestPageGeometry::zoomTo_pageSmallerThanTheViewport_centred()
{
    PageGeometry geometry = Make(QSize(100, 100), QSize(400, 400), DisplayMode::OriginalSize,
                                 ReadingDirection::LeftToRight);
    geometry.SetScroll(QPointF(300, 300));
    geometry.ZoomTo(0.1, QPointF(10, 10));
    QCOMPARE(geometry.GetPageRect(), QRectF(30, 30, 40, 40));
    QCOMPARE(geometry.GetScroll(), QPointF(0, 0));
}

void TestPageGeometry::zoomIn_fromAFitScale_stepsThroughTheZoomSteps()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize(1000, 2000));  // fits at 30%
    const QPointF centre(400, 300);
    geometry.ZoomIn(centre);
    QCOMPARE(geometry.GetScale(), 0.33);
    QVERIFY(geometry.IsZoomedManually());
    geometry.ZoomOut(centre);
    QCOMPARE(geometry.GetScale(), 0.25);
    geometry.ZoomOut(centre);
    QCOMPARE(geometry.GetScale(), 0.1);
    geometry.ZoomOut(centre);
    QCOMPARE(geometry.GetScale(), 0.1);
}

void TestPageGeometry::zoomIn_aboveTheLargestStep_unchanged()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize(10, 10));  // a small page fits at 6000%
    QCOMPARE(geometry.GetScale(), 60.0);
    geometry.ZoomIn(QPointF(400, 300));
    QCOMPARE(geometry.GetScale(), 60.0);
    QVERIFY(!geometry.IsZoomedManually());
    geometry.ZoomOut(QPointF(400, 300));
    QCOMPARE(geometry.GetScale(), 8.0);
}

void TestPageGeometry::setDisplayMode_afterAManualZoom_fitsAgainFromTheStart()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize(1000, 2000));
    geometry.ZoomTo(2.0, QPointF(400, 300));
    geometry.SetDisplayMode(DisplayMode::FitWindow);
    QVERIFY(!geometry.IsZoomedManually());
    QCOMPARE(geometry.GetScale(), 0.3);

    geometry.SetDisplayMode(DisplayMode::FitWidth);
    QCOMPARE(geometry.GetDisplayMode(), DisplayMode::FitWidth);
    QCOMPARE(geometry.GetScale(), 0.8);
    QCOMPARE(geometry.GetScroll(), QPointF(0, 0));

    geometry.SetScroll(QPointF(0, 500));
    geometry.SetDisplayMode(DisplayMode::OriginalSize);
    QCOMPARE(geometry.GetScroll(), QPointF(200, 0));  // the top right: right to left
}

void TestPageGeometry::rotate_fitWindow_fitsTheTurnedPage()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize(1000, 500));
    QCOMPARE(geometry.GetScaledSize(), QSize(800, 400));
    geometry.Rotate(1);
    QCOMPARE(geometry.GetRotation(), 1);
    QCOMPARE(geometry.GetScale(), 0.6);
    QCOMPARE(geometry.GetPageRect(), QRectF(250, 0, 300, 600));
}

void TestPageGeometry::rotate_quarterTurns_addUp()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize(1000, 500));
    geometry.Rotate(1);
    geometry.Rotate(1);
    QCOMPARE(geometry.GetRotation(), 2);
    geometry.Rotate(-1);
    QCOMPARE(geometry.GetRotation(), 1);
    geometry.Rotate(-1);
    geometry.Rotate(-1);
    QCOMPARE(geometry.GetRotation(), 3);
    geometry.Rotate(1);
    QCOMPARE(geometry.GetRotation(), 0);
    QCOMPARE(geometry.GetScaledSize(), QSize(800, 400));
}

void TestPageGeometry::rotate_originalSizeScrolled_keepsThePointAtTheCentre()
{
    PageGeometry geometry = Make(QSize(100, 100), QSize(400, 200), DisplayMode::OriginalSize,
                                 ReadingDirection::LeftToRight);
    geometry.SetScroll(QPointF(250, 0));  // the point 300, 50 of the page is at the centre
    geometry.Rotate(1);
    // Turned clockwise, that point is at 150, 300 of the 200×400 page.
    QCOMPARE(geometry.GetScroll(), QPointF(100, 250));
    geometry.Rotate(-1);
    QCOMPARE(geometry.GetScroll(), QPointF(250, 0));
}

void TestPageGeometry::setViewport_fitWindow_fitsAgain()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize(1000, 2000));
    QCOMPARE(geometry.GetScale(), 0.3);
    geometry.SetViewport(QSize(800, 1000), 1.5);
    QCOMPARE(geometry.GetViewport(), QSize(800, 1000));
    QCOMPARE(geometry.GetDevicePixelRatio(), 1.5);
    QCOMPARE(geometry.GetScale(), 0.75);  // in physical pixels
}

void TestPageGeometry::setViewport_zoomedIn_keepsTheScaleAndTheCentre()
{
    PageGeometry geometry = Make(QSize(100, 100), QSize(400, 400), DisplayMode::OriginalSize,
                                 ReadingDirection::LeftToRight);
    geometry.ZoomTo(1.0, QPointF(50, 50));
    geometry.SetScroll(QPointF(100, 100));  // the point 150, 150 of the page at the centre
    geometry.SetViewport(QSize(200, 200), 1.0);
    QVERIFY(geometry.IsZoomedManually());
    QCOMPARE(geometry.GetScale(), 1.0);
    QCOMPARE(geometry.GetScroll(), QPointF(50, 50));  // that point at the new centre
}

void TestPageGeometry::setViewport_scrolledToTheTop_staysAtTheTop()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize(1000, 4000), DisplayMode::FitWidth);
    QCOMPARE(geometry.GetScroll(), QPointF(0, 0));
    geometry.SetViewport(QSize(800, 400), 1.0);
    QCOMPARE(geometry.GetScroll(), QPointF(0, 0));
}

void TestPageGeometry::setViewport_scrolledToTheEnd_staysAtTheEnd()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize(1000, 4000), DisplayMode::FitWidth);
    geometry.SetScroll(QPointF(0, 2600));  // the bottom of the page
    geometry.SetViewport(QSize(800, 400), 1.0);
    QCOMPARE(geometry.GetScroll(), QPointF(0, 2800));
}

void TestPageGeometry::getPartInView_pageAllInView_isTheWholePage()
{
    // 400×300 fitted in 800×600: 800×600, all of it in view.
    const PageGeometry geometry = Make(QSize(800, 600), QSize(400, 300));
    QCOMPARE(geometry.GetPartInView(), QRect(0, 0, 800, 600));
    QCOMPARE(geometry.GetPartInView(0.25), QRect(0, 0, 800, 600));
    // A small page in the middle of the view.
    const PageGeometry small = Make(QSize(800, 600), QSize(100, 50), DisplayMode::OriginalSize);
    QCOMPARE(small.GetPartInView(0.25), QRect(0, 0, 100, 50));
}

void TestPageGeometry::getPartInView_fitWidthTallPage_followsTheScroll()
{
    // 500×2000 at the width of 1000×800: 1000×4000, from the top.
    PageGeometry geometry = Make(QSize(1000, 800), QSize(500, 2000), DisplayMode::FitWidth);
    QCOMPARE(geometry.GetPartInView(), QRect(0, 0, 1000, 800));
    geometry.SetScroll(QPointF(0, 1000));
    QCOMPARE(geometry.GetPartInView(), QRect(0, 1000, 1000, 800));
    geometry.SetScroll(QPointF(0, 3200));  // the end
    QCOMPARE(geometry.GetPartInView(), QRect(0, 3200, 1000, 800));
}

void TestPageGeometry::getPartInView_margin_reachesBeyondTheViewWithinThePage()
{
    // A quarter of the view (200 pixels of 800) above and below, none beside:
    // the page is no wider than the view.
    PageGeometry geometry = Make(QSize(1000, 800), QSize(500, 2000), DisplayMode::FitWidth);
    QCOMPARE(geometry.GetPartInView(0.25), QRect(0, 0, 1000, 1000));
    geometry.SetScroll(QPointF(0, 1000));
    QCOMPARE(geometry.GetPartInView(0.25), QRect(0, 800, 1000, 1200));
    // Zoomed in: 250 more pixels on the left and right, up to the page's edge.
    PageGeometry zoomed = Make(QSize(1000, 800), QSize(1000, 1000), DisplayMode::OriginalSize,
                               ReadingDirection::LeftToRight);
    zoomed.ZoomTo(4.0, QPointF(0, 0));  // 4000×4000, its top left in view
    QCOMPARE(zoomed.GetPartInView(0.25), QRect(0, 0, 1250, 1000));
    zoomed.SetScroll(QPointF(1000, 1000));
    QCOMPARE(zoomed.GetPartInView(0.25), QRect(750, 800, 1500, 1200));
}

void TestPageGeometry::getPartInView_highDpi_countsPhysicalPixels()
{
    // 1000×800 at 150% are 1500×1200 physical pixels; 750×3000 at their
    // width is 1500×6000. Scrolled 100 logical pixels: 150 physical ones.
    PageGeometry geometry = Make(QSize(1000, 800), QSize(750, 3000), DisplayMode::FitWidth,
                                 ReadingDirection::RightToLeft, 1.5);
    geometry.SetScroll(QPointF(0, 100));
    QCOMPARE(geometry.GetPartInView(), QRect(0, 150, 1500, 1200));
}

void TestPageGeometry::getPartInView_turnedPage_isInTheTurnedPage()
{
    // 2000×500 turned a quarter is 500×2000: 1000×4000 at the width of
    // 1000×800, from the top.
    PageGeometry geometry = Make(QSize(1000, 800), QSize(2000, 500), DisplayMode::FitWidth);
    geometry.Rotate(1);
    geometry.ScrollToStart();
    QCOMPARE(geometry.GetScaledSize(), QSize(1000, 4000));
    QCOMPARE(geometry.GetPartInView(), QRect(0, 0, 1000, 800));
}

void TestPageGeometry::getPartInView_noViewportOrPage_isEmpty()
{
    PageGeometry geometry;
    geometry.SetPage(QSize(500, 500));
    QVERIFY(geometry.GetPartInView().isEmpty());
    PageGeometry empty;
    empty.SetViewport(QSize(800, 600), 1.0);
    QVERIFY(empty.GetPartInView(0.25).isEmpty());
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestPageGeometry)
#include "test_PageGeometry.moc"
