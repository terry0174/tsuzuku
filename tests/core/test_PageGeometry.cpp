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

// As Make(), with the pages of image_sizes shown together (M13).
PageGeometry MakeGroup(QSize viewport, const QList<QSize>& image_sizes,
                       DisplayMode mode = DisplayMode::FitWindow,
                       ReadingDirection direction = ReadingDirection::RightToLeft,
                       qreal device_pixel_ratio = 1.0)
{
    PageGeometry geometry;
    geometry.SetReadingDirection(direction);
    geometry.SetViewport(viewport, device_pixel_ratio);
    geometry.SetDisplayMode(mode);
    geometry.SetPages(image_sizes);
    return geometry;
}

// As Make(), only shrinking (M27): a fitting display mode at most at the
// original size.
PageGeometry MakeShrinking(QSize viewport, QSize page, DisplayMode mode = DisplayMode::FitWindow,
                           qreal device_pixel_ratio = 1.0)
{
    PageGeometry geometry;
    geometry.SetShrinkOnly(true);
    geometry.SetViewport(viewport, device_pixel_ratio);
    geometry.SetDisplayMode(mode);
    geometry.SetPage(page);
    return geometry;
}

// As Make(), turning a page wider than high, alone, a quarter as rotation
// says when the viewport is higher than wide (M27).
PageGeometry MakeAutoRotating(QSize viewport, QSize page,
                              AutoRotation rotation = AutoRotation::Clockwise,
                              DisplayMode mode = DisplayMode::FitWindow)
{
    PageGeometry geometry;
    geometry.SetAutoRotation(rotation);
    geometry.SetViewport(viewport, 1.0);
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
    void scrollToEnd_afterScrolling_whereTheScreensLastStop_data();
    void scrollToEnd_afterScrolling_whereTheScreensLastStop();
    void setNewPageAtEnd_set_newPagesShownFromTheirEnd();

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

    // Two pages shown together (M13).
    void setPages_twoPagesFitWindow_sameHeightSideBySideInTheReadingOrder_data();
    void setPages_twoPagesFitWindow_sameHeightSideBySideInTheReadingOrder();
    void setPages_blankPage_asLargeAsTheOtherAndNotCounted();
    void setPages_originalSize_eachOneToOneTheLowerCentred();
    void setPages_fitHeightWiderThanTheViewport_startsAtTheReadingStart();
    void setPages_rotated_turnsThemTogether();
    void setPages_zoomIn_scalesThemTogether();
    void setPages_fractionalDevicePixelRatio_onWholePhysicalPixelsWithoutAGap();
    void setPages_noPageButBlankOnes_noPage();
    void setPages_fitWidth_thePagesTogetherNoWiderThanTheView_data();
    void setPages_fitWidth_thePagesTogetherNoWiderThanTheView();
    void getSlotAt_points_theSlotUnderThem();
    void getPartInView_twoPagesZoomedIn_eachPartInItsPage();
    void getPartInView_noViewportOrPage_isEmpty();

    // The custom scale (M14, M12-R2)
    void customScale_newPage_shownAtItFromTheStart();
    void customScale_twoPages_theFirstAtItTheOtherAsHigh();
    void setCustomScale_inTheMode_keepsThePointUnderTheAnchor();
    void setCustomScale_inAnotherMode_keptForLater();
    void setCustomScale_beyondTheLimits_clamped();
    void fixScale_fittedOrZoomed_theScaleShownWithoutMoving();
    void fixScale_noPage_keepsTheCustomScale();

    // Only shrinking (docs/milestones/M27-display-and-switching.md, 設計重點 1)
    void shrinkOnly_fitModesSmallPage_originalSizeCentred_data();
    void shrinkOnly_fitModesSmallPage_originalSizeCentred();
    void shrinkOnly_fitModesLargePage_fittedAsBefore_data();
    void shrinkOnly_fitModesLargePage_fittedAsBefore();
    void shrinkOnly_fitWidthNarrowTallPage_originalSizeFromTheTop();
    void shrinkOnly_originalSizeAndCustomScale_unchanged();
    void shrinkOnly_zoomIn_goesBeyondTheOriginalSize();
    void shrinkOnly_twoPages_togetherAtMostTheOriginalSize();
    void shrinkOnly_turned_judgedAsTurned();
    void shrinkOnly_highDpi_countsPhysicalPixels();
    void setShrinkOnly_changed_fitsAgainKeepingTheCentre();
    void setShrinkOnly_zoomedManually_keepsTheScale();

    // Auto-rotation (docs/milestones/M27-display-and-switching.md, 設計重點 3)
    void autoRotation_widePageInATallViewport_turnedTheWaySet_data();
    void autoRotation_widePageInATallViewport_turnedTheWaySet();
    void autoRotation_otherwise_notTurned_data();
    void autoRotation_otherwise_notTurned();
    void autoRotation_twoPagesSideBySide_notTurned();
    void autoRotation_viewportChanged_judgedAgain();
    void autoRotation_turnedAsTheViewportChanged_keepsThePointAtTheCentre();
    void autoRotation_rotatedByHand_fromTheAutoAngleAndStaysUntilTheNextPage();
    void autoRotation_nextPage_judgedForIt();
    void setAutoRotation_changed_turnsThePageShownAtOnce();
    void setAutoRotation_rotatedByHand_thePageStaysAsItIs();

    void flip_page_mirroredAsSeenKeepingThePointAtTheCentre();
    void flip_twoPages_theirPlacesMirroredToo();
    void flip_thenRotated_theMirrorTurnsWithThePage();
    void flip_thenTurnedAutomatically_theMirrorTurnsWithThePage();
    void flip_nextPageOrNoPage_notFlipped();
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

void TestPageGeometry::scrollToEnd_afterScrolling_whereTheScreensLastStop_data()
{
    // M27 (設計重點 5): where scrolling a screen at a time (Space) last stops.
    // A page taller than the view: its bottom, at the side it starts at. One
    // only wider: the end of the reading direction. One within the view:
    // where it is. In 800×600 at 100%.
    QTest::addColumn<QSize>("page");
    QTest::addColumn<bool>("right_to_left");
    QTest::addColumn<QPointF>("end");
    QTest::newRow("taller, right to left") << QSize(500, 1500) << true << QPointF(0, 900);
    QTest::newRow("taller, left to right") << QSize(500, 1500) << false << QPointF(0, 900);
    QTest::newRow("only wider, right to left") << QSize(2000, 500) << true << QPointF(0, 0);
    QTest::newRow("only wider, left to right") << QSize(2000, 500) << false << QPointF(1200, 0);
    QTest::newRow("both, right to left") << QSize(2000, 1500) << true << QPointF(1200, 900);
    QTest::newRow("both, left to right") << QSize(2000, 1500) << false << QPointF(0, 900);
    QTest::newRow("within, right to left") << QSize(400, 300) << true << QPointF(0, 0);
    QTest::newRow("within, left to right") << QSize(400, 300) << false << QPointF(0, 0);
}

void TestPageGeometry::scrollToEnd_afterScrolling_whereTheScreensLastStop()
{
    QFETCH(QSize, page);
    QFETCH(bool, right_to_left);
    QFETCH(QPointF, end);
    PageGeometry geometry =
        Make(QSize(800, 600), page, DisplayMode::OriginalSize, Direction(right_to_left));
    geometry.SetScroll(QPointF(300, 400));  // as far as it scrolls
    geometry.ScrollToEnd();
    QCOMPARE(geometry.GetScroll(), end);
}

void TestPageGeometry::setNewPageAtEnd_set_newPagesShownFromTheirEnd()
{
    // M27 (設計重點 5): for a page turned back to. The page shown does not
    // move; the next ones, alone or two together, are shown from their end
    // until it is unset. Another display mode still shows the page from its
    // start, as before.
    PageGeometry geometry = Make(QSize(800, 600), QSize(2000, 1500), DisplayMode::OriginalSize);
    QVERIFY(!geometry.IsNewPageAtEnd());
    geometry.SetNewPageAtEnd(true);
    QVERIFY(geometry.IsNewPageAtEnd());
    QCOMPARE(geometry.GetScroll(), QPointF(1200, 0));
    geometry.SetPage(QSize(2000, 1500));
    QCOMPARE(geometry.GetScroll(), QPointF(1200, 900));
    geometry.SetPages({QSize(1000, 1500), QSize(1000, 1500)});
    QCOMPARE(geometry.GetScroll(), QPointF(1200, 900));
    geometry.SetDisplayMode(DisplayMode::OriginalSize);
    QCOMPARE(geometry.GetScroll(), QPointF(1200, 0));

    geometry.SetNewPageAtEnd(false);
    QVERIFY(!geometry.IsNewPageAtEnd());
    geometry.SetPage(QSize(2000, 1500));
    QCOMPARE(geometry.GetScroll(), QPointF(1200, 0));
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

void TestPageGeometry::customScale_newPage_shownAtItFromTheStart()
{
    // At 150% a page of 400x300 is 600x450 physical pixels; in a viewport of
    // 300x200 (at 1.5, 450x300 physical) it scrolls, from the top right when
    // the pages go right to left. Kept on the next page, unlike a zoom.
    PageGeometry geometry;
    geometry.SetViewport(QSize(300, 200), 1.5);
    geometry.SetCustomScale(1.5, QPointF());
    geometry.SetDisplayMode(DisplayMode::CustomScale);
    geometry.SetPage(QSize(400, 300));
    QCOMPARE(geometry.GetDisplayMode(), DisplayMode::CustomScale);
    QCOMPARE(geometry.GetScale(), 1.5);
    QVERIFY(!geometry.IsZoomedManually());
    QCOMPARE(geometry.GetScaledSize(), QSize(600, 450));
    QCOMPARE(geometry.GetScroll(), QPointF(100, 0));  // 400x300 logical in 300x200

    geometry.SetPage(QSize(200, 100));
    QCOMPARE(geometry.GetScale(), 1.5);
    QCOMPARE(geometry.GetScaledSize(), QSize(300, 150));
}

void TestPageGeometry::customScale_twoPages_theFirstAtItTheOtherAsHigh()
{
    // As the fitting modes: the first page at the scale, the other as high.
    PageGeometry geometry;
    geometry.SetViewport(QSize(1000, 700), 1.0);
    geometry.SetCustomScale(0.5, QPointF());
    geometry.SetDisplayMode(DisplayMode::CustomScale);
    geometry.SetPages({QSize(600, 800), QSize(300, 400)});
    QCOMPARE(geometry.GetScale(), 0.5);
    QCOMPARE(geometry.GetSlotScaledSize(0), QSize(300, 400));
    QCOMPARE(geometry.GetSlotScaledSize(1), QSize(300, 400));
    QCOMPARE(geometry.GetSlotScale(1), 1.0);
}

void TestPageGeometry::setCustomScale_inTheMode_keepsThePointUnderTheAnchor()
{
    // As zoomTo_offCentreAnchor_keepsThePointUnderTheAnchor, without a zoom
    // by hand: the display mode stays, and so does the scale on the next page.
    PageGeometry geometry = Make(QSize(100, 100), QSize(400, 400), DisplayMode::CustomScale,
                                 ReadingDirection::LeftToRight);
    QCOMPARE(geometry.GetScale(), 1.0);     // 100% unless set
    geometry.SetScroll(QPointF(100, 100));  // the point 120, 180 of the page is at 20, 80
    geometry.SetCustomScale(2.0, QPointF(20, 80));
    QVERIFY(!geometry.IsZoomedManually());
    QCOMPARE(geometry.GetCustomScale(), 2.0);
    QCOMPARE(geometry.GetScale(), 2.0);
    QCOMPARE(geometry.GetScroll(), QPointF(220, 280));  // that point is now at 240, 360
    geometry.SetPage(QSize(300, 300));
    QCOMPARE(geometry.GetScale(), 2.0);
}

void TestPageGeometry::setCustomScale_inAnotherMode_keptForLater()
{
    PageGeometry geometry = Make(QSize(400, 300), QSize(800, 600));
    geometry.SetCustomScale(2.0, QPointF(200, 150));
    QCOMPARE(geometry.GetScale(), 0.5);  // still fitted
    QCOMPARE(geometry.GetCustomScale(), 2.0);
    geometry.SetDisplayMode(DisplayMode::CustomScale);
    QCOMPARE(geometry.GetScale(), 2.0);
}

void TestPageGeometry::setCustomScale_beyondTheLimits_clamped()
{
    // Without a viewport yet (the window not shown): at the scale too.
    PageGeometry unseen;
    unseen.SetCustomScale(1.5, QPointF());
    unseen.SetDisplayMode(DisplayMode::CustomScale);
    QCOMPARE(unseen.GetScale(), 1.5);  // no page yet: the scale it is shown at
    unseen.SetCustomScale(2.0, QPointF());
    QCOMPARE(unseen.GetScale(), 2.0);
    unseen.SetPage(QSize(400, 300));
    QCOMPARE(unseen.GetScale(), 2.0);

    PageGeometry geometry;
    geometry.SetCustomScale(20.0, QPointF());
    QCOMPARE(geometry.GetCustomScale(), PageGeometry::kMaxScale);
    geometry.SetCustomScale(0.01, QPointF());
    QCOMPARE(geometry.GetCustomScale(), PageGeometry::kMinScale);
}

void TestPageGeometry::fixScale_fittedOrZoomed_theScaleShownWithoutMoving()
{
    // Fitted at 50%: fixed at 50%, the page where it was.
    PageGeometry geometry = Make(QSize(400, 300), QSize(800, 600));
    const QRectF fitted = geometry.GetPageRect();
    geometry.FixScale();
    QCOMPARE(geometry.GetDisplayMode(), DisplayMode::CustomScale);
    QCOMPARE(geometry.GetCustomScale(), 0.5);
    QCOMPARE(geometry.GetPageRect(), fitted);

    // Zoomed by hand to 200% and scrolled: fixed there, no longer by hand.
    geometry.ZoomTo(2.0, QPointF(200, 150));
    geometry.SetScroll(QPointF(300, 200));
    const QPointF scroll = geometry.GetScroll();
    geometry.FixScale();
    QVERIFY(!geometry.IsZoomedManually());
    QCOMPARE(geometry.GetCustomScale(), 2.0);
    QCOMPARE(geometry.GetScale(), 2.0);
    QCOMPARE(geometry.GetScroll(), scroll);
    geometry.SetPage(QSize(800, 600));  // the next page at it too
    QCOMPARE(geometry.GetScale(), 2.0);
}

void TestPageGeometry::fixScale_noPage_keepsTheCustomScale()
{
    // No page shown (none yet, or it failed): no scale shown to fix. The
    // custom scale stays (code review), and the next page is shown at it.
    PageGeometry geometry;
    geometry.SetViewport(QSize(800, 600), 1.0);
    geometry.SetCustomScale(1.5, QPointF());
    geometry.SetDisplayMode(DisplayMode::FitWindow);
    geometry.FixScale();
    QCOMPARE(geometry.GetDisplayMode(), DisplayMode::CustomScale);
    QCOMPARE(geometry.GetCustomScale(), 1.5);
    geometry.SetPage(QSize(400, 300));
    QCOMPARE(geometry.GetScale(), 1.5);
}

void TestPageGeometry::setPages_twoPagesFitWindow_sameHeightSideBySideInTheReadingOrder_data()
{
    QTest::addColumn<bool>("right_to_left");
    QTest::newRow("right to left") << true;
    QTest::newRow("left to right") << false;
}

void TestPageGeometry::setPages_twoPagesFitWindow_sameHeightSideBySideInTheReadingOrder()
{
    // 600×800 and a page of half its resolution, 300×400: as high as the
    // first, 1200×800 together, fitted in 1000×700 at 5/6, each 500×667,
    // without a gap. The first page on the right when the pages go right
    // to left.
    QFETCH(bool, right_to_left);
    const PageGeometry geometry = MakeGroup(QSize(1000, 700), {QSize(600, 800), QSize(300, 400)},
                                            DisplayMode::FitWindow, Direction(right_to_left));
    QVERIFY(geometry.HasPage());
    QCOMPARE(geometry.GetSlotCount(), 2);
    QCOMPARE(geometry.GetScaledSize(), QSize(1000, 667));
    QCOMPARE(geometry.GetPageRect(), QRectF(0, 16, 1000, 667));
    QCOMPARE(geometry.GetSlotScaledSize(0), QSize(500, 667));
    QCOMPARE(geometry.GetSlotScaledSize(1), QSize(500, 667));
    const QRectF right(500, 16, 500, 667);
    const QRectF left(0, 16, 500, 667);
    QCOMPARE(geometry.GetSlotRect(0), right_to_left ? right : left);
    QCOMPARE(geometry.GetSlotRect(1), right_to_left ? left : right);
    // The scale shown is the first page's.
    QVERIFY(qAbs(geometry.GetScale() - 5.0 / 6) < 1e-9);
    QVERIFY(qAbs(geometry.GetSlotScale(0) - 5.0 / 6) < 1e-9);
    QVERIFY(qAbs(geometry.GetSlotScale(1) - 10.0 / 6) < 1e-9);
    QCOMPARE(geometry.GetSlotImageSize(1), QSize(300, 400));
}

void TestPageGeometry::setPages_blankPage_asLargeAsTheOtherAndNotCounted()
{
    // The blank page of a shift before the page: as large as it, on its side
    // of the spine; the scale shown is the page's.
    const PageGeometry geometry = MakeGroup(QSize(1000, 700), {QSize(), QSize(600, 800)});
    QCOMPARE(geometry.GetSlotCount(), 2);
    QVERIFY(geometry.IsSlotBlank(0));
    QVERIFY(!geometry.IsSlotBlank(1));
    QCOMPARE(geometry.GetSlotRect(0), QRectF(500, 16, 500, 667));  // on the right
    QCOMPARE(geometry.GetSlotRect(1), QRectF(0, 16, 500, 667));
    QVERIFY(qAbs(geometry.GetScale() - 5.0 / 6) < 1e-9);
}

void TestPageGeometry::setPages_originalSize_eachOneToOneTheLowerCentred()
{
    // 600×800 and 300×400 at 1:1: 900×800 together, centred in 2000×1000;
    // the lower page centred beside the other.
    const PageGeometry geometry =
        MakeGroup(QSize(2000, 1000), {QSize(600, 800), QSize(300, 400)}, DisplayMode::OriginalSize);
    QCOMPARE(geometry.GetScaledSize(), QSize(900, 800));
    QCOMPARE(geometry.GetSlotRect(0), QRectF(850, 100, 600, 800));
    QCOMPARE(geometry.GetSlotRect(1), QRectF(550, 300, 300, 400));
    QCOMPARE(geometry.GetSlotScale(0), 1.0);
    QCOMPARE(geometry.GetSlotScale(1), 1.0);
}

void TestPageGeometry::setPages_fitHeightWiderThanTheViewport_startsAtTheReadingStart()
{
    // 1200×800 together at the height of 600×400: 900 wide in 600, from the
    // first page, on the right.
    PageGeometry geometry =
        MakeGroup(QSize(600, 400), {QSize(600, 800), QSize(600, 800)}, DisplayMode::FitHeight);
    QCOMPARE(geometry.GetScaledSize(), QSize(600, 400));
    geometry =
        MakeGroup(QSize(450, 400), {QSize(600, 800), QSize(600, 800)}, DisplayMode::FitHeight);
    QCOMPARE(geometry.GetScaledSize(), QSize(600, 400));
    QCOMPARE(geometry.GetMaxScroll(), QPointF(150, 0));
    QCOMPARE(geometry.GetScroll(), QPointF(150, 0));
    QCOMPARE(geometry.GetSlotRect(0), QRectF(150, 0, 300, 400));  // the first page in view
}

void TestPageGeometry::setPages_rotated_turnsThemTogether()
{
    // A quarter turn clockwise: the first page, on the right, goes below.
    // 700×467 turned is 467×700, in 1000×700 at 7/12.
    PageGeometry geometry = MakeGroup(QSize(1000, 700), {QSize(600, 800), QSize(600, 800)});
    geometry.Rotate(1);
    QCOMPARE(geometry.GetRotation(), 1);
    QCOMPARE(geometry.GetScaledSize(), QSize(467, 700));
    QCOMPARE(geometry.GetSlotScaledSize(0), QSize(467, 350));
    QCOMPARE(geometry.GetSlotRect(1), QRectF(266, 0, 467, 350));
    QCOMPARE(geometry.GetSlotRect(0), QRectF(266, 350, 467, 350));

    geometry.SetPages({QSize(600, 800), QSize(600, 800)});  // turned back with a new group
    QCOMPARE(geometry.GetRotation(), 0);
}

void TestPageGeometry::setPages_zoomIn_scalesThemTogether()
{
    // From 5/6 to 100% of the first page: the second, of half its
    // resolution, at 200%, as high.
    PageGeometry geometry = MakeGroup(QSize(1000, 700), {QSize(600, 800), QSize(300, 400)});
    geometry.ZoomIn(QPointF(500, 350));
    QCOMPARE(geometry.GetScale(), 1.0);
    QCOMPARE(geometry.GetSlotScale(1), 2.0);
    QCOMPARE(geometry.GetSlotScaledSize(0), QSize(600, 800));
    QCOMPARE(geometry.GetSlotScaledSize(1), QSize(600, 800));
    QCOMPARE(geometry.GetScaledSize(), QSize(1200, 800));
    QCOMPARE(geometry.GetSlotRect(0).left(), geometry.GetSlotRect(1).right());
}

void TestPageGeometry::setPages_fractionalDevicePixelRatio_onWholePhysicalPixelsWithoutAGap()
{
    // 800×560 at 125% are 1000×700 physical pixels: as above, in them.
    const qreal ratio = 1.25;
    const PageGeometry geometry =
        MakeGroup(QSize(800, 560), {QSize(600, 800), QSize(300, 400)}, DisplayMode::FitWindow,
                  ReadingDirection::RightToLeft, ratio);
    for (const int slot : {0, 1}) {
        const QRectF rect = geometry.GetSlotRect(slot);
        QVERIFY2(IsWhole(rect.x() * ratio), qPrintable(QString::number(rect.x() * ratio)));
        QVERIFY2(IsWhole(rect.y() * ratio), qPrintable(QString::number(rect.y() * ratio)));
        QCOMPARE(rect.size(), QSizeF(500 / ratio, 667 / ratio));
    }
    QCOMPARE(geometry.GetSlotRect(1).right(), geometry.GetSlotRect(0).left());
}

void TestPageGeometry::setPages_fitWidth_thePagesTogetherNoWiderThanTheView_data()
{
    QTest::addColumn<int>("view_width");
    QTest::addRow("1001") << 1001;
    QTest::addRow("999") << 999;
    QTest::addRow("1003") << 1003;
}

void TestPageGeometry::setPages_fitWidth_thePagesTogetherNoWiderThanTheView()
{
    // Code review: each page's width rounded on its own, two pages of 1000
    // at 0.5005 were 501 each, a pixel wider than the view, which then
    // scrolled a pixel before the page turned.
    QFETCH(int, view_width);
    const PageGeometry geometry =
        MakeGroup(QSize(view_width, 800), {QSize(1000, 1400), QSize(1000, 1400)},
                  DisplayMode::FitWidth, ReadingDirection::RightToLeft, 1.0);
    QCOMPARE(geometry.GetScaledSize().width(), view_width);
    QCOMPARE(geometry.GetMaxScroll().x(), 0.0);
    QCOMPARE(geometry.GetSlotRect(1).right(), geometry.GetSlotRect(0).left());
    QCOMPARE(geometry.GetSlotRect(1).left() + geometry.GetSlotRect(1).width() +
                 geometry.GetSlotRect(0).width(),
             double(view_width));
}

void TestPageGeometry::setPages_noPageButBlankOnes_noPage()
{
    PageGeometry geometry = MakeGroup(QSize(1000, 700), {});
    QVERIFY(!geometry.HasPage());
    QCOMPARE(geometry.GetSlotCount(), 0);
    geometry.SetPages({QSize()});
    QVERIFY(!geometry.HasPage());
    geometry.SetPages({QSize(), QSize()});
    QVERIFY(!geometry.HasPage());
    geometry.SetPage(QSize(600, 800));
    QCOMPARE(geometry.GetSlotCount(), 1);
    QCOMPARE(geometry.GetSlotRect(0), geometry.GetPageRect());
}

void TestPageGeometry::getSlotAt_points_theSlotUnderThem()
{
    const PageGeometry geometry =
        MakeGroup(QSize(1000, 700), {QSize(600, 800), QSize(300, 400)});  // right to left
    QCOMPARE(geometry.GetSlotAt(QPointF(250, 300)), 1);
    QCOMPARE(geometry.GetSlotAt(QPointF(750, 300)), 0);
    QCOMPARE(geometry.GetSlotAt(QPointF(750, 5)), -1);  // above the pages
    QCOMPARE(PageGeometry().GetSlotAt(QPointF(10, 10)), -1);
}

void TestPageGeometry::getPartInView_twoPagesZoomedIn_eachPartInItsPage()
{
    // At 400% around the spine: the part of each page beside it, 500 wide,
    // as high as the view.
    PageGeometry geometry = MakeGroup(QSize(1000, 700), {QSize(600, 800), QSize(600, 800)});
    geometry.ZoomTo(4.0, QPointF(500, 350));
    const QRect first = geometry.GetSlotPartInView(0);  // on the right
    const QRect second = geometry.GetSlotPartInView(1);
    QCOMPARE(first.left(), 0);
    QCOMPARE(first.width(), 500);
    QCOMPARE(first.height(), 700);
    QCOMPARE(second.right(), geometry.GetSlotScaledSize(1).width() - 1);
    QCOMPARE(second.width(), 500);
    QCOMPARE(second.top(), first.top());
    QVERIFY(QRect(QPoint(0, 0), geometry.GetSlotScaledSize(0)).contains(first));
}

void TestPageGeometry::shrinkOnly_fitModesSmallPage_originalSizeCentred_data()
{
    QTest::addColumn<int>("mode");
    QTest::newRow("fit window") << static_cast<int>(DisplayMode::FitWindow);
    QTest::newRow("fit width") << static_cast<int>(DisplayMode::FitWidth);
    QTest::newRow("fit height") << static_cast<int>(DisplayMode::FitHeight);
}

void TestPageGeometry::shrinkOnly_fitModesSmallPage_originalSizeCentred()
{
    // 400×300 in 800×600: each fitting mode would show it at 200%.
    QFETCH(int, mode);
    const PageGeometry geometry =
        MakeShrinking(QSize(800, 600), QSize(400, 300), static_cast<DisplayMode>(mode));
    QVERIFY(geometry.IsShrinkOnly());
    QCOMPARE(geometry.GetScale(), 1.0);
    QCOMPARE(geometry.GetPageRect(), QRectF(200, 150, 400, 300));
    QCOMPARE(geometry.GetMaxScroll(), QPointF(0, 0));
    QVERIFY(!geometry.IsZoomedManually());
}

void TestPageGeometry::shrinkOnly_fitModesLargePage_fittedAsBefore_data()
{
    QTest::addColumn<int>("mode");
    QTest::addColumn<double>("scale");
    QTest::newRow("fit window") << static_cast<int>(DisplayMode::FitWindow) << 0.3;
    QTest::newRow("fit width") << static_cast<int>(DisplayMode::FitWidth) << 0.8;
    QTest::newRow("fit height") << static_cast<int>(DisplayMode::FitHeight) << 0.3;
}

void TestPageGeometry::shrinkOnly_fitModesLargePage_fittedAsBefore()
{
    QFETCH(int, mode);
    QFETCH(double, scale);
    const QSize viewport(800, 600);
    const QSize page(1000, 2000);
    const DisplayMode display_mode = static_cast<DisplayMode>(mode);
    QCOMPARE(MakeShrinking(viewport, page, display_mode).GetScale(), scale);
    QCOMPARE(Make(viewport, page, display_mode).GetScale(), scale);
}

void TestPageGeometry::shrinkOnly_fitWidthNarrowTallPage_originalSizeFromTheTop()
{
    // Narrower than the view, higher: fit width would show it at 200%.
    const PageGeometry geometry =
        MakeShrinking(QSize(800, 600), QSize(400, 1200), DisplayMode::FitWidth);
    QCOMPARE(geometry.GetScale(), 1.0);
    QCOMPARE(geometry.GetPageRect(), QRectF(200, 0, 400, 1200));
    QCOMPARE(geometry.GetMaxScroll(), QPointF(0, 600));
    QCOMPARE(geometry.GetScroll(), QPointF(0, 0));
}

void TestPageGeometry::shrinkOnly_originalSizeAndCustomScale_unchanged()
{
    const PageGeometry original =
        MakeShrinking(QSize(800, 600), QSize(400, 300), DisplayMode::OriginalSize);
    QCOMPARE(original.GetScale(), 1.0);

    PageGeometry custom;
    custom.SetShrinkOnly(true);
    custom.SetViewport(QSize(800, 600), 1.0);
    custom.SetCustomScale(2.0, QPointF());
    custom.SetDisplayMode(DisplayMode::CustomScale);
    custom.SetPage(QSize(400, 300));
    QCOMPARE(custom.GetScale(), 2.0);
}

void TestPageGeometry::shrinkOnly_zoomIn_goesBeyondTheOriginalSize()
{
    // Zooming by hand is not limited: from 100% to the next step.
    PageGeometry geometry = MakeShrinking(QSize(800, 600), QSize(400, 300));
    QCOMPARE(geometry.GetScale(), 1.0);
    geometry.ZoomIn(QPointF(400, 300));
    QCOMPARE(geometry.GetScale(), 1.25);
    QVERIFY(geometry.IsZoomedManually());
}

void TestPageGeometry::shrinkOnly_twoPages_togetherAtMostTheOriginalSize()
{
    // 300×400 and a page of half its resolution, 150×200, as high as the
    // first: 600×400 together, which 1000×700 would fit at 5/3. At 100%, the
    // second page as high as the first, at twice its size.
    PageGeometry geometry;
    geometry.SetShrinkOnly(true);
    geometry.SetViewport(QSize(1000, 700), 1.0);
    geometry.SetPages({QSize(300, 400), QSize(150, 200)});
    QCOMPARE(geometry.GetScale(), 1.0);
    QCOMPARE(geometry.GetScaledSize(), QSize(600, 400));
    QCOMPARE(geometry.GetPageRect(), QRectF(200, 150, 600, 400));
    QCOMPARE(geometry.GetSlotScale(1), 2.0);
}

void TestPageGeometry::shrinkOnly_turned_judgedAsTurned()
{
    // 300×700 fits 800×600 at 6/7 upright; turned, 700×300 would fit at
    // 8/7, more than its size.
    PageGeometry geometry = MakeShrinking(QSize(800, 600), QSize(300, 700));
    QVERIFY(qAbs(geometry.GetScale() - 6.0 / 7) < 1e-9);
    geometry.Rotate(1);
    QCOMPARE(geometry.GetScale(), 1.0);
    QCOMPARE(geometry.GetPageRect(), QRectF(50, 150, 700, 300));
}

void TestPageGeometry::shrinkOnly_highDpi_countsPhysicalPixels()
{
    // At 200%, 800×600 is 1600×1200 physical pixels, which would fit
    // 1000×500 at 160%. At 100% a pixel of it for each physical one: 500×250
    // logical pixels.
    const PageGeometry geometry =
        MakeShrinking(QSize(800, 600), QSize(1000, 500), DisplayMode::FitWindow, 2.0);
    QCOMPARE(geometry.GetScale(), 1.0);
    QCOMPARE(geometry.GetPageRect(), QRectF(150, 175, 500, 250));
}

void TestPageGeometry::setShrinkOnly_changed_fitsAgainKeepingTheCentre()
{
    // Fit width: 400×1200 at 200% in 800×600, its middle (1200 of 2400) at
    // the centre of the view; as it shrinks, its middle (600 of 1200) stays
    // there.
    PageGeometry geometry = Make(QSize(800, 600), QSize(400, 1200), DisplayMode::FitWidth);
    QVERIFY(!geometry.IsShrinkOnly());
    QCOMPARE(geometry.GetScale(), 2.0);
    geometry.SetScroll(QPointF(0, 900));
    geometry.SetShrinkOnly(true);
    QCOMPARE(geometry.GetScale(), 1.0);
    QCOMPARE(geometry.GetScroll(), QPointF(0, 300));
    geometry.SetShrinkOnly(false);
    QCOMPARE(geometry.GetScale(), 2.0);
    QCOMPARE(geometry.GetScroll(), QPointF(0, 900));
}

void TestPageGeometry::setShrinkOnly_zoomedManually_keepsTheScale()
{
    PageGeometry geometry = Make(QSize(800, 600), QSize(400, 300));  // fits at 200%
    geometry.ZoomTo(3.0, QPointF(400, 300));
    geometry.SetShrinkOnly(true);
    QVERIFY(geometry.IsZoomedManually());
    QCOMPARE(geometry.GetScale(), 3.0);
    // Back to the display mode: at most the page's size now.
    geometry.SetDisplayMode(DisplayMode::FitWindow);
    QCOMPARE(geometry.GetScale(), 1.0);
}

void TestPageGeometry::autoRotation_widePageInATallViewport_turnedTheWaySet_data()
{
    QTest::addColumn<AutoRotation>("rotation");
    QTest::addColumn<int>("expected");

    QTest::newRow("clockwise") << AutoRotation::Clockwise << 1;
    QTest::newRow("counterclockwise") << AutoRotation::Counterclockwise << 3;
}

void TestPageGeometry::autoRotation_widePageInATallViewport_turnedTheWaySet()
{
    // 1000×500 in 600×800: turned, 500×1000 fits at 80%, as high as the
    // viewport.
    QFETCH(AutoRotation, rotation);
    QFETCH(int, expected);
    const PageGeometry geometry = MakeAutoRotating(QSize(600, 800), QSize(1000, 500), rotation);
    QCOMPARE(geometry.GetRotation(), expected);
    QCOMPARE(geometry.GetScale(), 0.8);
    QCOMPARE(geometry.GetScaledSize(), QSize(400, 800));
    QCOMPARE(geometry.GetPageRect(), QRectF(100, 0, 400, 800));
}

void TestPageGeometry::autoRotation_otherwise_notTurned_data()
{
    QTest::addColumn<QSize>("viewport");
    QTest::addColumn<QSize>("page");
    QTest::addColumn<AutoRotation>("rotation");

    QTest::newRow("viewport wider than high")
        << QSize(800, 600) << QSize(1000, 500) << AutoRotation::Clockwise;
    QTest::newRow("square viewport")
        << QSize(700, 700) << QSize(1000, 500) << AutoRotation::Clockwise;
    QTest::newRow("no viewport yet") << QSize(0, 0) << QSize(1000, 500) << AutoRotation::Clockwise;
    QTest::newRow("page higher than wide")
        << QSize(600, 800) << QSize(500, 1000) << AutoRotation::Clockwise;
    QTest::newRow("square page") << QSize(600, 800) << QSize(500, 500)
                                 << AutoRotation::Counterclockwise;
    QTest::newRow("not set") << QSize(600, 800) << QSize(1000, 500) << AutoRotation::None;
}

void TestPageGeometry::autoRotation_otherwise_notTurned()
{
    QFETCH(QSize, viewport);
    QFETCH(QSize, page);
    QFETCH(AutoRotation, rotation);
    const PageGeometry geometry = MakeAutoRotating(viewport, page, rotation);
    QCOMPARE(geometry.GetRotation(), 0);
}

void TestPageGeometry::autoRotation_twoPagesSideBySide_notTurned()
{
    // The double page turns a page shown alone (the cover, a wide page, the
    // last one), not two side by side, wide as they are together, nor one
    // beside the blank page (Shift+D).
    PageGeometry geometry;
    geometry.SetAutoRotation(AutoRotation::Clockwise);
    geometry.SetViewport(QSize(600, 800), 1.0);
    geometry.SetPages({QSize(400, 500), QSize(400, 500)});
    QCOMPARE(geometry.GetRotation(), 0);
    geometry.SetPages({QSize(), QSize(1000, 500)});
    QCOMPARE(geometry.GetRotation(), 0);
    geometry.SetPages({QSize(1000, 500)});
    QCOMPARE(geometry.GetRotation(), 1);
}

void TestPageGeometry::autoRotation_viewportChanged_judgedAgain()
{
    // The screen turned, or the window made full screen: turned, and back.
    PageGeometry geometry = MakeAutoRotating(QSize(800, 600), QSize(1000, 500));
    QCOMPARE(geometry.GetRotation(), 0);
    QCOMPARE(geometry.GetScaledSize(), QSize(800, 400));
    geometry.SetViewport(QSize(600, 800), 1.0);
    QCOMPARE(geometry.GetRotation(), 1);
    QCOMPARE(geometry.GetScaledSize(), QSize(400, 800));
    geometry.SetViewport(QSize(800, 600), 1.0);
    QCOMPARE(geometry.GetRotation(), 0);
    QCOMPARE(geometry.GetScaledSize(), QSize(800, 400));
}

void TestPageGeometry::autoRotation_turnedAsTheViewportChanged_keepsThePointAtTheCentre()
{
    // As R turns it: at original size, the point 300, 50 of the 400×200 page
    // at the centre of 120×100, the top of the page in view; turned
    // clockwise in 100×120, that point is at 150, 300 of the 200×400 page,
    // at the centre still (the top is another side of the page now).
    PageGeometry geometry;
    geometry.SetAutoRotation(AutoRotation::Clockwise);
    geometry.SetReadingDirection(ReadingDirection::LeftToRight);
    geometry.SetViewport(QSize(120, 100), 1.0);
    geometry.SetDisplayMode(DisplayMode::OriginalSize);
    geometry.SetPage(QSize(400, 200));
    geometry.SetScroll(QPointF(240, 0));
    geometry.SetViewport(QSize(100, 120), 1.0);
    QCOMPARE(geometry.GetRotation(), 1);
    QCOMPARE(geometry.GetScroll(), QPointF(100, 240));
}

void TestPageGeometry::autoRotation_rotatedByHand_fromTheAutoAngleAndStaysUntilTheNextPage()
{
    // R from the angle turned automatically; turned by hand, the page stays
    // as it is as the viewport changes, until the next page.
    PageGeometry geometry = MakeAutoRotating(QSize(600, 800), QSize(1000, 500));
    QCOMPARE(geometry.GetRotation(), 1);
    geometry.Rotate(1);
    QCOMPARE(geometry.GetRotation(), 2);
    geometry.SetViewport(QSize(800, 600), 1.0);
    QCOMPARE(geometry.GetRotation(), 2);
    geometry.SetViewport(QSize(600, 900), 1.0);
    QCOMPARE(geometry.GetRotation(), 2);
    geometry.SetPage(QSize(1200, 600));
    QCOMPARE(geometry.GetRotation(), 1);
    // Back upright by hand (Shift+R): it stays so.
    geometry.Rotate(-1);
    QCOMPARE(geometry.GetRotation(), 0);
    geometry.SetViewport(QSize(600, 800), 1.0);
    QCOMPARE(geometry.GetRotation(), 0);
}

void TestPageGeometry::autoRotation_nextPage_judgedForIt()
{
    PageGeometry geometry =
        MakeAutoRotating(QSize(600, 800), QSize(1000, 500), AutoRotation::Counterclockwise);
    QCOMPARE(geometry.GetRotation(), 3);
    geometry.SetPage(QSize(500, 1000));
    QCOMPARE(geometry.GetRotation(), 0);
    geometry.SetPage(QSize(1000, 500));
    QCOMPARE(geometry.GetRotation(), 3);
    geometry.SetPage(QSize());  // no page
    QCOMPARE(geometry.GetRotation(), 0);
}

void TestPageGeometry::setAutoRotation_changed_turnsThePageShownAtOnce()
{
    // From the settings or the menu.
    PageGeometry geometry = MakeAutoRotating(QSize(600, 800), QSize(1000, 500), AutoRotation::None);
    QCOMPARE(geometry.GetRotation(), 0);
    QCOMPARE(geometry.GetScaledSize(), QSize(600, 300));
    geometry.SetAutoRotation(AutoRotation::Clockwise);
    QCOMPARE(geometry.GetAutoRotation(), AutoRotation::Clockwise);
    QCOMPARE(geometry.GetRotation(), 1);
    QCOMPARE(geometry.GetScaledSize(), QSize(400, 800));
    geometry.SetAutoRotation(AutoRotation::Counterclockwise);
    QCOMPARE(geometry.GetRotation(), 3);
    geometry.SetAutoRotation(AutoRotation::None);
    QCOMPARE(geometry.GetRotation(), 0);
    QCOMPARE(geometry.GetScaledSize(), QSize(600, 300));
}

void TestPageGeometry::setAutoRotation_rotatedByHand_thePageStaysAsItIs()
{
    PageGeometry geometry = MakeAutoRotating(QSize(600, 800), QSize(1000, 500), AutoRotation::None);
    geometry.Rotate(1);
    geometry.SetAutoRotation(AutoRotation::Counterclockwise);
    QCOMPARE(geometry.GetRotation(), 1);
    geometry.SetPage(QSize(1000, 500));  // the next page
    QCOMPARE(geometry.GetRotation(), 3);
}

void TestPageGeometry::flip_page_mirroredAsSeenKeepingThePointAtTheCentre()
{
    // M27 (設計重點 6): mirrored as seen, left to right or up and down, the
    // point of the page at the centre of the view staying there: the same
    // part of the page is in view, mirrored. The part in view is of the page
    // before it is mirrored, as it is scaled. Again: as it was.
    PageGeometry geometry = Make(QSize(800, 600), QSize(2000, 1500), DisplayMode::OriginalSize);
    QCOMPARE(geometry.GetScroll(), QPointF(1200, 0));  // right to left: from the right
    QVERIFY(!geometry.IsFlipped(Qt::Horizontal));
    QVERIFY(!geometry.IsFlipped(Qt::Vertical));
    QCOMPARE(geometry.GetPartInView(), QRect(1200, 0, 800, 600));
    QCOMPARE(geometry.GetPartInView(0.25), QRect(1000, 0, 1000, 750));

    geometry.Flip(Qt::Horizontal);
    QVERIFY(geometry.IsFlipped(Qt::Horizontal));
    QVERIFY(!geometry.IsFlipped(Qt::Vertical));
    QCOMPARE(geometry.GetScroll(), QPointF(0, 0));
    QCOMPARE(geometry.GetPageRect(), QRectF(0, 0, 2000, 1500));
    QCOMPARE(geometry.GetPartInView(), QRect(1200, 0, 800, 600));
    QCOMPARE(geometry.GetPartInView(0.25), QRect(1000, 0, 1000, 750));

    geometry.Flip(Qt::Vertical);
    QVERIFY(geometry.IsFlipped(Qt::Horizontal));
    QVERIFY(geometry.IsFlipped(Qt::Vertical));
    QCOMPARE(geometry.GetScroll(), QPointF(0, 900));
    QCOMPARE(geometry.GetPartInView(), QRect(1200, 0, 800, 600));

    geometry.Flip(Qt::Horizontal);
    geometry.Flip(Qt::Vertical);
    QVERIFY(!geometry.IsFlipped(Qt::Horizontal));
    QVERIFY(!geometry.IsFlipped(Qt::Vertical));
    QCOMPARE(geometry.GetScroll(), QPointF(1200, 0));
    QCOMPARE(geometry.GetPartInView(), QRect(1200, 0, 800, 600));
}

void TestPageGeometry::flip_twoPages_theirPlacesMirroredToo()
{
    // Two pages are mirrored together: left to right, their places swap
    // sides, each page mirrored in its own; up and down, they stay. Right to
    // left the first is on the right.
    PageGeometry geometry = MakeGroup(QSize(800, 600), {QSize(300, 600), QSize(500, 600)});
    QCOMPARE(geometry.GetSlotRect(0), QRectF(500, 0, 300, 600));
    QCOMPARE(geometry.GetSlotRect(1), QRectF(0, 0, 500, 600));
    geometry.Flip(Qt::Horizontal);
    QCOMPARE(geometry.GetSlotRect(0), QRectF(0, 0, 300, 600));
    QCOMPARE(geometry.GetSlotRect(1), QRectF(300, 0, 500, 600));
    QCOMPARE(geometry.GetSlotAt(QPointF(100, 300)), 0);
    QCOMPARE(geometry.GetSlotAt(QPointF(700, 300)), 1);
    geometry.Flip(Qt::Vertical);
    QCOMPARE(geometry.GetSlotRect(0), QRectF(0, 0, 300, 600));
    QCOMPARE(geometry.GetSlotRect(1), QRectF(300, 0, 500, 600));

    // Larger than the view: the part of each page in view, before it is
    // mirrored, is the same part as before.
    PageGeometry large =
        MakeGroup(QSize(400, 600), {QSize(300, 1200), QSize(500, 1200)}, DisplayMode::OriginalSize);
    QCOMPARE(large.GetSlotPartInView(0), QRect(0, 0, 300, 600));
    QCOMPARE(large.GetSlotPartInView(1), QRect(400, 0, 100, 600));
    large.Flip(Qt::Horizontal);
    QCOMPARE(large.GetSlotRect(0), QRectF(0, 0, 300, 1200));
    QCOMPARE(large.GetSlotRect(1), QRectF(300, 0, 500, 1200));
    QCOMPARE(large.GetSlotPartInView(0), QRect(0, 0, 300, 600));
    QCOMPARE(large.GetSlotPartInView(1), QRect(400, 0, 100, 600));
}

void TestPageGeometry::flip_thenRotated_theMirrorTurnsWithThePage()
{
    // Turned after it is mirrored, the page turns as it is seen, mirror and
    // all (設計重點 6.2: as seen): mirrored left to right and turned a
    // quarter, it is mirrored up and down as seen; turned back, left to
    // right again. A half turn leaves it so, as one mirrored both ways (a
    // half turn itself).
    PageGeometry geometry = Make(QSize(800, 600), QSize(400, 300));
    geometry.Flip(Qt::Horizontal);
    geometry.Rotate(1);
    QCOMPARE(geometry.GetRotation(), 1);
    QVERIFY(!geometry.IsFlipped(Qt::Horizontal));
    QVERIFY(geometry.IsFlipped(Qt::Vertical));
    geometry.Rotate(-1);
    QCOMPARE(geometry.GetRotation(), 0);
    QVERIFY(geometry.IsFlipped(Qt::Horizontal));
    QVERIFY(!geometry.IsFlipped(Qt::Vertical));
    geometry.Rotate(2);
    QVERIFY(geometry.IsFlipped(Qt::Horizontal));
    QVERIFY(!geometry.IsFlipped(Qt::Vertical));
    geometry.Flip(Qt::Vertical);
    geometry.Rotate(1);
    QVERIFY(geometry.IsFlipped(Qt::Horizontal));
    QVERIFY(geometry.IsFlipped(Qt::Vertical));
}

void TestPageGeometry::flip_thenTurnedAutomatically_theMirrorTurnsWithThePage()
{
    // So when the page is turned as the viewport changes (M27, 設計重點 3):
    // a wide page in a high view, then in a wide one.
    PageGeometry geometry = MakeAutoRotating(QSize(600, 800), QSize(400, 300));
    QCOMPARE(geometry.GetRotation(), 1);
    geometry.Flip(Qt::Horizontal);
    geometry.SetViewport(QSize(800, 600), 1.0);
    QCOMPARE(geometry.GetRotation(), 0);
    QVERIFY(!geometry.IsFlipped(Qt::Horizontal));
    QVERIFY(geometry.IsFlipped(Qt::Vertical));
}

void TestPageGeometry::flip_nextPageOrNoPage_notFlipped()
{
    // As turned by hand (設計重點 6.2): only the page shown; the next is not
    // mirrored, nor two shown next. Without a page, nothing.
    PageGeometry geometry = Make(QSize(800, 600), QSize(400, 300));
    geometry.Flip(Qt::Horizontal);
    geometry.Flip(Qt::Vertical);
    geometry.SetPage(QSize(400, 300));
    QVERIFY(!geometry.IsFlipped(Qt::Horizontal));
    QVERIFY(!geometry.IsFlipped(Qt::Vertical));
    geometry.Flip(Qt::Horizontal);
    geometry.SetPages({QSize(400, 300), QSize(400, 300)});
    QVERIFY(!geometry.IsFlipped(Qt::Horizontal));
    // Shown otherwise, it stays mirrored.
    geometry.Flip(Qt::Horizontal);
    geometry.SetDisplayMode(DisplayMode::OriginalSize);
    geometry.SetViewport(QSize(700, 500), 1.0);
    QVERIFY(geometry.IsFlipped(Qt::Horizontal));

    PageGeometry none;
    none.Flip(Qt::Horizontal);
    QVERIFY(!none.IsFlipped(Qt::Horizontal));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestPageGeometry)
#include "test_PageGeometry.moc"
