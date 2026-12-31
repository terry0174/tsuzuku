#include <QApplication>
#include <QBuffer>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>
#include <QTransform>
#include <QWheelEvent>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <new>
#include <utility>

#include <webp/encode.h>

#include "../image/TestImages.h"
#include "../image/WholeFrames.h"
#include "../vfs/FakeBackend.h"
#include "core/AutoRotation.h"
#include "core/KeyAction.h"
#include "core/KeyboardShortcutManager.h"
#include "core/MouseInput.h"
#include "core/PageBackground.h"
#include "image/ImageCache.h"
#include "image/ImageDecoder.h"
#include "image/ImageLoader.h"
#include "image/Resampler.h"
#include "image/ThumbnailService.h"
#include "ui/DebugOverlay.h"
#include "ui/ErrorText.h"
#include "ui/InterpolationText.h"
#include "ui/OverlayScrollBar.h"
#include "ui/PreviewPanel.h"
#include "ui/Theme.h"
#include "utils/Paths.h"
#include "utils/TaskScheduler.h"
#include "vfs/ContentNavigator.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

constexpr int kTimeoutMs = 10000;
// The volumes of a series: Vol 1 (four pages, the last broken), Vol 2 (two
// pages) and Vol 4 (one).
const QString kSeries = QStringLiteral("D:/manga");
const QString kFolder = QStringLiteral("D:/manga/Vol 1");
const QString kVolume2 = QStringLiteral("D:/manga/Vol 2");
const QString kVolume4 = QStringLiteral("D:/manga/Vol 4");
// Another series, in which the folder after the first has no images: not
// passed over (docs/milestones/M9.5-keyboard.md, 切換資料夾的規則).
const QString kGapSeries = QStringLiteral("D:/gap");
const QString kGapFirst = QStringLiteral("D:/gap/Vol 1");
const QString kGapExtras = QStringLiteral("D:/gap/Vol 1 extras");
const QString kLong = QStringLiteral("D:/manga/Long");
// Animations (M12): 001.gif (qt/animation.gif: five frames of 100, 0, 20, 50
// and 1000 ms), 002.jpg (still), 003.webp (webp/animation.webp); all 64×48.
const QString kAnimations = QStringLiteral("D:/animations");

VfsPath PathIn(const QString& folder, const QString& name)
{
    return VfsPath{JoinPath(folder, name), QString()};
}

VfsPath PathOf(const QString& name)
{
    return PathIn(kFolder, name);
}

// The double page (M13): pages 01.png and on, each in its colour
// (NavigateToDoubleFolder()).
const QString kDouble = QStringLiteral("D:/double");
const QString kDoubleOther = QStringLiteral("D:/double other");
const QString kDoubleAnimations = QStringLiteral("D:/double animations");
// Pages of four colours (NavigateToFlipFolder(), M27).
const QString kFlip = QStringLiteral("D:/flip");

QString DoublePageName(int index)
{
    return QStringLiteral("%1.png").arg(index + 1, 2, 10, QLatin1Char('0'));
}

VfsPath DoublePagePath(int index)
{
    return PathIn(kDouble, DoublePageName(index));
}

QColor DoublePageColour(int index)
{
    return QColor::fromHsv((index * 47) % 360, 200, 220);
}

// Whether colour is about expected (as drawn scaled).
bool IsAbout(QColor colour, QColor expected)
{
    return std::abs(colour.red() - expected.red()) <= 8 &&
           std::abs(colour.green() - expected.green()) <= 8 &&
           std::abs(colour.blue() - expected.blue()) <= 8;
}

// Turns the mouse wheel over panel at position by delta: 120 for a step,
// negative towards the user (down). At time (QInputEvent::timestamp(), in
// milliseconds): steps at the same time are of one swipe of a touchpad.
void Wheel(QAbstractScrollArea& panel, int delta, Qt::KeyboardModifiers modifiers = {},
           QPointF position = QPointF(10, 10), quint64 time = 0)
{
    QWheelEvent event(position, panel.viewport()->mapToGlobal(position), QPoint(), QPoint(0, delta),
                      Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
    event.setTimestamp(time);
    QApplication::sendEvent(panel.viewport(), &event);
}

// As Wheel(), at time.
void WheelAt(QAbstractScrollArea& panel, int delta, quint64 time,
             Qt::KeyboardModifiers modifiers = {})
{
    Wheel(panel, delta, modifiers, QPointF(10, 10), time);
}

// A swipe of a touchpad: count steps of delta from time, 10 ms apart. The
// time after it.
quint64 Swipe(QAbstractScrollArea& panel, int delta, int count, quint64 time)
{
    for (int i = 0; i < count; ++i) {
        WheelAt(panel, delta, time);
        time += 10;
    }
    return time;
}

// As WheelAt(), by angle (QWheelEvent::angleDelta()): x across, negative to
// the right (the wheel tilted right, a touchpad swiped so), y as Wheel()'s.
void WheelBy(QAbstractScrollArea& panel, QPoint angle, quint64 time,
             Qt::KeyboardModifiers modifiers = {})
{
    const QPointF position(10, 10);
    QWheelEvent event(position, panel.viewport()->mapToGlobal(position), QPoint(), angle,
                      Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
    event.setTimestamp(time);
    QApplication::sendEvent(panel.viewport(), &event);
}

// As Swipe(), by angle.
quint64 SwipeBy(QAbstractScrollArea& panel, QPoint angle, int count, quint64 time)
{
    for (int i = 0; i < count; ++i) {
        WheelBy(panel, angle, time);
        time += 10;
    }
    return time;
}

// Gives the keys to panel as when the program runs: its window active, the
// focus in it.
bool Focus(QWidget& panel)
{
    panel.activateWindow();
    if (!QTest::qWaitForWindowActive(&panel)) {
        return false;
    }
    panel.setFocus();
    return panel.hasFocus();
}

// Holds every decoding thread of a scheduler until released: the pages wait
// to be decoded.
class DecodeGate {
public:
    explicit DecodeGate(TaskScheduler& scheduler)
        : count_(scheduler.GetThreadCount(TaskScheduler::Lane::Decode)),
          state_(std::make_shared<State>())
    {
        for (int i = 0; i < count_; ++i) {
            scheduler.Submit(TaskScheduler::Lane::Decode, TaskScheduler::Priority::Current,
                             [state = state_](const TaskToken&) {
                                 state->started.release();
                                 state->gate.tryAcquire(1, kTimeoutMs);
                             });
        }
        state_->started.tryAcquire(count_, kTimeoutMs);
    }

    ~DecodeGate() { state_->gate.release(count_); }

private:
    // Shared with the tasks held: released, they may still be leaving the
    // semaphore when the gate is gone (M12-R6, as M12 did for
    // test_AnimationPlayer).
    struct State {
        QSemaphore started;
        QSemaphore gate;
    };
    const int count_;
    std::shared_ptr<State> state_;
};

// A PNG file of an image of size, in one colour.
QByteArray Png(QSize size, const QColor& colour = QColor(30, 200, 60))
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(colour);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

// A PNG file of an image of size in four colours, a quarter each: another
// image once mirrored either way, or turned (M27, 翻轉).
QByteArray QuadrantsPng(QSize size)
{
    QImage image(size, QImage::Format_RGB32);
    const int half_width = size.width() / 2;
    const int half_height = size.height() / 2;
    QPainter painter(&image);
    painter.fillRect(QRect(0, 0, half_width, half_height), QColor(220, 40, 40));
    painter.fillRect(QRect(half_width, 0, size.width() - half_width, half_height),
                     QColor(40, 180, 60));
    painter.fillRect(QRect(0, half_height, half_width, size.height() - half_height),
                     QColor(40, 80, 220));
    painter.fillRect(
        QRect(half_width, half_height, size.width() - half_width, size.height() - half_height),
        QColor(230, 200, 40));
    painter.end();
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

// A lossless WebP file of size in colour. Decoded smaller, WebP is exactly
// as large as fits in the size asked for (FitWithin()).
QByteArray Webp(QSize size, const QColor& colour)
{
    QImage image(size, QImage::Format_ARGB32);  // B, G, R, A in memory
    image.fill(colour);
    uint8_t* out = nullptr;
    const size_t bytes = WebPEncodeLosslessBGRA(image.constBits(), image.width(), image.height(),
                                                static_cast<int>(image.bytesPerLine()), &out);
    QByteArray data(reinterpret_cast<const char*>(out), static_cast<qsizetype>(bytes));
    WebPFree(out);
    return data;
}

// The pixels a widget shows, to compare with an image.
QImage Pixels(QWidget& widget)
{
    return widget.grab().toImage().convertToFormat(QImage::Format_RGB32);
}

// How actual differs from expected (in RGB): its size, or its first pixel
// that is not the same. Empty when they are the same.
QString PixelDifference(const QImage& actual, const QImage& expected)
{
    if (actual.size() != expected.size()) {
        return QStringLiteral("%1x%2 instead of %3x%4")
            .arg(actual.width())
            .arg(actual.height())
            .arg(expected.width())
            .arg(expected.height());
    }
    const QImage a = actual.convertToFormat(QImage::Format_RGB32);
    const QImage b = expected.convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            if (a.pixel(x, y) != b.pixel(x, y)) {
                return QStringLiteral("pixel %1,%2 is %3 instead of %4")
                    .arg(x)
                    .arg(y)
                    .arg(a.pixel(x, y), 8, 16, QLatin1Char('0'))
                    .arg(b.pixel(x, y), 8, 16, QLatin1Char('0'));
            }
        }
    }
    return {};
}

}  // namespace

class TestPreviewPanel : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void showPage_listedImage_isShownWithItsPageNumber();
    void loadingChanged_pageAskedForThenShown_toldBoth();
    void showPage_beforeTheLocationIsListed_findsItsPageOnceListed();
    void showPage_nameInAnotherCase_isThePageListedWhereCaseIsIgnored();
    void showPage_beforeThePanelIsShown_isScaledForTheSizeShown();
    void showPage_slowPage_waitedForWithoutANotice();
    void notices_areToldToTheWindow();
    void showPage_anotherPage_keepsThePageBeforeUntilReady();
    void showPage_brokenImage_isShownAsFailed();
    void paint_pageAt100Percent_drawsItsPixels();
    void paint_pageScaledDown_drawsTheScaledImage1To1();
    void paint_scaledDownThenOriginalSize_drawsFromTheWholeImage();
    void zoom_scaledWhileAt100Percent_isScaledAgainWhenBack();
    void showPage_pageBeforeScaledMeanwhile_isNotDrawnForTheNextPage();
    void resize_smaller_scalesThePageAgain();
    void refresh_imageGone_showsThePageInItsPlace();
    void refresh_imageReplacedByOneOfItsName_showsTheNewOne();
    void refresh_lastPageGone_showsTheNewLastPage();
    void refresh_fewerPages_thePagesGivenAreInTheList();
    void refresh_otherPageOfTheSpreadGone_showsThePageNowBesideIt();
    void reload_otherPageOfTheSpreadGoneListedMeanwhile_showsThePageNowBesideIt();
    void refresh_noImagesLeft_saysSo();
    void escape_asksToLeave();
    void contextMenu_mouseOrKey_isAskedForWhereItIs();
    void middleButton_asksForItsActionWhenPressed();
    void rightButton_withAnAction_asksForItWhenLetGoAndNoMenu();
    void rightButton_withAnActionAndShift_opensTheMenu();
    void rightButton_withoutAnAction_opensTheMenuOnly();
    void readingDirection_actions_followAndSetItButNotTheKeys();
    void keepPagePlace_viewportShrinks_pageStaysWhereItIs();
    void clear_pageLoading_nothingIsShown();
    void nextPage_middle_turnsToTheNextAndBack();
    void firstAndLastPage_goToTheEnds();
    void nextPage_lastPage_opensTheNextFolderAtItsFirstPage();
    void nextPage_lastPage_nextFolderWithoutImages_hasNoPages();
    void nextFolder_folderWithoutImages_hasNoPages();
    void previousPage_firstPage_opensThePreviousFolderAtItsFirstPage();
    void previousPage_firstPageLastPageSet_opensThePreviousFolderAtItsLastPage();
    void previousPage_anotherLocationBeforeItIsListed_notTakenForIt();
    void previousPage_doublePageLastPageSet_opensThePreviousFolderAtItsLastSpread();
    void previousFolder_lastPageSet_stillAtItsFirstPage();
    void nextPage_nextFolderSlowToLoad_itsNameStaysItsTime();
    void showPage_whileGoingToTheNextFolder_showsThatPage();
    void previousPage_whileFindingTheNextFolder_staysInThisOne();
    void nextPage_pathsResetWhileFinding_findsAgain();
    void nextPage_folderListedAgainWhileFinding_staysUntilFound();
    void nextPage_findingTheNextFolderTakesLong_pageStaysThenItsName();
    void clear_whileFindingTheNextFolder_staysThere();
    void nextPage_lastFolder_staysAndSaysSo();
    void nextPage_lastPageSetToFirstPage_goesBackToTheFirstPage();
    void nextPage_lastPageSetToStay_staysAndSaysSo();
    void previousPage_firstFolder_staysAndSaysSo();
    void nextFolder_anyPage_opensTheNextOrPreviousAtItsFirstPage();
    void keys_eitherDirection_rightIsTheNextPage_data();
    void keys_eitherDirection_rightIsTheNextPage();
    void pageDownAndUp_turnWhateverTheDirection();
    void pageDownAndUp_keypad_turnToo();
    void arrowKeys_eachSettingAndDirection_turnAsSet_data();
    void arrowKeys_eachSettingAndDirection_turnAsSet();
    void displayMode_keyM_cyclesThroughTheFiveModes();
    void customScaleAction_fitted_fixesTheScaleShownForTheNextPages();
    void zoomKeys_customScale_changeTheScaleAndAreSaid();
    void setCustomScale_fromTheSettings_shownAtOnceAndNotSaid();
    void setShrinkOnly_smallPage_originalSizeAtOnceAndForTheNextPages();
    void pageBackground_eachColour_besideAndThroughThePageAtOnce_data();
    void pageBackground_eachColour_besideAndThroughThePageAtOnce();
    void pageBackground_aColour_errorTextByItsLightness();
    // Auto-rotation (docs/milestones/M27-display-and-switching.md, 設計重點 3)
    void autoRotation_tallView_widePageTurnedTheWaySet_data();
    void autoRotation_tallView_widePageTurnedTheWaySet();
    void autoRotation_tallPage_notTurnedTheWidePageBeforeIs();
    void autoRotation_shrunk_scaledTurnedAsLoadedNotAgain();
    void autoRotation_preloadedPage_fromTheCacheAsItWasLoaded();
    void autoRotation_doublePage_pagesAloneTurnedTwoSideBySideNot();
    void autoRotation_resized_judgedAgain();
    void autoRotation_rotatedByHand_staysUntilTheNextPage();
    void setAutoRotation_changed_thePageShownTurnsAtOnce();
    void autoRotation_widePageRatio_onlyForThePairing();
    void zoomKeys_stepAndBackToTheDisplayMode();
    void zoomKeys_ctrlAndKeypadPlus_zoomInAsCtrlEquals();
    void zoomKeys_plusAndMinusAlone_doNothing();
    void zoomKeys_globalKeysChanged_zoomHere();
    void shortcuts_keysFormerlyFixed_canBeRemoved();
    void ctrlWheel_zoomsAroundTheMouse();
    void drag_largePage_pansItWithAHand();
    void clickCursor_halves_arrowsTowardsTheirSides();
    void clickCursor_twoPages_changesAtTheSpine();
    void clickCursor_endsOfTheBook_folderFirstPageOrPage();
    void clickCursor_goingToAPage_thePointer();
    void clickCursor_listedAgain_foldersBesideLookedUpAgain();
    void clickCursor_folderAfterGoneNotFound_theArrow();
    void clickCursor_foldersChanged_lookedUpAgain();
    void clickCursor_screenOfAnotherScale_drawnForIt();
    void clickCursor_viewMovedUnderTheMouse_whereTheMouseIsNow();
    void clickCursor_lookUpTakenOverWhileHidden_askedAgainWhenShown();
    void keysTurningPages_hideTheCursor_data();
    void keysTurningPages_hideTheCursor();
    void cursorHiddenByKeys_mouseUsed_shownAgain();
    void cursorHiddenByKeys_enteredWhereItStands_staysHidden();
    void scrollBars_largePage_overItFollowingAndDragged();
    void drag_panelMovesMeanwhile_pageFollowsOnlyTheMouse();
    void drag_releaseLost_movingTheMouseDoesNotDrag();
    void scrollKeys_tallPage_scrollALittle();
    void space_tallPage_scrollsThenTurns();
    void space_widePage_goesInTheReadingDirection();
    void rotate_keys_turnThePageUntilItIsTurned();
    void paint_turnedPage_drawsItTurnedClockwise();
    void flip_keys_mirrorThePageAsSeenAndBack();
    void flip_turnedPage_mirroredAsSeenAndTurnsWithIt();
    void flip_doublePage_theTwoPagesTogether();
    void flip_nextPage_notMirrored();
    void zoom_turningThePage_endsIt();
    void wheel_fittingPage_turnsAPagePerStep();
    void wheel_tallPage_scrollsThenTurns();
    void wheel_widePage_scrollsInTheReadingDirection();
    void wheel_zoomSetting_zoomsAndCtrlWheelTurns();
    void wheel_touchpadSwipe_turnsNoPage();
    void wheel_stepsOfTheWheelInARow_turnAPageEach();
    void wheel_touchpadSwipeOverATallPage_scrollsToItsEndOnly();
    void wheel_touchpadOverATallPage_scrollsAsMuchAsSwiped();
    void wheel_touchpadSwipeAlongAWidePage_scrollsToItsEdgeOnly();
    void wheel_stepOfTheWheelATenthOfASecondAfterASwipe_turns();
    void wheel_touchpadLiftedTheOtherWay_turnsNothing();
    void wheel_touchpadWholeStepsInASwipe_areNotTheWheels();
    void wheel_touchpadSwipesRecorded_turnNoPage();
    void wheel_reversedAfterPartOfAStep_zoomsBackAtOnce();
    void wheel_pauseAfterPartOfAStep_startsAgain();
    void wheel_zoomAfterPartOfATurn_eachAddsUpItsOwn();
    void wheel_across_scrollsAWidePageSidewaysOnly();
    void wheel_acrossOnAPageAsWideAsTheView_nothingAndShiftAsWithout();
    void wheel_touchpadAcrossAPageOnlyWider_itsDriftDownDoesNotScroll();
    void wheel_swipedDownAndALittleAcross_scrollsDownOnly();
    void click_halves_theNextPageAsTheReadingGoes_data();
    void click_halves_theNextPageAsTheReadingGoes();
    void click_eachLayout_turnsAsItSays_data();
    void click_eachLayout_turnsAsItSays();
    void click_twoPagesOfDifferentWidths_theSpineIsTheBorder_data();
    void click_twoPagesOfDifferentWidths_theSpineIsTheBorder();
    void doublePage_coverAlone_besideABlankPageDrawnAsAPage();
    void doublePage_clickOnTheCover_turnsOn();
    void doublePage_shiftOnTheCover_takesItsBlankPageAwayAndBack();
    void click_twoPagesTurnedOrSpineOutOfView_theMiddleIsTheBorder_data();
    void click_twoPagesTurnedOrSpineOutOfView_theMiddleIsTheBorder();
    void click_turningOff_doesNotTurnAndDoubleClickAsksForItsAction();
    void doubleClick_clickToTurn_turnsTwoPages_data();
    void doubleClick_clickToTurn_turnsTwoPages();
    void brokenPage_showsWhyItFailedInTextThatCanBeSelected();
    void brokenPage_wideView_detailsUnderTheTitleInTheMiddle();
    void brokenPage_pagesStillTurn();
    void brokenPage_isReportedOncePerVisit();
    void pageRead_shownPage_toldNotABrokenOne();
    void reload_brokenPage_isReportedAgain();
    void turn_page_isTimedUntilItIsDrawn();
    void turn_drawnWhileLoading_isNotOverYet();
    void turn_toTheNextFolder_isTimedUntilItsPageIsDrawn();
    void debugOverlay_shown_showsThePageInTheTopLeftCorner();
    void debugOverlay_shown_followsThePages();
    void debugOverlay_brokenPage_saysWhy();
    void debugOverlay_thumbnailService_showsItsCache();
    void debugOverlay_shown_letsTheClicksThrough();
    void preload_pagesAround_areKeptAsTheyAreDrawn();
    void preload_customScaleChanged_thePagesAroundAtTheNewScale();
    void preload_order_theNextPageFirstThenThoseBefore();
    void preload_goToAPageFarOn_preloadsAroundIt();
    void preload_noRoomInTheCache_preloadsAsManyAsFit();
    void preload_originalSize_asManyAsFitWhole();
    void preload_animationShown_itsFileNotCountedForThePagesAround();
    void preload_noPageShown_leavesThePagesKeptAsTheyAre();
    void turn_toAPagePreloaded_isShownFromTheCacheWithoutReading();
    void turn_pageBefore_keepsOnlyWhatIsDrawn();
    void resize_preloadsThePagesAgainAtTheNewSize();
    void refresh_changedFile_isReadAgain();
    void reload_letsEveryPageGo();
    void navigate_anotherFolder_letsThePagesGo();
    void clear_backToTheThumbnails_keepsThePages();
    void zoom_pageFromTheCache_isDrawnFromTheWholeImageOnceRead();
    void zoom_wholeImageReadAgain_countsInTheCache();
    void clearCache_pageShown_countsItsImagesAsShown();
    void rotate_pageFromTheCache_isScaledFromTheWholeImage();
    void debugOverlay_preload_showsThePagesAroundAndTheCache();
    void resize_dragged_scalesThePageOnceItStops();
    void resize_afterASteadySize_scalesThePageAtOnce();
    void isWindowSizePending_states_tellWhetherTheSizeIsToCome();
    void zoom_pageDecodedSmaller_readsTheWholeImageWhenItNeedsMore();
    void turn_whileTheWholeImageIsRead_dropsIt();
    void zoom_wholeImageCannotBeRead_isNotReadAgain();
    void rotate_decodedAPixelShort_isScaledWithoutReadingAgain();
    void setInterpolation_pageDecodedTwoPixelsShort_isReadOnce();
    void turn_backToAPageThatCouldNotBeRead_readsItAgain();

    void interpolation_unlessSet_isBilinear();
    void paint_enlargedAllInViewByBicubic_drawsTheScaledImage1To1();
    void paint_enlargedByNearestNeighbour_drawsBlocksOfPixels();
    void paint_enlargedBeyondTheView_drawsThePartInView1To1();
    void scroll_beyondThePartInView_scalesThePartWhereTheViewIs();
    void rotate_enlargedBeyondTheView_drawsThePartOfThePageTurned();
    void setInterpolation_pageShown_isScaledAgainAtOnce();
    void setInterpolation_enlargedToBilinear_isDrawnFromTheWholeImageAtOnce();
    void setInterpolation_pageFromTheCache_readsItsWholeImageOnce();
    void setInterpolation_switchedTwiceQuickly_preloadsThePagesAroundOnce();
    void turn_toAPageEnlargedBeyondTheView_isShownWithItsPartInView();
    void interpolationActions_followAndChooseIt();
    void keyI_goesThroughTheInterpolationsAndNamesThem();
    void debugOverlay_interpolation_isShownWithTheScaling();
    void setInterpolation_switchedBackBeforeItIsScaled_keepsWhatIsDrawn();
    void zoom_shrunkThenEnlarged_isDrawnFromTheWholeImageMeanwhile();
    void resize_toNothingWhileZoomedIn_doesNotScaleTheWholePage();
    void preload_arrivingWithAnInterpolationNoLongerChosen_isDropped();
    void scroll_afterScalingRanOutOfMemory_doesNotScaleAgain();
    void setInterpolation_pageFromTheCacheShownSmall_isDecodedSmaller();
    void animation_pageShown_playsItsFramesInPlaceOfThePage();
    void animation_damaged_toldAndListed_data();
    void animation_damaged_toldAndListed();
    void animation_stillPage_isNotAnimated();
    void animation_turnedAwayAndBack_playsItsFramesFromTheCache();
    void animation_played_fileReadOnceForItsPage();
    void animation_zoomed_framesArePreparedForTheNewSize();
    void animation_enlargedBeyondTheView_framesAreDrawnAsDecoded();
    void animation_clear_keepsTheFramesWithItsPage();
    void animation_windowMinimized_pausesAndPlaysOn();
    void animation_windowNotShownBySystem_pausesAndPlaysOn();
    void animation_openedWhileMinimized_playsOnceRestored();
    void animation_framesLate_saysItWaitsForTheIndicator();
    void animation_pageCacheTooSmall_decodesWhilePlaying();
    void animationActions_stillPage_onlyPlayingAndSteppingAreDisabled();
    void keyP_playsAndPausesAndTheItemSaysWhich();
    void keyPeriodAndComma_stepAFrameAndSayWhich();
    void keyPeriodPressedOnBeforeDecoded_saysTheFrameItStopsAt();
    void keyBrackets_changeTheSpeedAndSayIt();
    void keyBackslash_resetsTheSpeedAndSaysIt();
    void animationSpeedActions_followAndSetTheSpeed();
    void animationAutoplayAndLoopActions_followAndSetThePlayer();
    void debugOverlay_animation_showsItsLine();
    void debugOverlay_framesDecodedAtOnce_sayHowMany();
    void animationTooSlow_saysSoInANotice();
    void animation_pagesAroundNotLoadedYet_areCountedAsThePreloadsKeepThem();
    void animation_pagesAroundLoaded_roomIsWorkedOutAgainFromWhatTheyTake();
    void animation_lowMemory_decodedWhilePlaying();

    // The double page (M13).
    void doublePage_twoPages_sideBySideTheFirstOnTheRight();
    void doublePage_leftToRight_theFirstOnTheLeft();
    void doublePage_turning_goesBySpreads();
    void doublePage_goToPage_showsTheSpreadHoldingIt();
    void doublePage_widePage_shownAlone();
    void doublePage_brokenPageBesideANarrowOne_errorOnItsHalfOfTheView();
    void doublePage_readingDirectionChanged_errorMovesWithItsPage();
    void doublePage_brokenPageZoomedSoThatOnlyItIsInView_errorOverTheView();
    void doublePage_brokenPageTurnedAQuarter_errorOnItsHalfAboveOrBelow();
    void doublePage_pageTurnsOutWide_pairedAgainThePageShownStays();
    void doublePage_off_onePageAgain();
    void toggleShift_doublePage_blankPageBeforeTheFirstPage();
    void toggleShift_singlePage_nothing();
    void toggleShift_anotherBook_marksGone();
    void doublePage_turnToPreloadedSpread_fromTheCache();
    void doublePageAnimations_playBoth_bothPlayTheirFramesDrawn();
    void doublePageAnimations_playBoth_theLowerPageHasTheRoomFirst();
    void doublePageAnimations_playBoth_playedPausedAndSteppedTogether();
    void doublePageAnimations_besideAStillPage_playsAsAlone();
    void doublePageAnimations_tooSlow_saidOnceForTheTwo();
    void doublePageAnimations_turnedAway_bothKeepTheirFrames();
    void doublePageAnimations_shownAlone_eachPlaysAsAPageAlone();
    void doublePageAnimations_inOrder_aRoundEachInTurn();
    void doublePageAnimations_inOrderOneCannotPlay_theOtherPlays_data();
    void doublePageAnimations_inOrderOneCannotPlay_theOtherPlays();
    void doublePageAnimations_inOrderChosenOnceOneCannotPlay_theOtherPlays();
    void doublePageAnimations_inOrderWithoutLooping_eachPlaysOnce();
    void doublePageAnimations_inOrder_playedAndSteppedInTurn();
    void doublePageAnimations_inOrderSteppedOneCannotPlay_theOtherStepped();
    void doublePageAnimations_inOrder_secondJudgedAtItsFirstTurn();
    void doublePageAnimations_modeChanged_theTwoShownPlayAsItSays();
    void debugOverlay_doublePage_showsBothPagesAndTheSizesRead();
    void doublePage_turnedToAPageAlone_theOtherSlotIsNotWaitedFor();
    void debugOverlay_loadedAgainWithoutATurn_saysWhereThePagesCameFrom();
    void doublePage_thumbnailMode_readsNoSizes();
    void doublePage_listedAgain_readsTheSizesAroundThePageShownFirst();
    void doublePage_optionsChangedWhileLoading_theSpreadLoadingStays();
    void doublePageAnimations_shownAloneChosen_theSpreadShownChanges();
    void doublePageAnimations_oneFrameOutOfTheCache_pairedAsLoaded();
    void doublePage_shiftAfter_blankPageAfterTheFirstPageOfTheSpread();
    void doublePage_shiftAfter_aPageAloneHasItWithTheNextPage();
    void doublePage_shiftBeforeWithTheBlankAfterThePageBefore_notAvailable();
    void doublePage_shiftAfterWithTheBlankBeforeTheNextPage_notAvailable();
    void doublePage_coverAndWidePageActions_toggleTheRules();
    void doublePage_widePageRatioChanged_pairedAgainAtOnce();
    void setPairingOptions_singlePageSortedAgain_pageNotLoadedAgain();
    void animationAutoplayAndLoopActions_keysCanBeSet();
    void animationAutoplayAndLoopActions_triggered_sayWhetherOn();

private:
    // Lists folder and waits until it is.
    bool NavigateAndWait(const QString& folder = kFolder);
    // A panel with a viewport of size, shown.
    std::unique_ptr<PreviewPanel> MakePanel(QSize size);
    // Shows the page of name (in kFolder), or at path, in panel and waits
    // until it is shown.
    static bool ShowAndWait(PreviewPanel& panel, const QString& name);
    static bool ShowAndWait(PreviewPanel& panel, const VfsPath& path);
    // The cache's key of the page of name, as listed now.
    ImageCache::Key KeyOf(const QString& name) const;
    // Twelve pages, 01.png to 12.png (copies of png/rgb.png, 64 x 48), in
    // kLong, listed.
    bool NavigateToLongFolder();
    // Pages of sizes in kDouble, 01.png and on, each in its colour, listed.
    bool NavigateToDoubleFolder(const QList<QSize>& sizes);
    // Turns the page with turn and waits until the spread turned to is shown.
    static bool TurnAndWait(PreviewPanel& panel, const std::function<void()>& turn);
    // In kDoubleAnimations: 001.png, the cover; 002.gif and 003.gif
    // (qt/animation.gif, five frames of 64 x 48) side by side; 004.png
    // beside 005.gif. Listed.
    bool NavigateToDoubleAnimations();
    // In kFlip: 01.png and 02.png, 64 x 64 in four colours (QuadrantsPng()).
    // Listed.
    bool NavigateToFlipFolder();
    // A panel of size for them: the double page, the wide pages paired too,
    // the animations' clock now_.
    std::unique_ptr<PreviewPanel> MakeDoubleAnimationPanel(QSize size);
    // Plays player's round to its end on the clock now_, as fast as its
    // frames are ready.
    bool PlayRound(AnimationPlayer& player);

    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ContentNavigator> navigator_;
    std::unique_ptr<ImageLoader> loader_;
    std::unique_ptr<TaskScheduler> scheduler_;
    qint64 now_ = 0;  // the animations' clock (AnimationPlayer::SetManualClockForTesting())
};

void TestPreviewPanel::init()
{
    backend_ = std::make_unique<FakeBackend>();
    backend_->AddFolder(kFolder, {{QStringLiteral("001.jpg")},
                                  {QStringLiteral("002.png")},
                                  {QStringLiteral("003.png")},
                                  {QStringLiteral("004.jpg")}});
    const auto add = [this](const QString& name, const QString& test_image) {
        backend_->AddFile(JoinPath(kFolder, name), ReadTestImage(test_image));
    };
    add(QStringLiteral("001.jpg"), QStringLiteral("jpeg/baseline.jpg"));  // all 64×48
    add(QStringLiteral("002.png"), QStringLiteral("png/rgb.png"));
    add(QStringLiteral("003.png"), QStringLiteral("png/rgba.png"));
    add(QStringLiteral("004.jpg"), QStringLiteral("broken/jpeg-corrupt.jpg"));
    backend_->AddFolder(kSeries, {{QStringLiteral("Vol 1"), NodeKind::Folder},
                                  {QStringLiteral("Vol 2"), NodeKind::Folder},
                                  {QStringLiteral("Vol 4"), NodeKind::Folder}});
    backend_->AddFolder(kVolume2, {{QStringLiteral("001.png")}, {QStringLiteral("002.png")}});
    backend_->AddFolder(kVolume4, {{QStringLiteral("001.png")}});
    backend_->AddFolder(kGapSeries, {{QStringLiteral("Vol 1"), NodeKind::Folder},
                                     {QStringLiteral("Vol 1 extras"), NodeKind::Folder}});
    backend_->AddFolder(kGapFirst, {{QStringLiteral("001.png")}});
    backend_->AddFolder(kGapExtras, {{QStringLiteral("notes.txt"), NodeKind::Other}});
    for (const VfsPath& page :
         {PathIn(kVolume2, QStringLiteral("001.png")), PathIn(kVolume2, QStringLiteral("002.png")),
          PathIn(kVolume4, QStringLiteral("001.png")),
          PathIn(kGapFirst, QStringLiteral("001.png"))}) {
        backend_->AddFile(page.host, ReadTestImage(QStringLiteral("png/rgb.png")));
    }
    backend_->AddFolder(
        kAnimations,
        {{QStringLiteral("001.gif")}, {QStringLiteral("002.jpg")}, {QStringLiteral("003.webp")}});
    backend_->AddFile(JoinPath(kAnimations, QStringLiteral("001.gif")),
                      ReadTestImage(QStringLiteral("qt/animation.gif")));
    backend_->AddFile(JoinPath(kAnimations, QStringLiteral("002.jpg")),
                      ReadTestImage(QStringLiteral("jpeg/baseline.jpg")));
    backend_->AddFile(JoinPath(kAnimations, QStringLiteral("003.webp")),
                      ReadTestImage(QStringLiteral("webp/animation.webp")));
    now_ = 0;
    vfs_ = std::make_unique<Vfs>(*backend_);
    navigator_ = std::make_unique<ContentNavigator>(*vfs_);
    loader_ = std::make_unique<ImageLoader>(*vfs_);
    scheduler_ = std::make_unique<TaskScheduler>(2);
}

void TestPreviewPanel::cleanup()
{
    // The tasks use the loader and the file system: they finish first.
    scheduler_.reset();
    loader_.reset();
    navigator_.reset();
    vfs_.reset();
    backend_.reset();
}

bool TestPreviewPanel::NavigateAndWait(const QString& folder)
{
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{folder, QString()});
    return ready.wait(kTimeoutMs);
}

std::unique_ptr<PreviewPanel> TestPreviewPanel::MakePanel(QSize size)
{
    auto panel = std::make_unique<PreviewPanel>(*navigator_, *loader_, *scheduler_);
    panel->resize(size);
    panel->show();
    if (!QTest::qWaitForWindowExposed(panel.get())) {
        return nullptr;
    }
    return panel;
}

void TestPreviewPanel::loadingChanged_pageAskedForThenShown_toldBoth()
{
    // The window's loading indicator waits for the page shown (docs/
    // milestones/M16.5-loading-and-reading-animation.md, 載入提示).
    QVERIFY(NavigateAndWait(kFolder));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    QSignalSpy changed(panel.get(), &PreviewPanel::LoadingChanged);
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->ShowPage(PathOf(QStringLiteral("001.jpg")));
    QVERIFY(panel->IsLoading());
    QCOMPARE(changed.count(), 1);
    QVERIFY(shown.wait(kTimeoutMs));
    QVERIFY(!panel->IsLoading());
    QCOMPARE(changed.count(), 2);
}

bool TestPreviewPanel::ShowAndWait(PreviewPanel& panel, const QString& name)
{
    return ShowAndWait(panel, PathOf(name));
}

bool TestPreviewPanel::ShowAndWait(PreviewPanel& panel, const VfsPath& path)
{
    QSignalSpy shown(&panel, &PreviewPanel::PageShown);
    panel.ShowPage(path);
    return shown.wait(kTimeoutMs);
}

ImageCache::Key TestPreviewPanel::KeyOf(const QString& name) const
{
    for (const VfsNode& node : navigator_->GetImages()) {
        if (node.name == name) {
            return ImageCache::KeyFor(node);
        }
    }
    return {};
}

bool TestPreviewPanel::NavigateToDoubleFolder(const QList<QSize>& sizes)
{
    QList<FakeBackend::Entry> entries;
    for (int i = 0; i < sizes.size(); ++i) {
        entries.append({DoublePageName(i)});
        backend_->AddFile(DoublePagePath(i).host, Png(sizes.at(i), DoublePageColour(i)));
    }
    backend_->AddFolder(kDouble, entries);
    return NavigateAndWait(kDouble);
}

bool TestPreviewPanel::NavigateToFlipFolder()
{
    backend_->AddFolder(kFlip, {{QStringLiteral("01.png")}, {QStringLiteral("02.png")}});
    for (const QString& name : {QStringLiteral("01.png"), QStringLiteral("02.png")}) {
        backend_->AddFile(JoinPath(kFlip, name), QuadrantsPng(QSize(64, 64)));
    }
    return NavigateAndWait(kFlip);
}

bool TestPreviewPanel::NavigateToDoubleAnimations()
{
    const QByteArray gif = ReadTestImage(QStringLiteral("qt/animation.gif"));
    const QByteArray png = Png(QSize(64, 48));
    const QStringList names{QStringLiteral("001.png"), QStringLiteral("002.gif"),
                            QStringLiteral("003.gif"), QStringLiteral("004.png"),
                            QStringLiteral("005.gif")};
    QList<FakeBackend::Entry> entries;
    for (const QString& name : names) {
        entries.append({name});
        backend_->AddFile(JoinPath(kDoubleAnimations, name),
                          name.endsWith(QLatin1String(".gif")) ? gif : png);
    }
    backend_->AddFolder(kDoubleAnimations, entries);
    return NavigateAndWait(kDoubleAnimations);
}

std::unique_ptr<PreviewPanel> TestPreviewPanel::MakeDoubleAnimationPanel(QSize size)
{
    auto panel = MakePanel(size);
    if (panel) {
        panel->SetDoublePage(true);
        PairingOptions options;
        options.wide_page_single = false;
        panel->SetPairingOptions(options);
        for (int slot = 0; slot < PageLoader::kSlots; ++slot) {
            panel->GetAnimation(slot).SetManualClockForTesting([this] { return now_; });
        }
    }
    return panel;
}

bool TestPreviewPanel::PlayRound(AnimationPlayer& player)
{
    while (player.GetState() != AnimationPlayer::State::Ended) {
        // Waiting for its frames, or playing.
        if (!QTest::qWaitFor(
                [&player] {
                    return player.GetState() == AnimationPlayer::State::Playing ||
                           player.GetState() == AnimationPlayer::State::Ended;
                },
                kTimeoutMs)) {
            return false;
        }
        if (player.GetState() == AnimationPlayer::State::Playing) {
            now_ = std::max(now_, player.GetDueMs());
            player.Advance();
        }
    }
    return true;
}

bool TestPreviewPanel::TurnAndWait(PreviewPanel& panel, const std::function<void()>& turn)
{
    QSignalSpy shown(&panel, &PreviewPanel::PageShown);
    turn();
    return shown.wait(kTimeoutMs);
}

bool TestPreviewPanel::NavigateToLongFolder()
{
    QList<FakeBackend::Entry> entries;
    for (int page = 1; page <= 12; ++page) {
        const QString name = QStringLiteral("%1.png").arg(page, 2, 10, QLatin1Char('0'));
        entries.append({name});
        backend_->AddFile(JoinPath(kLong, name), ReadTestImage(QStringLiteral("png/rgb.png")));
    }
    backend_->AddFolder(kLong, entries);
    return NavigateAndWait(kLong);
}

void TestPreviewPanel::showPage_listedImage_isShownWithItsPageNumber()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy changed(panel.get(), &PreviewPanel::PageChanged);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetPageCount(), 4);
    QCOMPARE(panel->GetPageIndex(), 1);
    QCOMPARE(panel->GetPagePath(), PathOf(QStringLiteral("002.png")));
    QVERIFY(changed.count() >= 1);
    QVERIFY(!panel->IsLoading());
    QVERIFY(panel->GetNotice().isEmpty());
    QCOMPARE(panel->GetPage().path, PathOf(QStringLiteral("002.png")));
    QVERIFY(panel->GetPage().image.has_value());
    QCOMPARE(panel->GetGeometry().GetImageSize(), QSize(64, 48));
}

void TestPreviewPanel::showPage_beforeTheLocationIsListed_findsItsPageOnceListed()
{
    // An image opened from the command line is shown while its folder is
    // listed.
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{kFolder, QString()});
    panel->ShowPage(PathOf(QStringLiteral("003.png")));
    QCOMPARE(panel->GetPageIndex(), -1);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageIndex(), 2);
    QCOMPARE(panel->GetPageCount(), 4);
}

void TestPreviewPanel::showPage_nameInAnotherCase_isThePageListedWhereCaseIsIgnored()
{
    // An image opened from the command line, its name typed in another case:
    // on Windows, where file names ignore case, it is the page listed, named
    // as listed. Elsewhere it is another file, not listed: the page in its
    // place is shown, as for an image gone.
    const bool ignores_case = kPathCase == Qt::CaseInsensitive;
    const VfsPath typed = PathOf(QStringLiteral("002.PNG"));
    backend_->AddFile(typed.host, ReadTestImage(QStringLiteral("png/rgb.png")));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{kFolder, QString()});
    panel->ShowPage(typed);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageIndex(), ignores_case ? 1 : 0);
    QCOMPARE(panel->GetPagePath(),
             PathOf(ignores_case ? QStringLiteral("002.png") : QStringLiteral("001.jpg")));
    // Asked for once listed.
    QVERIFY(ShowAndWait(*panel, QStringLiteral("003.png")));
    panel->ShowPage(typed);
    QCOMPARE(panel->GetPageIndex(), ignores_case ? 1 : -1);
    QCOMPARE(panel->GetPagePath(), ignores_case ? PathOf(QStringLiteral("002.png")) : typed);
}

void TestPreviewPanel::showPage_beforeThePanelIsShown_isScaledForTheSizeShown()
{
    // An image opened from the command line is loaded before the window is
    // shown: the page is not scaled for the size of the hidden panel, which
    // is not known yet. Larger than any panel at first, it is scaled down
    // whatever that is.
    const VfsPath large = PathOf(QStringLiteral("large.png"));
    backend_->AddFile(large.host, Png(QSize(1280, 960)));
    PreviewPanel panel(*navigator_, *loader_, *scheduler_);
    QSignalSpy shown(&panel, &PreviewPanel::PageShown);
    {
        const DecodeGate gate(*scheduler_);
        panel.ShowPage(large);
        panel.resize(320, 240);  // the page fits at 25%
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
    }
    QVERIFY(shown.wait(kTimeoutMs));
    const QSize scaled = panel.GetScaledImage().size();
    QVERIFY2(
        scaled.isEmpty() || scaled == QSize(320, 240),
        qPrintable(QStringLiteral("scaled to %1x%2").arg(scaled.width()).arg(scaled.height())));
    QTRY_COMPARE_WITH_TIMEOUT(panel.GetScaledImage().size(), QSize(320, 240), kTimeoutMs);
    // What that took, for the debug overlay (M8).
    QVERIFY(panel.GetPage().scale_ms > 0.0);
}

void TestPreviewPanel::showPage_slowPage_waitedForWithoutANotice()
{
    // The window's loading indicator shows the wait (docs/milestones/
    // M16.5-loading-and-reading-animation.md, 載入提示; "Loading…" here
    // before): the panel is loading, with no notice.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    {
        const DecodeGate gate(*scheduler_);
        panel->ShowPage(PathOf(QStringLiteral("001.jpg")));
        QVERIFY(panel->IsLoading());
        QVERIFY(panel->GetNotice().isEmpty());
    }
    QVERIFY(shown.wait(kTimeoutMs));
    QVERIFY(!panel->IsLoading());
    QCOMPARE(notices.count(), 0);
}

void TestPreviewPanel::notices_areToldToTheWindow()
{
    // docs/milestones/M9.5-keyboard.md, 提示: the page draws no notice; the
    // window shows each as a toast.
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetAtLastPage(AtLastPage::Stay);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));
    QSignalSpy shown(panel.get(), &PreviewPanel::NoticeShown);
    panel->NextPage();
    QCOMPARE(shown.count(), 1);
    QCOMPARE(shown.at(0).at(0).toString(), QStringLiteral("This is the last page"));
}

void TestPreviewPanel::showPage_anotherPage_keepsThePageBeforeUntilReady()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->ShowPage(PathOf(QStringLiteral("002.png")));
    QCOMPARE(panel->GetPagePath(), PathOf(QStringLiteral("002.png")));
    QCOMPARE(panel->GetPageIndex(), 1);
    QCOMPARE(panel->GetPage().path, PathOf(QStringLiteral("001.jpg")));  // still shown
    QVERIFY(panel->GetPage().image.has_value());
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetPage().path, PathOf(QStringLiteral("002.png")));
}

void TestPreviewPanel::showPage_brokenImage_isShownAsFailed()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));
    QCOMPARE(panel->GetPageIndex(), 3);
    QVERIFY(!panel->IsLoading());
    QVERIFY(!panel->GetPage().image.has_value());
    QVERIFY(panel->GetPage().error.has_value());
    QVERIFY(!panel->GetGeometry().HasPage());
}

void TestPreviewPanel::paint_pageAt100Percent_drawsItsPixels()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 48));  // the page fits at 100%
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    QVERIFY(panel->GetScaledImage().isNull());  // drawn from the whole image
    const QString difference =
        PixelDifference(Pixels(*panel->viewport()), panel->GetPage().image->image);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::paint_pageScaledDown_drawsTheScaledImage1To1()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));  // the page fits at 50%
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
    QCOMPARE(panel->GetScaledImage().size(), QSize(32, 24));
    const QString difference = PixelDifference(Pixels(*panel->viewport()), panel->GetScaledImage());
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::paint_scaledDownThenOriginalSize_drawsFromTheWholeImage()
{
    // The image scaled down before is not stretched to 100%: the part in view
    // is drawn from the whole image.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetScaledImage().size(), QSize(32, 24));
    panel->SetDisplayMode(DisplayMode::OriginalSize);  // 64×48 in 32×24, from the top right
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    const QImage in_view = panel->GetPage().image->image.copy(32, 0, 32, 24);
    const QString difference = PixelDifference(Pixels(*panel->viewport()), in_view);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::zoom_scaledWhileAt100Percent_isScaledAgainWhenBack()
{
    // A scaling that arrives once the page is at 100% is not used: back at
    // its size, the page is scaled again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));  // fits at 50%
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    {
        const DecodeGate gate(*scheduler_);
        panel->ZoomIn();  // 67%, scaled once the gate opens
        panel->SetDisplayMode(DisplayMode::OriginalSize);
    }
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();           // the scaling arrives, at 100%
    panel->SetDisplayMode(DisplayMode::FitWindow);  // 50%, as scaled at first
    QCOMPARE(panel->GetScaledImage().size(), QSize(32, 24));
    panel->ZoomIn();
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScaledImage().size(), QSize(43, 32), kTimeoutMs);
}

void TestPreviewPanel::showPage_pageBeforeScaledMeanwhile_isNotDrawnForTheNextPage()
{
    // The page shown is scaled again while the next one loads (its display
    // mode changed): that scaling arrives once the next page is shown, of
    // the same size (pages often are), and must not be drawn for it.
    const VfsPath red = PathOf(QStringLiteral("red.png"));
    const VfsPath blue = PathOf(QStringLiteral("blue.png"));
    backend_->AddFile(red.host, Png(QSize(64, 48), Qt::red));
    backend_->AddFile(blue.host, Png(QSize(64, 48), Qt::blue));
    // A thread for each lane: the tasks run in the order asked for.
    scheduler_->SetThreadCount(TaskScheduler::Lane::Read, 1);
    scheduler_->SetThreadCount(TaskScheduler::Lane::Decode, 1);
    const auto panel = MakePanel(QSize(32, 24));  // fit at 50%
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, red));
    panel->ZoomOut();
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScaledImage().size(), panel->GetGeometry().GetScaledSize(),
                              kTimeoutMs);
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    {
        const DecodeGate gate(*scheduler_);
        panel->ShowPage(blue);
        // Once it is read, its decoding is first in line.
        const auto read = std::make_shared<QSemaphore>();
        scheduler_->Submit(TaskScheduler::Lane::Read, TaskScheduler::Priority::Current,
                           [read](const TaskToken&) { read->release(); });
        QVERIFY(read->tryAcquire(1, kTimeoutMs));
        panel->SetDisplayMode(DisplayMode::FitWindow);  // the red page at 50%, scaled after
    }
    QVERIFY(shown.wait(kTimeoutMs));
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(panel->GetPage().path, blue);
    QCOMPARE(panel->GetScaledImage().size(), QSize(32, 24));
    const QColor colour = panel->GetScaledImage().pixelColor(16, 12);
    QVERIFY2(colour.blue() > 200 && colour.red() < 50, qPrintable(colour.name()));
}

void TestPreviewPanel::resize_smaller_scalesThePageAgain()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(panel->GetScaledImage().isNull());
    panel->resize(32, 24);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScaledImage().size(), QSize(32, 24), kTimeoutMs);
}

void TestPreviewPanel::refresh_imageGone_showsThePageInItsPlace()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    // Deleted in the file manager: 003.png takes its place.
    backend_->AddFolder(
        kFolder,
        {{QStringLiteral("001.jpg")}, {QStringLiteral("003.png")}, {QStringLiteral("004.jpg")}});
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPagePath(), PathOf(QStringLiteral("003.png")));
    QCOMPARE(panel->GetPageIndex(), 1);
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetPage().path, PathOf(QStringLiteral("003.png")));
}

void TestPreviewPanel::refresh_imageReplacedByOneOfItsName_showsTheNewOne()
{
    // IMP (M31.5): the image shown replaced by another of its name (saved
    // over it elsewhere; M34 will watch the folder), listed again (F5): the
    // view kept the old one. Its size and date changed: read again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    const QPoint middle(160, 120);
    QVERIFY(Pixels(*panel->viewport()).pixelColor(middle) != QColor(Qt::magenta));
    backend_->AddFile(PathOf(QStringLiteral("002.png")).host, Png(QSize(64, 48), Qt::magenta));
    backend_->AddFolder(kFolder, {{QStringLiteral("001.jpg")},
                                  {QStringLiteral("002.png"), NodeKind::Image, 0, 2},
                                  {QStringLiteral("003.png")},
                                  {QStringLiteral("004.jpg")}});
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QTRY_COMPARE_WITH_TIMEOUT(Pixels(*panel->viewport()).pixelColor(middle), QColor(Qt::magenta),
                              kTimeoutMs);
    QCOMPARE(panel->GetPagePath(), PathOf(QStringLiteral("002.png")));
}

void TestPreviewPanel::refresh_lastPageGone_showsTheNewLastPage()
{
    // Deleted in the preview mode (docs/milestones/M7-preview-mode.md,
    // 預覽模式的檔案操作) or elsewhere: the page before it is the last now.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));
    backend_->AddFolder(
        kFolder,
        {{QStringLiteral("001.jpg")}, {QStringLiteral("002.png")}, {QStringLiteral("003.png")}});
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPagePath(), PathOf(QStringLiteral("003.png")));
    QCOMPARE(panel->GetPageIndex(), 2);
}

void TestPreviewPanel::refresh_fewerPages_thePagesGivenAreInTheList()
{
    // Listed again with fewer pages, the last one shown gone (M22): as the
    // panel tells of the new list (the pairing, the page), the pages it gives
    // are in that list. The main window reads them at once.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));
    QStringList outside;
    const auto check = [&panel, &outside](const QString& when) {
        const int count = panel->GetPageCount();
        if (panel->GetPageIndex() >= count) {
            outside << QStringLiteral("%1: page %2 of %3")
                           .arg(when)
                           .arg(panel->GetPageIndex())
                           .arg(count);
        }
        for (const int page : panel->GetSpreadPages()) {
            if (page < 0 || page >= count) {
                outside
                    << QStringLiteral("%1: spread page %2 of %3").arg(when).arg(page).arg(count);
            }
        }
    };
    connect(panel.get(), &PreviewPanel::SpreadsChanged, panel.get(),
            [&check] { check(QStringLiteral("spreads changed")); });
    connect(panel.get(), &PreviewPanel::PageChanged, panel.get(),
            [&check] { check(QStringLiteral("page changed")); });
    backend_->AddFolder(
        kFolder,
        {{QStringLiteral("001.jpg")}, {QStringLiteral("002.png")}, {QStringLiteral("003.png")}});
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QVERIFY2(outside.isEmpty(), qPrintable(outside.join(QStringLiteral("; "))));
}

void TestPreviewPanel::refresh_otherPageOfTheSpreadGone_showsThePageNowBesideIt()
{
    // M23 (the full review): 03.png, beside the page shown, deleted; listed
    // again, 04.png is beside 02.png. The spread starts where it did, with as
    // many pages: it was not loaded again, the image deleted stayed in view,
    // and over it no page was found (the context menu's file operations then
    // were on 02.png).
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(5, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));  // 02.png on the right, 03.png on the left
    QCOMPARE(panel->GetPage(1).path, DoublePagePath(2));
    backend_->AddFolder(
        kDouble,
        {{DoublePageName(0)}, {DoublePageName(1)}, {DoublePageName(3)}, {DoublePageName(4)}});
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPage(1).path, DoublePagePath(3), kTimeoutMs);
    QCOMPARE(panel->GetPage(0).path, DoublePagePath(1));
    QCOMPARE(panel->GetPageAt(QPoint(100, 150)), 2);
    QVERIFY(IsAbout(Pixels(*panel->viewport()).pixelColor(100, 150), DoublePageColour(3)));
}

void TestPreviewPanel::reload_otherPageOfTheSpreadGoneListedMeanwhile_showsThePageNowBesideIt()
{
    // F5 in the window loads the spread again before the folder is listed
    // again: 03.png, deleted, is not found. The listing arrives while the
    // spread loads; once it is shown, 04.png takes 03.png's place (M23: the
    // error stayed beside 02.png).
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(5, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    backend_->SetReadError(DoublePagePath(2).host, VfsError::Kind::NotFound);
    backend_->AddFolder(
        kDouble,
        {{DoublePageName(0)}, {DoublePageName(1)}, {DoublePageName(3)}, {DoublePageName(4)}});
    backend_->BlockRead(DoublePagePath(1));
    const auto unblock = qScopeGuard([this] { backend_->UnblockRead(DoublePagePath(1)); });
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Read failed")));
    panel->Reload();
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QVERIFY(panel->IsLoading());  // 02.png, still being read
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    backend_->UnblockRead(DoublePagePath(1));
    QVERIFY(shown.wait(kTimeoutMs));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPage(1).path, DoublePagePath(3), kTimeoutMs);
    QVERIFY(!panel->GetPage(1).error);
    QCOMPARE(panel->GetPageAt(QPoint(100, 150)), 2);
}

void TestPreviewPanel::refresh_noImagesLeft_saysSo()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    backend_->AddFolder(kFolder, {{QStringLiteral("notes.txt"), NodeKind::Other}});
    QSignalSpy no_pages(panel.get(), &PreviewPanel::NoPages);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(no_pages.count(), 1);
}

void TestPreviewPanel::escape_asksToLeave()
{
    // A shortcut since M26 (leave_mode), Esc by default.
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(Focus(*panel));
    QSignalSpy leave(panel.get(), &PreviewPanel::LeaveRequested);
    QTest::keyClick(panel.get(), Qt::Key_Escape);
    QCOMPARE(leave.count(), 1);
}

void TestPreviewPanel::contextMenu_mouseOrKey_isAskedForWhereItIs()
{
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy asked(panel.get(), &PreviewPanel::ContextMenuRequested);
    // A right click: where the mouse is.
    const QPoint at(100, 80);
    QContextMenuEvent mouse(QContextMenuEvent::Mouse, at, panel->viewport()->mapToGlobal(at));
    QApplication::sendEvent(panel->viewport(), &mouse);
    QCOMPARE(asked.count(), 1);
    QCOMPARE(asked.at(0).at(0).toPoint(), panel->viewport()->mapToGlobal(at));
    // The menu key: in the middle of the page.
    QContextMenuEvent key(QContextMenuEvent::Keyboard, QPoint(), panel->mapToGlobal(QPoint()));
    QApplication::sendEvent(panel.get(), &key);
    QCOMPARE(asked.count(), 2);
    QCOMPARE(asked.at(1).at(0).toPoint(),
             panel->viewport()->mapToGlobal(panel->viewport()->rect().center()));
}

// The inputs a panel asked the window to do the actions of (M26).
static QList<MouseInput> Inputs(const QSignalSpy& spy)
{
    QList<MouseInput> inputs;
    for (const QList<QVariant>& arguments : spy) {
        inputs << arguments.at(0).value<MouseInput>();
    }
    return inputs;
}

void TestPreviewPanel::middleButton_asksForItsActionWhenPressed()
{
    // docs/project_plan.md, 滑鼠操作 (M26): pressed, as the side buttons; the
    // window does the action set for it.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QSignalSpy asked(panel.get(), &PreviewPanel::MouseActionRequested);
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::MiddleButton, {}, QPoint(220, 120));
    QCOMPARE(Inputs(asked), QList<MouseInput>{MouseInput::MiddleClick});
    QTest::mouseRelease(viewport, Qt::MiddleButton, {}, QPoint(220, 120));
    // Pressed again quickly: a double click, still a press.
    QTest::mouseDClick(viewport, Qt::MiddleButton, {}, QPoint(220, 120));
    QTest::mouseRelease(viewport, Qt::MiddleButton, {}, QPoint(220, 120));
    QCOMPARE(Inputs(asked), (QList<MouseInput>{MouseInput::MiddleClick, MouseInput::MiddleClick}));
    QCOMPARE(panel->GetPageIndex(), 1);  // no page turned
}

void TestPreviewPanel::rightButton_withAnAction_asksForItWhenLetGoAndNoMenu()
{
    // M26: let go, when the menu would come on Windows; no menu.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    panel->SetRightButtonOpensMenu(false);
    QSignalSpy asked(panel.get(), &PreviewPanel::MouseActionRequested);
    QSignalSpy menu(panel.get(), &PreviewPanel::ContextMenuRequested);
    QWidget* viewport = panel->viewport();
    const QPoint at(220, 120);
    QTest::mousePress(viewport, Qt::RightButton, {}, at);
    QVERIFY(asked.isEmpty());
    QTest::mouseRelease(viewport, Qt::RightButton, {}, at);
    QCOMPARE(Inputs(asked), QList<MouseInput>{MouseInput::RightClick});
    // The system's context menu event, after the release on Windows, at the
    // press on Linux.
    QContextMenuEvent mouse(QContextMenuEvent::Mouse, at, viewport->mapToGlobal(at));
    QApplication::sendEvent(viewport, &mouse);
    QCOMPARE(menu.count(), 0);
    QCOMPARE(panel->GetPageIndex(), 1);
    // The menu key and Shift+F10 still open it.
    QContextMenuEvent key(QContextMenuEvent::Keyboard, QPoint(), panel->mapToGlobal(QPoint()));
    QApplication::sendEvent(panel.get(), &key);
    QCOMPARE(menu.count(), 1);
    QCOMPARE(asked.count(), 1);
}

void TestPreviewPanel::rightButton_withAnActionAndShift_opensTheMenu()
{
    // M26 (待確認問題 5): Shift and the right button for the menu, without
    // the action.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    panel->SetRightButtonOpensMenu(false);
    QSignalSpy asked(panel.get(), &PreviewPanel::MouseActionRequested);
    QSignalSpy menu(panel.get(), &PreviewPanel::ContextMenuRequested);
    QWidget* viewport = panel->viewport();
    const QPoint at(220, 120);
    QTest::mousePress(viewport, Qt::RightButton, Qt::ShiftModifier, at);
    QTest::mouseRelease(viewport, Qt::RightButton, Qt::ShiftModifier, at);
    QContextMenuEvent mouse(QContextMenuEvent::Mouse, at, viewport->mapToGlobal(at),
                            Qt::ShiftModifier);
    QApplication::sendEvent(viewport, &mouse);
    QCOMPARE(asked.count(), 0);
    QCOMPARE(menu.count(), 1);
    QCOMPARE(menu.at(0).at(0).toPoint(), viewport->mapToGlobal(at));
}

void TestPreviewPanel::rightButton_withoutAnAction_opensTheMenuOnly()
{
    // The default, as before M26.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(panel->GetRightButtonOpensMenu());
    QSignalSpy asked(panel.get(), &PreviewPanel::MouseActionRequested);
    QSignalSpy menu(panel.get(), &PreviewPanel::ContextMenuRequested);
    QWidget* viewport = panel->viewport();
    const QPoint at(220, 120);
    QTest::mousePress(viewport, Qt::RightButton, {}, at);
    QTest::mouseRelease(viewport, Qt::RightButton, {}, at);
    QContextMenuEvent mouse(QContextMenuEvent::Mouse, at, viewport->mapToGlobal(at));
    QApplication::sendEvent(viewport, &mouse);
    QCOMPARE(asked.count(), 0);
    QCOMPARE(menu.count(), 1);
}

void TestPreviewPanel::readingDirection_actions_followAndSetItButNotTheKeys()
{
    // The menus' (docs/milestones/M7-preview-mode.md, 圖 7): the reading
    // direction. The next page and folder are the same keys whichever it is
    // (M7-02); → and ← turn the page right and left, PageDown is the next
    // page and Alt+↓ the next folder since M26.5 (M26.5-02).
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    const QList<QAction*> directions = panel->GetReadingDirectionActions();
    QCOMPARE(directions.size(), 2);
    QVERIFY(directions.at(0)->isChecked());  // right to left
    QVERIFY(!directions.at(1)->isChecked());
    const auto check_keys = [&panel] {
        QCOMPARE(panel->GetAction(KeyAction::NextImage)->text(), QStringLiteral("&Next Page"));
        QCOMPARE(panel->GetAction(KeyAction::NextImage)->shortcut(),
                 QKeySequence(Qt::Key_PageDown));
        QCOMPARE(panel->GetAction(KeyAction::PreviousImage)->text(),
                 QStringLiteral("&Previous Page"));
        QCOMPARE(panel->GetAction(KeyAction::PreviousImage)->shortcut(),
                 QKeySequence(Qt::Key_PageUp));
        QCOMPARE(panel->GetAction(KeyAction::TurnPageRight)->shortcut(),
                 QKeySequence(Qt::Key_Right));
        QCOMPARE(panel->GetAction(KeyAction::TurnPageLeft)->shortcut(), QKeySequence(Qt::Key_Left));
        QCOMPARE(panel->GetAction(KeyAction::NextFolder)->text(), QStringLiteral("Next F&older"));
        QCOMPARE(panel->GetAction(KeyAction::NextFolder)->shortcut(),
                 QKeySequence(Qt::ALT | Qt::Key_Down));
    };
    check_keys();

    QSignalSpy changed(panel.get(), &PreviewPanel::ReadingDirectionChanged);
    directions.at(1)->trigger();
    QCOMPARE(panel->GetReadingDirection(), ReadingDirection::LeftToRight);
    QCOMPARE(changed.count(), 1);
    QVERIFY(directions.at(1)->isChecked());
    check_keys();

    panel->SetReadingDirection(ReadingDirection::RightToLeft);
    QVERIFY(directions.at(0)->isChecked());
    QCOMPARE(changed.count(), 2);
    panel->SetReadingDirection(ReadingDirection::RightToLeft);  // as it is: no change
    QCOMPARE(changed.count(), 2);
}

void TestPreviewPanel::keepPagePlace_viewportShrinks_pageStaysWhereItIs()
{
    // As the control bars float over the page (docs/milestones/
    // M7-preview-mode.md, 圖 3): the panel's top part is covered and it is
    // laid out smaller, but the page keeps its size and place in the window.
    QVERIFY(NavigateAndWait());
    QWidget window;
    window.resize(400, 300);
    auto* panel = new PreviewPanel(*navigator_, *loader_, *scheduler_, &window);
    panel->setGeometry(0, 0, 400, 300);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    const double scale = panel->GetGeometry().GetScale();
    const QRectF page = panel->GetGeometry().GetPageRect();
    const QPoint inside(100, 220);  // in the window: inside the blue quarter, below the bars
    const QColor colour = window.grab().toImage().pixelColor(inside);

    panel->KeepPagePlace(true);
    panel->setGeometry(0, 40, 400, 220);
    QCOMPARE(panel->GetGeometry().GetScale(), scale);
    QCOMPARE(panel->GetGeometry().GetPageRect(), page);
    QCOMPARE(window.grab().toImage().pixelColor(inside), colour);
    // Ctrl+wheel still zooms around the mouse: the page's point under it
    // stays there.
    const QPointF at(150, 100);  // in the viewport, 40 below the window's top
    const QPointF in_view = at + QPointF(0, 40);
    const QPointF point_before = (in_view - page.topLeft()) / scale;
    QWheelEvent wheel(at, panel->viewport()->mapToGlobal(at), QPoint(), QPoint(0, 120),
                      Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(panel->viewport(), &wheel);
    const PageGeometry& zoomed = panel->GetGeometry();
    QVERIFY(zoomed.GetScale() > scale);
    const QPointF point_after = (in_view - zoomed.GetPageRect().topLeft()) / zoomed.GetScale();
    QVERIFY(std::abs(point_after.x() - point_before.x()) < 1.0);
    QVERIFY(std::abs(point_after.y() - point_before.y()) < 1.0);

    // Back at its size: as it was, without scaling again.
    panel->SetDisplayMode(DisplayMode::FitWindow);
    panel->setGeometry(0, 0, 400, 300);
    panel->KeepPagePlace(false);
    QCOMPARE(panel->GetGeometry().GetScale(), scale);
    QCOMPARE(panel->GetGeometry().GetPageRect(), page);
}

void TestPreviewPanel::clear_pageLoading_nothingIsShown()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->ShowPage(PathOf(QStringLiteral("001.jpg")));
    panel->Clear();
    QVERIFY(!panel->IsLoading());
    QVERIFY(panel->GetPagePath().host.isEmpty());
    QCOMPARE(panel->GetPageIndex(), -1);
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(shown.count(), 0);
    QVERIFY(!panel->GetPage().image.has_value());
}

void TestPreviewPanel::nextPage_middle_turnsToTheNextAndBack()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    panel->NextPage();
    QCOMPARE(panel->GetPageIndex(), 1);
    QCOMPARE(panel->GetPagePath(), PathOf(QStringLiteral("002.png")));
    panel->PreviousPage();
    QCOMPARE(panel->GetPageIndex(), 0);
    QCOMPARE(navigator_->GetLocation().host, kFolder);
}

void TestPreviewPanel::firstAndLastPage_goToTheEnds()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    panel->LastPage();
    QCOMPARE(panel->GetPageIndex(), 3);
    panel->FirstPage();
    QCOMPARE(panel->GetPageIndex(), 0);
}

void TestPreviewPanel::nextPage_lastPage_opensTheNextFolderAtItsFirstPage()
{
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    panel->NextPage();
    QVERIFY(navigator_->IsFindingFolder());  // found in the background (M7-R5)
    QCOMPARE(panel->GetPage().path, PathIn(kVolume2, QStringLiteral("002.png")));  // still shown
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kVolume4);
    QCOMPARE(panel->GetPagePath(), PathIn(kVolume4, QStringLiteral("001.png")));
    QCOMPARE(panel->GetPageIndex(), 0);
    QCOMPARE(panel->GetNotice(), QStringLiteral("Vol 4"));
    QVERIFY(shown.count() > 0 || shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetPage().path, PathIn(kVolume4, QStringLiteral("001.png")));
}

void TestPreviewPanel::nextPage_lastPage_nextFolderWithoutImages_hasNoPages()
{
    // Gone to, not passed over: it has no pages, and the owner shows it in
    // the thumbnails (MainWindow).
    QVERIFY(NavigateAndWait(kGapFirst));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kGapFirst, QStringLiteral("001.png"))));
    QSignalSpy no_pages(panel.get(), &PreviewPanel::NoPages);
    panel->NextPage();
    QVERIFY(no_pages.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kGapExtras);
}

void TestPreviewPanel::nextFolder_folderWithoutImages_hasNoPages()
{
    // The folder keys too.
    QVERIFY(NavigateAndWait(kGapFirst));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kGapFirst, QStringLiteral("001.png"))));
    QSignalSpy no_pages(panel.get(), &PreviewPanel::NoPages);
    panel->NextFolder();
    QVERIFY(no_pages.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kGapExtras);
}

void TestPreviewPanel::previousPage_firstPage_opensThePreviousFolderAtItsFirstPage()
{
    // To Vol 1: at its first page, as the owner chose (M7-03).
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("001.png"))));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    panel->PreviousPage();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kFolder);
    QCOMPARE(panel->GetPagePath(), PathOf(QStringLiteral("001.jpg")));
    QCOMPARE(panel->GetPageIndex(), 0);
    QCOMPARE(panel->GetNotice(), QStringLiteral("Vol 1"));
    QVERIFY(shown.count() > 0 || shown.wait(kTimeoutMs));
}

void TestPreviewPanel::previousPage_firstPageLastPageSet_opensThePreviousFolderAtItsLastPage()
{
    // M27-01: set, turning back from Vol 2's first page opens Vol 1 at its
    // last page (004.jpg, which fails to load: the page gone to all the
    // same), its name shown as at its first page.
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("001.png"))));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    panel->PreviousPage();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kFolder);
    QCOMPARE(panel->GetPagePath(), PathOf(QStringLiteral("004.jpg")));
    QCOMPARE(panel->GetPageIndex(), 3);
    QCOMPARE(panel->GetNotice(), QStringLiteral("Vol 1"));

    // Back to the first page as set otherwise.
    panel->SetPreviousFolderPage(PreviousFolderPage::FirstPage);
    QVERIFY(NavigateAndWait(kVolume2));
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("001.png"))));
    panel->PreviousPage();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kFolder);
    QCOMPARE(panel->GetPageIndex(), 0);
}

void TestPreviewPanel::previousPage_anotherLocationBeforeItIsListed_notTakenForIt()
{
    // PV-01 (M31.5): the folder before found and gone to, another location
    // gone to before it was listed (the folder tree): that one was taken for
    // it, at its last page and its name shown. Gone to as any location now.
    QVERIFY(NavigateToLongFolder());  // listed: gone to after
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("001.png"))));
    QSignalSpy changed(navigator_.get(), &ContentNavigator::LocationChanged);
    panel->PreviousPage();
    QVERIFY(changed.wait(kTimeoutMs));  // Vol 1 gone to, not listed yet
    QCOMPARE(navigator_->GetLocation().host, kFolder);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{kLong, QString()});
    QTRY_VERIFY_WITH_TIMEOUT(
        navigator_->GetLocation().host == kLong && !navigator_->IsListing() && !ready.isEmpty(),
        kTimeoutMs);
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetPageCount() > 1, kTimeoutMs);
    QCOMPARE(panel->GetPageIndex(), 0);
    QVERIFY(panel->GetNotice().isEmpty());
}

void TestPreviewPanel::previousPage_doublePageLastPageSet_opensThePreviousFolderAtItsLastSpread()
{
    // M27-01: in the double page, the spread holding the last page; with
    // neither the cover nor the wide pages alone, Vol 1 is [1 2] [3 4].
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    panel->SetPairingOptions(PairingOptions{.first_page_single = false, .wide_page_single = false});
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("001.png"))));
    QCOMPARE(panel->GetSpreadPages(), (QList<int>{0, 1}));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    panel->PreviousPage();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kFolder);
    QCOMPARE(panel->GetSpreadPages(), (QList<int>{2, 3}));
    QCOMPARE(panel->GetNotice(), QStringLiteral("Vol 1"));
}

void TestPreviewPanel::previousFolder_lastPageSet_stillAtItsFirstPage()
{
    // M27-01: only turning back from the first page; the previous folder as
    // such (Alt+Up, the tool bar's button, the menus) at its first page.
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    panel->PreviousFolder();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kFolder);
    QCOMPARE(panel->GetPagePath(), PathOf(QStringLiteral("001.jpg")));
    QCOMPARE(panel->GetPageIndex(), 0);
}

void TestPreviewPanel::nextPage_nextFolderSlowToLoad_itsNameStaysItsTime()
{
    // The name of the folder gone to stays its time though its first page
    // takes long; after it no notice ("Loading…" before), the window's
    // loading indicator showing the wait (docs/milestones/
    // M16.5-loading-and-reading-animation.md).
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    const DecodeGate gate(*scheduler_);
    panel->NextPage();
    QVERIFY(ready.wait(kTimeoutMs));
    QElapsedTimer shown;
    shown.start();
    QCOMPARE(panel->GetNotice(), QStringLiteral("Vol 4"));
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetNotice() != QStringLiteral("Vol 4"), kTimeoutMs);
    // Not cut short (by "Loading…" after half a second, before M16.5).
    QVERIFY2(shown.elapsed() >= PreviewPanel::kNoticeMs - 500,
             qPrintable(QString::number(shown.elapsed())));
    QVERIFY(panel->GetNotice().isEmpty());
    QVERIFY(panel->IsLoading());
}

void TestPreviewPanel::showPage_whileGoingToTheNextFolder_showsThatPage()
{
    // Past the last page the next folder is listed, to open at its first
    // page. A page asked for meanwhile (an image dropped on the window, a
    // deletion undone) is the one shown.
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));
    backend_->Block(kVolume4);  // listing it waits (the search lists only the parent)
    const auto unblock = qScopeGuard([this] { backend_->Unblock(kVolume4); });
    panel->NextPage();  // to Vol 4: found, then being listed
    QTRY_COMPARE_WITH_TIMEOUT(navigator_->GetLocation().host, kVolume4, kTimeoutMs);
    QVERIFY(navigator_->IsListing());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{kVolume2, QString()});
    panel->ShowPage(PathIn(kVolume2, QStringLiteral("002.png")));
    backend_->Unblock(kVolume4);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kVolume2);
    QCOMPARE(panel->GetPagePath(), PathIn(kVolume2, QStringLiteral("002.png")));
    QCOMPARE(panel->GetPageIndex(), 1);
    QVERIFY(panel->GetNotice().isEmpty());  // not the name of a folder gone to
}

void TestPreviewPanel::previousPage_whileFindingTheNextFolder_staysInThisOne()
{
    // Turning back while the next folder is being found: the search is
    // dropped, the folder stays.
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));
    backend_->Block(kSeries);  // the search waits for the parent
    panel->NextPage();
    QVERIFY(navigator_->IsFindingFolder());
    panel->PreviousPage();
    QVERIFY(!navigator_->IsFindingFolder());
    QCOMPARE(panel->GetPageIndex(), 0);
    QSignalSpy location_changed(navigator_.get(), &ContentNavigator::LocationChanged);
    backend_->Unblock(kSeries);
    navigator_->WaitForBackgroundListing();
    QCoreApplication::processEvents();
    QCOMPARE(location_changed.count(), 0);
    QCOMPARE(navigator_->GetLocation().host, kVolume2);
    QCOMPARE(panel->GetPagePath(), PathIn(kVolume2, QStringLiteral("001.png")));
}

void TestPreviewPanel::nextPage_pathsResetWhileFinding_findsAgain()
{
    // Changing the encoding of names (ResetPathsInArchives()) drops the
    // search for the next folder; in a folder, nothing is listed again: told,
    // the panel waits for none, and the next page finds the next folder
    // again (docs/milestones/M24-core-fixes.md).
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));
    backend_->Block(kSeries);  // the search waits for the parent
    const auto unblock = qScopeGuard([this] { backend_->Unblock(kSeries); });
    panel->NextPage();
    QVERIFY(navigator_->IsFindingFolder());
    navigator_->ResetPathsInArchives();
    QVERIFY(!navigator_->IsFindingFolder());
    // Listed again (as an archive whose paths were reset is): its page
    // stays, not the first page of a folder gone to, nor its name.
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPagePath(), PathIn(kVolume2, QStringLiteral("002.png")));
    QVERIFY(panel->GetNotice().isEmpty());
    panel->NextPage();
    QVERIFY(navigator_->IsFindingFolder());
}

void TestPreviewPanel::nextPage_folderListedAgainWhileFinding_staysUntilFound()
{
    // The folder shown is listed again while the next one is being found
    // (F5, a page moved to the recycle bin): that is not the folder found.
    // Its page stays, and the search goes on.
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));
    backend_->Block(kSeries);  // the search waits for the parent
    const auto unblock = qScopeGuard([this] { backend_->Unblock(kSeries); });
    panel->NextPage();
    QVERIFY(navigator_->IsFindingFolder());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kVolume2);
    QCOMPARE(panel->GetPagePath(), PathIn(kVolume2, QStringLiteral("002.png")));
    QVERIFY(navigator_->IsFindingFolder());
    QVERIFY(panel->GetNotice() != QStringLiteral("Vol 2"));

    backend_->Unblock(kSeries);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPagePath(), PathIn(kVolume4, QStringLiteral("001.png")),
                              kTimeoutMs);
    QCOMPARE(panel->GetNotice(), QStringLiteral("Vol 4"));
}

void TestPreviewPanel::nextPage_findingTheNextFolderTakesLong_pageStaysThenItsName()
{
    // A slow drive: while the next folder is being found, the page stays and
    // no notice is told (the navigator is busy: the window's loading
    // indicator, docs/milestones/M16.5-loading-and-reading-animation.md;
    // "Loading…" here before); then its name.
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));
    backend_->Block(kSeries);
    panel->NextPage();
    QVERIFY(navigator_->IsBusy());
    QVERIFY(panel->GetNotice().isEmpty());
    QCOMPARE(panel->GetPage().path, PathIn(kVolume2, QStringLiteral("002.png")));  // still shown
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    backend_->Unblock(kSeries);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kVolume4);
    QCOMPARE(panel->GetNotice(), QStringLiteral("Vol 4"));
}

void TestPreviewPanel::clear_whileFindingTheNextFolder_staysThere()
{
    // Back to the thumbnails while the next folder is being found: the
    // thumbnails stay at this folder.
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));
    backend_->Block(kSeries);
    panel->NextPage();
    panel->Clear();
    QVERIFY(!navigator_->IsFindingFolder());
    backend_->Unblock(kSeries);
    navigator_->WaitForBackgroundListing();
    QCoreApplication::processEvents();
    QCOMPARE(navigator_->GetLocation().host, kVolume2);
}

void TestPreviewPanel::nextPage_lastFolder_staysAndSaysSo()
{
    QVERIFY(NavigateAndWait(kVolume4));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume4, QStringLiteral("001.png"))));
    panel->NextPage();
    // Once the search in the background finds none.
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetNotice(), QStringLiteral("This is the last folder"),
                              kTimeoutMs);
    QCOMPARE(navigator_->GetLocation().host, kVolume4);
    QVERIFY(!navigator_->IsListing());
    QCOMPARE(panel->GetPageIndex(), 0);
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetNotice().isEmpty(), kTimeoutMs);  // after a moment
}

void TestPreviewPanel::nextPage_lastPageSetToFirstPage_goesBackToTheFirstPage()
{
    // viewer.preview_mode.at_last_page (M7-03): the folder over again, said
    // so; back from the first page, the page stays.
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetAtLastPage(AtLastPage::FirstPage);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));  // the last page
    panel->NextPage();
    QCOMPARE(panel->GetPageIndex(), 0);
    QCOMPARE(panel->GetNotice(), QStringLiteral("Back to the first page"));
    QCOMPARE(navigator_->GetLocation().host, kVolume2);
    QVERIFY(!navigator_->IsListing());
    panel->PreviousPage();
    QCOMPARE(panel->GetPageIndex(), 0);
    QCOMPARE(panel->GetNotice(), QStringLiteral("This is the first page"));
    QVERIFY(!navigator_->IsListing());
}

void TestPreviewPanel::nextPage_lastPageSetToStay_staysAndSaysSo()
{
    // Nor back from the first page; the folder keys still go to the folders.
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetAtLastPage(AtLastPage::Stay);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));
    panel->NextPage();
    QCOMPARE(panel->GetPageIndex(), 1);
    QCOMPARE(panel->GetNotice(), QStringLiteral("This is the last page"));
    QVERIFY(!navigator_->IsListing());
    panel->FirstPage();
    panel->PreviousPage();
    QCOMPARE(panel->GetPageIndex(), 0);
    QCOMPARE(panel->GetNotice(), QStringLiteral("This is the first page"));
    QVERIFY(!navigator_->IsListing());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    panel->NextFolder();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kVolume4);
}

void TestPreviewPanel::previousPage_firstFolder_staysAndSaysSo()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    panel->PreviousPage();
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetNotice(), QStringLiteral("This is the first folder"),
                              kTimeoutMs);
    QCOMPARE(navigator_->GetLocation().host, kFolder);
    QCOMPARE(panel->GetPageIndex(), 0);
}

void TestPreviewPanel::nextFolder_anyPage_opensTheNextOrPreviousAtItsFirstPage()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    panel->NextFolder();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kVolume2);
    QCOMPARE(panel->GetPageIndex(), 0);
    panel->PreviousFolder();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kFolder);
    QCOMPARE(panel->GetPageIndex(), 0);  // its first page, not its last
}

void TestPreviewPanel::keys_eitherDirection_rightIsTheNextPage_data()
{
    QTest::addColumn<bool>("right_to_left");
    QTest::newRow("right to left") << true;
    QTest::newRow("left to right") << false;
}

void TestPreviewPanel::keys_eitherDirection_rightIsTheNextPage()
{
    // → is the next page whatever the reading direction (M7-02), as the
    // arrow keys turn by default (M26.5); Alt+↓ the next folder (M26.5-02;
    // Ctrl+→ in 1.1.0).
    QFETCH(bool, right_to_left);
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetReadingDirection(right_to_left ? ReadingDirection::RightToLeft
                                             : ReadingDirection::LeftToRight);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(Focus(*panel));
    QTest::keyClick(panel.get(), Qt::Key_Right);
    QCOMPARE(panel->GetPageIndex(), 2);
    QTest::keyClick(panel.get(), Qt::Key_Left);
    QCOMPARE(panel->GetPageIndex(), 1);
    QTest::keyClick(panel.get(), Qt::Key_End);
    QCOMPARE(panel->GetPageIndex(), 3);
    QTest::keyClick(panel.get(), Qt::Key_Home);
    QCOMPARE(panel->GetPageIndex(), 0);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QTest::keyClick(panel.get(), Qt::Key_Down, Qt::AltModifier);  // the next folder
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kVolume2);
    QTest::keyClick(panel.get(), Qt::Key_Up, Qt::AltModifier);  // and back
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kFolder);
}

void TestPreviewPanel::pageDownAndUp_turnWhateverTheDirection()
{
    // Keys of the next and previous page since M26.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(Focus(*panel));
    for (const ReadingDirection direction :
         {ReadingDirection::RightToLeft, ReadingDirection::LeftToRight}) {
        panel->SetReadingDirection(direction);
        QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
        QTest::keyClick(panel.get(), Qt::Key_PageDown);
        QCOMPARE(panel->GetPageIndex(), 1);
        QTest::keyClick(panel.get(), Qt::Key_PageUp);
        QCOMPARE(panel->GetPageIndex(), 0);
    }
}

void TestPreviewPanel::pageDownAndUp_keypad_turnToo()
{
    // With Num Lock off, the keypad's 3 and 9 are PageDown and PageUp: Qt
    // looks for a shortcut again without the keypad (M26).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(Focus(*panel));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QTest::keyClick(panel.get(), Qt::Key_PageDown, Qt::KeypadModifier);
    QCOMPARE(panel->GetPageIndex(), 1);
    QTest::keyClick(panel.get(), Qt::Key_PageUp, Qt::KeypadModifier);
    QCOMPARE(panel->GetPageIndex(), 0);
}

void TestPreviewPanel::arrowKeys_eachSettingAndDirection_turnAsSet_data()
{
    QTest::addColumn<ArrowKeyTurn>("turn");
    QTest::addColumn<bool>("right_to_left");
    QTest::addColumn<bool>("double_page");
    QTest::addColumn<bool>("right_is_next");

    for (const bool double_page : {false, true}) {
        const char* pages = double_page ? "double page" : "single page";
        const auto row = [pages, double_page](const char* name, ArrowKeyTurn turn,
                                              bool right_to_left, bool right_is_next) {
            QTest::addRow("%s, %s", name, pages)
                << turn << right_to_left << double_page << right_is_next;
        };
        // As since 1.0 (the default), and the other way, whatever the
        // reading direction.
        row("right next, right to left", ArrowKeyTurn::RightNext, true, true);
        row("right next, left to right", ArrowKeyTurn::RightNext, false, true);
        row("left next, right to left", ArrowKeyTurn::LeftNext, true, false);
        row("left next, left to right", ArrowKeyTurn::LeftNext, false, false);
        // By the reading direction, as a book's pages are turned (M26.5-01):
        // right to left, the left page over to the right, → is the next page.
        row("by the direction, right to left", ArrowKeyTurn::ByReadingDirection, true, true);
        row("by the direction, left to right", ArrowKeyTurn::ByReadingDirection, false, false);
    }
}

void TestPreviewPanel::arrowKeys_eachSettingAndDirection_turnAsSet()
{
    // M26.5 (設計重點 3, M26-10): → and ← are "Turn Page Left to Right" and
    // "Turn Page Right to Left", which turn as the setting says, by other keys
    // too; PageDown and PageUp are the next and the previous page whatever it
    // is.
    QFETCH(ArrowKeyTurn, turn);
    QFETCH(bool, right_to_left);
    QFETCH(bool, double_page);
    QFETCH(bool, right_is_next);

    // The pages by the index of the first one shown: [1] [2 3] [4 5] with
    // the double page, the second shown first.
    QVERIFY(double_page ? NavigateToDoubleFolder(QList<QSize>(5, QSize(30, 40)))
                        : NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetReadingDirection(right_to_left ? ReadingDirection::RightToLeft
                                             : ReadingDirection::LeftToRight);
    panel->SetArrowKeyTurn(turn);
    QCOMPARE(panel->GetArrowKeyTurn(), turn);
    panel->SetDoublePage(double_page);
    QVERIFY(
        ShowAndWait(*panel, double_page ? DoublePagePath(1) : PathOf(QStringLiteral("002.png"))));
    if (double_page) {
        QTRY_COMPARE(panel->GetPage(1).path, DoublePagePath(2));
    }
    const int shown = 1;
    const int next = double_page ? 3 : 2;
    const int previous = 0;
    const int right = right_is_next ? next : previous;
    const int left = right_is_next ? previous : next;
    QCOMPARE(panel->GetPageIndex(), shown);
    QVERIFY(Focus(*panel));

    QTest::keyClick(panel.get(), Qt::Key_Right);
    QTRY_COMPARE(panel->GetPageIndex(), right);
    QTest::keyClick(panel.get(), Qt::Key_Left);
    QTRY_COMPARE(panel->GetPageIndex(), shown);
    QTest::keyClick(panel.get(), Qt::Key_Left);
    QTRY_COMPARE(panel->GetPageIndex(), left);
    QTest::keyClick(panel.get(), Qt::Key_Right);
    QTRY_COMPARE(panel->GetPageIndex(), shown);
    QTest::keyClick(panel.get(), Qt::Key_PageDown);
    QTRY_COMPARE(panel->GetPageIndex(), next);
    QTest::keyClick(panel.get(), Qt::Key_PageUp);
    QTRY_COMPARE(panel->GetPageIndex(), shown);

    // Another key: the same way. → then turns no page.
    QVERIFY(shortcuts.SetShortcuts(KeyContext::PreviewMode, KeyAction::TurnPageRight,
                                   {QKeySequence(Qt::Key_X)}));
    QTest::keyClick(panel.get(), Qt::Key_X);
    QTRY_COMPARE(panel->GetPageIndex(), right);
    QTest::keyClick(panel.get(), Qt::Key_Left);
    QTRY_COMPARE(panel->GetPageIndex(), shown);
    QTest::keyClick(panel.get(), Qt::Key_Right);
    QCOMPARE(panel->GetPageIndex(), shown);
}

void TestPreviewPanel::displayMode_keyM_cyclesThroughTheFiveModes()
{
    // The custom scale (M14) after fitting the window, at the scale set.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));  // the pages are 64×48
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetCustomScale(150);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(Focus(*panel));
    QCOMPARE(panel->GetDisplayMode(), DisplayMode::FitWindow);
    QTest::keyClick(panel.get(), Qt::Key_M);
    QCOMPARE(panel->GetDisplayMode(), DisplayMode::CustomScale);
    QCOMPARE(panel->GetGeometry().GetScale(), 1.5);
    QTest::keyClick(panel.get(), Qt::Key_M);
    QCOMPARE(panel->GetDisplayMode(), DisplayMode::OriginalSize);
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    QTest::keyClick(panel.get(), Qt::Key_M);
    QCOMPARE(panel->GetDisplayMode(), DisplayMode::FitWidth);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
    QTest::keyClick(panel.get(), Qt::Key_M);
    QCOMPARE(panel->GetDisplayMode(), DisplayMode::FitHeight);
    QCOMPARE(panel->GetGeometry().GetScale(), 32.0 / 48.0);
    QTest::keyClick(panel.get(), Qt::Key_M);
    QCOMPARE(panel->GetDisplayMode(), DisplayMode::FitWindow);
}

void TestPreviewPanel::customScaleAction_fitted_fixesTheScaleShownForTheNextPages()
{
    // M14 (M12-R2): "Custom Scale" fixes the scale shown, 50% fitting the
    // window here, for the next pages too; the window is told to save it.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));  // the pages are 64×48: 50%
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QAction* custom = nullptr;
    for (QAction* action : panel->GetDisplayModeActions()) {
        if (action->objectName() == QLatin1String("actionCustomScale")) {
            custom = action;
        }
    }
    QVERIFY(custom != nullptr);
    QVERIFY(custom->isCheckable());
    QCOMPARE(custom->text(), QStringLiteral("C&ustom Scale (50%)"));  // as shown now
    QSignalSpy mode_changed(panel.get(), &PreviewPanel::DisplayModeChanged);
    QSignalSpy scale_changed(panel.get(), &PreviewPanel::CustomScaleChanged);

    custom->trigger();
    QCOMPARE(panel->GetDisplayMode(), DisplayMode::CustomScale);
    QVERIFY(custom->isChecked());
    QCOMPARE(panel->GetCustomScale(), 50);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
    QCOMPARE(mode_changed.count(), 1);
    QCOMPARE(scale_changed.count(), 1);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->NextPage(); }));
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
}

void TestPreviewPanel::zoomKeys_customScale_changeTheScaleAndAreSaid()
{
    // In the custom scale Ctrl+= and Ctrl+- change it, kept on the next page
    // and told to the window; in another mode they zoom until the page turns.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetCustomScale(100);
    panel->SetDisplayMode(DisplayMode::CustomScale);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(Focus(*panel));
    QSignalSpy scale_changed(panel.get(), &PreviewPanel::CustomScaleChanged);

    QTest::keyClick(panel.get(), Qt::Key_Equal, Qt::ControlModifier);
    QCOMPARE(panel->GetCustomScale(), 125);
    QCOMPARE(panel->GetGeometry().GetScale(), 1.25);
    QVERIFY(!panel->GetGeometry().IsZoomedManually());
    QCOMPARE(scale_changed.count(), 1);
    QTest::keyClick(panel.get(), Qt::Key_Minus, Qt::ControlModifier);
    QTest::keyClick(panel.get(), Qt::Key_Minus, Qt::ControlModifier);
    QCOMPARE(panel->GetCustomScale(), 75);
    QCOMPARE(scale_changed.count(), 3);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->NextPage(); }));
    QCOMPARE(panel->GetGeometry().GetScale(), 0.75);

    panel->SetDisplayMode(DisplayMode::FitWindow);
    QTest::keyClick(panel.get(), Qt::Key_Equal, Qt::ControlModifier);
    QVERIFY(panel->GetGeometry().IsZoomedManually());
    QCOMPARE(panel->GetCustomScale(), 75);
    QCOMPARE(scale_changed.count(), 3);
}

void TestPreviewPanel::setCustomScale_fromTheSettings_shownAtOnceAndNotSaid()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetDisplayMode(DisplayMode::CustomScale);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QSignalSpy scale_changed(panel.get(), &PreviewPanel::CustomScaleChanged);
    panel->SetCustomScale(200);
    QCOMPARE(panel->GetGeometry().GetScale(), 2.0);
    QCOMPARE(scale_changed.count(), 0);
    // Out of range: clamped, as the settings are.
    panel->SetCustomScale(5000);
    QCOMPARE(panel->GetCustomScale(), 800);
}

void TestPreviewPanel::setShrinkOnly_smallPage_originalSizeAtOnceAndForTheNextPages()
{
    // M27 (設計重點 1): the pages 64×48 fit a view of 128×96 at 200%; only
    // shrinking, at 100% in the middle at once, drawn 1:1, and the next page
    // so; not set, fitted again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(128, 96));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(!panel->IsShrinkOnly());
    QCOMPARE(panel->GetGeometry().GetScale(), 2.0);
    QSignalSpy view_changed(panel.get(), &PreviewPanel::ViewChanged);
    QSignalSpy mode_changed(panel.get(), &PreviewPanel::DisplayModeChanged);
    panel->SetShrinkOnly(true);
    QVERIFY(panel->IsShrinkOnly());
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    QCOMPARE(panel->GetGeometry().GetPageRect(), QRectF(32, 24, 64, 48));
    QVERIFY(view_changed.count() > 0);
    QCOMPARE(mode_changed.count(), 0);
    QCOMPARE(panel->GetDisplayMode(), DisplayMode::FitWindow);
    const QString difference = PixelDifference(Pixels(*panel->viewport()).copy(32, 24, 64, 48),
                                               panel->GetPage().image->image);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("003.png")));
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    panel->SetShrinkOnly(false);
    QCOMPARE(panel->GetGeometry().GetScale(), 2.0);
}

void TestPreviewPanel::pageBackground_eachColour_besideAndThroughThePageAtOnce_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<QColor>("custom");

    using Kind = PageBackground::Kind;
    QTest::newRow("theme") << static_cast<int>(Kind::Theme) << QColor();
    QTest::newRow("black") << static_cast<int>(Kind::Black) << QColor();
    QTest::newRow("white") << static_cast<int>(Kind::White) << QColor();
    QTest::newRow("gray") << static_cast<int>(Kind::Gray) << QColor();
    QTest::newRow("custom") << static_cast<int>(Kind::Custom) << QColor(0x33, 0x66, 0x99);
}

void TestPreviewPanel::pageBackground_eachColour_besideAndThroughThePageAtOnce()
{
    // M27 (設計重點 2): beside the page and through its translucent parts
    // (alpha 64 to 255 here), at once; the theme's content colour as before.
    QFETCH(int, kind);
    QFETCH(QColor, custom);
    const PageBackground background{.kind = static_cast<PageBackground::Kind>(kind),
                                    .custom = custom};
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 64));  // the page at 100%, from 8 to 56
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("003.png")));
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    panel->SetPageBackground(background);
    QCOMPARE(panel->GetPageBackground(), background);
    const std::optional<QColor> set = background.GetColor();
    const QColor colour = set ? *set : panel->palette().color(QPalette::Base);
    QCOMPARE(panel->GetPageColors().background, colour);
    QImage expected(panel->viewport()->size(), QImage::Format_RGB32);
    expected.fill(colour);
    QPainter painter(&expected);
    painter.drawImage(QPointF(0, 8), panel->GetPage().image->image);
    painter.end();
    const QString difference = PixelDifference(Pixels(*panel->viewport()), expected);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::pageBackground_aColour_errorTextByItsLightness()
{
    // Why a page cannot be shown (設計重點 2.3): on a colour, in a text
    // colour by its lightness; on the theme's, the panel's as before.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));  // broken
    const QWidget* view = panel->findChild<QWidget*>(QStringLiteral("errorView"));
    QVERIFY(view != nullptr && view->isVisible());
    const auto* title = view->findChild<QLabel*>(QStringLiteral("errorTitle"));
    const auto* reason = view->findChild<QLabel*>(QStringLiteral("errorReason"));
    QVERIFY(title != nullptr && reason != nullptr);
    const QColor theirs = panel->palette().color(QPalette::WindowText);
    QCOMPARE(reason->palette().color(QPalette::WindowText), theirs);

    using Kind = PageBackground::Kind;
    const QList<std::pair<PageBackground, QColor>> texts{
        {PageBackground{.kind = Kind::Black}, DarkTheme().text},
        {PageBackground{.kind = Kind::White}, LightTheme().text},
        {PageBackground{.kind = Kind::Gray}, QColor(0x00, 0x00, 0x00)},
        {PageBackground{.kind = Kind::Custom, .custom = QColor(0x1E, 0x3A, 0x5F)},
         DarkTheme().text}};
    for (const auto& [background, text] : texts) {
        panel->SetPageBackground(background);
        QCOMPARE(panel->GetPageColors().text, text);
        QCOMPARE(title->palette().color(QPalette::WindowText), text);
        QCOMPARE(reason->palette().color(QPalette::WindowText), text);
    }
    panel->SetPageBackground(PageBackground{});
    QCOMPARE(reason->palette().color(QPalette::WindowText), theirs);
    QCOMPARE(title->palette().color(QPalette::WindowText), theirs);
}

void TestPreviewPanel::autoRotation_tallView_widePageTurnedTheWaySet_data()
{
    QTest::addColumn<AutoRotation>("rotation");
    QTest::addColumn<int>("turns");

    QTest::newRow("clockwise") << AutoRotation::Clockwise << 1;
    QTest::newRow("counterclockwise") << AutoRotation::Counterclockwise << 3;
}

void TestPreviewPanel::autoRotation_tallView_widePageTurnedTheWaySet()
{
    // The 64×48 page in a view of 48×64: turned, it fits at 100%, drawn
    // turned the way set.
    QFETCH(AutoRotation, rotation);
    QFETCH(int, turns);
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(48, 64));
    QVERIFY(panel);
    QCOMPARE(panel->GetAutoRotation(), AutoRotation::None);
    panel->SetAutoRotation(rotation);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetGeometry().GetRotation(), turns);
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    const QImage turned =
        panel->GetPage().image->image.transformed(QTransform().rotate(90.0 * turns));
    const QString difference = PixelDifference(Pixels(*panel->viewport()), turned);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::autoRotation_tallPage_notTurnedTheWidePageBeforeIs()
{
    // Judged for each page: the page higher than wide stays as it is, the
    // one before, wider than high, is turned.
    QVERIFY(NavigateToDoubleFolder({QSize(64, 48), QSize(48, 64)}));
    const auto panel = MakePanel(QSize(48, 64));
    QVERIFY(panel);
    panel->SetAutoRotation(AutoRotation::Clockwise);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    QCOMPARE(panel->GetGeometry().GetRotation(), 0);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->PreviousPage(); }));
    QCOMPARE(panel->GetPageIndex(), 0);
    QCOMPARE(panel->GetGeometry().GetRotation(), 1);
}

void TestPreviewPanel::autoRotation_shrunk_scaledTurnedAsLoadedNotAgain()
{
    // In 24×32 the page, turned, fits at 50%: scaled turned as it is
    // loaded, and shown with that, not scaled again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(24, 32));
    QVERIFY(panel);
    panel->SetAutoRotation(AutoRotation::Clockwise);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetGeometry().GetRotation(), 1);
    QCOMPARE(panel->GetScaledImage().size(), QSize(24, 32));
    QVERIFY(!panel->GetRequestedScaleSize().isValid());
}

void TestPreviewPanel::autoRotation_preloadedPage_fromTheCacheAsItWasLoaded()
{
    // Preloaded turned and scaled as it is to be shown: from the cache, not
    // read or scaled again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(24, 32));
    QVERIFY(panel);
    panel->SetAutoRotation(AutoRotation::Clockwise);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("002.png"))));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->NextPage(); }));
    QCOMPARE(panel->GetGeometry().GetRotation(), 1);
    QCOMPARE(panel->GetScaledImage().size(), QSize(24, 32));
    QVERIFY(!panel->GetRequestedScaleSize().isValid());
    QCOMPARE(backend_->GetReadCount(PathOf(QStringLiteral("002.png")).host), 1);
}

void TestPreviewPanel::autoRotation_doublePage_pagesAloneTurnedTwoSideBySideNot()
{
    // [1] the cover, higher than wide; [2] wide; [3 4]; [5] wide, the last:
    // in a tall view the wide pages alone are turned, not the cover, nor the
    // two side by side.
    QVERIFY(NavigateToDoubleFolder(
        {QSize(48, 64), QSize(64, 48), QSize(48, 64), QSize(48, 64), QSize(64, 48)}));
    const auto panel = MakePanel(QSize(48, 64));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    panel->SetAutoRotation(AutoRotation::Clockwise);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));
    QTRY_COMPARE(panel->GetSpreads().size(), 4);
    QCOMPARE(panel->GetGeometry().GetRotation(), 0);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->GoToPage(1); }));
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 1);
    QCOMPARE(panel->GetGeometry().GetRotation(), 1);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->GoToPage(2); }));
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 2);
    QCOMPARE(panel->GetGeometry().GetRotation(), 0);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->GoToPage(4); }));
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 1);
    QCOMPARE(panel->GetGeometry().GetRotation(), 1);
}

void TestPreviewPanel::autoRotation_resized_judgedAgain()
{
    // Not turned in a view wider than high; the view made higher than wide
    // (the screen turned, full screen), the page is turned and drawn so;
    // wider again, upright again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    panel->SetAutoRotation(AutoRotation::Clockwise);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetGeometry().GetRotation(), 0);
    panel->resize(48, 64);
    QCOMPARE(panel->GetGeometry().GetRotation(), 1);
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    const QImage turned = panel->GetPage().image->image.transformed(QTransform().rotate(90));
    const QString difference = PixelDifference(Pixels(*panel->viewport()), turned);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
    panel->resize(64, 48);
    QCOMPARE(panel->GetGeometry().GetRotation(), 0);
}

void TestPreviewPanel::autoRotation_rotatedByHand_staysUntilTheNextPage()
{
    // R from the angle turned automatically; the page then stays as it is
    // as the view changes, until the next page, judged again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(48, 64));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetAutoRotation(AutoRotation::Clockwise);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetGeometry().GetRotation(), 1);
    QVERIFY(Focus(*panel));
    QTest::keyClick(panel.get(), Qt::Key_R);
    QCOMPARE(panel->GetGeometry().GetRotation(), 2);
    panel->resize(64, 48);
    QCOMPARE(panel->GetGeometry().GetRotation(), 2);
    panel->resize(48, 64);
    QCOMPARE(panel->GetGeometry().GetRotation(), 2);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->NextPage(); }));
    QCOMPARE(panel->GetGeometry().GetRotation(), 1);  // 003.png, as wide
}

void TestPreviewPanel::setAutoRotation_changed_thePageShownTurnsAtOnce()
{
    // From the settings or the menu: the page shown turns at once, and back.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(48, 64));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetGeometry().GetRotation(), 0);
    QSignalSpy view_changed(panel.get(), &PreviewPanel::ViewChanged);
    panel->SetAutoRotation(AutoRotation::Counterclockwise);
    QCOMPARE(panel->GetAutoRotation(), AutoRotation::Counterclockwise);
    QCOMPARE(panel->GetGeometry().GetRotation(), 3);
    QVERIFY(view_changed.count() > 0);
    const QImage turned = panel->GetPage().image->image.transformed(QTransform().rotate(270));
    const QString difference = PixelDifference(Pixels(*panel->viewport()), turned);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
    panel->SetAutoRotation(AutoRotation::None);
    QCOMPARE(panel->GetGeometry().GetRotation(), 0);
}

void TestPreviewPanel::autoRotation_widePageRatio_onlyForThePairing()
{
    // M27 (設計重點 3.5): the threshold is the double page's; turning looks
    // only at the page being wider than high. The cover, alone, 1.10 wide,
    // below the threshold of 1.30: turned in a tall view. Alone: without its
    // blank page beside it (M30-16), taken away with Shift+D.
    QList<QSize> sizes(4, QSize(30, 40));
    sizes[0] = QSize(44, 40);
    QVERIFY(NavigateToDoubleFolder(sizes));
    const auto panel = MakePanel(QSize(48, 64));
    QVERIFY(panel);
    panel->SetAutoRotation(AutoRotation::Clockwise);
    panel->SetPairingOptions(PairingOptions{.wide_page_percent = 130});
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));
    panel->ToggleShift(PreviewPanel::BlankSide::Before);
    QTRY_COMPARE(panel->GetGeometry().GetSlotCount(), 1);
    QCOMPARE(panel->GetSpreadPages(), QList<int>{0});
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 1);
    QCOMPARE(panel->GetGeometry().GetRotation(), 1);
}

void TestPreviewPanel::zoomKeys_stepAndBackToTheDisplayMode()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));  // fits at 50%
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(Focus(*panel));
    QTest::keyClick(panel.get(), Qt::Key_Equal, Qt::ControlModifier);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.67);
    QVERIFY(panel->GetGeometry().IsZoomedManually());
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScaledImage().size(), QSize(43, 32), kTimeoutMs);
    QTest::keyClick(panel.get(), Qt::Key_Minus, Qt::ControlModifier);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
    QTest::keyClick(panel.get(), Qt::Key_1, Qt::ControlModifier);
    QCOMPARE(panel->GetDisplayMode(), DisplayMode::OriginalSize);
    QVERIFY(!panel->GetGeometry().IsZoomedManually());
    QTest::keyClick(panel.get(), Qt::Key_0, Qt::ControlModifier);
    QCOMPARE(panel->GetDisplayMode(), DisplayMode::FitWindow);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
}

void TestPreviewPanel::zoomKeys_ctrlAndKeypadPlus_zoomInAsCtrlEquals()
{
    // M23 (the owner): Ctrl and the keypad's "-" zoomed out (Qt looks again
    // without the keypad: Ctrl+-), its "+" did nothing (Ctrl++, not Ctrl+=
    // of zooming in).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));  // fits at 50%
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(Focus(*panel));
    QTest::keyClick(panel.get(), Qt::Key_Plus, Qt::ControlModifier | Qt::KeypadModifier);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.67);
    QTest::keyClick(panel.get(), Qt::Key_Minus, Qt::ControlModifier | Qt::KeypadModifier);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
}

void TestPreviewPanel::zoomKeys_plusAndMinusAlone_doNothing()
{
    // M26.5 (表 1): zooming in and out global, without + and - alone, of the
    // keyboard or the keypad (M26 had them); Ctrl++ still (Shift and = on a
    // US keyboard, which Windows gives as +).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));  // fits at 50%
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(Focus(*panel));
    // Checked after each: one zooming in and the next out would leave the
    // scale as it was (M26.5 code review).
    QTest::keyClick(panel.get(), Qt::Key_Plus);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
    QTest::keyClick(panel.get(), Qt::Key_Minus);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
    QTest::keyClick(panel.get(), Qt::Key_Plus, Qt::KeypadModifier);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
    QTest::keyClick(panel.get(), Qt::Key_Minus, Qt::KeypadModifier);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
    QTest::keyClick(panel.get(), Qt::Key_Plus, Qt::ControlModifier);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.67);
}

void TestPreviewPanel::zoomKeys_globalKeysChanged_zoomHere()
{
    // M26.5 (設計重點 1.1): zooming in and out is global, its keys set once
    // for the three modes; here the scale.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));  // fits at 50%
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(Focus(*panel));
    QVERIFY(
        shortcuts.SetShortcuts(KeyContext::Global, KeyAction::ZoomIn, {QKeySequence(Qt::Key_F7)}));
    QVERIFY(
        shortcuts.SetShortcuts(KeyContext::Global, KeyAction::ZoomOut, {QKeySequence(Qt::Key_F8)}));
    QCOMPARE(panel->GetAction(KeyAction::ZoomIn)->shortcut(), QKeySequence(Qt::Key_F7));
    QTest::keyClick(panel.get(), Qt::Key_F7);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.67);
    QTest::keyClick(panel.get(), Qt::Key_F8);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
    // The keys before: no longer.
    QTest::keyClick(panel.get(), Qt::Key_Equal, Qt::ControlModifier);
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
}

void TestPreviewPanel::shortcuts_keysFormerlyFixed_canBeRemoved()
{
    // M26: PageDown, PageUp and Esc were fixed before; taken off their
    // actions, they do nothing, the actions' other keys still work. (N and
    // B: → and ← turn the page right and left since M26.5.)
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    QVERIFY(shortcuts.SetShortcuts(KeyContext::PreviewMode, KeyAction::NextImage,
                                   {QKeySequence(Qt::Key_N)}));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::PreviewMode, KeyAction::PreviousImage,
                                   {QKeySequence(Qt::Key_B)}));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::PreviewMode, KeyAction::LeaveMode, {}));
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(Focus(*panel));
    QSignalSpy leave(panel.get(), &PreviewPanel::LeaveRequested);
    QTest::keyClick(panel.get(), Qt::Key_PageDown);
    QTest::keyClick(panel.get(), Qt::Key_PageUp);
    QTest::keyClick(panel.get(), Qt::Key_Escape);
    QCOMPARE(panel->GetPageIndex(), 1);
    QCOMPARE(leave.count(), 0);
    QTest::keyClick(panel.get(), Qt::Key_N);
    QCOMPARE(panel->GetPageIndex(), 2);
    QTest::keyClick(panel.get(), Qt::Key_B);
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::ctrlWheel_zoomsAroundTheMouse()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 48));  // fits at 100%
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    const QPointF mouse(16, 12);
    Wheel(*panel, 60, Qt::ControlModifier, mouse);  // half a step of the wheel, from a touchpad
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    Wheel(*panel, 60, Qt::ControlModifier, mouse);
    QCOMPARE(panel->GetGeometry().GetScale(), 1.25);
    // The point under the mouse stays: a quarter of the page in, now 80×60.
    QCOMPARE(panel->GetGeometry().GetScroll(), QPointF(4, 3));
    Wheel(*panel, -120, Qt::ControlModifier, mouse);
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
}

void TestPreviewPanel::clickCursor_halves_arrowsTowardsTheirSides()
{
    // docs/milestones/M30-startup-history.md, M30-20: the cursor shows what a
    // click does where the mouse is: an arrow towards the half it is in;
    // with a click turning to the next page anywhere, towards the next page
    // (on the right from left to right); clicks turning nothing, the pointer.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QWidget* view = panel->viewport();
    using Cursor = PreviewPanel::ClickCursor;

    QTest::mouseMove(view, QPoint(300, 150));
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Turn);
    QVERIFY(!panel->GetClickCursor().left);
    QCOMPARE(view->cursor().shape(), Qt::BitmapCursor);
    QTest::mouseMove(view, QPoint(100, 150));
    QTRY_VERIFY(panel->GetClickCursor().left);
    QCOMPARE(panel->GetClickCursor().kind, Cursor::Turn);

    panel->SetClickLayout(ClickLayout::AnywhereNext);
    QCOMPARE(panel->GetClickCursor().kind, Cursor::Turn);
    QVERIFY(!panel->GetClickCursor().left);  // towards the next page
    panel->SetReadingDirection(ReadingDirection::RightToLeft);
    QVERIFY(panel->GetClickCursor().left);

    panel->SetClickLayout(ClickLayout::None);
    QCOMPARE(panel->GetClickCursor().kind, Cursor::None);
    QCOMPARE(view->cursor().shape(), Qt::ArrowCursor);
}

void TestPreviewPanel::clickCursor_twoPages_changesAtTheSpine()
{
    // M30-20: where a click turns the other way, the cursor turns too: in
    // the double page, at the spine (M26), not in the middle of the view.
    // [1] [2 3] [4 5] (the cover beside its blank page), 2 twice as wide as
    // 3: the spine more than 50 pixels from the middle.
    QVERIFY(NavigateToDoubleFolder(
        {QSize(30, 40), QSize(30, 40), QSize(15, 40), QSize(30, 40), QSize(30, 40)}));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    const PageGeometry& geometry = panel->GetGeometry();
    QCOMPARE(geometry.GetSlotCount(), 2);
    const double spine = geometry.GetSlotRect(0).right();
    QVERIFY2(std::abs(spine - 200) > 50, qPrintable(QString::number(spine)));
    QWidget* view = panel->viewport();
    QTest::mouseMove(view, QPoint(qRound(spine) - 10, 150));
    QTRY_VERIFY(panel->GetClickCursor().left);
    QTest::mouseMove(view, QPoint(qRound(spine) + 10, 150));
    QTRY_VERIFY(!panel->GetClickCursor().left);
    QCOMPARE(panel->GetClickCursor().kind, PreviewPanel::ClickCursor::Turn);
}

void TestPreviewPanel::clickCursor_endsOfTheBook_folderFirstPageOrPage()
{
    // M30-20: at the last page, the next folder with a book on the arrow,
    // once found there (Vol 4 after Vol 2); back to the first page (the
    // setting) with a bar at its head; staying, the arrow. At the first
    // page, back to the folder before (Vol 1). Nothing after Vol 4: the
    // arrow, once that is known. (Pages that decode: the error placeholder's
    // text takes the mouse.)
    QVERIFY(NavigateAndWait(kVolume2));  // 001.png, 002.png
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    QWidget* view = panel->viewport();
    using Cursor = PreviewPanel::ClickCursor;
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));
    QTest::mouseMove(view, QPoint(300, 150));
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Folder);
    QVERIFY(!panel->GetClickCursor().left);
    QTest::mouseMove(view, QPoint(100, 150));  // back: a page
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Turn);
    QTest::mouseMove(view, QPoint(300, 150));
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Folder);

    panel->SetAtLastPage(AtLastPage::FirstPage);
    QCOMPARE(panel->GetClickCursor().kind, Cursor::FirstPage);
    panel->SetAtLastPage(AtLastPage::Stay);
    QCOMPARE(panel->GetClickCursor().kind, Cursor::Turn);
    panel->SetAtLastPage(AtLastPage::NextFolder);
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Folder);

    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("001.png"))));
    QTest::mouseMove(view, QPoint(100, 150));  // back: Vol 1
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Folder);
    QVERIFY(panel->GetClickCursor().left);

    QSignalSpy found(navigator_.get(), &ContentNavigator::SiblingFound);
    QVERIFY(NavigateAndWait(kVolume4));  // one page: the first and the last
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume4, QStringLiteral("001.png"))));
    QTest::mouseMove(view, QPoint(300, 150));  // on: nothing after Vol 4
    QTRY_VERIFY(std::any_of(found.cbegin(), found.cend(),
                            [](const QList<QVariant>& call) { return call.at(0).toInt() == 1; }));
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Turn);
    QTest::mouseMove(view, QPoint(100, 150));  // back: Vol 2
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Folder);
}

void TestPreviewPanel::clickCursor_goingToAPage_thePointer()
{
    // M30-20: while a page is gone to (Ctrl+G), a click on the page ends it:
    // the pointer; the page dragged, the hand as before.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QWidget* view = panel->viewport();
    QTest::mouseMove(view, QPoint(300, 150));
    QTRY_COMPARE(panel->GetClickCursor().kind, PreviewPanel::ClickCursor::Turn);
    panel->SetGoingToPage(true);
    QCOMPARE(panel->GetClickCursor().kind, PreviewPanel::ClickCursor::None);
    QCOMPARE(view->cursor().shape(), Qt::ArrowCursor);
    panel->SetGoingToPage(false);
    QCOMPARE(panel->GetClickCursor().kind, PreviewPanel::ClickCursor::Turn);
    panel->SetDisplayMode(DisplayMode::OriginalSize);
    panel->resize(32, 24);
    QTRY_COMPARE(view->cursor().shape(), Qt::OpenHandCursor);
    QCOMPARE(panel->GetClickCursor().kind, PreviewPanel::ClickCursor::None);
}

void TestPreviewPanel::clickCursor_listedAgain_foldersBesideLookedUpAgain()
{
    // M30-20, code review: listed again (F5, sorted again, hidden folders
    // shown), the folders beside may be others: looked up again, as the
    // reading mode does. Vol 5 added after Vol 4: on from its last page, the
    // book, the mouse standing still; taken away again, the arrow.
    const QString volume5 = QStringLiteral("D:/manga/Vol 5");
    QVERIFY(NavigateAndWait(kVolume4));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    QWidget* view = panel->viewport();
    using Cursor = PreviewPanel::ClickCursor;
    const auto told_after = [](const QSignalSpy& found) {
        return std::any_of(found.cbegin(), found.cend(),
                           [](const QList<QVariant>& call) { return call.at(0).toInt() == 1; });
    };
    QSignalSpy found(navigator_.get(), &ContentNavigator::SiblingFound);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume4, QStringLiteral("001.png"))));
    QTest::mouseMove(view, QPoint(300, 150));
    QTRY_VERIFY(told_after(found));
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Turn);  // nothing after Vol 4

    backend_->AddFolder(kSeries, {{QStringLiteral("Vol 1"), NodeKind::Folder},
                                  {QStringLiteral("Vol 2"), NodeKind::Folder},
                                  {QStringLiteral("Vol 4"), NodeKind::Folder},
                                  {QStringLiteral("Vol 5"), NodeKind::Folder}});
    backend_->AddFolder(volume5, {{QStringLiteral("001.png")}});
    backend_->AddFile(JoinPath(volume5, QStringLiteral("001.png")),
                      ReadTestImage(QStringLiteral("png/rgb.png")));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Folder);

    backend_->AddFolder(kSeries, {{QStringLiteral("Vol 1"), NodeKind::Folder},
                                  {QStringLiteral("Vol 2"), NodeKind::Folder},
                                  {QStringLiteral("Vol 4"), NodeKind::Folder}});
    found.clear();
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QTRY_VERIFY(told_after(found));
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Turn);
}

void TestPreviewPanel::clickCursor_folderAfterGoneNotFound_theArrow()
{
    // RD-04 (M31.5): the folder after gone meanwhile (deleted elsewhere):
    // turning on found none and said so, but the cursor went on showing a
    // folder there (M30-20). As found now: a page's arrow.
    const QString volume5 = QStringLiteral("D:/manga/Vol 5");
    backend_->AddFolder(kSeries, {{QStringLiteral("Vol 1"), NodeKind::Folder},
                                  {QStringLiteral("Vol 2"), NodeKind::Folder},
                                  {QStringLiteral("Vol 4"), NodeKind::Folder},
                                  {QStringLiteral("Vol 5"), NodeKind::Folder}});
    backend_->AddFolder(volume5, {{QStringLiteral("001.png")}});
    backend_->AddFile(JoinPath(volume5, QStringLiteral("001.png")),
                      ReadTestImage(QStringLiteral("png/rgb.png")));
    QVERIFY(NavigateAndWait(kVolume4));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    using Cursor = PreviewPanel::ClickCursor;
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume4, QStringLiteral("001.png"))));
    QTest::mouseMove(panel->viewport(), QPoint(300, 150));
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Folder);
    backend_->AddFolder(kSeries, {{QStringLiteral("Vol 1"), NodeKind::Folder},
                                  {QStringLiteral("Vol 2"), NodeKind::Folder},
                                  {QStringLiteral("Vol 4"), NodeKind::Folder}});
    QSignalSpy not_found(navigator_.get(), &ContentNavigator::FolderNotFound);
    panel->NextPage();
    QVERIFY(not_found.wait(kTimeoutMs));
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Turn);
}

void TestPreviewPanel::clickCursor_foldersChanged_lookedUpAgain()
{
    // RD-04 (M31.5): the folders beside changed by the program itself (one
    // made beside the location): looked up again once the main window tells
    // the location's folder changed.
    QVERIFY(NavigateAndWait(kVolume4));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    using Cursor = PreviewPanel::ClickCursor;
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume4, QStringLiteral("001.png"))));
    QTest::mouseMove(panel->viewport(), QPoint(300, 150));
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Turn);  // nothing after Vol 4
    const QString volume5 = QStringLiteral("D:/manga/Vol 5");
    backend_->AddFolder(kSeries, {{QStringLiteral("Vol 1"), NodeKind::Folder},
                                  {QStringLiteral("Vol 2"), NodeKind::Folder},
                                  {QStringLiteral("Vol 4"), NodeKind::Folder},
                                  {QStringLiteral("Vol 5"), NodeKind::Folder}});
    backend_->AddFolder(volume5, {{QStringLiteral("001.png")}});
    panel->FoldersChanged({kSeries});
    QTRY_COMPARE(panel->GetClickCursor().kind, Cursor::Folder);
}

void TestPreviewPanel::clickCursor_screenOfAnotherScale_drawnForIt()
{
    // M30-20, code review: moved to a screen of another scale, the cursor is
    // drawn again for it, not the one drawn for the screen before shown
    // scaled (blurred) until the mouse goes to the other half. Offscreen has
    // one scale: a cursor drawn for twice it stands for the one before.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QWidget* view = panel->viewport();
    QTest::mouseMove(view, QPoint(300, 150));
    QTRY_COMPARE(panel->GetClickCursor().kind, PreviewPanel::ClickCursor::Turn);
    const qreal ratio = view->devicePixelRatioF();
    QCOMPARE(view->cursor().pixmap().devicePixelRatio(), ratio);
    QPixmap before(QSize(64, 64) * ratio);
    before.setDevicePixelRatio(ratio * 2);
    before.fill(Qt::white);
    view->setCursor(QCursor(before, 16, 14));
    QEvent changed(QEvent::DevicePixelRatioChange);
    QCoreApplication::sendEvent(panel.get(), &changed);
    QCOMPARE(view->cursor().shape(), Qt::BitmapCursor);
    QCOMPARE(view->cursor().pixmap().devicePixelRatio(), ratio);
    QCOMPARE(panel->GetClickCursor().kind, PreviewPanel::ClickCursor::Turn);
}

void TestPreviewPanel::clickCursor_viewMovedUnderTheMouse_whereTheMouseIsNow()
{
    // M30-20, code review: the view moved under a mouse standing still (the
    // left bar shown with its key): the arrow where the mouse is now, the way
    // a click there turns. 20 pixels right of the middle of 400 before; with
    // a bar of 100 beside the view, 120 in 300: left of its middle.
    QVERIFY(NavigateAndWait());
    QWidget host;
    auto* layout = new QHBoxLayout(&host);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* bar = new QWidget;
    bar->setFixedWidth(100);
    bar->hide();
    layout->addWidget(bar);
    auto* panel = new PreviewPanel(*navigator_, *loader_, *scheduler_);
    layout->addWidget(panel);
    host.resize(400, 300);
    host.show();
    QVERIFY(QTest::qWaitForWindowExposed(&host));
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QWidget* view = panel->viewport();
    QCOMPARE(view->width(), 400);
    QTest::mouseMove(view, QPoint(220, 150));
    QTRY_COMPARE(panel->GetClickCursor().kind, PreviewPanel::ClickCursor::Turn);
    QVERIFY(!panel->GetClickCursor().left);
    bar->show();
    QTRY_COMPARE(view->width(), 300);
    QTRY_VERIFY(panel->GetClickCursor().left);
    QCOMPARE(panel->GetClickCursor().kind, PreviewPanel::ClickCursor::Turn);
}

void TestPreviewPanel::clickCursor_lookUpTakenOverWhileHidden_askedAgainWhenShown()
{
    // M30-20: one search for a folder beside at a time, only the last asked
    // told (ContentNavigator::FindSibling()): the reading mode's, asked while
    // the preview waits for its own (the mode changed meanwhile), takes its
    // place. Shown again, the preview asks again: back from the first page
    // of Vol 2, Vol 1.
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    QWidget* view = panel->viewport();
    backend_->Block(kSeries);  // the searches list the parent: they wait
    const auto unblock = qScopeGuard([this] { backend_->Unblock(kSeries); });
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("001.png"))));
    panel->hide();
    QSignalSpy found(navigator_.get(), &ContentNavigator::SiblingFound);
    navigator_->FindSibling(1);  // the reading mode's
    backend_->Unblock(kSeries);
    QTRY_COMPARE(found.count(), 1);
    QCOMPARE(found.at(0).at(0).toInt(), 1);
    panel->show();
    QVERIFY(QTest::qWaitForWindowExposed(panel.get()));
    QTest::mouseMove(view, QPoint(100, 150));  // back: Vol 1
    QTRY_COMPARE(panel->GetClickCursor().kind, PreviewPanel::ClickCursor::Folder);
    QVERIFY(panel->GetClickCursor().left);
}

void TestPreviewPanel::keysTurningPages_hideTheCursor_data()
{
    QTest::addColumn<int>("key");
    QTest::addColumn<Qt::KeyboardModifiers>("modifiers");
    // The preview mode's keys turning or scrolling the page (their
    // defaults), from 002.png, a page in the middle that fits.
    QTest::newRow("→") << int(Qt::Key_Right) << Qt::KeyboardModifiers();
    QTest::newRow("←") << int(Qt::Key_Left) << Qt::KeyboardModifiers();
    QTest::newRow("PageDown") << int(Qt::Key_PageDown) << Qt::KeyboardModifiers();
    QTest::newRow("PageUp") << int(Qt::Key_PageUp) << Qt::KeyboardModifiers();
    QTest::newRow("Space") << int(Qt::Key_Space) << Qt::KeyboardModifiers();
    QTest::newRow("Shift+Space") << int(Qt::Key_Space) << Qt::KeyboardModifiers(Qt::ShiftModifier);
    QTest::newRow("Home") << int(Qt::Key_Home) << Qt::KeyboardModifiers();
    QTest::newRow("End") << int(Qt::Key_End) << Qt::KeyboardModifiers();
    QTest::newRow("↓") << int(Qt::Key_Down) << Qt::KeyboardModifiers();
    QTest::newRow("↑") << int(Qt::Key_Up) << Qt::KeyboardModifiers();
}

void TestPreviewPanel::keysTurningPages_hideTheCursor()
{
    // docs/milestones/M30-startup-history.md, M30-21: a key turning (or
    // scrolling) the page hides the cursor over it at once, so that its
    // arrow is not taken for the keys'.
    QFETCH(int, key);
    QFETCH(Qt::KeyboardModifiers, modifiers);
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(Focus(*panel));
    QWidget* view = panel->viewport();
    QTest::mouseMove(view, QPoint(300, 150));
    QTRY_COMPARE(view->cursor().shape(), Qt::BitmapCursor);
    QTest::keyClick(panel.get(), static_cast<Qt::Key>(key), modifiers);
    QCOMPARE(view->cursor().shape(), Qt::BlankCursor);
}

void TestPreviewPanel::cursorHiddenByKeys_mouseUsed_shownAgain()
{
    // M30-21: hidden by a key turning the page, the cursor stays hidden as
    // the page turns and for an event of the mouse where it stands (some
    // come so), and is shown again once the mouse moves, is pressed or its
    // wheel turned. Another key (rotating), or the menus (the action without
    // its key), leave it shown.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(Focus(*panel));
    QWidget* view = panel->viewport();
    const QPoint at(300, 150);
    QTest::mouseMove(view, at);
    QTRY_COMPARE(view->cursor().shape(), Qt::BitmapCursor);

    QTest::keyClick(panel.get(), Qt::Key_R);  // rotated: not turned
    QCOMPARE(view->cursor().shape(), Qt::BitmapCursor);
    QTest::keyClick(panel.get(), Qt::Key_R, Qt::ShiftModifier);
    panel->GetAction(KeyAction::NextImage)->trigger();  // the menu's: 003.png
    QTRY_COMPARE(panel->GetPageIndex(), 2);
    QCOMPARE(view->cursor().shape(), Qt::BitmapCursor);

    QTest::keyClick(panel.get(), Qt::Key_PageUp);
    QCOMPARE(view->cursor().shape(), Qt::BlankCursor);
    QTRY_COMPARE(panel->GetPageIndex(), 1);
    QCOMPARE(view->cursor().shape(), Qt::BlankCursor);  // the page turned, still
    QMouseEvent standing(QEvent::MouseMove, QPointF(at), view->mapToGlobal(QPointF(at)),
                         Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view, &standing);
    QCOMPARE(view->cursor().shape(), Qt::BlankCursor);
    const QPoint moved = at + QPoint(10, 0);
    QTest::mouseMove(view, moved);
    QTRY_COMPARE(view->cursor().shape(), Qt::BitmapCursor);

    QTest::keyClick(panel.get(), Qt::Key_PageUp);  // 001.jpg
    QCOMPARE(view->cursor().shape(), Qt::BlankCursor);
    Wheel(*panel, -120, {}, QPointF(moved));  // a step on: 002.png
    QCOMPARE(view->cursor().shape(), Qt::BitmapCursor);

    QTRY_COMPARE(panel->GetPageIndex(), 1);
    QTest::keyClick(panel.get(), Qt::Key_PageDown);
    QCOMPARE(view->cursor().shape(), Qt::BlankCursor);
    QTest::mousePress(view, Qt::MiddleButton, {}, moved);
    QCOMPARE(view->cursor().shape(), Qt::BitmapCursor);
    QTest::mouseRelease(view, Qt::MiddleButton, {}, moved);
}

void TestPreviewPanel::cursorHiddenByKeys_enteredWhereItStands_staysHidden()
{
    // M30-21, code review: a widget over the page going away under the mouse
    // standing (a toast, a floating bar) sends the page a Leave and an Enter
    // where the mouse stands (Qt's synthetic ones): hidden still. Entered
    // elsewhere, the mouse moved: shown.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(Focus(*panel));
    QWidget* view = panel->viewport();
    const QPoint at(300, 150);
    QTest::mouseMove(view, at);
    QTRY_COMPARE(view->cursor().shape(), Qt::BitmapCursor);
    QTest::keyClick(panel.get(), Qt::Key_Down);
    QCOMPARE(view->cursor().shape(), Qt::BlankCursor);
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(view, &leave);
    // Named first: GCC 12 takes QEnterEvent standing(QPointF(at), ...) for a
    // declaration (M30-23).
    const QPointF standing_at(at);
    QEnterEvent standing(standing_at, standing_at, view->mapToGlobal(standing_at));
    QApplication::sendEvent(view, &standing);
    QCOMPARE(view->cursor().shape(), Qt::BlankCursor);
    QApplication::sendEvent(view, &leave);
    const QPointF elsewhere(at + QPoint(0, 20));
    QEnterEvent moved(elsewhere, elsewhere, view->mapToGlobal(elsewhere));
    QApplication::sendEvent(view, &moved);
    QCOMPARE(view->cursor().shape(), Qt::BitmapCursor);
}

void TestPreviewPanel::drag_largePage_pansItWithAHand()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    // Fits: nothing to drag (the pointer, or the clicks' cursor, M30-20).
    QVERIFY(panel->viewport()->cursor().shape() != Qt::OpenHandCursor);
    panel->SetDisplayMode(DisplayMode::OriginalSize);            // 64×48 in 32×24
    QCOMPARE(panel->GetGeometry().GetScroll(), QPointF(32, 0));  // the top right
    QCOMPARE(panel->viewport()->cursor().shape(), Qt::OpenHandCursor);
    QTest::mousePress(panel->viewport(), Qt::LeftButton, {}, QPoint(10, 10));
    QTest::mouseMove(panel->viewport(), QPoint(20, 5));
    QCOMPARE(panel->viewport()->cursor().shape(), Qt::ClosedHandCursor);
    QTest::mouseRelease(panel->viewport(), Qt::LeftButton, {}, QPoint(20, 5));
    QCOMPARE(panel->GetGeometry().GetScroll(), QPointF(22, 5));
    QCOMPARE(panel->viewport()->cursor().shape(), Qt::OpenHandCursor);
    QCOMPARE(panel->GetPageIndex(), 1);  // dragging does not turn the page
}

void TestPreviewPanel::scrollBars_largePage_overItFollowingAndDragged()
{
    // docs/milestones/M29.5-tree-jump-redo.md, 設計重點 6: drawn over the page
    // (Qt's off), there while it is larger than the view, either way; they
    // follow it as it scrolls, and dragged or pressed, it scrolls there.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    auto* down = panel->findChild<OverlayScrollBar*>(QStringLiteral("overlayVerticalScrollBar"));
    auto* across =
        panel->findChild<OverlayScrollBar*>(QStringLiteral("overlayHorizontalScrollBar"));
    QVERIFY(down != nullptr && across != nullptr);
    QCOMPARE(panel->verticalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
    QVERIFY(!down->isVisible());  // fits
    QVERIFY(!across->isVisible());
    panel->SetDisplayMode(DisplayMode::OriginalSize);  // 64×48 in 32×24, from the top right
    QVERIFY(down->isVisible());
    QVERIFY(across->isVisible());
    QCOMPARE(down->GetMaximum(), 24.0);
    QCOMPARE(down->GetPage(), 24.0);
    QCOMPARE(across->GetMaximum(), 32.0);
    QCOMPARE(across->GetValue(), 32.0);
    QTest::mousePress(panel->viewport(), Qt::LeftButton, {}, QPoint(10, 10));
    QTest::mouseMove(panel->viewport(), QPoint(20, 5));
    QTest::mouseRelease(panel->viewport(), Qt::LeftButton, {}, QPoint(20, 5));
    QCOMPARE(panel->GetGeometry().GetScroll(), QPointF(22, 5));
    QCOMPARE(down->GetValue(), 5.0);
    QCOMPARE(across->GetValue(), 22.0);
    QCOMPARE(down->GetOpacity(), 1.0);   // scrolled: drawn
    QCOMPARE(panel->GetPageIndex(), 1);  // not turned

    // Pressed at the end of its track: there. A larger view, its track
    // longer than the bar's least length.
    panel->resize(120, 90);
    QTRY_COMPARE(panel->viewport()->size(), QSize(120, 90));
    panel->SetCustomScale(400);  // 256×192
    panel->SetDisplayMode(DisplayMode::CustomScale);
    QTRY_COMPARE(down->height(), 90);
    const QPointF max = panel->GetGeometry().GetMaxScroll();
    QCOMPARE(down->GetMaximum(), max.y());
    const QRect track = down->GetTrackRect();
    QVERIFY(down->GetKnobRect().height() < track.height());
    QTest::mousePress(down, Qt::LeftButton, {}, QPoint(track.center().x(), track.bottom()));
    QTest::mouseRelease(down, Qt::LeftButton, {}, QPoint(track.center().x(), track.bottom()));
    QCOMPARE(panel->GetGeometry().GetScroll().y(), max.y());
    QCOMPARE(down->GetValue(), max.y());
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::drag_panelMovesMeanwhile_pageFollowsOnlyTheMouse()
{
    // Control bars float over the page while it is dragged (the mouse went
    // near them): the panel is laid out lower, and the page keeps its place;
    // it moves only as the mouse does.
    QVERIFY(NavigateAndWait());
    QWidget window;
    window.resize(32, 48);
    auto* panel = new PreviewPanel(*navigator_, *loader_, *scheduler_, &window);
    panel->setGeometry(0, 0, 32, 24);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    panel->SetDisplayMode(DisplayMode::OriginalSize);  // 64×48 in 32×24, from the top right
    QTest::mousePress(panel->viewport(), Qt::LeftButton, {}, QPoint(5, 5));
    QTest::mouseMove(panel->viewport(), QPoint(20, 5));
    QCOMPARE(panel->GetGeometry().GetScroll(), QPointF(17, 0));

    panel->KeepPagePlace(true);
    panel->setGeometry(0, 10, 32, 14);
    QTest::mouseMove(panel->viewport(), QPoint(20, -5));  // where it was
    QCOMPARE(panel->GetGeometry().GetScroll(), QPointF(17, 0));
    QTest::mouseMove(panel->viewport(), QPoint(20, -8));  // 3 up: the page goes down in it
    QCOMPARE(panel->GetGeometry().GetScroll(), QPointF(17, 3));
    QTest::mouseRelease(panel->viewport(), Qt::LeftButton, {}, QPoint(20, -8));
}

void TestPreviewPanel::drag_releaseLost_movingTheMouseDoesNotDrag()
{
    // The button was let go elsewhere (a dialog came up while it was held):
    // moving the mouse over the page afterwards does not drag it, nor does a
    // release turn the page.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    panel->SetDisplayMode(DisplayMode::OriginalSize);  // 64×48 in 32×24
    const QPointF scroll = panel->GetGeometry().GetScroll();
    QWidget* viewport = panel->viewport();
    viewport->setMouseTracking(true);  // as in the main window, for the control bars
    const auto send = [viewport](QEvent::Type type, QPointF at, Qt::MouseButton button,
                                 Qt::MouseButtons buttons) {
        QMouseEvent event(type, at, viewport->mapToGlobal(at), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(viewport, &event);
    };
    send(QEvent::MouseButtonPress, QPointF(5, 5), Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, QPointF(25, 15), Qt::NoButton, Qt::NoButton);  // not pressed
    QCOMPARE(panel->GetGeometry().GetScroll(), scroll);
    QCOMPARE(viewport->cursor().shape(), Qt::OpenHandCursor);
    send(QEvent::MouseButtonRelease, QPointF(25, 15), Qt::LeftButton, Qt::NoButton);
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::scrollKeys_tallPage_scrollALittle()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 24));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    panel->SetDisplayMode(DisplayMode::FitWidth);  // 64×48 in 64×24
    QVERIFY(Focus(*panel));
    QTest::keyClick(panel.get(), Qt::Key_Down);
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 20.0);
    QTest::keyClick(panel.get(), Qt::Key_Down);
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 24.0);  // the bottom
    QTest::keyClick(panel.get(), Qt::Key_Up);
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 4.0);
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::space_tallPage_scrollsThenTurns()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 24));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    panel->SetDisplayMode(DisplayMode::FitWidth);
    QVERIFY(Focus(*panel));
    QTest::keyClick(panel.get(), Qt::Key_Space);
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 24 * 0.9);  // a screen, but a tenth
    QTest::keyClick(panel.get(), Qt::Key_Space);
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 24.0);
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    QTest::keyClick(panel.get(), Qt::Key_Space);  // at the bottom: the next page
    QCOMPARE(panel->GetPageIndex(), 1);
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 0.0);             // from its top
    QTest::keyClick(panel.get(), Qt::Key_Space, Qt::ShiftModifier);  // at the top: back
    QCOMPARE(panel->GetPageIndex(), 0);
}

void TestPreviewPanel::space_widePage_goesInTheReadingDirection()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 48));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    panel->SetDisplayMode(DisplayMode::FitHeight);               // 64×48 in 32×48
    QCOMPARE(panel->GetGeometry().GetScroll(), QPointF(32, 0));  // right to left: the right
    QVERIFY(Focus(*panel));
    QTest::keyClick(panel.get(), Qt::Key_Space);
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 32 - 32 * 0.9);  // leftwards
    QTest::keyClick(panel.get(), Qt::Key_Space);
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 0.0);
    QTest::keyClick(panel.get(), Qt::Key_Space);
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::rotate_keys_turnThePageUntilItIsTurned()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 64));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(Focus(*panel));
    QTest::keyClick(panel.get(), Qt::Key_R);
    QCOMPARE(panel->GetGeometry().GetRotation(), 1);
    QCOMPARE(panel->GetGeometry().GetScaledSize(), QSize(48, 64));  // fits turned
    QTest::keyClick(panel.get(), Qt::Key_R, Qt::ShiftModifier);
    QTest::keyClick(panel.get(), Qt::Key_R, Qt::ShiftModifier);
    QCOMPARE(panel->GetGeometry().GetRotation(), 3);
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetGeometry().GetRotation(), 0);  // the next page is not turned
}

void TestPreviewPanel::paint_turnedPage_drawsItTurnedClockwise()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(48, 64));  // the page fits at 100% once turned
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    panel->Rotate(1);
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    const QImage turned = panel->GetPage().image->image.transformed(QTransform().rotate(90));
    const QString difference = PixelDifference(Pixels(*panel->viewport()), turned);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::flip_keys_mirrorThePageAsSeenAndBack()
{
    // M27 (設計重點 6): H mirrors the page left to right, V up and down, as
    // seen; again, back as it was. Their actions are checked while it is
    // so. A page of four colours at 100%.
    QVERIFY(NavigateToFlipFolder());
    const auto panel = MakePanel(QSize(64, 64));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, PathIn(kFlip, QStringLiteral("01.png"))));
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    QAction* horizontal = panel->GetAction(KeyAction::FlipHorizontally);
    QAction* vertical = panel->GetAction(KeyAction::FlipVertically);
    QCOMPARE(horizontal->text(), QStringLiteral("Flip &Horizontally"));
    QCOMPARE(vertical->text(), QStringLiteral("Flip &Vertically"));
    QVERIFY(horizontal->isCheckable());
    QVERIFY(vertical->isCheckable());
    QVERIFY(!horizontal->isChecked());
    QVERIFY(!vertical->isChecked());
    const QImage page = panel->GetPage().image->image.convertToFormat(QImage::Format_RGB32);
    QVERIFY(Focus(*panel));
    const auto check = [&panel, horizontal, vertical, &page](Qt::Orientations flipped) {
        QCOMPARE(horizontal->isChecked(), flipped.testFlag(Qt::Horizontal));
        QCOMPARE(vertical->isChecked(), flipped.testFlag(Qt::Vertical));
        const QString difference =
            PixelDifference(Pixels(*panel->viewport()), page.flipped(flipped));
        QVERIFY2(difference.isEmpty(), qPrintable(difference));
    };
    QTest::keyClick(panel.get(), Qt::Key_H);
    check(Qt::Horizontal);
    QTest::keyClick(panel.get(), Qt::Key_V);
    check(Qt::Horizontal | Qt::Vertical);
    QTest::keyClick(panel.get(), Qt::Key_H);
    check(Qt::Vertical);
    QTest::keyClick(panel.get(), Qt::Key_V);
    check({});
}

void TestPreviewPanel::flip_turnedPage_mirroredAsSeenAndTurnsWithIt()
{
    // Turned, then mirrored left to right as seen (設計重點 6.2); turned
    // again, the page turns as it is seen, mirror and all: mirrored up and
    // down as seen then, V checked instead of H.
    QVERIFY(NavigateToFlipFolder());
    const auto panel = MakePanel(QSize(64, 64));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, PathIn(kFlip, QStringLiteral("01.png"))));
    const QImage page = panel->GetPage().image->image.convertToFormat(QImage::Format_RGB32);
    QAction* horizontal = panel->GetAction(KeyAction::FlipHorizontally);
    QAction* vertical = panel->GetAction(KeyAction::FlipVertically);
    panel->Rotate(1);
    horizontal->trigger();
    QVERIFY(horizontal->isChecked());
    const QImage seen = page.transformed(QTransform().rotate(90)).flipped(Qt::Horizontal);
    QString difference = PixelDifference(Pixels(*panel->viewport()), seen);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
    panel->Rotate(1);
    QVERIFY(!horizontal->isChecked());
    QVERIFY(vertical->isChecked());
    difference =
        PixelDifference(Pixels(*panel->viewport()), seen.transformed(QTransform().rotate(90)));
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
    // V now mirrors it up and down as seen: back to the page turned a half.
    vertical->trigger();
    QVERIFY(!vertical->isChecked());
    difference =
        PixelDifference(Pixels(*panel->viewport()), page.transformed(QTransform().rotate(180)));
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::flip_doublePage_theTwoPagesTogether()
{
    // Two pages are mirrored together (設計重點 6.2): left to right, they
    // swap sides. Right to left, page 2 is on the right of page 3.
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(4, QSize(32, 48))));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetSpreadPages(), (QList<int>{1, 2}), kTimeoutMs);
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QTRY_VERIFY(!panel->IsLoading());
    const auto colour_at = [&panel](int x) {
        return Pixels(*panel->viewport()).pixelColor(x, 24);
    };
    QVERIFY(IsAbout(colour_at(48), DoublePageColour(1)));
    QVERIFY(IsAbout(colour_at(16), DoublePageColour(2)));
    panel->Flip(Qt::Horizontal);
    QVERIFY(IsAbout(colour_at(16), DoublePageColour(1)));
    QVERIFY(IsAbout(colour_at(48), DoublePageColour(2)));
    QCOMPARE(panel->GetGeometry().GetSlotRect(0), QRectF(0, 0, 32, 48));
    panel->Flip(Qt::Vertical);
    QVERIFY(IsAbout(colour_at(16), DoublePageColour(1)));
    QVERIFY(IsAbout(colour_at(48), DoublePageColour(2)));
}

void TestPreviewPanel::flip_nextPage_notMirrored()
{
    // As turned (設計重點 6.2): only the page shown; the next one as it is,
    // the actions not checked.
    QVERIFY(NavigateToFlipFolder());
    const auto panel = MakePanel(QSize(64, 64));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, PathIn(kFlip, QStringLiteral("01.png"))));
    panel->Flip(Qt::Horizontal);
    panel->Flip(Qt::Vertical);
    QVERIFY(panel->GetAction(KeyAction::FlipHorizontally)->isChecked());
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->NextPage(); }));
    QVERIFY(!panel->GetAction(KeyAction::FlipHorizontally)->isChecked());
    QVERIFY(!panel->GetAction(KeyAction::FlipVertically)->isChecked());
    const QImage page = panel->GetPage().image->image.convertToFormat(QImage::Format_RGB32);
    const QString difference = PixelDifference(Pixels(*panel->viewport()), page);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::zoom_turningThePage_endsIt()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    panel->ZoomIn();
    QVERIFY(panel->GetGeometry().IsZoomedManually());
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();
    QVERIFY(shown.wait(kTimeoutMs));
    QVERIFY(!panel->GetGeometry().IsZoomedManually());
    QCOMPARE(panel->GetGeometry().GetScale(), 0.5);
}

void TestPreviewPanel::wheel_fittingPage_turnsAPagePerStep()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    WheelAt(*panel, -120, 1000);  // down: the next page
    QCOMPARE(panel->GetPageIndex(), 1);
    // Half a step, from a touchpad, after a pause: another swipe, a
    // touchpad's, which turns no page (docs/milestones/
    // M29.5-tree-jump-redo.md, M29.5-05; it turned one from M23).
    WheelAt(*panel, -60, 2000);
    QCOMPARE(panel->GetPageIndex(), 1);
    WheelAt(*panel, -60, 2010);
    QCOMPARE(panel->GetPageIndex(), 1);
    WheelAt(*panel, 120, 3000);  // up: the page before
    QCOMPARE(panel->GetPageIndex(), 0);
    WheelAt(*panel, -360, 4000);  // three steps at once: one page, the rest go with it
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::wheel_tallPage_scrollsThenTurns()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 24));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    panel->SetDisplayMode(DisplayMode::FitWidth);  // 64×48 in 64×24
    Wheel(*panel, -120);
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 20.0);
    Wheel(*panel, -120);
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 24.0);  // the bottom
    QCOMPARE(panel->GetPageIndex(), 0);
    Wheel(*panel, -120);
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::wheel_widePage_scrollsInTheReadingDirection()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 48));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    panel->SetDisplayMode(DisplayMode::FitHeight);  // 64×48 in 32×48, from the right
    Wheel(*panel, -120);
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 32.0 - 20.0);  // leftwards
    Wheel(*panel, -120);
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 0.0);
    Wheel(*panel, -120);
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::wheel_zoomSetting_zoomsAndCtrlWheelTurns()
{
    // mouse.preview_wheel set to zoom: the wheel and Ctrl+wheel swap.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 48));  // fits at 100%
    QVERIFY(panel);
    panel->SetWheelZooms(true);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    Wheel(*panel, -120, Qt::ControlModifier);  // the page fits: the next one
    QCOMPARE(panel->GetPageIndex(), 1);
    QVERIFY(shown.wait(kTimeoutMs));
    Wheel(*panel, 120);
    QCOMPARE(panel->GetGeometry().GetScale(), 1.25);
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::wheel_touchpadSwipe_turnsNoPage()
{
    // docs/milestones/M29.5-tree-jump-redo.md, M29.5-05 (changing M23): a
    // swipe of a touchpad, many small steps, turns no page, down or up; the
    // steps of the wheel still do (wheel_fittingPage_turnsAPagePerStep).
    QVERIFY(NavigateToLongFolder());
    const auto panel = MakePanel(QSize(320, 240));  // the pages fit
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kLong, QStringLiteral("01.png"))));
    quint64 time = Swipe(*panel, -30, 20, 1000);
    QCOMPARE(panel->GetPageIndex(), 0);
    time = Swipe(*panel, -30, 20, time + 300);
    QCOMPARE(panel->GetPageIndex(), 0);
    time = Swipe(*panel, 30, 20, time + 300);  // up
    QCOMPARE(panel->GetPageIndex(), 0);
    WheelAt(*panel, -120, time + 300);  // the wheel
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::wheel_stepsOfTheWheelInARow_turnAPageEach()
{
    // The wheel turned quickly: a page for each of its steps, whole at once,
    // without a pause between them (M7).
    QVERIFY(NavigateToLongFolder());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kLong, QStringLiteral("01.png"))));
    for (int i = 0; i < 3; ++i) {
        WheelAt(*panel, -120, 1000 + 20 * i);
    }
    QCOMPARE(panel->GetPageIndex(), 3);
}

void TestPreviewPanel::wheel_touchpadSwipeOverATallPage_scrollsToItsEndOnly()
{
    // A page taller than the view: a touchpad's swipe scrolls it to its end
    // and stops there; the next swipe turns no page either (M29.5-05,
    // changing M26-03). 64×48 as wide as the view, 64×24: 24 to scroll, 20
    // a step.
    QVERIFY(NavigateToLongFolder());
    const auto panel = MakePanel(QSize(64, 24));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kLong, QStringLiteral("01.png"))));
    panel->SetDisplayMode(DisplayMode::FitWidth);
    quint64 time = Swipe(*panel, -40, 9, 1000);  // three steps: to its end, and on
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 24.0);
    QCOMPARE(panel->GetPageIndex(), 0);
    time = Swipe(*panel, -40, 3, time + 100);  // after a pause
    QCOMPARE(panel->GetPageIndex(), 0);
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 24.0);
    Swipe(*panel, 40, 3, time + 100);  // up a step
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 4.0);
    QCOMPARE(panel->GetPageIndex(), 0);
}

void TestPreviewPanel::wheel_touchpadOverATallPage_scrollsAsMuchAsSwiped()
{
    // R3-U55 (M31.5): a touchpad scrolled a page larger than the view down
    // a tenth of the view at a time, once its small steps made one: in
    // jumps, as it scrolled across by as much as swiped (M29.5-04). Down by
    // as much as swiped too. 64×24: 24 to scroll, 20 a step.
    QVERIFY(NavigateToLongFolder());
    const auto panel = MakePanel(QSize(64, 24));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kLong, QStringLiteral("01.png"))));
    panel->SetDisplayMode(DisplayMode::FitWidth);
    WheelAt(*panel, -30, 1000);  // a quarter of a step
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 5.0);
    WheelAt(*panel, -30, 1010);
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 10.0);
    WheelAt(*panel, 18, 1020);  // back a little
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 7.0);
    QCOMPARE(panel->GetPageIndex(), 0);
}

void TestPreviewPanel::wheel_touchpadSwipeAlongAWidePage_scrollsToItsEdgeOnly()
{
    // A page only wider than the view scrolls along in the reading direction
    // (M7); a touchpad's swipe stops at its edge, and the next turns no page
    // either (M29.5-05). Left to right: from the left; 32 to scroll, 20 a
    // step.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 48));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    panel->SetDisplayMode(DisplayMode::FitHeight);  // 64×48 in 32×48
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    const quint64 time = Swipe(*panel, -40, 12, 1000);     // four steps down
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 32.0);  // the right edge
    QCOMPARE(panel->GetPageIndex(), 1);
    Swipe(*panel, -40, 3, time - 10 + 100);  // the next swipe
    QCOMPARE(panel->GetPageIndex(), 1);
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 32.0);
}

void TestPreviewPanel::wheel_stepOfTheWheelATenthOfASecondAfterASwipe_turns()
{
    // A pause of a tenth of a second ends a swipe (M26-02): a step of the
    // wheel then is the wheel's and turns; sooner, it is taken for the
    // swipe's (a touchpad gives whole steps now and then) and turns none
    // (M29.5-05).
    QVERIFY(NavigateToLongFolder());
    const auto panel = MakePanel(QSize(320, 240));  // the pages fit
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kLong, QStringLiteral("01.png"))));
    const quint64 time = Swipe(*panel, -30, 20, 1000);  // Swipe(): 10 ms after its last
    WheelAt(*panel, -120, time - 10 + 90);              // less: the same swipe
    QCOMPARE(panel->GetPageIndex(), 0);
    WheelAt(*panel, -120, time - 10 + 90 + 100);  // a tenth after it
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::wheel_touchpadLiftedTheOtherWay_turnsNothing()
{
    // M26-02: as the finger is lifted, a touchpad gives an event the other
    // way (here more than a step), and then the inertia of the swipe: none
    // of them turns a page (M29.5-05).
    QVERIFY(NavigateToLongFolder());
    const auto panel = MakePanel(QSize(320, 240));  // the pages fit
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kLong, QStringLiteral("02.png"))));
    quint64 time = Swipe(*panel, -30, 5, 1000);  // down
    QCOMPARE(panel->GetPageIndex(), 1);
    WheelAt(*panel, 130, time);  // lifted: more than a step up
    QCOMPARE(panel->GetPageIndex(), 1);
    Swipe(*panel, -30, 20, time + 16);  // the inertia
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::wheel_touchpadWholeStepsInASwipe_areNotTheWheels()
{
    // M26-02: now and then a touchpad gives an amount of whole steps of the
    // wheel. Only a swipe of whole steps alone is the wheel's, a page a step
    // (wheel_stepsOfTheWheelInARow_turnAPageEach); in a touchpad's swipe
    // they turn none (M29.5-05).
    QVERIFY(NavigateToLongFolder());
    const auto panel = MakePanel(QSize(320, 240));  // the pages fit
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kLong, QStringLiteral("01.png"))));
    const quint64 time = Swipe(*panel, -30, 5, 1000);
    QCOMPARE(panel->GetPageIndex(), 0);
    WheelAt(*panel, -240, time);  // two steps at once
    QCOMPARE(panel->GetPageIndex(), 0);
    Swipe(*panel, -30, 10, time + 16);
    QCOMPARE(panel->GetPageIndex(), 0);
}

void TestPreviewPanel::wheel_touchpadSwipesRecorded_turnNoPage()
{
    // M26-02: four swipes of a precision touchpad on Windows, as recorded
    // (the owner): for each, its events up to the next swipe, with its
    // inertia, {milliseconds from the first, the amount}. Swiped sideways,
    // quicker and with a longer inertia than down and up, here as down:
    // since across does nothing (M26-08), down and up have the rule. The
    // first two have an event the other way as the finger is lifted (98,
    // 89), the first one of whole steps (-240); the last two each start
    // less than 0.25 s after the inertia of the one before ends. Before
    // M26-02, they turned 3, 2, 0 and 0 pages; from M26-02 a page each; a
    // touchpad's swipe turns none now (M29.5-05).
    static const QList<QList<std::pair<int, int>>> kSwipes{
        {{0, -418},   {15, -117},  {15, -148},  {31, -141},  {31, -132},  {31, -73},   {47, 98},
         {78, -186},  {94, -186},  {109, -240}, {125, -183}, {140, -187}, {156, -159}, {172, -185},
         {187, -148}, {203, -150}, {219, -163}, {234, -128}, {250, -143}, {265, -122}, {281, -110},
         {297, -99},  {312, -84},  {328, -75},  {344, -73},  {359, -61},  {375, -53},  {390, -42},
         {406, -35},  {422, -25},  {437, -24},  {453, -20},  {469, -15},  {484, -9},   {500, -7},
         {515, -4},   {531, -2},   {547, -2}},
        {{797, -410},  {797, -154},  {812, -174},  {812, -128},  {828, -75},   {828, 89},
         {859, -195},  {875, -178},  {890, -172},  {906, -258},  {922, -172},  {937, -192},
         {953, -207},  {969, -113},  {984, -214},  {1000, -163}, {1015, -117}, {1031, -143},
         {1047, -161}, {1062, -123}, {1078, -113}, {1094, -123}, {1109, -69},  {1125, -84},
         {1140, -88},  {1156, -59},  {1172, -62},  {1187, -44},  {1203, -40},  {1219, -28},
         {1234, -34},  {1250, -22},  {1265, -15},  {1281, -13},  {1297, -13},  {1312, -5},
         {1328, -4},   {1344, -2},   {1359, -3}},
        {{1578, -339}, {1578, -146}, {1594, -152}, {1594, -167}, {1609, -84},  {1609, -79},
         {1640, -133}, {1656, -255}, {1672, -236}, {1687, -230}, {1703, -308}, {1719, -214},
         {1734, -208}, {1750, -200}, {1765, -207}, {1781, -203}, {1797, -192}, {1812, -176},
         {1828, -157}, {1844, -174}, {1859, -148}, {1875, -159}, {1890, -145}, {1906, -146},
         {1922, -158}, {1937, -84},  {1953, -113}, {1969, -99},  {1984, -90},  {2000, -78},
         {2015, -61},  {2031, -55},  {2047, -51},  {2062, -46},  {2078, -36},  {2094, -28},
         {2109, -29},  {2125, -18},  {2140, -13},  {2156, -13},  {2172, -7},   {2187, -4},
         {2203, -2},   {2219, -3}},
        {{2375, -332}, {2375, -148}, {2375, -146}, {2390, -110}, {2390, -119}, {2406, -57},
         {2406, -62},  {2437, -108}, {2453, -146}, {2469, -178}, {2484, -135}, {2500, -136},
         {2515, -130}, {2531, -131}, {2547, -110}, {2562, -86},  {2578, -90},  {2594, -80},
         {2609, -61},  {2625, -69},  {2640, -48},  {2656, -49},  {2672, -35},  {2687, -31},
         {2703, -26},  {2719, -20},  {2734, -16},  {2750, -11},  {2765, -8},   {2781, -5},
         {2797, -2},   {2812, -2}},
    };
    QVERIFY(NavigateToLongFolder());
    const auto panel = MakePanel(QSize(320, 240));  // the pages fit
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kLong, QStringLiteral("01.png"))));
    for (const QList<std::pair<int, int>>& swipe : kSwipes) {
        for (const auto& [ms, amount] : swipe) {
            WheelAt(*panel, amount, 1000 + ms);
        }
        QCOMPARE(panel->GetPageIndex(), 0);
    }
}

void TestPreviewPanel::wheel_reversedAfterPartOfAStep_zoomsBackAtOnce()
{
    // Part of a step one way, then a step the other: that way at once (M23:
    // the part was taken off the step, which then did nothing). Zooming
    // (Ctrl), as a touchpad's small steps turn no page (M29.5-05).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 48));  // fits at 100%
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    WheelAt(*panel, -100, 1000, Qt::ControlModifier);  // part of a step out
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    WheelAt(*panel, 120, 1050, Qt::ControlModifier);  // a step in
    QVERIFY(panel->GetGeometry().GetScale() > 1.0);
}

void TestPreviewPanel::wheel_pauseAfterPartOfAStep_startsAgain()
{
    // What was left of a step goes after a pause (M23: the next swipe went
    // on sooner). Zooming (Ctrl), as a touchpad's small steps turn no page
    // (M29.5-05).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 48));  // fits at 100%
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    WheelAt(*panel, -100, 1000, Qt::ControlModifier);
    WheelAt(*panel, -20, 1500, Qt::ControlModifier);
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    WheelAt(*panel, -100, 1510, Qt::ControlModifier);
    QVERIFY(panel->GetGeometry().GetScale() < 1.0);
}

void TestPreviewPanel::wheel_zoomAfterPartOfATurn_eachAddsUpItsOwn()
{
    // Zooming (Ctrl) and turning add up their own steps: what was left of
    // one is not taken for the other (M23: one sum for both).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 48));  // fits at 100%
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    WheelAt(*panel, -60, 1000, Qt::ControlModifier);  // half a step out
    WheelAt(*panel, -60, 1010);                       // half a step down
    QCOMPARE(panel->GetPageIndex(), 0);
    WheelAt(*panel, -60, 1020, Qt::ControlModifier);
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    WheelAt(*panel, -60, 1030, Qt::ControlModifier);  // with the one before, a step
    QVERIFY(panel->GetGeometry().GetScale() < 1.0);
    QCOMPARE(panel->GetPageIndex(), 0);
}

void TestPreviewPanel::wheel_across_scrollsAWidePageSidewaysOnly()
{
    // docs/milestones/M29.5-tree-jump-redo.md, M29.5-04 (changing M26-08):
    // the wheel tilted, a touchpad swiped sideways or the wheel with Shift
    // scroll a page wider than the view sideways, as the reading mode does,
    // a tenth of the view (here the least, 20) a step, to its edge; they
    // never turn the page. With Ctrl, nothing across, nor zoomed by it.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 48));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    panel->SetDisplayMode(DisplayMode::FitHeight);  // 64×48 in 32×48, from the left
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    const double scale = panel->GetGeometry().GetScale();
    WheelBy(*panel, QPoint(-120, 0), 1000);  // right
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 20.0);
    WheelBy(*panel, QPoint(-120, 0), 2000);
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 32.0);  // its edge
    WheelBy(*panel, QPoint(-120, 0), 3000);
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 32.0);
    QCOMPARE(panel->GetPageIndex(), 1);
    WheelBy(*panel, QPoint(120, 0), 4000);  // left
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 12.0);
    // A touchpad, by its amount: a step's worth.
    SwipeBy(*panel, QPoint(30, 0), 4, 5000);
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 0.0);
    QCOMPARE(panel->GetPageIndex(), 1);
    // The wheel with Shift: across.
    WheelBy(*panel, QPoint(0, -120), 6000, Qt::ShiftModifier);
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 20.0);
    WheelBy(*panel, QPoint(-120, 0), 7000, Qt::ControlModifier);
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 20.0);
    QCOMPARE(panel->GetGeometry().GetScale(), scale);
    QCOMPARE(panel->GetPageIndex(), 1);
    // Down and across at once: both, along in the reading direction and
    // across.
    WheelBy(*panel, QPoint(120, -120), 8000);
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 20.0);  // left 20, along 20
}

void TestPreviewPanel::wheel_acrossOnAPageAsWideAsTheView_nothingAndShiftAsWithout()
{
    // A page as wide as the view: across nothing, as in 1.0; the wheel with
    // Shift as without it.
    QVERIFY(NavigateToLongFolder());
    const auto panel = MakePanel(QSize(320, 240));  // the pages fit
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kLong, QStringLiteral("01.png"))));
    WheelBy(*panel, QPoint(-120, 0), 1000);
    SwipeBy(*panel, QPoint(-30, 0), 20, 2000);
    QCOMPARE(panel->GetPageIndex(), 0);
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 0.0);
    WheelBy(*panel, QPoint(0, -120), 3000, Qt::ShiftModifier);
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::wheel_touchpadAcrossAPageOnlyWider_itsDriftDownDoesNotScroll()
{
    // Code review (M29.5-04): a page only wider than the view, swiped across
    // on a touchpad drifting down a little: across only; the drift down,
    // which goes along the page as across, does not scroll it too. 64×48 in
    // 16×48: 48 to scroll, 20 a step.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(16, 48));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    panel->SetDisplayMode(DisplayMode::FitHeight);  // from the left
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 0.0);
    SwipeBy(*panel, QPoint(-30, -20), 8, 1000);  // across 240 (two steps), down 160
    QCOMPARE(panel->GetGeometry().GetScroll().x(), 40.0);
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::wheel_swipedDownAndALittleAcross_scrollsDownOnly()
{
    // Of an event both ways, down and up count (as 1.0, M26-08). A touchpad
    // swiped down over a tall page, a little to the right too (across, in
    // all more than a step), scrolls down only.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 24));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    panel->SetDisplayMode(DisplayMode::FitWidth);  // 64×48 in 64×24
    SwipeBy(*panel, QPoint(-20, -30), 8, 1000);    // down 240 (two steps), across 160
    QCOMPARE(panel->GetPageIndex(), 0);
    QCOMPARE(panel->GetGeometry().GetScroll().y(), 24.0);  // the bottom
}

void TestPreviewPanel::click_halves_theNextPageAsTheReadingGoes_data()
{
    QTest::addColumn<bool>("right_to_left");
    QTest::newRow("right to left") << true;
    QTest::newRow("left to right") << false;
}

void TestPreviewPanel::click_halves_theNextPageAsTheReadingGoes()
{
    // By default (M26-05, the owner): right to left, the left half is the
    // next page and the right half the one before; left to right, the other
    // way around. The right half whatever the direction before (M7-02).
    QFETCH(bool, right_to_left);
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QCOMPARE(panel->GetClickLayout(), ClickLayout::ByReadingDirection);
    panel->SetReadingDirection(right_to_left ? ReadingDirection::RightToLeft
                                             : ReadingDirection::LeftToRight);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    const QPoint next(right_to_left ? 100 : 220, 120);
    const QPoint before(right_to_left ? 220 : 100, 120);
    QTest::mouseClick(panel->viewport(), Qt::LeftButton, {}, next);
    QCOMPARE(panel->GetPageIndex(), 2);
    QTest::mouseClick(panel->viewport(), Qt::LeftButton, {}, before);
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::click_eachLayout_turnsAsItSays_data()
{
    QTest::addColumn<ClickLayout>("layout");
    QTest::addColumn<ReadingDirection>("direction");
    // The page after a click on the left half of the view, and after one on
    // the right half, each from 002.png (1).
    QTest::addColumn<int>("left");
    QTest::addColumn<int>("right");
    QTest::newRow("by the direction, right to left")
        << ClickLayout::ByReadingDirection << ReadingDirection::RightToLeft << 2 << 0;
    QTest::newRow("by the direction, left to right")
        << ClickLayout::ByReadingDirection << ReadingDirection::LeftToRight << 0 << 2;
    QTest::newRow("anywhere next")
        << ClickLayout::AnywhereNext << ReadingDirection::RightToLeft << 2 << 2;
    QTest::newRow("none") << ClickLayout::None << ReadingDirection::RightToLeft << 1 << 1;
}

void TestPreviewPanel::click_eachLayout_turnsAsItSays()
{
    // The layouts of clicking (M26, docs/milestones/
    // M26-shortcuts-and-mouse.md, 設計重點 4.1; M26-05).
    QFETCH(ClickLayout, layout);
    QFETCH(ReadingDirection, direction);
    QFETCH(int, left);
    QFETCH(int, right);
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetReadingDirection(direction);
    panel->SetClickLayout(layout);
    QCOMPARE(panel->GetClickLayout(), layout);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    const QList<std::pair<int, int>> clicks{{100, left}, {220, right}};
    for (const auto& click : clicks) {
        if (panel->GetPageIndex() != 1) {
            QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
        }
        const QPoint at(click.first, 120);
        const auto press = [&panel, at] {
            QTest::mouseClick(panel->viewport(), Qt::LeftButton, {}, at);
        };
        if (click.second == 1) {
            press();  // no page to wait for
        } else {
            QVERIFY(TurnAndWait(*panel, press));
        }
        QCOMPARE(panel->GetPageIndex(), click.second);
    }
}

void TestPreviewPanel::click_twoPagesOfDifferentWidths_theSpineIsTheBorder_data()
{
    QTest::addColumn<ReadingDirection>("direction");
    // The page after a click just right of the spine, and after one just
    // left of it, each from [2 3]: [1] before it, [4 5] after it. The
    // halves by the reading direction (M26-05).
    QTest::addColumn<int>("right");
    QTest::addColumn<int>("left");
    // 2, wide, on the right: the spine left of the middle of the view.
    QTest::newRow("right to left") << ReadingDirection::RightToLeft << 0 << 3;
    // 3, narrow, on the right: the spine right of the middle.
    QTest::newRow("left to right") << ReadingDirection::LeftToRight << 3 << 0;
}

void TestPreviewPanel::click_twoPagesOfDifferentWidths_theSpineIsTheBorder()
{
    // M26 (docs/milestones/M26-shortcuts-and-mouse.md, 設計重點 4.2): the
    // halves meet at the spine, not in the middle of the view: a click on
    // the right page beside the spine turned to the page before. [1] [2 3]
    // [4 5], 2 twice as wide as 3: in 400×300, 225 and 112 wide, the spine
    // more than 50 pixels from the middle.
    QFETCH(ReadingDirection, direction);
    QFETCH(int, right);
    QFETCH(int, left);
    QVERIFY(NavigateToDoubleFolder(
        {QSize(30, 40), QSize(30, 40), QSize(15, 40), QSize(30, 40), QSize(30, 40)}));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetReadingDirection(direction);
    panel->SetDoublePage(true);
    const QList<std::pair<int, int>> clicks{{10, right}, {-10, left}};
    for (const auto& click : clicks) {
        QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
        const PageGeometry& geometry = panel->GetGeometry();
        QCOMPARE(geometry.GetSlotCount(), 2);
        // The page on the left: 3 from right to left, 2 from left to right.
        const int on_the_left = direction == ReadingDirection::RightToLeft ? 1 : 0;
        const QRectF left_page = geometry.GetSlotRect(on_the_left);
        const QRectF right_page = geometry.GetSlotRect(1 - on_the_left);
        QCOMPARE(left_page.right(), right_page.left());
        const double spine = left_page.right();
        QVERIFY2(std::abs(spine - 200) > 50, qPrintable(QString::number(spine)));
        const QPoint at(qRound(spine) + click.first, 150);
        QVERIFY(TurnAndWait(*panel, [&panel, at] {
            QTest::mouseClick(panel->viewport(), Qt::LeftButton, {}, at);
        }));
        QCOMPARE(panel->GetPageIndex(), click.second);
    }
}

void TestPreviewPanel::doublePage_coverAlone_besideABlankPageDrawnAsAPage()
{
    // docs/milestones/M30-startup-history.md, M30-16: the cover alone (by its
    // rule only) beside a blank page before it, on the side the reading goes
    // towards: on the left from right to left; the blank page drawn a shade
    // of the background (ColorsOfPages()).
    QVERIFY(NavigateToDoubleFolder({QSize(30, 40), QSize(30, 40), QSize(30, 40)}));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::RightToLeft);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));
    const PageGeometry& geometry = panel->GetGeometry();
    QCOMPARE(geometry.GetSlotCount(), 2);
    QVERIFY(geometry.IsSlotBlank(0));
    const QRectF blank = geometry.GetSlotRect(0);
    const QRectF cover = geometry.GetSlotRect(1);
    QCOMPARE(cover.right(), blank.left());  // the blank page on the right
    const QImage image = panel->viewport()->grab().toImage();
    // The slots' places in the viewport (as the spine's in the test above).
    const QPoint inside = blank.center().toPoint();
    QCOMPARE(image.pixelColor(inside), panel->GetPageColors().blank);
    QVERIFY(panel->GetPageColors().blank != panel->GetPageColors().background);
}

void TestPreviewPanel::doublePage_clickOnTheCover_turnsOn()
{
    // M30-16: a click anywhere on the cover turns on; on its blank page,
    // back. Alone in the middle of the view, a click on its right half
    // turned back, from the first page to the folder before.
    QVERIFY(NavigateToDoubleFolder({QSize(30, 40), QSize(30, 40), QSize(30, 40)}));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::RightToLeft);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));
    // The cover's place, whichever slot it has.
    const PageGeometry& geometry = panel->GetGeometry();
    QRectF cover;
    for (int slot = 0; slot < geometry.GetSlotCount(); ++slot) {
        if (!geometry.IsSlotBlank(slot)) {
            cover = geometry.GetSlotRect(slot);
        }
    }
    QVERIFY(!cover.isEmpty());
    const QPoint near_the_spine =
        QPointF(cover.left() + cover.width() * 0.9, cover.center().y()).toPoint();
    QVERIFY(TurnAndWait(*panel, [&panel, near_the_spine] {
        QTest::mouseClick(panel->viewport(), Qt::LeftButton, {}, near_the_spine);
    }));
    QCOMPARE(panel->GetPageIndex(), 1);  // [2 3]
}

void TestPreviewPanel::doublePage_shiftOnTheCover_takesItsBlankPageAwayAndBack()
{
    // M30-16: Shift+D on the cover takes its blank page away (the cover alone
    // in the middle) and puts it back, with a notice, while the book is read.
    QVERIFY(NavigateToDoubleFolder({QSize(30, 40), QSize(30, 40), QSize(30, 40)}));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 2);
    QVERIFY(panel->CanShift(PreviewPanel::BlankSide::Before));

    panel->ToggleShift(PreviewPanel::BlankSide::Before);
    QTRY_COMPARE(panel->GetGeometry().GetSlotCount(), 1);
    QCOMPARE(panel->GetNotice(), QStringLiteral("No blank page before page 1 any more"));
    panel->ToggleShift(PreviewPanel::BlankSide::Before);
    QTRY_COMPARE(panel->GetGeometry().GetSlotCount(), 2);
    QCOMPARE(panel->GetNotice(), QStringLiteral("A blank page before page 1"));
}

void TestPreviewPanel::click_twoPagesTurnedOrSpineOutOfView_theMiddleIsTheBorder_data()
{
    QTest::addColumn<bool>("zoomed");
    // Turned a quarter: one page above the other.
    QTest::newRow("turned a quarter") << false;
    // At 800%, 800 and 400 wide: from the right end (right to left), 3 on
    // the left and the spine out of view.
    QTest::newRow("spine out of view") << true;
}

void TestPreviewPanel::click_twoPagesTurnedOrSpineOutOfView_theMiddleIsTheBorder()
{
    // M26 (設計重點 4.2): without the spine upright in view, the halves meet
    // in the middle of the view, as before. [1] [2 3] [4 5], 2 twice as wide
    // as 3; right to left, 2 on the right, the left half to the next page
    // (M26-05).
    QFETCH(bool, zoomed);
    QVERIFY(NavigateToDoubleFolder(
        {QSize(100, 140), QSize(100, 140), QSize(50, 140), QSize(100, 140), QSize(100, 140)}));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    if (zoomed) {
        panel->SetCustomScale(800);
        panel->SetDisplayMode(DisplayMode::CustomScale);
    }
    // Just left of the middle, the next spread; just right, the one before.
    const QList<std::pair<int, int>> clicks{{190, 3}, {210, 0}};
    for (const auto& click : clicks) {
        QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
        if (!zoomed) {
            panel->Rotate(1);  // each spread starts not turned
        }
        const QRectF first = panel->GetGeometry().GetSlotRect(0);
        const QRectF second = panel->GetGeometry().GetSlotRect(1);
        if (zoomed) {
            QVERIFY2(second.right() <= 0, qPrintable(QString::number(second.right())));
            QVERIFY(first.contains(QPointF(click.first, 150)));
        } else {
            QVERIFY(first.bottom() <= second.top() || second.bottom() <= first.top());
        }
        const QPoint at(click.first, 150);
        QVERIFY(TurnAndWait(*panel, [&panel, at] {
            QTest::mouseClick(panel->viewport(), Qt::LeftButton, {}, at);
        }));
        QCOMPARE(panel->GetPageIndex(), click.second);
    }
}

void TestPreviewPanel::click_turningOff_doesNotTurnAndDoubleClickAsksForItsAction()
{
    // The double click's action, set for it (M26; full screen before).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetClickLayout(ClickLayout::None);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QSignalSpy asked(panel.get(), &PreviewPanel::MouseActionRequested);
    QTest::mouseClick(panel->viewport(), Qt::LeftButton, {}, QPoint(100, 120));
    QCOMPARE(panel->GetPageIndex(), 1);
    QCOMPARE(asked.count(), 0);
    // A double-click is a click, the double-click and a release; QTest sends
    // the double-click only.
    QTest::mouseDClick(panel->viewport(), Qt::LeftButton, {}, QPoint(100, 120));
    QTest::mouseRelease(panel->viewport(), Qt::LeftButton, {}, QPoint(100, 120));
    QCOMPARE(panel->GetPageIndex(), 1);
    QCOMPARE(Inputs(asked), QList<MouseInput>{MouseInput::DoubleClick});
}

void TestPreviewPanel::doubleClick_clickToTurn_turnsTwoPages_data()
{
    QTest::addColumn<ClickLayout>("layout");
    QTest::addColumn<int>("x");  // where a click turns to the next page
    // Right to left, the left half (M26-05).
    QTest::newRow("by the reading direction") << ClickLayout::ByReadingDirection << 100;
    QTest::newRow("anywhere next") << ClickLayout::AnywhereNext << 220;
}

void TestPreviewPanel::doubleClick_clickToTurn_turnsTwoPages()
{
    // Each click turns: a double-click is two (docs/milestones/
    // M7-preview-mode.md, 待確認問題 12), in each layout that turns (M26).
    QFETCH(ClickLayout, layout);
    QFETCH(int, x);
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::RightToLeft);
    panel->SetClickLayout(layout);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QSignalSpy asked(panel.get(), &PreviewPanel::MouseActionRequested);
    QTest::mouseClick(panel->viewport(), Qt::LeftButton, {}, QPoint(x, 120));
    QTest::mouseDClick(panel->viewport(), Qt::LeftButton, {}, QPoint(x, 120));
    QTest::mouseRelease(panel->viewport(), Qt::LeftButton, {}, QPoint(x, 120));
    QCOMPARE(panel->GetPageIndex(), 2);
    QCOMPARE(asked.count(), 0);
}

void TestPreviewPanel::brokenPage_showsWhyItFailedInTextThatCanBeSelected()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(480, 360));
    QVERIFY(panel);
    const QWidget* view = panel->findChild<QWidget*>(QStringLiteral("errorView"));
    QVERIFY(view != nullptr);
    QVERIFY(!view->isVisible());
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));
    QVERIFY(view->isVisible());
    QCOMPARE(view->geometry(), panel->viewport()->rect());
    const LoadError& error = *panel->GetPage().error;
    const auto text = [&panel](const char* name) {
        const auto* label = panel->findChild<QLabel*>(QLatin1String(name));
        return label != nullptr && label->isVisible() ? label->text() : QString();
    };
    QCOMPARE(text("errorTitle"), QStringLiteral("This image cannot be shown"));
    QVERIFY(panel->findChild<QLabel*>(QStringLiteral("errorTitle"))->font().bold());
    QCOMPARE(text("errorReason"), ReasonText(error));
    QCOMPARE(text("errorName"), QStringLiteral("004.jpg"));
    QCOMPARE(text("errorPath"), PathOf(QStringLiteral("004.jpg")).ToDisplayString());
    QVERIFY(text("errorFormat").contains(QLatin1String("JPEG")));
    QCOMPARE(text("errorDetail"), Detail(error));
    for (const QLabel* label : view->findChildren<QLabel*>()) {
        if (!label->text().isEmpty()) {
            QVERIFY2(label->textInteractionFlags().testFlag(Qt::TextSelectableByMouse),
                     qPrintable(label->objectName()));
        }
    }
}

void TestPreviewPanel::brokenPage_wideView_detailsUnderTheTitleInTheMiddle()
{
    // M16 (the owner): the details were a column two thirds as wide as the
    // view, their text from its left, far from the title in the middle of a
    // wide view. Now as wide as their longest line (at most about 60
    // characters), in the middle under the title.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(1600, 400));
    QVERIFY(panel);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));
    const QWidget* view = panel->findChild<QWidget*>(QStringLiteral("errorView"));
    const QWidget* details = view->findChild<QWidget*>(QStringLiteral("errorDetails"));
    QVERIFY(details != nullptr);
    QTRY_VERIFY(details->isVisible() && details->width() > 0);
    const QRect area(details->mapTo(view, QPoint(0, 0)), details->size());
    QVERIFY2(std::abs(area.center().x() - view->rect().center().x()) <= 1,
             qPrintable(QStringLiteral("%1 of %2").arg(area.center().x()).arg(view->width())));
    int widest = 0;
    for (const QLabel* label : details->findChildren<QLabel*>()) {
        if (label->isVisible()) {
            widest = std::max(widest, label->fontMetrics().horizontalAdvance(label->text()));
        }
    }
    const int most = 60 * details->fontMetrics().averageCharWidth();
    QVERIFY2(area.width() <= std::min(widest, most) + 2,
             qPrintable(QStringLiteral("%1, widest %2").arg(area.width()).arg(widest)));
    const QWidget* title = view->findChild<QWidget*>(QStringLiteral("errorTitle"));
    QVERIFY(area.top() > title->geometry().bottom());
}

void TestPreviewPanel::brokenPage_pagesStillTurn()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));
    QWidget* view = panel->findChild<QWidget*>(QStringLiteral("errorView"));
    QVERIFY(view->isVisible());
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    // On it, beside the text; the right half, right to left the page before
    // (M26-05).
    QTest::mouseClick(view, Qt::LeftButton, {}, QPoint(view->width() - 10, 10));
    QCOMPARE(panel->GetPageIndex(), 2);
    QVERIFY(shown.wait(kTimeoutMs));
    QVERIFY(!view->isVisible());
    QVERIFY(panel->GetPage().image.has_value());
}

void TestPreviewPanel::pageRead_shownPage_toldNotABrokenOne()
{
    // docs/milestones/M29-search-covers-sort.md, M29-13: a page shown tells
    // the window, which makes its thumbnail again if it had failed.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy read(panel.get(), &PreviewPanel::PageRead);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("003.png")));
    QCOMPARE(read.count(), 1);
    QCOMPARE(read.last().first().value<VfsPath>(), PathOf(QStringLiteral("003.png")));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));
    QCOMPARE(read.count(), 1);
}

void TestPreviewPanel::brokenPage_isReportedOncePerVisit()
{
    // For the error list (M10): shown again, the page is not reported again
    // until its folder is left.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy failed(panel.get(), &PreviewPanel::PageFailed);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.first().first().value<LoadError>().path, PathOf(QStringLiteral("004.jpg")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("003.png")));
    // From the page cache (M8), where the failure is kept: not read again.
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));
    QCOMPARE(panel->GetPageSource(), DebugOverlay::Source::Cache);
    QCOMPARE(failed.count(), 1);

    QVERIFY(NavigateAndWait(kVolume2));
    QVERIFY(NavigateAndWait(kFolder));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));
    QCOMPARE(failed.count(), 2);
}

void TestPreviewPanel::reload_brokenPage_isReportedAgain()
{
    // Refreshing clears the error list and loads the page again: it is
    // reported again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QSignalSpy failed(panel.get(), &PreviewPanel::PageFailed);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));
    QCOMPARE(failed.count(), 1);
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    panel->Reload();
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(failed.count(), 2);
}

void TestPreviewPanel::turn_page_isTimedUntilItIsDrawn()
{
    // docs/milestones/M8-cache-and-timing.md, 效能計時與除錯覆蓋層: from the
    // turn to the page drawn, with where it came from and what loading it
    // took.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QTRY_VERIFY(panel->GetTurnMs().has_value());  // once drawn
    QVERIFY(*panel->GetTurnMs() >= 0.0);
    QCOMPARE(panel->GetPageSource(), DebugOverlay::Source::Read);
    QVERIFY(panel->GetPage().decode_ms > 0.0);
    // The next turn: unknown until its page is drawn.
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();
    QVERIFY(!panel->GetTurnMs().has_value());
    QVERIFY(shown.wait(kTimeoutMs));
    QTRY_VERIFY(panel->GetTurnMs().has_value());
}

void TestPreviewPanel::turn_drawnWhileLoading_isNotOverYet()
{
    // The page before, drawn again while the next one loads, is not the end
    // of the turn.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    {
        const DecodeGate gate(*scheduler_);
        panel->NextPage();
        panel->viewport()->repaint();
        QVERIFY(!panel->GetTurnMs().has_value());
    }
    QVERIFY(shown.wait(kTimeoutMs));
    QTRY_VERIFY(panel->GetTurnMs().has_value());
}

void TestPreviewPanel::turn_toTheNextFolder_isTimedUntilItsPageIsDrawn()
{
    QVERIFY(NavigateAndWait(kVolume2));
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kVolume2, QStringLiteral("002.png"))));
    QTRY_VERIFY(panel->GetTurnMs().has_value());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    panel->NextPage();  // to Vol 4
    QVERIFY(!panel->GetTurnMs().has_value());
    QVERIFY(ready.wait(kTimeoutMs));
    QTRY_VERIFY(panel->GetTurnMs().has_value());
    QCOMPARE(panel->GetPage().path, PathIn(kVolume4, QStringLiteral("001.png")));
}

void TestPreviewPanel::debugOverlay_shown_showsThePageInTheTopLeftCorner()
{
    // docs/milestones/M8-cache-and-timing.md, 圖 1: hidden unless asked for.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    auto* overlay = panel->findChild<DebugOverlay*>();
    QVERIFY(overlay != nullptr);
    QVERIFY(!panel->IsDebugOverlayVisible());
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(!overlay->isVisible());
    panel->SetDebugOverlayVisible(true);
    QVERIFY(panel->IsDebugOverlayVisible());
    QVERIFY(overlay->isVisible());
    QTRY_VERIFY(panel->GetTurnMs().has_value());
    QVERIFY2(overlay->GetLines().value(0).startsWith(QStringLiteral("002.png  64 × 48  PNG · ")),
             qPrintable(overlay->GetLines().value(0)));
    QTRY_VERIFY2(overlay->GetLines().value(2).endsWith(QStringLiteral(" ms (read)")),
                 qPrintable(overlay->GetLines().value(2)));
    // Over the page, in its top left corner.
    QCOMPARE(overlay->parentWidget(), panel->viewport());
    QVERIFY(!overlay->size().isEmpty());
    QVERIFY(overlay->x() >= 0 && overlay->x() < panel->viewport()->width() / 4);
    QVERIFY(overlay->y() >= 0 && overlay->y() < panel->viewport()->height() / 4);
    panel->SetDebugOverlayVisible(false);
    QVERIFY(!overlay->isVisible());
}

void TestPreviewPanel::debugOverlay_shown_followsThePages()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetDebugOverlayVisible(true);
    const auto* overlay = panel->findChild<DebugOverlay*>();
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QTRY_VERIFY(overlay->GetLines().value(0).startsWith(QStringLiteral("001.jpg  64 × 48  JPEG")));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();
    QVERIFY(shown.wait(kTimeoutMs));
    QTRY_VERIFY(overlay->GetLines().value(0).startsWith(QStringLiteral("002.png")));
    QTRY_VERIFY(overlay->GetLines().value(2).endsWith(QStringLiteral(" ms (read)")));
    // Not preloaded yet.
    QCOMPARE(overlay->GetLines().value(3), QStringLiteral("Preload off"));
}

void TestPreviewPanel::debugOverlay_brokenPage_saysWhy()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetDebugOverlayVisible(true);
    const auto* overlay = panel->findChild<DebugOverlay*>();
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("004.jpg")));
    QTRY_COMPARE(overlay->GetLines().value(0), QStringLiteral("004.jpg"));
    QCOMPARE(overlay->GetLines().value(1),
             QStringLiteral("Failed: %1").arg(ReasonText(*panel->GetPage().error)));
}

void TestPreviewPanel::debugOverlay_thumbnailService_showsItsCache()
{
    ThumbnailService thumbnails(*vfs_, *loader_, *scheduler_, qint64(128) << 20);
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetThumbnailService(&thumbnails);
    panel->SetDebugOverlayVisible(true);
    const auto* overlay = panel->findChild<DebugOverlay*>();
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    // After the pages' own.
    QTRY_VERIFY2(
        overlay->GetLines().value(4).startsWith(QStringLiteral("Page cache ")) &&
            overlay->GetLines().value(4).endsWith(QStringLiteral("  Thumbnail cache 0 / 128 MB")),
        qPrintable(overlay->GetLines().value(4)));
}

void TestPreviewPanel::debugOverlay_shown_letsTheClicksThrough()
{
    // A click on it turns the page as anywhere else.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetDebugOverlayVisible(true);
    const auto* overlay = panel->findChild<DebugOverlay*>();
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QTRY_VERIFY(!overlay->size().isEmpty());
    QCOMPARE(panel->viewport()->childAt(overlay->geometry().center()), nullptr);
}

void TestPreviewPanel::preload_pagesAround_areKeptAsTheyAreDrawn()
{
    // docs/milestones/M8-cache-and-timing.md, 預載、方案 B: scaled down for
    // the screen, without their whole images; a failure too.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));  // the pages at 50%
    QVERIFY(panel);
    panel->SetPreloadPages(3);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetPreloadedPages(), (QList<int>{2, 0, 3}));
    const ImageCache& cache = panel->GetCache();
    QTRY_VERIFY(cache.Contains(KeyOf(QStringLiteral("003.png"))) &&
                cache.Contains(KeyOf(QStringLiteral("001.jpg"))) &&
                cache.Contains(KeyOf(QStringLiteral("004.jpg"))));
    const LoadedPage* next = cache.Peek(KeyOf(QStringLiteral("003.png")));
    QVERIFY(next->image.has_value());
    QVERIFY(next->image->image.isNull());
    QCOMPARE(next->scaled.size(), QSize(32, 24));
    QVERIFY(cache.Peek(KeyOf(QStringLiteral("004.jpg")))->error.has_value());
}

void TestPreviewPanel::preload_customScaleChanged_thePagesAroundAtTheNewScale()
{
    // PV-05 (M31.5): the custom scale changed (Ctrl and the wheel, a scale
    // typed) kept the pages around at the scale before, the next page read
    // again from its file as it was turned to. Preloaded again at the new
    // one, as for the other ways of showing them.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    panel->SetPreloadPages(3);
    panel->SetCustomScale(50);
    panel->SetDisplayMode(DisplayMode::CustomScale);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    const ImageCache& cache = panel->GetCache();
    const auto next_size = [this, &cache] {
        const LoadedPage* page = cache.Peek(KeyOf(QStringLiteral("003.png")));
        return page != nullptr ? page->scaled.size() : QSize();
    };
    QTRY_COMPARE(next_size(), QSize(32, 24));
    panel->SetCustomScale(75);
    QTRY_COMPARE_WITH_TIMEOUT(next_size(), QSize(48, 36), kTimeoutMs);
}

void TestPreviewPanel::preload_order_theNextPageFirstThenThoseBefore()
{
    QVERIFY(NavigateToLongFolder());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(3);
    QVERIFY(ShowAndWait(*panel, PathIn(kLong, QStringLiteral("06.png"))));
    // +1, -1, +2, +3, -2, -3.
    QCOMPARE(panel->GetPreloadedPages(), (QList<int>{6, 4, 7, 8, 3, 2}));
    panel->SetPreloadPages(0);
    QVERIFY(panel->GetPreloadedPages().isEmpty());
}

void TestPreviewPanel::preload_goToAPageFarOn_preloadsAroundIt()
{
    QVERIFY(NavigateToLongFolder());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(3);
    QVERIFY(ShowAndWait(*panel, PathIn(kLong, QStringLiteral("01.png"))));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->GoToPage(10);
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetPreloadedPages(), (QList<int>{11, 9, 8, 7}));  // none past the last
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("12.png"))) &&
                panel->GetCache().Contains(KeyOf(QStringLiteral("08.png"))));
}

void TestPreviewPanel::preload_noRoomInTheCache_preloadsAsManyAsFit()
{
    // Large pages: as many as fit with the page shown, the nearest first. The
    // page shown holds its whole image of 64 x 48 too, counted with the
    // pages (M18.5, 工作項目 5).
    QVERIFY(NavigateToLongFolder());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(3);
    LoadedPage sample;
    sample.scaled = QImage(32, 24, QImage::Format_RGB32);
    const qint64 page_bytes = ImageCache::BytesOf(sample);
    // The page shown and two more.
    panel->SetCacheMaxBytes(3 * page_bytes + page_bytes / 2 + ImageBytes(QSize(64, 48)));
    QVERIFY(ShowAndWait(*panel, PathIn(kLong, QStringLiteral("06.png"))));
    QCOMPARE(panel->GetPreloadedPages(), (QList<int>{6, 4}));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("07.png"))) &&
                panel->GetCache().Contains(KeyOf(QStringLiteral("05.png"))));
}

void TestPreviewPanel::preload_originalSize_asManyAsFitWhole()
{
    // docs/milestones/M18.5-memory.md, 工作項目 5: shown at 100%, a page is
    // drawn from its whole image, and so are the pages preloaded around it:
    // as many as fit whole with it, not as many as fit scaled down, as the
    // page kept from before says (the cache grew to 620 MB in 256 so).
    QVERIFY(NavigateToLongFolder());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(3);
    // Scaled down to 32 x 24, all six fit beside the page shown, which holds
    // its whole image too (方案 B); whole, one does.
    const qint64 whole = ImageBytes(QSize(64, 48));
    panel->SetCacheMaxBytes(3 * whole + whole / 2);
    QVERIFY(ShowAndWait(*panel, PathIn(kLong, QStringLiteral("06.png"))));
    QCOMPARE(panel->GetPreloadedPages().size(), 6);
    panel->SetDisplayMode(DisplayMode::OriginalSize);
    QTRY_COMPARE(panel->GetPreloadedPages(), (QList<int>{6}));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("07.png"))) &&
                panel->GetCache().Peek(KeyOf(QStringLiteral("07.png")))->image->image.size() ==
                    QSize(64, 48));
    QVERIFY(panel->GetCache().GetBytes() <= panel->GetCache().GetMaxBytes());
}

void TestPreviewPanel::preload_noPageShown_leavesThePagesKeptAsTheyAre()
{
    // The reading mode keeps its pages in the cache it shares with the
    // preview, cleared and hidden meanwhile. A setting of both modes reaching
    // the preview then (shrinking only from the reading mode's page width
    // menu, M27; code review) preloaded nothing and let those pages go.
    QVERIFY(NavigateAndWait(kFolder));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    panel->hide();
    const std::shared_ptr<ImageCache> cache = panel->GetSharedCache();
    const ImageCache::Key key = ImageCache::KeyFor(navigator_->GetImages().at(0));
    LoadedPage page;  // as the reading mode keeps it: scaled to its column
    page.path = PathOf(QStringLiteral("001.jpg"));
    page.size = QSize(64, 48);
    page.scaled = QImage(32, 24, QImage::Format_RGB32);
    page.scaled.fill(Qt::gray);
    page.scaled_size = page.scaled.size();
    page.scaled_part = QRect(QPoint(0, 0), page.scaled_size);
    cache->Insert(key, std::move(page));
    cache->SetKept({key});
    const qint64 kept = cache->GetKeptBytes();
    QVERIFY(kept > 0);
    panel->SetPreloadPages(2);  // preloads at once, as the setting does after a moment
    QCOMPARE(cache->GetKeptBytes(), kept);
}

void TestPreviewPanel::preload_animationShown_itsFileNotCountedForThePagesAround()
{
    // How many pages around are preloaded counts each as large as the page
    // shown (a book's pages are alike). An animation's file, kept with its
    // page to play it (M12-R5), is its own: a large one cut the preloading
    // (M17's review). The same folder with the animation's file 1 MiB longer
    // (after the GIF's end: read, not decoded) preloads the same pages.
    const QByteArray gif = ReadTestImage(QStringLiteral("qt/animation.gif"));
    const QByteArray png = ReadTestImage(QStringLiteral("png/rgb.png"));
    QList<int> preloaded[2];
    for (int padded = 0; padded < 2; ++padded) {
        const QString folder = QStringLiteral("D:/padded/%1").arg(padded);
        QList<FakeBackend::Entry> entries;
        for (int page = 1; page <= 9; ++page) {
            const bool animation = page == 5;
            const QString name =
                QStringLiteral("%1.%2")
                    .arg(page, 2, 10, QLatin1Char('0'))
                    .arg(animation ? QStringLiteral("gif") : QStringLiteral("png"));
            entries.append({name});
            backend_->AddFile(JoinPath(folder, name), !animation ? png
                                                      : padded   ? gif + QByteArray(1 << 20, '\0')
                                                                 : gif);
        }
        backend_->AddFolder(folder, entries);
        QVERIFY(NavigateAndWait(folder));
        const auto panel = MakePanel(QSize(32, 32));
        QVERIFY(panel);
        panel->SetPreloadPages(3);
        panel->SetCacheMaxBytes(qint64(4) << 20);
        QVERIFY(ShowAndWait(*panel, PathIn(folder, QStringLiteral("05.gif"))));
        preloaded[padded] = panel->GetPreloadedPages();
    }
    QCOMPARE(preloaded[0].size(), 6);
    QCOMPARE(preloaded[1], preloaded[0]);
}

void TestPreviewPanel::turn_toAPagePreloaded_isShownFromTheCacheWithoutReading()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("002.png"))));
    const QString next = PathOf(QStringLiteral("002.png")).host;
    QCOMPARE(backend_->GetReadCount(next), 1);
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetPage().path, PathOf(QStringLiteral("002.png")));
    QCOMPARE(panel->GetPageSource(), DebugOverlay::Source::Cache);
    QCOMPARE(panel->GetScaledImage().size(), QSize(32, 24));
    QCOMPARE(backend_->GetReadCount(next), 1);
    QTRY_VERIFY(panel->GetTurnMs().has_value());
    // And back: the page before is in the cache too.
    panel->PreviousPage();
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageSource(), DebugOverlay::Source::Cache);
    QCOMPARE(backend_->GetReadCount(PathOf(QStringLiteral("001.jpg")).host), 1);
}

void TestPreviewPanel::turn_pageBefore_keepsOnlyWhatIsDrawn()
{
    // The page shown has its whole image; kept in the cache, only its scaled
    // image (方案 B).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QCOMPARE(panel->GetPage().image->image.size(), QSize(64, 48));
    const LoadedPage* kept = panel->GetCache().Peek(KeyOf(QStringLiteral("001.jpg")));
    QVERIFY(kept != nullptr);
    QVERIFY(kept->image->image.isNull());
    QCOMPARE(kept->scaled.size(), QSize(32, 24));
    QCOMPARE(kept->size, QSize(64, 48));
}

void TestPreviewPanel::resize_preloadsThePagesAgainAtTheNewSize()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    const ImageCache::Key next = KeyOf(QStringLiteral("003.png"));
    const auto scaled = [&panel, &next] {
        const LoadedPage* page = panel->GetCache().Peek(next);
        return page != nullptr ? page->scaled.size() : QSize();
    };
    QTRY_COMPARE(scaled(), QSize(32, 24));
    panel->resize(16, 16);
    QTRY_COMPARE(scaled(), QSize(16, 12));
    // The page shown, scaled again from its whole image.
    QTRY_COMPARE(panel->GetScaledImage().size(), QSize(16, 12));
}

void TestPreviewPanel::refresh_changedFile_isReadAgain()
{
    // 快取的釋放: listed again, a page whose size or date changed goes.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    const ImageCache::Key before = KeyOf(QStringLiteral("002.png"));
    QTRY_VERIFY(panel->GetCache().Contains(before));
    backend_->AddFile(PathOf(QStringLiteral("002.png")).host,
                      ReadTestImage(QStringLiteral("png/rgba.png")));
    backend_->AddFolder(kFolder, {{QStringLiteral("001.jpg")},
                                  {QStringLiteral("002.png"), NodeKind::Image, 0, 2},
                                  {QStringLiteral("003.png")},
                                  {QStringLiteral("004.jpg")}});
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QVERIFY(!panel->GetCache().Contains(before));
    QVERIFY(!(KeyOf(QStringLiteral("002.png")) == before));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("002.png"))));
    QCOMPARE(backend_->GetReadCount(PathOf(QStringLiteral("002.png")).host), 2);
}

void TestPreviewPanel::reload_letsEveryPageGo()
{
    // Refreshing (F5): everything is read again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QTRY_COMPARE(panel->GetCache().GetCount(), 3);
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->Reload();
    QCOMPARE(panel->GetCache().GetCount(), 0);
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(backend_->GetReadCount(PathOf(QStringLiteral("002.png")).host), 2);
    QTRY_COMPARE(panel->GetCache().GetCount(), 3);  // preloaded again
}

void TestPreviewPanel::navigate_anotherFolder_letsThePagesGo()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QTRY_COMPARE(panel->GetCache().GetCount(), 3);
    panel->Clear();  // back to the thumbnails
    QVERIFY(NavigateAndWait(kVolume2));
    QCOMPARE(panel->GetCache().GetCount(), 0);
    QCOMPARE(panel->GetCache().GetBytes(), qint64(0));
}

void TestPreviewPanel::clear_backToTheThumbnails_keepsThePages()
{
    // Back in the preview mode at the same location, they are not read again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QTRY_COMPARE(panel->GetCache().GetCount(), 3);
    panel->Clear();
    QCOMPARE(panel->GetCache().GetCount(), 3);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("003.png")));
    QCOMPARE(panel->GetPageSource(), DebugOverlay::Source::Cache);
    QCOMPARE(backend_->GetReadCount(PathOf(QStringLiteral("003.png")).host), 1);
}

void TestPreviewPanel::zoom_pageFromTheCache_isDrawnFromTheWholeImageOnceRead()
{
    // 方案 B: at 100%, its whole image is read, the scaled image stretched
    // meanwhile.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("002.png"))));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();
    QVERIFY(shown.wait(kTimeoutMs));
    QVERIFY(panel->GetPage().image->image.isNull());
    panel->SetDisplayMode(DisplayMode::OriginalSize);
    QCOMPARE(panel->GetGeometry().GetScale(), 1.0);
    QTRY_COMPARE(panel->GetPage().image->image.size(), QSize(64, 48));
    QCOMPARE(backend_->GetReadCount(PathOf(QStringLiteral("002.png")).host), 2);
    // Drawn from it, as a page loaded is: its right part first, as the pages
    // go right to left.
    const QImage part = panel->GetPage().image->image.copy(QRect(32, 0, 32, 32));
    QTRY_COMPARE(PixelDifference(Pixels(*panel->viewport()), part), QString());
}

void TestPreviewPanel::zoom_wholeImageReadAgain_countsInTheCache()
{
    // A page from the cache has only its scaled image (方案 B); at 100% its
    // whole image is read again, for the page shown: counted with the pages
    // of the cache, so that the others make room for it (docs/milestones/
    // M18.5-memory.md, 工作項目 5; 206 MB were left out for a page of
    // 6000 x 9000).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("002.png"))));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetCache().GetShownBytes(), qint64(0));  // its scaled image, kept
    panel->SetDisplayMode(DisplayMode::OriginalSize);
    QTRY_COMPARE(panel->GetPage().image->image.size(), QSize(64, 48));
    QCOMPARE(panel->GetCache().GetShownBytes(), ImageBytes(QSize(64, 48)));
    // Another page shown: no more.
    panel->PreviousPage();
    QTRY_COMPARE(panel->GetPage().path, PathOf(QStringLiteral("001.jpg")));
    QTRY_COMPARE(panel->GetCache().GetShownBytes(), qint64(0));
}

void TestPreviewPanel::clearCache_pageShown_countsItsImagesAsShown()
{
    // The cache emptied (the pixel limit changed), the images of the page
    // shown are held by the panel alone: counted as shown at once, for the
    // room of the preloading (M18.5's review: counted nowhere until another
    // page showed).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    // Its whole image, which the cache does not keep (方案 B); its scaled
    // image is the cache's.
    QCOMPARE(panel->GetCache().GetShownBytes(), ImageBytes(QSize(64, 48)));
    panel->ClearCache();
    QCOMPARE(panel->GetCache().GetShownBytes(),
             ImageBytes(QSize(64, 48)) + ImageBytes(QSize(32, 24)));
}

void TestPreviewPanel::rotate_pageFromTheCache_isScaledFromTheWholeImage()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("002.png"))));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();
    QVERIFY(shown.wait(kTimeoutMs));
    panel->Rotate(1);
    // Turned, 48 x 64 fits at 50%: scaled from the whole image once read.
    QTRY_COMPARE(panel->GetScaledImage().size(), QSize(24, 32));
    QVERIFY(!panel->GetPage().image->image.isNull());
}

void TestPreviewPanel::debugOverlay_preload_showsThePagesAroundAndTheCache()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(3);
    panel->SetDebugOverlayVisible(true);
    const auto* overlay = panel->findChild<DebugOverlay*>();
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QTRY_COMPARE(overlay->GetLines().value(3), QStringLiteral("Preload  −1 ✓  |  +1 ✓  +2 ✗"));
    QTRY_VERIFY2(overlay->GetLines().value(4).startsWith(QStringLiteral("Page cache ")) &&
                     overlay->GetLines().value(4).contains(QStringLiteral("(4 pages)")),
                 qPrintable(overlay->GetLines().value(4)));
}

void TestPreviewPanel::resize_dragged_scalesThePageOnceItStops()
{
    // M7-R1: dragging the window's edge, the page is not scaled again at each
    // step, but stretched until the size stops changing. The first step,
    // after a steady size, is scaled at once (M19.5).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetScaledImage().size(), QSize(32, 24));
    // Steady: the delay the showing started is over (not to depend on how
    // long showing took, code review).
    QTRY_VERIFY(!panel->IsWaitingToScale());
    panel->resize(30, 30);
    QVERIFY(panel->IsWaitingToScale());
    const QSize first = panel->GetRequestedScaleSize();
    QVERIFY(first.isValid());
    panel->resize(28, 28);
    panel->resize(24, 24);
    QVERIFY(panel->IsWaitingToScale());
    QCOMPARE(panel->GetRequestedScaleSize(), first);          // not at each step
    QCOMPARE(panel->GetScaledImage().size(), QSize(32, 24));  // stretched meanwhile
    QTRY_COMPARE(panel->GetScaledImage().size(), QSize(24, 18));
    QVERIFY(!panel->IsWaitingToScale());
    // Zooming is not resizing: scaled at once.
    panel->ZoomOut();
    QVERIFY(!panel->IsWaitingToScale());
}

void TestPreviewPanel::resize_afterASteadySize_scalesThePageAtOnce()
{
    // The window maximized, made full screen, or shown at the start: one
    // change of the size, scaled at once, not stretched until the delay of
    // M7-R1 ends (M19.5: the start was 0.1 s slower).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetScaledImage().size(), QSize(32, 24));
    QTRY_VERIFY(!panel->IsWaitingToScale());  // steady
    panel->resize(24, 24);
    QCOMPARE(panel->GetRequestedScaleSize(), QSize(24, 18));  // asked for at once
    QTRY_COMPARE(panel->GetScaledImage().size(), QSize(24, 18));
}

void TestPreviewPanel::isWindowSizePending_states_tellWhetherTheSizeIsToCome()
{
    // Shown maximized at the start, the window is told its size after it is
    // shown, keeping meanwhile its size when normal: pages are loaded whole
    // until then (M19.5).
    const QSize normal(1280, 800);
    QVERIFY(!PreviewPanel::IsWindowSizePending(Qt::WindowNoState, normal, normal));
    QVERIFY(PreviewPanel::IsWindowSizePending(Qt::WindowMaximized, normal, normal));
    QVERIFY(!PreviewPanel::IsWindowSizePending(Qt::WindowMaximized, QSize(1920, 1009), normal));
    QVERIFY(PreviewPanel::IsWindowSizePending(Qt::WindowFullScreen, normal, normal));
    QVERIFY(!PreviewPanel::IsWindowSizePending(Qt::WindowFullScreen, QSize(1920, 1080), normal));
    QVERIFY(PreviewPanel::IsWindowSizePending(Qt::WindowMaximized | Qt::WindowFullScreen, normal,
                                              normal));
    // Not a share of the screen: a Wayland compositor's available geometry
    // includes its panels, and a maximized window under a top bar, a title
    // and a dock can be under 90 % of it, once it has its size (code review).
    QVERIFY(!PreviewPanel::IsWindowSizePending(Qt::WindowMaximized, QSize(1920, 947), normal));
}

void TestPreviewPanel::zoom_pageDecodedSmaller_readsTheWholeImageWhenItNeedsMore()
{
    // docs/milestones/M8-cache-and-timing.md, 縮小解碼: shown at 25%, the page
    // is decoded at 1/4; zoomed to 100% it needs more pixels than that, and
    // its whole image is read.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(16, 16));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QCOMPARE(panel->GetGeometry().GetImageSize(), QSize(64, 48));
    QCOMPARE(panel->GetPage().image->image.size(), QSize(16, 12));
    const QString file = PathOf(QStringLiteral("001.jpg")).host;
    QCOMPARE(backend_->GetReadCount(file), 1);
    panel->SetDisplayMode(DisplayMode::OriginalSize);
    QTRY_COMPARE(panel->GetPage().image->image.size(), QSize(64, 48));
    QCOMPARE(backend_->GetReadCount(file), 2);
}

void TestPreviewPanel::turn_whileTheWholeImageIsRead_dropsIt()
{
    // A page from the cache, zoomed: its whole image is read; turned away
    // meanwhile, it is not needed any more.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("002.png"))));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();
    QVERIFY(shown.wait(kTimeoutMs));
    {
        const DecodeGate gate(*scheduler_);
        panel->ZoomIn();
        QVERIFY(panel->IsLoadingOriginal());
        panel->PreviousPage();  // from the cache
        QVERIFY(shown.wait(kTimeoutMs));
        QVERIFY(!panel->IsLoadingOriginal());
    }
}

void TestPreviewPanel::zoom_wholeImageCannotBeRead_isNotReadAgain()
{
    // Its file gone unreadable meanwhile: the scaled image stays, and the
    // whole image is not read again at each zoom step.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("002.png"))));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();
    QVERIFY(shown.wait(kTimeoutMs));
    const QString file = PathOf(QStringLiteral("002.png")).host;
    backend_->ThrowOnRead(file);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("unknown exception")));
    QTest::ignoreMessage(QtWarningMsg,
                         QRegularExpression(QStringLiteral("could not be read again")));
    panel->ZoomIn();
    QVERIFY(panel->IsLoadingOriginal());
    QTRY_VERIFY(!panel->IsLoadingOriginal());
    const int reads = backend_->GetReadCount(file);
    panel->ZoomIn();
    QVERIFY(!panel->IsLoadingOriginal());
    QCOMPARE(backend_->GetReadCount(file), reads);
    QVERIFY(!panel->GetScaledImage().isNull());
}

void TestPreviewPanel::rotate_decodedAPixelShort_isScaledWithoutReadingAgain()
{
    // In 21 x 21, the 64 x 48 page is shown at 21 x 16; fitted, WebP decodes
    // it 21 x 15, a pixel short from rounding. Turned, it is scaled from that
    // without reading the whole image.
    backend_->AddFolder(kFolder, {{QStringLiteral("001.webp")}, {QStringLiteral("002.png")}});
    backend_->AddFile(PathOf(QStringLiteral("001.webp")).host,
                      ReadTestImage(QStringLiteral("webp/lossy.webp")));
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(21, 21));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.webp")));
    QCOMPARE(panel->GetScaledImage().size(), QSize(21, 16));
    QCOMPARE(panel->GetPage().image->image.size(), QSize(21, 15));
    panel->Rotate(1);
    QTRY_COMPARE(panel->GetScaledImage().size(), QSize(16, 21));
    QVERIFY(!panel->IsLoadingOriginal());
    QCOMPARE(backend_->GetReadCount(PathOf(QStringLiteral("001.webp")).host), 1);
}

void TestPreviewPanel::setInterpolation_pageDecodedTwoPixelsShort_isReadOnce()
{
    // M23 (the full review): in 48 x 48, the 100 x 30 page is shown at
    // 48 x 14; fitted in that, WebP decodes it 46 x 14, as wide as its height
    // allows: two pixels short. From the cache, scaled only, another
    // interpolation read its image again and again, each one as short.
    backend_->AddFolder(kFolder, {{QStringLiteral("001.png")}, {QStringLiteral("002.webp")}});
    backend_->AddFile(PathOf(QStringLiteral("001.png")).host,
                      ReadTestImage(QStringLiteral("png/rgb.png")));
    const QString wide = PathOf(QStringLiteral("002.webp")).host;
    backend_->AddFile(wide, Webp(QSize(100, 30), Qt::darkCyan));
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(48, 48));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.png")));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("002.webp"))));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetGeometry().GetScaledSize(), QSize(48, 14));
    QVERIFY(panel->GetPage().image->image.isNull());  // scaled only
    panel->SetInterpolation(Interpolation::Lanczos);
    QTRY_VERIFY_WITH_TIMEOUT(!panel->GetPage().image->image.isNull() && !panel->IsLoadingOriginal(),
                             kTimeoutMs);
    QCOMPARE(panel->GetPage().image->image.size(), QSize(46, 14));
    QTRY_COMPARE(panel->GetScaledImage().size(), QSize(48, 14));
    QCOMPARE(backend_->GetReadCount(wide), 2);  // preloaded, then its image once
}

void TestPreviewPanel::turn_backToAPageThatCouldNotBeRead_readsItAgain()
{
    // A file that could not be read (locked, a network drive gone for a
    // moment) is not kept in the cache: read again next time.
    backend_->AddFolder(kFolder, {{QStringLiteral("001.jpg")},
                                  {QStringLiteral("002.png")},
                                  {QStringLiteral("missing.png")}});
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    const QString missing = PathOf(QStringLiteral("missing.png")).host;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Read failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("missing.png")));
    QVERIFY(panel->GetPage().error.has_value());
    QVERIFY(!panel->GetCache().Contains(KeyOf(QStringLiteral("missing.png"))));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Read failed")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("missing.png")));
    QCOMPARE(backend_->GetReadCount(missing), 2);
}

void TestPreviewPanel::interpolation_unlessSet_isBilinear()
{
    // The scaling before M11; the window sets the one of the settings.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    QCOMPARE(panel->GetInterpolation(), Interpolation::Bilinear);
}

void TestPreviewPanel::paint_enlargedAllInViewByBicubic_drawsTheScaledImage1To1()
{
    // docs/milestones/M11-interpolation.md, 放大時的繪製: the 64×48 page fits
    // at 200%, all in view: enlarged beforehand, drawn as it is.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(128, 96));
    QVERIFY(panel);
    panel->SetInterpolation(Interpolation::Bicubic);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetGeometry().GetScale(), 2.0);
    QCOMPARE(panel->GetScaledPart(), QRect(0, 0, 128, 96));
    QCOMPARE(panel->GetScaledImage(), Resampler::Scale(panel->GetPage().image->image,
                                                       QSize(128, 96), Interpolation::Bicubic));
    const QString difference = PixelDifference(Pixels(*panel->viewport()), panel->GetScaledImage());
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::paint_enlargedByNearestNeighbour_drawsBlocksOfPixels()
{
    // Enlarged as it is drawn: each pixel of the page a block of 2×2.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(128, 96));
    QVERIFY(panel);
    panel->SetInterpolation(Interpolation::NearestNeighbor);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(panel->GetScaledImage().isNull());
    const QImage blocks = Resampler::Scale(panel->GetPage().image->image, QSize(128, 96),
                                           Interpolation::NearestNeighbor);
    const QString difference = PixelDifference(Pixels(*panel->viewport()), blocks);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::paint_enlargedBeyondTheView_drawsThePartInView1To1()
{
    // At the width of 128×40, the page is 128×96 from its top: the part in
    // view and a quarter of the view below it are scaled, and drawn as they
    // are.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(128, 40));
    QVERIFY(panel);
    panel->SetDisplayMode(DisplayMode::FitWidth);
    panel->SetInterpolation(Interpolation::Lanczos);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QCOMPARE(panel->GetGeometry().GetScaledSize(), QSize(128, 96));
    QCOMPARE(panel->GetScaledPart(), QRect(0, 0, 128, 50));
    QCOMPARE(panel->GetScaledImage(),
             Resampler::ScalePart(panel->GetPage().image->image, QSize(128, 96),
                                  QRect(0, 0, 128, 50), Interpolation::Lanczos));
    const QString difference =
        PixelDifference(Pixels(*panel->viewport()), panel->GetScaledImage().copy(0, 0, 128, 40));
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::scroll_beyondThePartInView_scalesThePartWhereTheViewIs()
{
    // Down to the bottom (56 of 96): the view leaves the part scaled, which
    // follows it, and the page is drawn from it as it is.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(128, 40));
    QVERIFY(panel);
    panel->SetDisplayMode(DisplayMode::FitWidth);
    panel->SetInterpolation(Interpolation::Lanczos);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    for (int i = 0; i < 3; ++i) {
        panel->ScrollDown();
    }
    QCOMPARE(panel->GetGeometry().GetScroll(), QPointF(0, 56));
    const QRect in_view(0, 56, 128, 40);
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetScaledPart().contains(in_view), kTimeoutMs);
    const QRect part = panel->GetScaledPart();
    QCOMPARE(part, QRect(0, 46, 128, 50));  // a quarter of the view above it
    QCOMPARE(panel->GetScaledImage(),
             Resampler::ScalePart(panel->GetPage().image->image, QSize(128, 96), part,
                                  Interpolation::Lanczos));
    const QString difference =
        PixelDifference(Pixels(*panel->viewport()),
                        panel->GetScaledImage().copy(in_view.translated(-part.topLeft())));
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::rotate_enlargedBeyondTheView_drawsThePartOfThePageTurned()
{
    // Turned a quarter, the page is 48×64: at the width of 128×40 it is
    // 128×171, from its top. Its part in view is scaled turned and drawn as
    // it is.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(128, 40));
    QVERIFY(panel);
    panel->SetDisplayMode(DisplayMode::FitWidth);
    panel->SetInterpolation(Interpolation::Bicubic);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    panel->Rotate(1);
    QCOMPARE(panel->GetGeometry().GetScaledSize(), QSize(128, 171));
    const QRect in_view = panel->GetGeometry().GetPartInView();
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetScaledPart().contains(in_view) &&
                                 panel->GetScaledImage().size() == panel->GetScaledPart().size(),
                             kTimeoutMs);
    const QRect part = panel->GetScaledPart();
    const QString difference =
        PixelDifference(Pixels(*panel->viewport()),
                        panel->GetScaledImage().copy(in_view.translated(-part.topLeft())));
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::setInterpolation_pageShown_isScaledAgainAtOnce()
{
    // docs/milestones/M11-interpolation.md, 切換演算法: from its whole image,
    // kept while it is shown, without reading it again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));  // 50%
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    const QImage whole = panel->GetPage().image->image;
    panel->SetInterpolation(Interpolation::Lanczos);
    const QImage lanczos = Resampler::Scale(whole, QSize(32, 24), Interpolation::Lanczos);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScaledImage(), lanczos, kTimeoutMs);
    panel->SetInterpolation(Interpolation::NearestNeighbor);
    const QImage nearest = Resampler::Scale(whole, QSize(32, 24), Interpolation::NearestNeighbor);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScaledImage(), nearest, kTimeoutMs);
    QCOMPARE(backend_->GetReadCount(PathOf(QStringLiteral("002.png")).host), 1);
    QTRY_COMPARE(PixelDifference(Pixels(*panel->viewport()), nearest), QString());
}

void TestPreviewPanel::setInterpolation_enlargedToBilinear_isDrawnFromTheWholeImageAtOnce()
{
    // Enlarged by bicubic beforehand, then by bilinear as it is drawn: at
    // once, without waiting for a scaling.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(128, 96));
    QVERIFY(panel);
    panel->SetInterpolation(Interpolation::Bicubic);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    const QImage bicubic = Pixels(*panel->viewport());
    panel->SetInterpolation(Interpolation::Bilinear);
    QVERIFY(!panel->IsLoadingOriginal());
    const QImage bilinear = Pixels(*panel->viewport());
    QVERIFY(bilinear != bicubic);
    // Back to bicubic: the image scaled for it is still there.
    panel->SetInterpolation(Interpolation::Bicubic);
    QCOMPARE(PixelDifference(Pixels(*panel->viewport()), bicubic), QString());
}

void TestPreviewPanel::setInterpolation_pageFromTheCache_readsItsWholeImageOnce()
{
    // A page from the cache has only its scaled image (方案 B): its whole
    // image is read once, and kept while it is shown; switching on only
    // scales it again (docs/milestones/M8-cache-and-timing.md, 快取的內容).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("002.png"))));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();
    QVERIFY(shown.wait(kTimeoutMs));
    QVERIFY(panel->GetPage().image->image.isNull());
    const QString next = PathOf(QStringLiteral("002.png")).host;
    panel->SetInterpolation(Interpolation::Lanczos);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPage().image->image.size(), QSize(64, 48), kTimeoutMs);
    const QImage whole = panel->GetPage().image->image;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScaledImage(),
                              Resampler::Scale(whole, QSize(32, 24), Interpolation::Lanczos),
                              kTimeoutMs);
    panel->SetInterpolation(Interpolation::Bicubic);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScaledImage(),
                              Resampler::Scale(whole, QSize(32, 24), Interpolation::Bicubic),
                              kTimeoutMs);
    QCOMPARE(backend_->GetReadCount(next), 2);
}

void TestPreviewPanel::setInterpolation_switchedTwiceQuickly_preloadsThePagesAroundOnce()
{
    // The pages around wait until the interpolation stays the same for a
    // moment: switching twice reads them again once, with the last one.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    const ImageCache::Key next = KeyOf(QStringLiteral("002.png"));
    QTRY_VERIFY(panel->GetCache().Contains(next));
    panel->SetInterpolation(Interpolation::Lanczos);
    panel->SetInterpolation(Interpolation::Bicubic);
    QTRY_VERIFY_WITH_TIMEOUT(
        panel->GetCache().Peek(next) != nullptr &&
            panel->GetCache().Peek(next)->interpolation == Interpolation::Bicubic,
        kTimeoutMs);
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCOMPARE(backend_->GetReadCount(PathOf(QStringLiteral("002.png")).host), 2);
}

void TestPreviewPanel::turn_toAPageEnlargedBeyondTheView_isShownWithItsPartInView()
{
    // 放大時的繪製: preloaded with its whole image, the page is shown once
    // its part in view is scaled, not drawn as it is first.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(128, 40));
    QVERIFY(panel);
    panel->SetDisplayMode(DisplayMode::FitWidth);
    panel->SetInterpolation(Interpolation::Lanczos);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    const ImageCache::Key next = KeyOf(QStringLiteral("002.png"));
    QTRY_VERIFY(panel->GetCache().Contains(next));
    QVERIFY(panel->GetCache().Peek(next)->scaled.isNull());  // its whole image only
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageSource(), DebugOverlay::Source::Cache);
    QCOMPARE(panel->GetScaledPart(), QRect(0, 0, 128, 50));
    QVERIFY(!panel->GetScaledImage().isNull());
    QCOMPARE(backend_->GetReadCount(PathOf(QStringLiteral("002.png")).host), 1);
}

void TestPreviewPanel::interpolationActions_followAndChooseIt()
{
    // docs/milestones/M11-interpolation.md, 圖 1: the five, in order, named
    // with how fast and how good they are; the one set checked.
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    const QList<QAction*> actions = panel->GetInterpolationActions();
    QCOMPARE(actions.size(), 5);
    for (qsizetype i = 0; i < actions.size(); ++i) {
        QCOMPARE(actions.at(i)->text(), InterpolationMenuText(kInterpolations.at(i)));
    }
    QVERIFY(actions.at(2)->isChecked());  // bilinear, unless set
    panel->SetInterpolation(Interpolation::Auto);
    QVERIFY(actions.at(0)->isChecked());

    // Chosen from the menu: set, named for a moment, and told to the window.
    QSignalSpy changed(panel.get(), &PreviewPanel::InterpolationChanged);
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    actions.at(4)->trigger();
    QCOMPARE(panel->GetInterpolation(), Interpolation::Lanczos);
    QVERIFY(actions.at(4)->isChecked());
    QCOMPARE(changed.count(), 1);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.first().first().toString(),
             QStringLiteral("Scaling quality: Highest Quality (Lanczos)"));
    // Set by the window (the settings): neither named nor told.
    panel->SetInterpolation(Interpolation::Bicubic);
    QVERIFY(actions.at(3)->isChecked());
    QCOMPARE(changed.count(), 1);
    QCOMPARE(notices.count(), 1);
}

void TestPreviewPanel::keyI_goesThroughTheInterpolationsAndNamesThem()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetInterpolation(Interpolation::Auto);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(Focus(*panel));
    QCOMPARE(panel->GetAction(KeyAction::SwitchInterpolation)->text(),
             QStringLiteral("&Switch Scaling Quality"));
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    QSignalSpy changed(panel.get(), &PreviewPanel::InterpolationChanged);
    const QList<Interpolation> order{Interpolation::NearestNeighbor, Interpolation::Bilinear,
                                     Interpolation::Bicubic, Interpolation::Lanczos,
                                     Interpolation::Auto};
    for (const Interpolation interpolation : order) {
        QTest::keyClick(panel.get(), Qt::Key_I);
        QCOMPARE(panel->GetInterpolation(), interpolation);
        // Named as the menu and the settings name it (M32.5, 待確認問題 6).
        QCOMPARE(notices.last().first().toString(),
                 QStringLiteral("Scaling quality: %1").arg(InterpolationLabel(interpolation)));
    }
    QCOMPARE(changed.count(), 5);
}

void TestPreviewPanel::debugOverlay_interpolation_isShownWithTheScaling()
{
    // docs/milestones/M11-interpolation.md, 效能: with what the page is
    // scaled, what auto chose, the part in view.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));  // 50%
    QVERIFY(panel);
    panel->SetInterpolation(Interpolation::Auto);
    panel->SetDebugOverlayVisible(true);
    const auto* overlay = panel->findChild<DebugOverlay*>();
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QTRY_VERIFY(overlay->GetLines().value(1).contains(QStringLiteral("Scale (Auto: Bilinear) ")));
    panel->SetDisplayMode(DisplayMode::OriginalSize);
    QTRY_VERIFY(overlay->GetLines().value(1).endsWith(QStringLiteral("Not scaled")));
    panel->SetInterpolation(Interpolation::NearestNeighbor);
    panel->SetDisplayMode(DisplayMode::FitWindow);
    panel->resize(128, 40);  // at the width, 128×96: enlarged beyond the view
    panel->SetDisplayMode(DisplayMode::FitWidth);
    QTRY_VERIFY(overlay->GetLines().value(1).endsWith(
        QStringLiteral("Scaled as drawn (Nearest Neighbor)")));
    panel->SetInterpolation(Interpolation::Lanczos);
    QTRY_VERIFY_WITH_TIMEOUT(
        overlay->GetLines().value(1).contains(QStringLiteral("Scale (Lanczos, 128 × 50) ")),
        kTimeoutMs);
}

void TestPreviewPanel::setInterpolation_switchedBackBeforeItIsScaled_keepsWhatIsDrawn()
{
    // Lanczos chosen, then bilinear again before Lanczos's scaling arrives:
    // the page drawn is as bilinear has it, not the scaling no longer asked
    // for (code review).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));  // 50%
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    const QImage bilinear = panel->GetScaledImage();
    {
        const DecodeGate gate(*scheduler_);
        panel->SetInterpolation(Interpolation::Lanczos);
        panel->SetInterpolation(Interpolation::Bilinear);
    }
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(panel->GetScaledImage().cacheKey(), bilinear.cacheKey());
}

void TestPreviewPanel::zoom_shrunkThenEnlarged_isDrawnFromTheWholeImageMeanwhile()
{
    // Shrunk to 50%, then zoomed to 125% with auto (bicubic beforehand):
    // until it is scaled, drawn from its whole image, not the image shrunk
    // stretched (code review).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));
    QVERIFY(panel);
    panel->SetInterpolation(Interpolation::Auto);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    const DecodeGate gate(*scheduler_);
    for (int i = 0; i < 4; ++i) {
        panel->ZoomIn();  // 67%, 75%, 100%, 125%
    }
    QCOMPARE(panel->GetGeometry().GetScale(), 1.25);
    QCOMPARE(panel->GetScaledImage().size(), QSize(32, 24));  // the one before
    QImage expected(panel->viewport()->size(), QImage::Format_RGB32);
    expected.fill(panel->palette().color(QPalette::Base));
    QPainter painter(&expected);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF target = panel->GetGeometry().GetPageRect();
    painter.translate(target.center());
    painter.drawImage(QRectF(QPointF(-target.width() / 2, -target.height() / 2), target.size()),
                      panel->GetPage().image->image);
    painter.end();
    const QString difference = PixelDifference(Pixels(*panel->viewport()), expected);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::resize_toNothingWhileZoomedIn_doesNotScaleTheWholePage()
{
    // Zoomed in to 400% with Lanczos, the view then of no size: nothing is in
    // view to scale, not the whole page (code review).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 24));
    QVERIFY(panel);
    panel->SetInterpolation(Interpolation::Lanczos);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    for (int i = 0; i < 8; ++i) {
        panel->ZoomIn();  // 67% ... 300%, 400%: 256×192
    }
    QCOMPARE(panel->GetGeometry().GetScale(), 4.0);
    // Its part in view, at 400%.
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScaledPart(),
                              panel->GetGeometry().GetPartInView(PageLoader::kPartMargin),
                              kTimeoutMs);
    const QRect part = panel->GetScaledPart();
    panel->resize(0, 0);
    QTRY_VERIFY(!panel->IsWaitingToScale());
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(panel->GetScaledPart(), part);
}

void TestPreviewPanel::preload_arrivingWithAnInterpolationNoLongerChosen_isDropped()
{
    // The page after preloaded with bilinear; nearest neighbour chosen, its
    // preloading read, then bilinear again before it is decoded: arriving,
    // it does not take the place of the page as it is shown (code review).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(32, 32));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("001.jpg")));
    const ImageCache::Key next = KeyOf(QStringLiteral("002.png"));
    const QString next_file = PathOf(QStringLiteral("002.png")).host;
    QTRY_VERIFY(panel->GetCache().Contains(next));
    {
        const DecodeGate gate(*scheduler_);
        panel->SetInterpolation(Interpolation::NearestNeighbor);
        QTRY_COMPARE_WITH_TIMEOUT(backend_->GetReadCount(next_file), 2, kTimeoutMs);
        panel->SetInterpolation(Interpolation::Bilinear);
    }
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(panel->GetCache().Peek(next)->interpolation, Interpolation::Bilinear);
}

namespace {

// A scaler that runs out of memory each time, counting how often it is asked.
std::atomic<int> g_scalings{0};

QImage OutOfMemory(const QImage&, int, QSize, const QRect&, Interpolation, int)
{
    ++g_scalings;
    throw std::bad_alloc();
}

}  // namespace

void TestPreviewPanel::scroll_afterScalingRanOutOfMemory_doesNotScaleAgain()
{
    // Shrunk at the width of 32×10, 32×24, taller than the view: its scaling
    // runs out of memory, it is drawn from its whole image (M7-R3), and
    // scrolling does not ask for it again each time (code review).
    QVERIFY(NavigateAndWait());
    g_scalings = 0;
    PageLoader::SetScaler(&OutOfMemory);
    const auto restore = qScopeGuard([] { PageLoader::SetScaler(nullptr); });
    const auto panel = MakePanel(QSize(32, 10));
    QVERIFY(panel);
    panel->SetDisplayMode(DisplayMode::FitWidth);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Could not scale")));
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Could not scale")));
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(g_scalings.load(), 2);  // loading it, then the panel once
    panel->ScrollDown();
    panel->ScrollUp();
    panel->ScrollDown();
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(g_scalings.load(), 2);
    QVERIFY(panel->GetScaledImage().isNull());
}

void TestPreviewPanel::setInterpolation_pageFromTheCacheShownSmall_isDecodedSmaller()
{
    // At 25%, the JPEG page from the cache has only its scaled image: for
    // another interpolation, its image is read decoded smaller as when it was
    // loaded (16×12), not whole (code review; M8, 縮小解碼).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(16, 16));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(QStringLiteral("001.jpg"))));
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->PreviousPage();
    QVERIFY(shown.wait(kTimeoutMs));
    QVERIFY(panel->GetPage().image->image.isNull());
    panel->SetInterpolation(Interpolation::Lanczos);
    QTRY_VERIFY_WITH_TIMEOUT(!panel->GetPage().image->image.isNull(), kTimeoutMs);
    QCOMPARE(panel->GetPage().image->image.size(), QSize(16, 12));
}

void TestPreviewPanel::animation_damaged_toldAndListed_data()
{
    QTest::addColumn<int>("broken");
    QTest::addColumn<QString>("notice");
    QTest::newRow("cannot play") << 1
                                 << QStringLiteral(
                                        "Frame 2 of the animation is damaged: it cannot be played");
    QTest::newRow("plays the frames before")
        << 3
        << QStringLiteral("Frame 4 of the animation is damaged: only the 3 frames before it play");
}

void TestPreviewPanel::animation_damaged_toldAndListed()
{
    // A frame that cannot be decoded (M24-01): a toast says which frame and
    // what plays, and it goes to the error list (PageFailed()).
    QFETCH(int, broken);
    QFETCH(QString, notice);
    const QString name = QStringLiteral("damaged.webp");
    backend_->AddFolder(kAnimations, {{QStringLiteral("001.gif")},
                                      {QStringLiteral("002.jpg")},
                                      {QStringLiteral("003.webp")},
                                      {name}});
    backend_->AddFile(JoinPath(kAnimations, name), test::WholeFrames(6, broken));
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    QSignalSpy failed(panel.get(), &PreviewPanel::PageFailed);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("cannot be decoded")));
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, name)));
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, kTimeoutMs);
    QCOMPARE(failed.at(0).at(0).value<LoadError>().path, PathIn(kAnimations, name));
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.at(0).at(0).toString(), notice);
}

void TestPreviewPanel::animation_pageShown_playsItsFramesInPlaceOfThePage()
{
    // The animation of the page plays (docs/milestones/M12-animation.md): its
    // frames drawn in place of the page's image, which is its first frame.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));  // 100%: drawn as decoded
    QVERIFY(panel);
    AnimationPlayer& player = panel->GetAnimation();
    player.SetManualClockForTesting([this] { return now_; });
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    QVERIFY(panel->IsAnimated());
    QTRY_VERIFY_WITH_TIMEOUT(player.GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    now_ = player.GetDueMs();
    player.Advance();
    QCOMPARE(player.GetFrameIndex(), 1);
    QImage expected(panel->viewport()->size(), QImage::Format_RGB32);
    expected.fill(panel->palette().color(QPalette::Base));
    QPainter painter(&expected);
    painter.drawImage(panel->GetGeometry().GetPageRect().topLeft(),
                      LoadReference(QStringLiteral("reference/qt-animation-2.png")));
    painter.end();
    const QString difference = PixelDifference(Pixels(*panel->viewport()), expected);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
}

void TestPreviewPanel::animation_stillPage_isNotAnimated()
{
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("002.jpg"))));
    QVERIFY(!panel->IsAnimated());
    QCOMPARE(panel->GetAnimation().GetState(), AnimationPlayer::State::Closed);
}

void TestPreviewPanel::animation_turnedAwayAndBack_playsItsFramesFromTheCache()
{
    // Its frames stay with its page in the cache when it is left; turned
    // back to, they play at once, nothing read or decoded again
    // (記憶體與快取).
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    const VfsPath animation = PathIn(kAnimations, QStringLiteral("001.gif"));
    QVERIFY(ShowAndWait(*panel, animation));
    AnimationPlayer& player = panel->GetAnimation();
    QTRY_VERIFY_WITH_TIMEOUT(player.GetReadyCount() == 5, kTimeoutMs);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("002.jpg"))));
    QVERIFY(!panel->IsAnimated());
    QVERIFY(panel->GetCache().HasFrames(KeyOf(QStringLiteral("001.gif"))));
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    const int reads = backend_->GetReadCount(animation.host);
    QVERIFY(ShowAndWait(*panel, animation));
    QVERIFY(panel->IsAnimated());
    QVERIFY(player.IsFromCache());
    QCOMPARE(player.GetState(), AnimationPlayer::State::Playing);
    QVERIFY(!panel->GetCache().HasFrames(KeyOf(QStringLiteral("001.gif"))));  // playing
    QCOMPARE(panel->GetCache().GetReserved(), player.GetBytes());
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCOMPARE(backend_->GetReadCount(animation.host), reads);
}

void TestPreviewPanel::animation_played_fileReadOnceForItsPage()
{
    // Played from the file as read for its page, not read again: from an
    // archive, that would decompress it again (docs/milestones/
    // M17-rar-7z.md, M12-R5).
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    const VfsPath animation = PathIn(kAnimations, QStringLiteral("001.gif"));
    QVERIFY(ShowAndWait(*panel, animation));
    QVERIFY(panel->IsAnimated());
    AnimationPlayer& player = panel->GetAnimation();
    QTRY_VERIFY_WITH_TIMEOUT(player.GetReadyCount() == 5, kTimeoutMs);
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCOMPARE(backend_->GetReadCount(animation.host), 1);
}

void TestPreviewPanel::animation_zoomed_framesArePreparedForTheNewSize()
{
    // Shrunk, the frames are scaled beforehand as the page is (M11); zoomed,
    // for the new size from then on.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(32, 24));  // 50%
    QVERIFY(panel);
    AnimationPlayer& player = panel->GetAnimation();
    player.SetManualClockForTesting([this] { return now_; });
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("003.webp"))));
    QTRY_VERIFY_WITH_TIMEOUT(player.GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    QCOMPARE(player.GetShownFrame()->image.size(), QSize(32, 24));
    panel->ZoomIn();  // 67%
    const QSize size = panel->GetGeometry().GetScaledSize();
    QCOMPARE(panel->GetFrameTarget().size, size);
    QVERIFY(player.GetTarget() == panel->GetFrameTarget());
    QTRY_VERIFY_WITH_TIMEOUT(player.GetReadyCount() == 5, kTimeoutMs);
    now_ = player.GetDueMs();
    player.Advance();
    QCOMPARE(player.GetShownFrame()->image.size(), size);
}

void TestPreviewPanel::animation_enlargedBeyondTheView_framesAreDrawnAsDecoded()
{
    // Each frame's part in view would be scaled again as it scrolls: drawn
    // from the frame as decoded instead (播放的規則).
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(32, 24));
    QVERIFY(panel);
    panel->SetInterpolation(Interpolation::Lanczos);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    for (int i = 0; i < 8; ++i) {
        panel->ZoomIn();  // 400%: 256×192
    }
    QVERIFY(panel->GetFrameTarget().size.isEmpty());
    QVERIFY(panel->GetAnimation().GetTarget().size.isEmpty());
}

void TestPreviewPanel::animation_clear_keepsTheFramesWithItsPage()
{
    // Back to the thumbnails: the animation stops, its frames stay with its
    // page in the cache.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetAnimation().GetReadyCount() == 5, kTimeoutMs);
    panel->Clear();
    QVERIFY(!panel->IsAnimated());
    QVERIFY(panel->GetCache().HasFrames(KeyOf(QStringLiteral("001.gif"))));
    QCOMPARE(panel->GetCache().GetReserved(), qint64(0));
}

void TestPreviewPanel::animation_windowMinimized_pausesAndPlaysOn()
{
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    AnimationPlayer& player = panel->GetAnimation();
    QTRY_VERIFY_WITH_TIMEOUT(player.GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    panel->setWindowState(Qt::WindowMinimized);
    QCOMPARE(player.GetState(), AnimationPlayer::State::Paused);
    panel->setWindowState(Qt::WindowNoState);
    QVERIFY(player.IsPlaying());
}

void TestPreviewPanel::animation_windowNotShownBySystem_pausesAndPlaysOn()
{
    // M19 (P3): Wayland does not tell the program it was minimized, but the
    // desktop stops showing the window (QWindow::isExposed()): paused so too.
    // Here the window hidden.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    AnimationPlayer& player = panel->GetAnimation();
    QTRY_VERIFY_WITH_TIMEOUT(player.GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    panel->hide();
    QTRY_COMPARE(player.GetState(), AnimationPlayer::State::Paused);
    panel->show();
    QVERIFY(QTest::qWaitForWindowExposed(panel.get()));
    QTRY_VERIFY(player.IsPlaying());
}

void TestPreviewPanel::animation_openedWhileMinimized_playsOnceRestored()
{
    // Opened out of sight (minimized; on Wayland not shown by the system):
    // it does not play until the window is back, as the reading mode's (M19
    // code review: the preview's played and decoded meanwhile).
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    panel->setWindowState(Qt::WindowMinimized);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    QTRY_VERIFY_WITH_TIMEOUT(panel->IsAnimated(), kTimeoutMs);
    AnimationPlayer& player = panel->GetAnimation();
    QVERIFY(!player.IsPlaying());
    panel->setWindowState(Qt::WindowNoState);
    QVERIFY(player.IsPlaying());
}

void TestPreviewPanel::animation_framesLate_saysItWaitsForTheIndicator()
{
    // Waiting for frames for 0.2 s: the loading indicator (圖 5), until the
    // frames are there. The window's, at the bottom left of the content
    // (docs/milestones/M16.5-loading-and-reading-animation.md: test_LoadingIndicator,
    // test_MainWindow); the panel says when.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    AnimationPlayer& player = panel->GetAnimation();
    player.SetManualClockForTesting([this] { return now_; });
    player.SetAutoplay(false);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    QSignalSpy changed(panel.get(), &PreviewPanel::AnimationWaitingChanged);
    {
        const DecodeGate gate(*scheduler_);
        player.Play();
        QVERIFY(!panel->IsAnimationWaiting());
        now_ = AnimationPlayer::kIndicatorDelayMs;
        player.Advance();
        QVERIFY(panel->IsAnimationWaiting());
        QCOMPARE(changed.count(), 1);
    }
    QTRY_VERIFY_WITH_TIMEOUT(player.GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    QVERIFY(!panel->IsAnimationWaiting());
    QCOMPARE(changed.count(), 2);
}

void TestPreviewPanel::animation_pageCacheTooSmall_decodesWhilePlaying()
{
    // The frames do not fit in what the page cache has left: only the next
    // ones are kept.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    panel->SetCacheMaxBytes(4 * 64 * 48 * 4);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("003.webp"))));
    QVERIFY(panel->GetAnimation().IsStreaming());
}

void TestPreviewPanel::animationActions_stillPage_onlyPlayingAndSteppingAreDisabled()
{
    // docs/milestones/M12-animation.md, 介面: on a page that is no animation,
    // playing and the steps are grey; the speeds and the settings are not.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    const QList<KeyAction> playing{KeyAction::ToggleAnimation, KeyAction::NextFrame,
                                   KeyAction::PreviousFrame};
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("002.jpg"))));
    for (const KeyAction action : playing) {
        QVERIFY2(!panel->GetAction(action)->isEnabled(), qPrintable(KeyActionName(action)));
    }
    QVERIFY(panel->GetAction(KeyAction::SpeedUpAnimation)->isEnabled());
    QVERIFY(panel->GetAction(KeyAction::SlowDownAnimation)->isEnabled());
    QVERIFY(panel->GetAnimationAutoplayAction()->isEnabled());
    QVERIFY(panel->GetAnimationLoopAction()->isEnabled());
    for (const QAction* action : panel->GetAnimationSpeedActions()) {
        QVERIFY(action->isEnabled());
    }

    QSignalSpy changed(panel.get(), &PreviewPanel::AnimationChanged);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    QVERIFY(!changed.isEmpty());  // the window shows its controls
    for (const KeyAction action : playing) {
        QVERIFY2(panel->GetAction(action)->isEnabled(), qPrintable(KeyActionName(action)));
    }
    changed.clear();
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("002.jpg"))));
    QVERIFY(!changed.isEmpty());
    QVERIFY(!panel->GetAction(KeyAction::ToggleAnimation)->isEnabled());
}

void TestPreviewPanel::keyP_playsAndPausesAndTheItemSaysWhich()
{
    // P plays and pauses; the item and the toolbar button say which it does,
    // with the icon for it (圖 1).
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    const AnimationPlayer& player = panel->GetAnimation();
    QAction* toggle = panel->GetAction(KeyAction::ToggleAnimation);
    QVERIFY(player.IsPlaying());  // played as shown
    QCOMPARE(toggle->text(), QStringLiteral("P&ause"));
    QCOMPARE(toggle->icon().name(), QStringLiteral("pause"));
    QCOMPARE(toggle->toolTip(), QStringLiteral("Pause (P)"));
    QVERIFY(Focus(*panel));
    QSignalSpy changed(panel.get(), &PreviewPanel::AnimationChanged);
    QTest::keyClick(panel.get(), Qt::Key_P);
    QCOMPARE(player.GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(toggle->text(), QStringLiteral("Pl&ay"));
    QCOMPARE(toggle->icon().name(), QStringLiteral("play"));
    QCOMPARE(toggle->toolTip(), QStringLiteral("Play (P)"));
    QVERIFY(!changed.isEmpty());
    QTest::keyClick(panel.get(), Qt::Key_P);
    QVERIFY(player.IsPlaying());
    QCOMPARE(toggle->text(), QStringLiteral("P&ause"));

    // Another key, or none: the tooltip follows. The animation's group of
    // the preview and the reading mode since M26.5 (設計重點 1.2).
    QVERIFY(shortcuts.SetShortcuts(KeyContext::Animation, KeyAction::ToggleAnimation,
                                   {QKeySequence(Qt::Key_K)}));
    QCOMPARE(toggle->toolTip(), QStringLiteral("Pause (K)"));
    QTest::keyClick(panel.get(), Qt::Key_P);  // no longer its key
    QVERIFY(player.IsPlaying());
    QTest::keyClick(panel.get(), Qt::Key_K);
    QCOMPARE(player.GetState(), AnimationPlayer::State::Paused);
    QTest::keyClick(panel.get(), Qt::Key_K);
    QVERIFY(player.IsPlaying());
    QVERIFY(shortcuts.SetShortcuts(KeyContext::Animation, KeyAction::ToggleAnimation, {}));
    QCOMPARE(toggle->toolTip(), QStringLiteral("Pause"));
}

void TestPreviewPanel::keyPeriodAndComma_stepAFrameAndSayWhich()
{
    // A frame on or back, round at the ends: paused, and a toast says which
    // frame shows once it does (介面).
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetAnimationAutoplay(false);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    const AnimationPlayer& player = panel->GetAnimation();
    QVERIFY(Focus(*panel));
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    QTest::keyClick(panel.get(), Qt::Key_Period);
    QTRY_COMPARE_WITH_TIMEOUT(notices.count(), 1, kTimeoutMs);
    QCOMPARE(player.GetFrameIndex(), 1);
    QCOMPARE(notices.last().first().toString(), QStringLiteral("Frame: 2 / 5"));
    QCOMPARE(player.GetState(), AnimationPlayer::State::Paused);
    QTest::keyClick(panel.get(), Qt::Key_Comma);
    QTRY_COMPARE_WITH_TIMEOUT(notices.count(), 2, kTimeoutMs);
    QCOMPARE(notices.last().first().toString(), QStringLiteral("Frame: 1 / 5"));
    QTest::keyClick(panel.get(), Qt::Key_Comma);
    QTRY_COMPARE_WITH_TIMEOUT(notices.count(), 3, kTimeoutMs);
    QCOMPARE(player.GetFrameIndex(), 4);
    QCOMPARE(notices.last().first().toString(), QStringLiteral("Frame: 5 / 5"));
}

void TestPreviewPanel::keyPeriodPressedOnBeforeDecoded_saysTheFrameItStopsAt()
{
    // PV-03 (M31.5): pressed on faster than the frames are decoded (a key
    // held): those on the way are shown, and the toast said the first of
    // them, short of the one it stops at. It says the last, once shown.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetAnimationAutoplay(false);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    const AnimationPlayer& player = panel->GetAnimation();
    QVERIFY(Focus(*panel));
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    for (int i = 0; i < 3; ++i) {
        QTest::keyClick(panel.get(), Qt::Key_Period);  // before any is decoded
    }
    QTRY_COMPARE_WITH_TIMEOUT(player.GetFrameIndex(), 3, kTimeoutMs);
    QTRY_VERIFY_WITH_TIMEOUT(!notices.isEmpty(), kTimeoutMs);
    QCoreApplication::processEvents();
    QCOMPARE(notices.last().first().toString(), QStringLiteral("Frame: 4 / 5"));
}

void TestPreviewPanel::keyBrackets_changeTheSpeedAndSayIt()
{
    // ] and [ go through the speeds, said in a toast and told to the window
    // (to save it); no further than the fastest and the slowest (播放速度).
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetAnimationSpeed(1.75);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    QVERIFY(Focus(*panel));
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    QSignalSpy saved(panel.get(), &PreviewPanel::AnimationSettingsChanged);
    QTest::keyClick(panel.get(), Qt::Key_BracketRight);  // a quarter faster (M12-01)
    QCOMPARE(panel->GetAnimation().GetSpeed(), 2.0);
    QCOMPARE(notices.last().first().toString(), QStringLiteral("Playback speed: 2\u00D7"));
    QCOMPARE(saved.count(), 1);
    QTest::keyClick(panel.get(), Qt::Key_BracketRight);
    QTest::keyClick(panel.get(), Qt::Key_BracketRight);
    QCOMPARE(panel->GetAnimation().GetSpeed(), 2.5);
    QVERIFY(!panel->GetAction(KeyAction::SpeedUpAnimation)->isEnabled());
    QTest::keyClick(panel.get(), Qt::Key_BracketRight);  // the fastest already
    QCOMPARE(panel->GetAnimation().GetSpeed(), 2.5);
    QCOMPARE(saved.count(), 3);
    QTest::keyClick(panel.get(), Qt::Key_BracketLeft);
    QCOMPARE(panel->GetAnimation().GetSpeed(), 2.25);
    QVERIFY(panel->GetAction(KeyAction::SpeedUpAnimation)->isEnabled());
    QCOMPARE(saved.count(), 4);

    panel->SetAnimationSpeed(0.5);  // the settings: neither said nor saved
    QCOMPARE(saved.count(), 4);
    QTest::keyClick(panel.get(), Qt::Key_BracketLeft);
    QTest::keyClick(panel.get(), Qt::Key_BracketLeft);
    QCOMPARE(panel->GetAnimation().GetSpeed(), 0.25);
    QVERIFY(!panel->GetAction(KeyAction::SlowDownAnimation)->isEnabled());
}

void TestPreviewPanel::keyBackslash_resetsTheSpeedAndSaysIt()
{
    // M12-01: \ goes back to 1x, said and told to the window as the other
    // speeds; grey at 1x already.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QAction* reset = panel->GetAction(KeyAction::ResetAnimationSpeed);
    QCOMPARE(reset->text(), QStringLiteral("Rese&t Speed"));
    QVERIFY(!reset->isEnabled());  // 1x
    panel->SetAnimationSpeed(2.25);
    QVERIFY(reset->isEnabled());
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    QVERIFY(Focus(*panel));
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    QSignalSpy saved(panel.get(), &PreviewPanel::AnimationSettingsChanged);
    QTest::keyClick(panel.get(), Qt::Key_Backslash);
    QCOMPARE(panel->GetAnimation().GetSpeed(), 1.0);
    QCOMPARE(notices.last().first().toString(), QStringLiteral("Playback speed: 1\u00D7"));
    QCOMPARE(saved.count(), 1);
    QVERIFY(!reset->isEnabled());
}

void TestPreviewPanel::animationSpeedActions_followAndSetTheSpeed()
{
    // The speeds of the menu (圖 3): one checked, the player's; chosen, it
    // is said and told to the window, as with the keys.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    const QList<QAction*> speeds = panel->GetAnimationSpeedActions();
    QCOMPARE(speeds.size(), 10);  // 0.25x to 2.5x (M12-01)
    QCOMPARE(speeds.at(3)->text(), QStringLiteral("1\u00D7"));
    QCOMPARE(speeds.at(4)->text(), QStringLiteral("1.25\u00D7"));
    QCOMPARE(speeds.at(9)->text(), QStringLiteral("2.5\u00D7"));
    QVERIFY(speeds.at(3)->isChecked());
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    QSignalSpy saved(panel.get(), &PreviewPanel::AnimationSettingsChanged);
    panel->SetAnimationSpeed(2.0);
    QVERIFY(speeds.at(7)->isChecked());
    QVERIFY(!speeds.at(3)->isChecked());
    QVERIFY(notices.isEmpty());
    QVERIFY(saved.isEmpty());
    speeds.at(9)->trigger();
    QCOMPARE(panel->GetAnimation().GetSpeed(), 2.5);
    QVERIFY(speeds.at(9)->isChecked());
    QCOMPARE(notices.last().first().toString(), QStringLiteral("Playback speed: 2.5\u00D7"));
    QCOMPARE(saved.count(), 1);
}

void TestPreviewPanel::debugOverlay_animation_showsItsLine()
{
    // docs/milestones/M12-animation.md, 效能: the animation's line follows
    // its frames; the frames count in the page cache's use. None on a still
    // page.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    panel->SetDebugOverlayVisible(true);
    const auto* overlay = panel->findChild<DebugOverlay*>();
    AnimationPlayer& player = panel->GetAnimation();
    player.SetManualClockForTesting([this] { return now_; });
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    QTRY_VERIFY_WITH_TIMEOUT(player.GetReadyCount() == 5, kTimeoutMs);
    QTRY_VERIFY(overlay->GetLines().value(3).startsWith(
        QStringLiteral("Animation 1 / 5  All kept 0.1 MB  Decode ")));
    now_ = player.GetDueMs();
    player.Advance();
    QVERIFY2(overlay->GetLines().value(3).startsWith(QStringLiteral("Animation 2 / 5")),
             qPrintable(overlay->GetLines().value(3)));
    QVERIFY(panel->GetCache().GetBytes() >= player.GetBytes());

    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("002.jpg"))));
    QTRY_VERIFY(overlay->GetLines().value(0).startsWith(QStringLiteral("002.jpg")));
    for (const QString& line : overlay->GetLines()) {
        QVERIFY2(!line.startsWith(QLatin1String("Animation")), qPrintable(line));
    }
}

void TestPreviewPanel::animationTooSlow_saysSoInANotice()
{
    // docs/milestones/M12-animation.md, 解碼跟不上時: not played by itself,
    // the notice says how fast, and the key that plays it, if any.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    // No actions yet (the program gives them): no key said.
    emit panel->GetAnimation().TooSlowToPlay(10.0, 4.0);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().first().toString(),
             QStringLiteral("Decoding cannot keep up with this animation (10 frames a second "
                            "needed, about 4 decoded), so it does not play by itself."));
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);  // P plays
    emit panel->GetAnimation().TooSlowToPlay(59.6, 27.1);
    QCOMPARE(notices.count(), 2);
    QCOMPARE(notices.last().first().toString(),
             QStringLiteral("Decoding cannot keep up with this animation (60 frames a second "
                            "needed, about 27 decoded), so it does not play by itself. Press P "
                            "to play it."));
}

void TestPreviewPanel::debugOverlay_framesDecodedAtOnce_sayHowMany()
{
    // docs/milestones/M12-animation.md, 同時解碼: frames each decoded on their
    // own (two whole frames), as many at once as set; the GIF one at a time.
    const QString folder = QStringLiteral("D:/animation-whole");
    backend_->AddFolder(folder, {{QStringLiteral("001.webp")}, {QStringLiteral("002.gif")}});
    backend_->AddFile(JoinPath(folder, QStringLiteral("001.webp")),
                      ReadTestImage(QStringLiteral("webp/animated.webp")));
    backend_->AddFile(JoinPath(folder, QStringLiteral("002.gif")),
                      ReadTestImage(QStringLiteral("qt/animation.gif")));
    QVERIFY(NavigateAndWait(folder));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    panel->SetAnimationFramesAtOnce(3);
    panel->SetDebugOverlayVisible(true);
    const auto* overlay = panel->findChild<DebugOverlay*>();
    QVERIFY(ShowAndWait(*panel, PathIn(folder, QStringLiteral("001.webp"))));
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetAnimation().GetReadyCount() == 2, kTimeoutMs);
    QTRY_VERIFY2(overlay->GetLines().value(3).contains(QStringLiteral(" ms (3 at once)  Scale ")),
                 qPrintable(overlay->GetLines().value(3)));

    QVERIFY(ShowAndWait(*panel, PathIn(folder, QStringLiteral("002.gif"))));
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetAnimation().GetDecodedCount() > 0, kTimeoutMs);
    QTRY_VERIFY(overlay->GetLines().value(3).startsWith(QStringLiteral("Animation ")));
    QVERIFY2(!overlay->GetLines().value(3).contains(QStringLiteral("at once")),
             qPrintable(overlay->GetLines().value(3)));
}

void TestPreviewPanel::animation_pagesAroundNotLoadedYet_areCountedAsThePreloadsKeepThem()
{
    // M12-02: the pages around, not loaded yet, count as large as their
    // preloads keep them (what is drawn, when shrunk), not with the whole
    // image of the page shown too: an animation that fits is all kept.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(32, 24));  // the 64 x 48 pages shrunk
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    const AnimationPlayer& player = panel->GetAnimation();
    QTRY_VERIFY_WITH_TIMEOUT(player.GetReadyCount() == 5, kTimeoutMs);
    // The page around, of the same size, will take what the page shown takes
    // in the cache (what is drawn). Room for it and the frames, but not if
    // it were counted with a whole image of 64 x 48 too. The page shown's
    // own whole image, which it holds, counts once (M18.5, 工作項目 5).
    const qint64 page = panel->GetCache().GetKeptBytes();
    const qint64 frames = player.GetBytes();
    QCOMPARE(panel->GetCache().GetShownBytes(), qint64(64 * 48 * 4));
    panel->SetCacheMaxBytes(page + page + frames + 64 * 48 * 4 + 64 * 48 * 4 / 2);
    QVERIFY(!player.IsStreaming());
    {
        const DecodeGate gate(*scheduler_);  // the page around stays to come
        panel->SetPreloadPages(1);
        QCOMPARE(panel->GetCache().GetKeptMissing(), 1);
        QVERIFY(!player.IsStreaming());
    }
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetCache().GetKeptMissing(), 0, kTimeoutMs);
    QVERIFY(!player.IsStreaming());
}

void TestPreviewPanel::animation_pagesAroundLoaded_roomIsWorkedOutAgainFromWhatTheyTake()
{
    // M12-02: once the pages around are loaded, the room for the frames is
    // what they actually take, here a page of another shape, smaller than
    // estimated from the page shown.
    const QString folder = QStringLiteral("D:/animation-shapes");
    QImage tall(48, 64, QImage::Format_RGB32);
    tall.fill(Qt::gray);
    QByteArray png;
    QBuffer buffer(&png);
    QVERIFY(buffer.open(QIODevice::WriteOnly) && tall.save(&buffer, "PNG"));
    backend_->AddFolder(folder, {{QStringLiteral("001.gif")}, {QStringLiteral("002.png")}});
    backend_->AddFile(JoinPath(folder, QStringLiteral("001.gif")),
                      ReadTestImage(QStringLiteral("qt/animation.gif")));
    backend_->AddFile(JoinPath(folder, QStringLiteral("002.png")), png);
    QVERIFY(NavigateAndWait(folder));
    const auto panel = MakePanel(QSize(32, 24));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndWait(*panel, PathIn(folder, QStringLiteral("001.gif"))));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetCache().GetKeptMissing(), 0, kTimeoutMs);
    QCOMPARE(panel->GetAnimation().GetMemoryLimit(),
             panel->GetCache().GetMaxBytes() - panel->GetCache().GetKeptBytes() -
                 panel->GetCache().GetShownBytes());  // M18.5
}

void TestPreviewPanel::animation_lowMemory_decodedWhilePlaying()
{
    // docs/milestones/M19-linux-cross-platform.md, 系統記憶體不足時: memory
    // low, the frames take no room beyond the pages kept, decoded while the
    // animation plays (M12); all kept again once it is not low. The
    // measurement: an animation's frames kept within a limit near 300 MB.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(32, 24));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kAnimations, QStringLiteral("001.gif"))));
    const AnimationPlayer& player = panel->GetAnimation();
    QTRY_VERIFY_WITH_TIMEOUT(player.GetReadyCount() == 5, kTimeoutMs);
    QVERIFY(!player.IsStreaming());

    panel->SetCacheLowMemory(true);
    QCOMPARE(player.GetMemoryLimit(), 0);
    QVERIFY(player.IsStreaming());
    panel->SetCacheLowMemory(false);
    QVERIFY(player.GetMemoryLimit() > 0);
    QVERIFY(!player.IsStreaming());
}

void TestPreviewPanel::animationAutoplayAndLoopActions_followAndSetThePlayer()
{
    // Checked as the settings have them; checked or not in the menu, the
    // player follows and the window is told (to save them).
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QAction* autoplay = panel->GetAnimationAutoplayAction();
    QAction* loop = panel->GetAnimationLoopAction();
    QVERIFY(autoplay->isCheckable());
    QVERIFY(autoplay->isChecked());  // the defaults
    QVERIFY(loop->isChecked());
    QSignalSpy saved(panel.get(), &PreviewPanel::AnimationSettingsChanged);
    panel->SetAnimationAutoplay(false);
    panel->SetAnimationLoop(false);
    QVERIFY(!autoplay->isChecked());
    QVERIFY(!loop->isChecked());
    QVERIFY(saved.isEmpty());
    autoplay->trigger();
    QVERIFY(panel->GetAnimation().GetAutoplay());
    QCOMPARE(saved.count(), 1);
    loop->trigger();
    QVERIFY(panel->GetAnimation().GetLoop());
    QCOMPARE(saved.count(), 2);
}

void TestPreviewPanel::doublePage_twoPages_sideBySideTheFirstOnTheRight()
{
    // The cover alone, then 2 and 3 side by side, the first on the right: in
    // 400×300, two pages of 30×40 are 200×267 each.
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(5, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 2);
    QCOMPARE(panel->GetPage(0).path, DoublePagePath(1));
    QCOMPARE(panel->GetPage(1).path, DoublePagePath(2));
    QCOMPARE(panel->GetPageIndex(), 1);
    const QImage pixels = Pixels(*panel->viewport());
    QVERIFY(IsAbout(pixels.pixelColor(300, 150), DoublePageColour(1)));
    QVERIFY(IsAbout(pixels.pixelColor(100, 150), DoublePageColour(2)));
}

void TestPreviewPanel::doublePage_brokenPageBesideANarrowOne_errorOnItsHalfOfTheView()
{
    // M16 (the owner): the error of a page that cannot be read takes its
    // side of the view, from the edge to the spine. Its own place is as
    // large as the other page's: a few pixels beside a strip of a webtoon,
    // its path cut off. The cover, then 2 (a strip) on the right and 3, not
    // an image, on the left.
    QVERIFY(NavigateToDoubleFolder({QSize(30, 40), QSize(20, 400), QSize(20, 400)}));
    backend_->AddFile(DoublePagePath(2).host, QByteArray("not an image"));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 2);
    QVERIFY(panel->GetPage(1).error.has_value());
    const QWidget* view = panel->findChild<QWidget*>(QStringLiteral("errorView"));
    QVERIFY(view->isVisible());
    QCOMPARE(view->geometry(), QRect(0, 0, 200, 300));
}

void TestPreviewPanel::doublePage_readingDirectionChanged_errorMovesWithItsPage()
{
    // M23 (the full review): the pages swap sides at once; the error of the
    // page that cannot be read stayed on its side until the view changed
    // otherwise (zoomed, resized, turned). 03.png, not an image, on the left,
    // then on the right.
    QVERIFY(NavigateToDoubleFolder({QSize(30, 40), QSize(20, 400), QSize(20, 400)}));
    backend_->AddFile(DoublePagePath(2).host, QByteArray("not an image"));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    const QWidget* view = panel->findChild<QWidget*>(QStringLiteral("errorView"));
    QCOMPARE(view->geometry(), QRect(0, 0, 200, 300));
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    QCOMPARE(view->geometry(), QRect(200, 0, 200, 300));
    panel->SetReadingDirection(ReadingDirection::RightToLeft);
    QCOMPARE(view->geometry(), QRect(0, 0, 200, 300));
}

void TestPreviewPanel::doublePage_brokenPageZoomedSoThatOnlyItIsInView_errorOverTheView()
{
    // M16 code review: zoomed in, the spine out of view, its side reached
    // past the view, and the error was in its middle, out of view. The
    // cover, then 2 (not an image) on the right and 3: at 800% each page is
    // 800 wide; from the right end (right to left), only 2 is in view.
    QVERIFY(NavigateToDoubleFolder({QSize(100, 140), QSize(100, 140), QSize(100, 140)}));
    backend_->AddFile(DoublePagePath(1).host, QByteArray("not an image"));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 2);
    QVERIFY(panel->GetPage(0).error.has_value());
    panel->SetCustomScale(800);
    panel->SetDisplayMode(DisplayMode::CustomScale);
    const QRectF other = panel->GetGeometry().GetSlotRect(1);
    QVERIFY2(other.right() <= 0, qPrintable(QString::number(other.right())));  // out of view
    const QWidget* view = panel->findChild<QWidget*>(QStringLiteral("errorView"));
    QVERIFY(view->isVisible());
    QCOMPARE(view->geometry(), QRect(0, 0, 400, 300));
}

void TestPreviewPanel::doublePage_brokenPageTurnedAQuarter_errorOnItsHalfAboveOrBelow()
{
    // Turned a quarter, the two pages are one above the other (M16 code
    // review: the error took the right half of the view, over both).
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(3, QSize(30, 40))));
    backend_->AddFile(DoublePagePath(2).host, QByteArray("not an image"));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    QVERIFY(panel->GetPage(1).error.has_value());
    panel->Rotate(1);
    const QRectF failed = panel->GetGeometry().GetSlotRect(1);
    const QRectF other = panel->GetGeometry().GetSlotRect(0);
    QVERIFY(failed.bottom() <= other.top() || other.bottom() <= failed.top());
    const int spine = qRound(failed.top() < other.top() ? (failed.bottom() + other.top()) / 2
                                                        : (other.bottom() + failed.top()) / 2);
    const QRect half =
        failed.top() < other.top() ? QRect(0, 0, 400, spine) : QRect(0, spine, 400, 300 - spine);
    const QWidget* view = panel->findChild<QWidget*>(QStringLiteral("errorView"));
    QVERIFY(view->isVisible());
    QCOMPARE(view->geometry(), half);
}

void TestPreviewPanel::doublePage_leftToRight_theFirstOnTheLeft()
{
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(5, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetReadingDirection(ReadingDirection::LeftToRight);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    const QImage pixels = Pixels(*panel->viewport());
    QVERIFY(IsAbout(pixels.pixelColor(100, 150), DoublePageColour(1)));
    QVERIFY(IsAbout(pixels.pixelColor(300, 150), DoublePageColour(2)));
}

void TestPreviewPanel::doublePage_turning_goesBySpreads()
{
    // [_ 1] [2 3] [4 5]: the cover beside its blank page (M30-16).
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(5, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 2);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->NextPage(); }));
    QCOMPARE(panel->GetPage(0).path, DoublePagePath(1));
    QCOMPARE(panel->GetPage(1).path, DoublePagePath(2));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->NextPage(); }));
    QCOMPARE(panel->GetPageIndex(), 3);
    QCOMPARE(panel->GetPage(1).path, DoublePagePath(4));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->PreviousPage(); }));
    QCOMPARE(panel->GetPageIndex(), 1);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->FirstPage(); }));
    QCOMPARE(panel->GetPageIndex(), 0);
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 2);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->LastPage(); }));
    QCOMPARE(panel->GetPage(0).path, DoublePagePath(3));
}

void TestPreviewPanel::doublePage_goToPage_showsTheSpreadHoldingIt()
{
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(5, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->GoToPage(4); }));
    QCOMPARE(panel->GetPageIndex(), 4);  // the page gone to
    QCOMPARE(panel->GetPage(0).path, DoublePagePath(3));
    QCOMPARE(panel->GetPage(1).path, DoublePagePath(4));
}

void TestPreviewPanel::doublePage_widePage_shownAlone()
{
    // Page 3 is wide: once its header is read, [1] [2] [3] [4 5].
    QVERIFY(NavigateToDoubleFolder(
        {QSize(30, 40), QSize(30, 40), QSize(80, 40), QSize(30, 40), QSize(30, 40)}));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));
    QTRY_COMPARE(panel->GetSpreads().size(), 4);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->GoToPage(2); }));
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 1);
    QCOMPARE(panel->GetPage(0).path, DoublePagePath(2));
}

void TestPreviewPanel::doublePage_pageTurnsOutWide_pairedAgainThePageShownStays()
{
    // Page 3's header not read yet: taken as upright, it goes with page 2;
    // loaded, it is wide, and page 2 is shown alone.
    QVERIFY(NavigateToDoubleFolder(
        {QSize(30, 40), QSize(30, 40), QSize(80, 40), QSize(30, 40), QSize(30, 40)}));
    backend_->BlockHeadRead(DoublePagePath(2));
    const auto unblock = qScopeGuard([this] { backend_->UnblockHeadRead(DoublePagePath(2)); });
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    QTRY_COMPARE(panel->GetGeometry().GetSlotCount(), 1);
    QCOMPARE(panel->GetPage(0).path, DoublePagePath(1));
    QCOMPARE(panel->GetPageIndex(), 1);
}

void TestPreviewPanel::doublePage_off_onePageAgain()
{
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(5, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(2)));
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 2);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->SetDoublePage(false); }));
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 1);
    QCOMPARE(panel->GetPage(0).path, DoublePagePath(2));
    QCOMPARE(panel->GetSpreads().size(), 5);
}

void TestPreviewPanel::toggleShift_doublePage_blankPageBeforeTheFirstPage()
{
    // [1] [2 3] [4 5] [6 7]: at [4 5], a blank page before 4, which goes on
    // the left; then back.
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(7, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(3)));
    QVERIFY(panel->CanShift());
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->ToggleShift(); }));
    QVERIFY(panel->GetGeometry().IsSlotBlank(0));
    QCOMPARE(panel->GetPage(1).path, DoublePagePath(3));
    QVERIFY(!notices.isEmpty());
    QVERIFY2(notices.last().at(0).toString().contains(QLatin1String("4")),
             qPrintable(notices.last().at(0).toString()));
    const QImage pixels = Pixels(*panel->viewport());
    QVERIFY(IsAbout(pixels.pixelColor(100, 150), DoublePageColour(3)));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->ToggleShift(); }));
    QVERIFY(!panel->GetGeometry().IsSlotBlank(0));
    QCOMPARE(panel->GetPage(0).path, DoublePagePath(3));
    QCOMPARE(panel->GetPage(1).path, DoublePagePath(4));
}

void TestPreviewPanel::toggleShift_singlePage_nothing()
{
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(7, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(3)));
    QVERIFY(!panel->CanShift());
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    panel->ToggleShift();
    QVERIFY(notices.isEmpty());
    QCOMPARE(panel->GetSpreads().size(), 7);
}

void TestPreviewPanel::toggleShift_anotherBook_marksGone()
{
    // The marks are for the book being read: gone once another is opened.
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(7, QSize(30, 40))));
    backend_->AddFolder(kDoubleOther, {{QStringLiteral("01.png")}});
    backend_->AddFile(PathIn(kDoubleOther, QStringLiteral("01.png")).host, Png(QSize(30, 40)));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(3)));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->ToggleShift(); }));
    QVERIFY(panel->GetGeometry().IsSlotBlank(0));

    QVERIFY(NavigateAndWait(kDoubleOther));
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleOther, QStringLiteral("01.png"))));
    QVERIFY(NavigateAndWait(kDouble));
    QVERIFY(ShowAndWait(*panel, DoublePagePath(3)));
    QVERIFY(!panel->GetGeometry().IsSlotBlank(0));
    QCOMPARE(panel->GetPage(1).path, DoublePagePath(4));
}

void TestPreviewPanel::doublePage_turnToPreloadedSpread_fromTheCache()
{
    // The next spread is preloaded as it is shown: turned to, from the cache.
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(7, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetPreloadPages(2);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    QTRY_VERIFY(panel->GetCache().Contains(KeyOf(DoublePageName(3))) &&
                panel->GetCache().Contains(KeyOf(DoublePageName(4))));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->NextPage(); }));
    QCOMPARE(panel->GetPage(0).path, DoublePagePath(3));
    QCOMPARE(panel->GetPageSource(), DebugOverlay::Source::Cache);
}

void TestPreviewPanel::doublePageAnimations_playBoth_bothPlayTheirFramesDrawn()
{
    // docs/milestones/M13-double-page.md, 雙頁時的動畫 (both at once, the
    // default): each plays as its frames say, drawn in its page's place; the
    // frames of both count in the page cache's use.
    QVERIFY(NavigateToDoubleAnimations());
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));  // both at 100%
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    const QList<const AnimationPlayer*> players = panel->GetAnimations();
    QCOMPARE(players.size(), 2);
    QCOMPARE(players.at(0)->GetPath(), PathIn(kDoubleAnimations, QStringLiteral("002.gif")));
    QCOMPARE(players.at(1)->GetPath(), PathIn(kDoubleAnimations, QStringLiteral("003.gif")));
    AnimationPlayer& first = panel->GetAnimation(0);
    AnimationPlayer& second = panel->GetAnimation(1);
    QTRY_VERIFY_WITH_TIMEOUT(first.GetState() == AnimationPlayer::State::Playing &&
                                 second.GetState() == AnimationPlayer::State::Playing,
                             kTimeoutMs);
    now_ = std::max(first.GetDueMs(), second.GetDueMs());
    first.Advance();
    second.Advance();
    QCOMPARE(first.GetFrameIndex(), 1);
    QCOMPARE(second.GetFrameIndex(), 1);
    QImage expected(panel->viewport()->size(), QImage::Format_RGB32);
    expected.fill(panel->palette().color(QPalette::Base));
    QPainter painter(&expected);
    const QImage frame = LoadReference(QStringLiteral("reference/qt-animation-2.png"));
    painter.drawImage(panel->GetGeometry().GetSlotRect(0).topLeft(), frame);
    painter.drawImage(panel->GetGeometry().GetSlotRect(1).topLeft(), frame);
    painter.end();
    const QString difference = PixelDifference(Pixels(*panel->viewport()), expected);
    QVERIFY2(difference.isEmpty(), qPrintable(difference));
    QCOMPARE(panel->GetCache().GetReserved(), first.GetBytes() + second.GetBytes());
}

void TestPreviewPanel::doublePageAnimations_playBoth_theLowerPageHasTheRoomFirst()
{
    // Room for the frames of one: the lower page's are all kept, the other's
    // decoded while it plays, in what the first leaves.
    QVERIFY(NavigateToDoubleAnimations());
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    const qint64 frames = 5 * 64 * 48 * 4;
    panel->SetCacheMaxBytes(panel->GetCache().GetKeptBytes() + frames + frames / 2);
    const AnimationPlayer& first = panel->GetAnimation(0);
    const AnimationPlayer& second = panel->GetAnimation(1);
    QVERIFY(!first.IsStreaming());
    QVERIFY(second.IsStreaming());
    QCOMPARE(second.GetMemoryLimit(), first.GetMemoryLimit() - first.GetPlannedBytes());
}

void TestPreviewPanel::doublePageAnimations_playBoth_playedPausedAndSteppedTogether()
{
    // P: both paused while one plays, else both played; a step: each a
    // frame on, both said once shown.
    QVERIFY(NavigateToDoubleAnimations());
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetAnimationAutoplay(false);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    AnimationPlayer& first = panel->GetAnimation(0);
    AnimationPlayer& second = panel->GetAnimation(1);
    QCOMPARE(first.GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(second.GetState(), AnimationPlayer::State::Paused);
    first.Play();
    QVERIFY(panel->IsAnimationPlaying());
    QCOMPARE(panel->GetAction(KeyAction::ToggleAnimation)->text(), QStringLiteral("P&ause"));
    panel->ToggleAnimation();
    QCOMPARE(first.GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(second.GetState(), AnimationPlayer::State::Paused);
    panel->ToggleAnimation();
    QVERIFY(first.IsPlaying());
    QVERIFY(second.IsPlaying());
    QTRY_VERIFY_WITH_TIMEOUT(first.GetReadyCount() == 5 && second.GetReadyCount() == 5, kTimeoutMs);

    panel->ToggleAnimation();
    const int first_frame = first.GetFrameIndex();
    const int second_frame = second.GetFrameIndex();
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    panel->NextAnimationFrame();
    QCOMPARE(first.GetFrameIndex(), (first_frame + 1) % 5);
    QCOMPARE(second.GetFrameIndex(), (second_frame + 1) % 5);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().first().toString(), QStringLiteral("Frames: %1 / 5  %2 / 5")
                                                    .arg((first_frame + 1) % 5 + 1)
                                                    .arg((second_frame + 1) % 5 + 1));
    panel->PreviousAnimationFrame();
    QCOMPARE(first.GetFrameIndex(), first_frame);
    QCOMPARE(second.GetFrameIndex(), second_frame);
}

void TestPreviewPanel::doublePageAnimations_besideAStillPage_playsAsAlone()
{
    // Only one of the two is an animation: as a page alone, whichever side.
    QVERIFY(NavigateToDoubleAnimations());
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("004.png"))));
    QCOMPARE(panel->GetAnimations().size(), 1);
    QVERIFY(!panel->GetAnimation(0).IsOpen());
    AnimationPlayer& player = panel->GetAnimation(1);
    QVERIFY(&panel->GetAnimation() == &player);
    QCOMPARE(player.GetPath(), PathIn(kDoubleAnimations, QStringLiteral("005.gif")));
    QTRY_VERIFY_WITH_TIMEOUT(player.GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    panel->ToggleAnimation();
    QCOMPARE(player.GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(panel->GetAnimationFrameOf(player.GetPath()), player.GetFrameIndex());
    QCOMPARE(panel->GetAnimationFrameOf(PathIn(kDoubleAnimations, QStringLiteral("004.png"))), 0);
}

void TestPreviewPanel::doublePageAnimations_tooSlow_saidOnceForTheTwo()
{
    // Each judged as it is (M12-08); the notice says which page's, and both
    // at once in place of the first. The key is said only where it plays the
    // animation: not while the other plays (it pauses then).
    QVERIFY(NavigateToDoubleAnimations());
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    AnimationPlayer& first = panel->GetAnimation(0);
    AnimationPlayer& second = panel->GetAnimation(1);
    QVERIFY(second.IsPlaying());
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    emit first.TooSlowToPlay(10.0, 4.0);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().first().toString(),
             QStringLiteral("Decoding cannot keep up with the animation of page 2 (10 frames a "
                            "second needed, about 4 decoded), so it does not play by itself."));
    emit second.TooSlowToPlay(20.0, 5.0);
    QCOMPARE(notices.count(), 2);
    QCOMPARE(notices.last().first().toString(),
             QStringLiteral("Decoding cannot keep up with the animations of pages 2 and 3, so "
                            "they do not play by themselves. Press P to play them."));
}

void TestPreviewPanel::doublePageAnimations_turnedAway_bothKeepTheirFrames()
{
    // Left, both stop and their frames stay with their pages in the cache;
    // back, both play from there.
    QVERIFY(NavigateToDoubleAnimations());
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    AnimationPlayer& first = panel->GetAnimation(0);
    AnimationPlayer& second = panel->GetAnimation(1);
    QTRY_VERIFY_WITH_TIMEOUT(first.GetReadyCount() == 5 && second.GetReadyCount() == 5, kTimeoutMs);
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->NextPage(); }));
    QCOMPARE(panel->GetPageIndex(), 3);
    QVERIFY(panel->GetCache().HasFrames(KeyOf(QStringLiteral("002.gif"))));
    QVERIFY(panel->GetCache().HasFrames(KeyOf(QStringLiteral("003.gif"))));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->PreviousPage(); }));
    QCOMPARE(panel->GetAnimations().size(), 2);
    QVERIFY(first.IsFromCache());
    QVERIFY(second.IsFromCache());
}

void TestPreviewPanel::doublePageAnimations_shownAlone_eachPlaysAsAPageAlone()
{
    // "Shown alone": paired as the wide pages are, each animation alone,
    // once known to be one (its header read, or the page loaded).
    QVERIFY(NavigateToDoubleAnimations());
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    PairingOptions options;
    options.wide_page_single = false;
    options.animation_single = true;
    panel->SetPairingOptions(options);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetSpreadPages(), QList<int>{1}, kTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetGeometry().GetSlotCount(), 1, kTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimations().size(), 1, kTimeoutMs);
    QCOMPARE(panel->GetAnimation().GetPath(), PathIn(kDoubleAnimations, QStringLiteral("002.gif")));
    QTRY_VERIFY_WITH_TIMEOUT(
        !panel->GetSpreads().isEmpty() && panel->GetSpreads().size() == 5,  // all alone
        kTimeoutMs);
}

void TestPreviewPanel::doublePageAnimations_inOrder_aRoundEachInTurn()
{
    // "In reading order" (雙頁時的動畫, taking turns): the lower page's plays
    // a round, the other on its first frame; then it stays on its last and
    // the other plays a round; and so on.
    QVERIFY(NavigateToDoubleAnimations());
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    panel->SetAnimationDoublePage(DoublePageAnimation::InOrder);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    AnimationPlayer& first = panel->GetAnimation(0);
    AnimationPlayer& second = panel->GetAnimation(1);
    QVERIFY(first.IsPlaying());
    QCOMPARE(second.GetState(), AnimationPlayer::State::Paused);
    QVERIFY(second.GetShownFrame() == nullptr);  // the page's image, its first frame
    QVERIFY(PlayRound(first));
    QCOMPARE(first.GetFrameIndex(), 4);  // its last stays
    QVERIFY(second.IsPlaying());
    QVERIFY(PlayRound(second));
    QCOMPARE(second.GetFrameIndex(), 4);
    QVERIFY(first.IsPlaying());  // looping (the default): its turn again
    QCOMPARE(second.GetState(), AnimationPlayer::State::Ended);
    QVERIFY(PlayRound(first));
    QVERIFY(second.IsPlaying());
    // The setting as it was: the turns are the panel's.
    QVERIFY(panel->GetAnimationLoop());
}

void TestPreviewPanel::doublePageAnimations_inOrderOneCannotPlay_theOtherPlays_data()
{
    // "In reading order" with an animation that cannot play (its frames
    // after the first cannot be decoded: fewer than two): no more turns, the
    // other plays as one alone does (docs/milestones/M24-core-fixes.md).
    QTest::addColumn<QString>("cannot_play");
    QTest::newRow("the lower page's, whose turn is first") << QStringLiteral("002.gif");
    QTest::newRow("the other, after the lower page's round") << QStringLiteral("003.gif");
}

void TestPreviewPanel::doublePageAnimations_inOrderOneCannotPlay_theOtherPlays()
{
    QFETCH(QString, cannot_play);
    QVERIFY(NavigateToDoubleAnimations());
    backend_->AddFile(JoinPath(kDoubleAnimations, cannot_play), test::WholeFrames(6, 1));
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    panel->SetAnimationDoublePage(DoublePageAnimation::InOrder);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    AnimationPlayer& first = panel->GetAnimation(0);
    AnimationPlayer& second = panel->GetAnimation(1);
    if (cannot_play == QLatin1String("002.gif")) {
        QTRY_VERIFY_WITH_TIMEOUT(second.IsPlaying(), kTimeoutMs);
        return;
    }
    QVERIFY(PlayRound(first));
    QTRY_VERIFY_WITH_TIMEOUT(first.IsPlaying(), kTimeoutMs);  // on its own, looping
}

void TestPreviewPanel::doublePageAnimations_inOrderChosenOnceOneCannotPlay_theOtherPlays()
{
    // "In reading order" chosen while the two are shown, one of them found
    // by then to have nothing to play (played together first): its frames
    // from the cache tell it at once, and the other plays as one alone does
    // (M24-02: it waited for a turn that never came, on its first frame).
    QVERIFY(NavigateToDoubleAnimations());
    backend_->AddFile(JoinPath(kDoubleAnimations, QStringLiteral("002.gif")),
                      test::WholeFrames(6, 1));
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    AnimationPlayer& first = panel->GetAnimation(0);
    AnimationPlayer& second = panel->GetAnimation(1);
    QTRY_VERIFY_WITH_TIMEOUT(!first.CanPlay(), kTimeoutMs);
    QTRY_VERIFY_WITH_TIMEOUT(second.IsPlaying(), kTimeoutMs);

    panel->SetAnimationDoublePage(DoublePageAnimation::InOrder);
    QVERIFY(!first.CanPlay());
    QTRY_VERIFY_WITH_TIMEOUT(second.IsPlaying(), kTimeoutMs);
}

void TestPreviewPanel::doublePageAnimations_inOrderWithoutLooping_eachPlaysOnce()
{
    QVERIFY(NavigateToDoubleAnimations());
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    panel->SetAnimationDoublePage(DoublePageAnimation::InOrder);
    panel->SetAnimationLoop(false);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    AnimationPlayer& first = panel->GetAnimation(0);
    AnimationPlayer& second = panel->GetAnimation(1);
    QVERIFY(PlayRound(first));
    QVERIFY(PlayRound(second));
    QCOMPARE(first.GetState(), AnimationPlayer::State::Ended);
    QVERIFY(!panel->IsAnimationPlaying());
    // Played again: the lower page's first, from its first frame.
    panel->ToggleAnimation();
    QVERIFY(first.IsPlaying());
    QCOMPARE(second.GetState(), AnimationPlayer::State::Ended);
}

void TestPreviewPanel::doublePageAnimations_inOrder_playedAndSteppedInTurn()
{
    // P and the steps: the one whose turn it is.
    QVERIFY(NavigateToDoubleAnimations());
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    panel->SetAnimationDoublePage(DoublePageAnimation::InOrder);
    panel->SetAnimationAutoplay(false);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    AnimationPlayer& first = panel->GetAnimation(0);
    AnimationPlayer& second = panel->GetAnimation(1);
    QCOMPARE(first.GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(second.GetState(), AnimationPlayer::State::Paused);
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    panel->NextAnimationFrame();
    QTRY_COMPARE_WITH_TIMEOUT(first.GetFrameIndex(), 1, kTimeoutMs);
    QCOMPARE(second.GetFrameIndex(), 0);
    QTRY_COMPARE(notices.count(), 1);
    QCOMPARE(notices.last().first().toString(), QStringLiteral("Frames: 2 / 5  1 / 5"));
    panel->ToggleAnimation();
    QVERIFY(first.IsPlaying());
    QCOMPARE(second.GetState(), AnimationPlayer::State::Paused);
    QVERIFY(PlayRound(first));
    QVERIFY(second.IsPlaying());
    panel->ToggleAnimation();
    QCOMPARE(second.GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(first.GetState(), AnimationPlayer::State::Ended);
    panel->ToggleAnimation();
    QVERIFY(second.IsPlaying());
}

void TestPreviewPanel::doublePageAnimations_inOrderSteppedOneCannotPlay_theOtherStepped()
{
    // "In reading order", autoplay off: the lower page's found not to play as
    // it is stepped (its second frame damaged): no more turns, P and the
    // steps work on the other (M31.5, IMP-02; M24-02 when found playing).
    QVERIFY(NavigateToDoubleAnimations());
    backend_->AddFile(JoinPath(kDoubleAnimations, QStringLiteral("002.gif")),
                      test::WholeFrames(6, 1));
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    panel->SetAnimationDoublePage(DoublePageAnimation::InOrder);
    panel->SetAnimationAutoplay(false);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    AnimationPlayer& first = panel->GetAnimation(0);
    AnimationPlayer& second = panel->GetAnimation(1);
    QVERIFY(first.CanPlay());  // not known yet
    panel->NextAnimationFrame();
    QTRY_VERIFY_WITH_TIMEOUT(!first.CanPlay(), kTimeoutMs);
    QCOMPARE(second.GetState(), AnimationPlayer::State::Paused);  // autoplay is off
    QCOMPARE(second.GetFrameIndex(), 0);
    panel->NextAnimationFrame();
    QTRY_COMPARE_WITH_TIMEOUT(second.GetFrameIndex(), 1, kTimeoutMs);
    panel->ToggleAnimation();
    QVERIFY(second.IsPlaying());
}

void TestPreviewPanel::doublePageAnimations_inOrder_secondJudgedAtItsFirstTurn()
{
    // Taking turns by themselves, each is judged at its first turn (M12-08):
    // the second's frames decoding slower than they play, it stays on its
    // first frame, the turns stop, and the notice says so.
    QVERIFY(NavigateToDoubleAnimations());
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    panel->SetAnimationDoublePage(DoublePageAnimation::InOrder);
    panel->SetAnimationStopWhenTooSlow(true);
    // Room for the two pages and four frames: both decoded while they play.
    const qint64 page = 64 * 48 * 4;
    panel->SetCacheMaxBytes(2 * page + 4 * page);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    AnimationPlayer& first = panel->GetAnimation(0);
    AnimationPlayer& second = panel->GetAnimation(1);
    QVERIFY(first.IsStreaming());
    QVERIFY(second.IsStreaming());
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    QSignalSpy too_slow(&second, &AnimationPlayer::TooSlowToPlay);
    // Its round but the last frame, then the second's turn while its frames
    // wait, and they take 0.5 s.
    while (first.GetFrameIndex() < 4 || first.GetState() != AnimationPlayer::State::Playing) {
        QVERIFY(QTest::qWaitFor(
            [&first] { return first.GetState() == AnimationPlayer::State::Playing; }, kTimeoutMs));
        if (first.GetFrameIndex() < 4) {
            now_ = std::max(now_, first.GetDueMs());
            first.Advance();
        }
    }
    {
        const DecodeGate gate(*scheduler_);
        now_ = std::max(now_, first.GetDueMs());
        first.Advance();
        QCOMPARE(first.GetState(), AnimationPlayer::State::Ended);
        QVERIFY(second.IsPlaying());
        QVERIFY(QTest::qWaitFor([&second] { return second.GetDecodingCount() > 0; }, kTimeoutMs));
        now_ += 500;
    }
    QTRY_COMPARE_WITH_TIMEOUT(too_slow.count(), 1, kTimeoutMs);
    QCOMPARE(second.GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(first.GetState(), AnimationPlayer::State::Ended);
    QVERIFY(!panel->IsAnimationPlaying());
    QVERIFY(!notices.isEmpty());
    QCOMPARE(notices.last().first().toString(),
             QStringLiteral("Decoding cannot keep up with the animation of page 3 (10 frames a "
                            "second needed, about 4 decoded), so it does not play by itself."));
}

void TestPreviewPanel::doublePageAnimations_modeChanged_theTwoShownPlayAsItSays()
{
    // Set meanwhile: the two shown play as it says now, their frames kept.
    QVERIFY(NavigateToDoubleAnimations());
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    AnimationPlayer& first = panel->GetAnimation(0);
    AnimationPlayer& second = panel->GetAnimation(1);
    QTRY_VERIFY_WITH_TIMEOUT(first.GetReadyCount() == 5 && second.GetReadyCount() == 5, kTimeoutMs);
    QVERIFY(second.IsPlaying());
    panel->SetAnimationDoublePage(DoublePageAnimation::InOrder);
    QVERIFY(first.IsPlaying());
    QCOMPARE(second.GetState(), AnimationPlayer::State::Paused);
    QVERIFY(first.IsFromCache());
    QVERIFY(second.IsFromCache());
    panel->SetAnimationDoublePage(DoublePageAnimation::PlayBoth);
    QVERIFY(first.IsPlaying());
    QVERIFY(second.IsPlaying());
}

void TestPreviewPanel::debugOverlay_doublePage_showsBothPagesAndTheSizesRead()
{
    // docs/milestones/M13-double-page.md: both pages, in their order, and
    // how many sizes are known; the blank page has no lines.
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(5, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    panel->SetDebugOverlayVisible(true);
    const auto* overlay = panel->findChild<DebugOverlay*>();
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    QTRY_VERIFY(overlay->GetLines().contains(QStringLiteral("Sizes read 5 / 5")) &&
                overlay->GetLines().value(4).startsWith(QStringLiteral("Turn ")) &&
                !overlay->GetLines().value(4).contains(QStringLiteral("—")));
    QStringList lines = overlay->GetLines();
    QVERIFY2(lines.value(0).startsWith(DoublePageName(1)), qPrintable(lines.join(u'\n')));
    QVERIFY2(lines.value(2).startsWith(DoublePageName(2)), qPrintable(lines.join(u'\n')));
    QVERIFY2(lines.value(4).startsWith(QStringLiteral("Turn ")), qPrintable(lines.join(u'\n')));
    QVERIFY2(lines.value(4).endsWith(QStringLiteral(" ms (read, read)")),
             qPrintable(lines.join(u'\n')));

    // A blank page before page 2: page 2 alone beside it.
    panel->ToggleShift();
    QTRY_VERIFY(panel->GetGeometry().IsSlotBlank(0));
    QTRY_VERIFY(overlay->GetLines().value(0).startsWith(DoublePageName(1)));
    lines = overlay->GetLines();
    QVERIFY2(lines.value(2).startsWith(QStringLiteral("Turn ")), qPrintable(lines.join(u'\n')));
}

void TestPreviewPanel::doublePage_turnedToAPageAlone_theOtherSlotIsNotWaitedFor()
{
    // Code review: turned from a spread still loading to a page alone, what
    // the other slot was loading is dropped; nothing is loading once the
    // page shows (the pages around are preloaded then).
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(5, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));  // the cover, alone
    backend_->BlockRead(DoublePagePath(2));
    const auto unblock = qScopeGuard([this] {
        backend_->UnblockRead(DoublePagePath(2));
        scheduler_->WaitForIdle(kTimeoutMs);
    });
    panel->NextPage();  // 2 and 3: page 3 waits
    QVERIFY(panel->IsLoading());
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->PreviousPage(); }));
    QCOMPARE(panel->GetSpreadPages(), QList<int>{0});
    QVERIFY(!panel->IsLoading());
}

void TestPreviewPanel::debugOverlay_loadedAgainWithoutATurn_saysWhereThePagesCameFrom()
{
    // Code review: loaded again without a turn (D, paired again), where each
    // page came from is that load's, not the turn's before.
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(5, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDebugOverlayVisible(true);
    const auto* overlay = panel->findChild<DebugOverlay*>();
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    QVERIFY(ShowAndWait(*panel, DoublePagePath(2)));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->PreviousPage(); }));
    QTRY_VERIFY(overlay->GetLines().value(2).endsWith(QStringLiteral(" ms (cache)")));
    panel->ClearCache();
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->SetDoublePage(true); }));
    QTRY_VERIFY2(overlay->GetLines().value(4).endsWith(QStringLiteral(" ms (read, read)")),
                 qPrintable(overlay->GetLines().join(u'\n')));
}

void TestPreviewPanel::doublePage_thumbnailMode_readsNoSizes()
{
    // Left for the thumbnails, the sizes are read no more, also of the
    // folders listed there (code review); back at a page, they are.
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(5, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    panel->Clear();
    const QString other = QStringLiteral("D:/double other folder");
    backend_->AddFolder(other, {{QStringLiteral("01.png")}, {QStringLiteral("02.png")}});
    for (const QString& name : {QStringLiteral("01.png"), QStringLiteral("02.png")}) {
        backend_->AddFile(JoinPath(other, name), Png(QSize(30, 40)));
    }
    QVERIFY(NavigateAndWait(other));
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::processEvents();
    QCOMPARE(backend_->GetHeadReadCount(JoinPath(other, QStringLiteral("02.png"))), 0);
    QVERIFY(ShowAndWait(*panel, PathIn(other, QStringLiteral("01.png"))));
    QTRY_COMPARE(backend_->GetHeadReadCount(JoinPath(other, QStringLiteral("02.png"))), 1);
}

void TestPreviewPanel::doublePage_listedAgain_readsTheSizesAroundThePageShownFirst()
{
    // Code review: listed again with pages put before the page shown, the
    // sizes are read from around where it is now, not where it was.
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(5, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(3)));  // 04.png
    QTRY_COMPARE(backend_->GetHeadReadCount(DoublePagePath(4)), 1);
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    // 20 pages put before it: it is the 24th; those after it are new too.
    QList<FakeBackend::Entry> entries;
    for (int i = 0; i < 20; ++i) {
        const QString name = QStringLiteral("00 %1.png").arg(i, 2, 10, QLatin1Char('0'));
        entries.append({name});
        backend_->AddFile(JoinPath(kDouble, name), Png(QSize(30, 40)));
    }
    for (int i = 0; i < 5; ++i) {
        entries.append({DoublePageName(i)});
    }
    for (int i = 0; i < 10; ++i) {
        const QString name = QStringLiteral("10 %1.png").arg(i, 2, 10, QLatin1Char('0'));
        entries.append({name});
        backend_->AddFile(JoinPath(kDouble, name), Png(QSize(30, 40)));
    }
    backend_->AddFolder(kDouble, entries);
    const qsizetype reads = backend_->GetHeadReads().size();
    QSignalSpy listed(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(listed.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageIndex(), 23);
    QTRY_VERIFY(backend_->GetHeadReads().size() > reads);
    // The first read after: one of the pages after it (25th and on), unknown.
    QCOMPARE(backend_->GetHeadReads().at(reads).GetName(), QStringLiteral("10 00.png"));
}

void TestPreviewPanel::doublePage_optionsChangedWhileLoading_theSpreadLoadingStays()
{
    // Code review: the rules changed while the spread asked for loads, and
    // it is still the one holding the page: its pages are not asked for
    // again. Here 4 is wide: alone, or beside 5 once wide pages pair.
    QList<QSize> sizes(6, QSize(30, 40));
    sizes[3] = QSize(60, 40);
    QVERIFY(NavigateToDoubleFolder(sizes));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));
    QTRY_COMPARE(backend_->GetHeadReadCount(DoublePagePath(3)), 1);  // known to be wide
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    backend_->BlockRead(DoublePagePath(2));
    const auto unblock = qScopeGuard([this] {
        backend_->UnblockRead(DoublePagePath(2));
        scheduler_->WaitForIdle(kTimeoutMs);
    });
    QSignalSpy shown(panel.get(), &PreviewPanel::PageShown);
    panel->NextPage();  // 2 and 3: page 3 waits
    QTRY_COMPARE(backend_->GetReadCount(DoublePagePath(2)), 1);
    PairingOptions options;
    options.wide_page_single = false;
    panel->SetPairingOptions(options);  // 4 and 5 paired; 2 and 3 as they were
    QCOMPARE(panel->GetSpreads().size(), 4);
    backend_->UnblockRead(DoublePagePath(2));
    QVERIFY(shown.wait(kTimeoutMs));
    QCOMPARE(panel->GetSpreadPages(), (QList<int>{1, 2}));
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCOMPARE(backend_->GetReadCount(DoublePagePath(2)), 1);
}

void TestPreviewPanel::doublePageAnimations_shownAloneChosen_theSpreadShownChanges()
{
    // "Shown alone" chosen while two animations are side by side: each
    // alone at once (they are known to be animations, loaded).
    QVERIFY(NavigateToDoubleAnimations());
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, PathIn(kDoubleAnimations, QStringLiteral("002.gif"))));
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 2);
    PairingOptions options;
    options.wide_page_single = false;
    options.animation_single = true;
    panel->SetPairingOptions(options);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetGeometry().GetSlotCount(), 1, kTimeoutMs);
    QCOMPARE(panel->GetSpreadPages(), QList<int>{1});
}

void TestPreviewPanel::doublePageAnimations_oneFrameOutOfTheCache_pairedAsLoaded()
{
    // "Shown alone": an animation of one frame (past what the header's read
    // reads) is one by its header until it is loaded, then a page as any
    // other; out of the cache, still (M24: paired by its header again).
    const QString folder = QStringLiteral("D:/one frame");
    const QByteArray png = Png(QSize(64, 48));
    QList<FakeBackend::Entry> entries;
    for (const QString& name :
         {QStringLiteral("001.png"), QStringLiteral("002.webp"), QStringLiteral("003.png"),
          QStringLiteral("004.png"), QStringLiteral("005.png")}) {
        entries.append({name});
        backend_->AddFile(JoinPath(folder, name), name.endsWith(QLatin1String(".webp"))
                                                      ? test::LargeOneFrameAnimation()
                                                      : png);
    }
    backend_->AddFolder(folder, entries);
    QVERIFY(NavigateAndWait(folder));
    const auto panel = MakeDoubleAnimationPanel(QSize(128, 48));
    QVERIFY(panel);
    PairingOptions options;
    options.wide_page_single = false;
    options.animation_single = true;
    panel->SetPairingOptions(options);
    QVERIFY(ShowAndWait(*panel, PathIn(folder, QStringLiteral("001.png"))));
    // The headers read: the cover, the animation, 3 and 4, 5.
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetSpreads().size(), 4, kTimeoutMs);
    QVERIFY(ShowAndWait(*panel, PathIn(folder, QStringLiteral("002.webp"))));
    // Loaded, of one frame: with 3, shown.
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetSpreadPages(), (QList<int>{1, 2}), kTimeoutMs);
    QTRY_VERIFY_WITH_TIMEOUT(!panel->IsLoading() && panel->GetGeometry().GetSlotCount() == 2,
                             kTimeoutMs);
    const QList<Spread> loaded = panel->GetSpreads();
    QCOMPARE(loaded.size(), 3);

    panel->ClearCache();
    QVERIFY(ShowAndWait(*panel, PathIn(folder, QStringLiteral("005.png"))));  // paired again
    QCOMPARE(panel->GetSpreads().size(), 3);
    QVERIFY(panel->GetSpreads() == loaded);
    QCOMPARE(panel->GetSpreadPages(), (QList<int>{3, 4}));
}

void TestPreviewPanel::doublePage_shiftAfter_blankPageAfterTheFirstPageOfTheSpread()
{
    // M13-01 (插入下一頁): the blank page after the spread's first page, it
    // on the right and the blank page on the left; again, gone. A page has
    // one side: the other replaces it.
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(8, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));  // 2 and 3
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    QVERIFY(panel->CanShift(PreviewPanel::BlankSide::After));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->ToggleShift(PreviewPanel::BlankSide::After); }));
    QCOMPARE(panel->GetSpreadPages(), QList<int>{1});
    QVERIFY(panel->GetGeometry().IsSlotBlank(1));
    QCOMPARE(notices.last().first().toString(), QStringLiteral("A blank page after page 2"));
    QCOMPARE(panel->GetSpreads().size(), 5);  // [1] [2 _] [3 4] [5 6] [7 8]
    QCOMPARE(panel->GetSpreads().at(2), (Spread{.first_page = 2, .page_count = 2}));

    QVERIFY(TurnAndWait(*panel, [&panel] { panel->ToggleShift(PreviewPanel::BlankSide::Before); }));
    QVERIFY(panel->GetGeometry().IsSlotBlank(0));  // [_ 2]
    QCOMPARE(notices.last().first().toString(), QStringLiteral("A blank page before page 2"));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->ToggleShift(PreviewPanel::BlankSide::After); }));
    QVERIFY(panel->GetGeometry().IsSlotBlank(1));  // [2 _] again
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->ToggleShift(PreviewPanel::BlankSide::After); }));
    QCOMPARE(panel->GetSpreadPages(), (QList<int>{1, 2}));
    QCOMPARE(notices.last().first().toString(),
             QStringLiteral("No blank page after page 2 any more"));
}

void TestPreviewPanel::doublePage_shiftAfter_aPageAloneHasItWithTheNextPage()
{
    // After the cover (beside its own blank page, M30-16), the blank page
    // pairs with the next page: [_ 1] [_ 2] [3 4]. Before the cover, Shift+D
    // takes the cover's blank page away (M30-16). After a spread before
    // another spread, the blank page would be alone.
    QList<QSize> sizes(6, QSize(30, 40));
    sizes[3] = QSize(60, 40);
    sizes[4] = QSize(60, 40);
    QVERIFY(NavigateToDoubleFolder(sizes));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));
    QVERIFY(panel->CanShift(PreviewPanel::BlankSide::Before));  // the cover's blank page
    QVERIFY(panel->CanShift(PreviewPanel::BlankSide::After));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->ToggleShift(PreviewPanel::BlankSide::After); }));
    QCOMPARE(panel->GetSpreadPages(), QList<int>{0});
    QCOMPARE(panel->GetSpreads().at(1),
             (Spread{.first_page = 1, .page_count = 1, .blank_slot = 0}));

    QVERIFY(ShowAndWait(*panel, DoublePagePath(3)));  // 4, a spread, before 5, another
    QTRY_VERIFY_WITH_TIMEOUT(!panel->CanShift(PreviewPanel::BlankSide::After), kTimeoutMs);
    QVERIFY(!panel->CanShift(PreviewPanel::BlankSide::Before));
}

void TestPreviewPanel::doublePage_shiftBeforeWithTheBlankAfterThePageBefore_notAvailable()
{
    // Code review: after the cover's blank page, [1] [_ 2]; a blank page
    // before page 2 too would be beside it, left out, and change nothing: not
    // marked (the mark would show once the cover's is taken back).
    QVERIFY(NavigateToDoubleFolder(QList<QSize>(6, QSize(30, 40))));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->ToggleShift(PreviewPanel::BlankSide::After); }));
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));  // [_ 2]
    QVERIFY(panel->GetGeometry().IsSlotBlank(0));
    const QList<Spread> spreads = panel->GetSpreads();
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);

    QVERIFY(!panel->CanShift(PreviewPanel::BlankSide::Before));
    panel->ToggleShift(PreviewPanel::BlankSide::Before);
    QCOMPARE(notices.count(), 0);
    QCOMPARE(panel->GetSpreads(), spreads);

    // The cover's taken back: no blank page left.
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->ToggleShift(PreviewPanel::BlankSide::After); }));
    QCOMPARE(panel->GetSpreads().at(1), (Spread{.first_page = 1, .page_count = 2}));
}

void TestPreviewPanel::doublePage_shiftAfterWithTheBlankBeforeTheNextPage_notAvailable()
{
    // Code review: the page after a wide page (alone) has a blank page before
    // it, [3] [_ 4]; one after the wide page too would be beside it, left out:
    // not marked, as above.
    QList<QSize> sizes(6, QSize(30, 40));
    sizes[2] = QSize(60, 40);
    QVERIFY(NavigateToDoubleFolder(sizes));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(3)));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetSpreads().size(), 5, kTimeoutMs);  // [1] [2] [3] [4 5] [6]
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->ToggleShift(PreviewPanel::BlankSide::Before); }));
    QVERIFY(ShowAndWait(*panel, DoublePagePath(2)));  // [3], then [_ 4]
    QCOMPARE(panel->GetSpreads().at(3),
             (Spread{.first_page = 3, .page_count = 1, .blank_slot = 0}));
    const QList<Spread> spreads = panel->GetSpreads();
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);

    QVERIFY(!panel->CanShift(PreviewPanel::BlankSide::After));
    panel->ToggleShift(PreviewPanel::BlankSide::After);
    QCOMPARE(notices.count(), 0);
    QCOMPARE(panel->GetSpreads(), spreads);

    // Page 4's taken back: no blank page left.
    QVERIFY(ShowAndWait(*panel, DoublePagePath(3)));
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->ToggleShift(PreviewPanel::BlankSide::Before); }));
    QCOMPARE(panel->GetSpreads().at(3), (Spread{.first_page = 3, .page_count = 2}));
}

void TestPreviewPanel::doublePage_coverAndWidePageActions_toggleTheRules()
{
    // M13-02: the cover alone (C) and the wide pages alone (W), checkable,
    // as the settings have them; chosen, the pages are paired again at once,
    // a notice says so and the window is told (to save them). Set from the
    // settings, nothing is said.
    QList<QSize> sizes(6, QSize(30, 40));
    sizes[3] = QSize(60, 40);
    QVERIFY(NavigateToDoubleFolder(sizes));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetDoublePage(true);
    QAction* cover = panel->GetAction(KeyAction::ToggleFirstPageSingle);
    QAction* wide = panel->GetAction(KeyAction::ToggleWidePageSingle);
    QVERIFY(cover->isCheckable());
    QVERIFY(wide->isCheckable());
    QVERIFY(cover->isChecked());
    QVERIFY(wide->isChecked());
    QCOMPARE(cover->text(), QStringLiteral("&Cover Alone"));
    QCOMPARE(wide->text(), QStringLiteral("Wide Pages A&lone"));
    QVERIFY(ShowAndWait(*panel, DoublePagePath(0)));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetSpreads().size(), 4, kTimeoutMs);  // [1] [2 3] [4] [5 6]
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    QSignalSpy chosen(panel.get(), &PreviewPanel::PairingOptionsChosen);

    QVERIFY(TurnAndWait(*panel, [cover] { cover->trigger(); }));
    QVERIFY(!panel->GetPairingOptions().first_page_single);
    QVERIFY(!cover->isChecked());
    QCOMPARE(panel->GetSpreadPages(), (QList<int>{0, 1}));  // [1 2] [3] [4] [5 6]
    QCOMPARE(notices.last().first().toString(), QStringLiteral("Cover alone: off"));
    QCOMPARE(chosen.count(), 1);

    wide->trigger();
    QVERIFY(!panel->GetPairingOptions().wide_page_single);
    QCOMPARE(panel->GetSpreads().size(), 3);  // [1 2] [3 4] [5 6]
    QCOMPARE(notices.last().first().toString(), QStringLiteral("Wide pages alone: off"));
    QCOMPARE(chosen.count(), 2);

    // From the settings: checked as they say, nothing said or told.
    PairingOptions options;
    panel->SetPairingOptions(options);
    QVERIFY(cover->isChecked());
    QVERIFY(wide->isChecked());
    QCOMPARE(notices.count(), 2);
    QCOMPARE(chosen.count(), 2);
    // Also in the single page (they apply in the double page).
    panel->SetDoublePage(false);
    QVERIFY(cover->isEnabled());
    QVERIFY(wide->isEnabled());
}

void TestPreviewPanel::doublePage_widePageRatioChanged_pairedAgainAtOnce()
{
    // M27 (設計重點 4): the threshold set (from the settings), the pages are
    // paired again by it at once, and the spread now holding the page gone
    // to is shown; W keeps it. Page 3 is 1.10 wide: alone at 1.00, beside
    // page 2 at 1.30, and at 1.10 (as wide as it, not wider).
    QList<QSize> sizes(6, QSize(30, 40));
    sizes[2] = QSize(44, 40);
    QVERIFY(NavigateToDoubleFolder(sizes));
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetDoublePage(true);
    QVERIFY(ShowAndWait(*panel, DoublePagePath(1)));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetSpreads().size(), 5, kTimeoutMs);  // [1] [2] [3] [4 5] [6]
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetGeometry().GetSlotCount(), 1, kTimeoutMs);
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QTRY_VERIFY(!panel->IsLoading());

    QVERIFY(TurnAndWait(
        *panel, [&panel] { panel->SetPairingOptions(PairingOptions{.wide_page_percent = 130}); }));
    QCOMPARE(panel->GetSpreads().size(), 4);  // [1] [2 3] [4 5] [6]
    QCOMPARE(panel->GetSpreadPages(), (QList<int>{1, 2}));
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 2);
    panel->SetPairingOptions(PairingOptions{.wide_page_percent = 110});
    QCOMPARE(panel->GetSpreads().size(), 4);
    QVERIFY(!panel->IsLoading());

    // W: the wide pages paired, and alone again, at the threshold set.
    QAction* wide = panel->GetAction(KeyAction::ToggleWidePageSingle);
    wide->trigger();
    QCOMPARE(panel->GetPairingOptions().wide_page_percent, 110);
    wide->trigger();
    QVERIFY(panel->GetPairingOptions().wide_page_single);
    QCOMPARE(panel->GetPairingOptions().wide_page_percent, 110);
    QCOMPARE(panel->GetSpreads().size(), 4);

    // Back to 1.00: alone again.
    QVERIFY(TurnAndWait(*panel, [&panel] { panel->SetPairingOptions({}); }));
    QCOMPARE(panel->GetSpreads().size(), 5);
    QCOMPARE(panel->GetSpreadPages(), QList<int>{1});
    QCOMPARE(panel->GetGeometry().GetSlotCount(), 1);
}

void TestPreviewPanel::setPairingOptions_singlePageSortedAgain_pageNotLoadedAgain()
{
    // M23 (the full review): in the single page, the spread kept as shown
    // was the page's place when it was shown. Sorted again, the page
    // elsewhere, the options of the double page (the settings closed, C, W)
    // loaded it again: its zoom and turn reset, an animation from its start.
    // They change nothing shown in the single page.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(320, 240));
    QVERIFY(panel);
    QVERIFY(ShowAndWait(*panel, QStringLiteral("002.png")));
    panel->Rotate(1);
    navigator_->SetSortOptions(SortOptions{.key = SortKey::Name, .descending = true});
    QCOMPARE(panel->GetPageIndex(), 2);  // 004.jpg, 003.png, 002.png, 001.jpg
    panel->SetPairingOptions(PairingOptions{.first_page_single = false});
    QVERIFY(!panel->IsLoading());
    QCOMPARE(panel->GetGeometry().GetRotation(), 1);
}

void TestPreviewPanel::animationAutoplayAndLoopActions_keysCanBeSet()
{
    // M13-03: autoplay and loop have keys of their own, none unless set; the
    // tooltips (the toolbar's buttons) say them.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QAction* autoplay = panel->GetAnimationAutoplayAction();
    QAction* loop = panel->GetAnimationLoopAction();
    QCOMPARE(panel->GetAction(KeyAction::ToggleAnimationAutoplay), autoplay);
    QCOMPARE(panel->GetAction(KeyAction::ToggleAnimationLoop), loop);
    QVERIFY(autoplay->shortcut().isEmpty());
    QCOMPARE(autoplay->toolTip(), QStringLiteral("Autoplay"));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::Animation, KeyAction::ToggleAnimationAutoplay,
                                   {QKeySequence(Qt::SHIFT | Qt::Key_A)}));
    QCOMPARE(autoplay->shortcut(), QKeySequence(Qt::SHIFT | Qt::Key_A));
    QCOMPARE(autoplay->toolTip(),
             QStringLiteral("Autoplay (%1)")
                 .arg(QKeySequence(Qt::SHIFT | Qt::Key_A).toString(QKeySequence::NativeText)));
    QCOMPARE(loop->toolTip(), QStringLiteral("Loop"));
    QSignalSpy saved(panel.get(), &PreviewPanel::AnimationSettingsChanged);
    autoplay->trigger();
    QVERIFY(!panel->GetAnimationAutoplay());
    QCOMPARE(saved.count(), 1);
}

void TestPreviewPanel::animationAutoplayAndLoopActions_triggered_sayWhetherOn()
{
    // Code review: as for C, W and the speeds, a notice says what autoplay
    // and loop are now; their keys work on pages with no buttons for them.
    // Set from the settings, nothing is said.
    QVERIFY(NavigateAndWait(kAnimations));
    const auto panel = MakePanel(QSize(64, 48));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QSignalSpy notices(panel.get(), &PreviewPanel::NoticeShown);
    panel->SetAnimationAutoplay(true);
    panel->SetAnimationLoop(true);
    QCOMPARE(notices.count(), 0);

    const auto said = [&notices] {
        return notices.isEmpty() ? QString() : notices.last().first().toString();
    };
    panel->GetAnimationAutoplayAction()->trigger();
    QCOMPARE(said(), QStringLiteral("Autoplay: off"));
    panel->GetAnimationAutoplayAction()->trigger();
    QCOMPARE(said(), QStringLiteral("Autoplay: on"));
    panel->GetAnimationLoopAction()->trigger();
    QCOMPARE(said(), QStringLiteral("Loop: off"));
    panel->GetAnimationLoopAction()->trigger();
    QCOMPARE(said(), QStringLiteral("Loop: on"));
    QCOMPARE(notices.count(), 4);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestPreviewPanel)
#include "test_PreviewPanel.moc"
