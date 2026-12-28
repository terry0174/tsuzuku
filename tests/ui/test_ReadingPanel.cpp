#include <QApplication>
#include <QBuffer>
#include <QColor>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QEnterEvent>
#include <QFontMetricsF>
#include <QImage>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>
#include <QTranslator>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

#include "../image/TestImages.h"
#include "../vfs/FakeBackend.h"
#include "core/AtLastPage.h"
#include "core/Interpolation.h"
#include "core/KeyAction.h"
#include "core/KeyboardShortcutManager.h"
#include "core/MouseInput.h"
#include "core/PageBackground.h"
#include "core/PullMeter.h"
#include "image/ImageCache.h"
#include "image/ImageLoader.h"
#include "image/Resampler.h"
#include "ui/DebugOverlay.h"
#include "ui/OverlayScrollBar.h"
#include "ui/PageErrorView.h"
#include "ui/ReadingPanel.h"
#include "ui/Theme.h"
#include "utils/TaskScheduler.h"
#include "vfs/ContentNavigator.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

constexpr int kTimeoutMs = 10000;
const QString kBook = QStringLiteral("D:/book");
const QString kOther = QStringLiteral("D:/other");
// A strip 50x2000: in a column 100 wide, enlarged to 100x4000, four bands.
const QString kStrip = QStringLiteral("D:/strip");
// An animation (qt/animation.gif: five frames of 64x48).
const QString kAnimation = QStringLiteral("D:/animation");
// Stills (64x48) and animations (qt/animation.gif) in turn, from 001.png:
// 002.gif, 004.gif and 006.gif are animations. On a drive of its own: not
// beside the other folders.
const QString kAnimations = QStringLiteral("E:/animations");

QString AnimationsPageName(int index)
{
    return QStringLiteral("%1.%2")
        .arg(index + 1, 3, 10, QLatin1Char('0'))
        .arg(index % 2 == 1 ? QStringLiteral("gif") : QStringLiteral("png"));
}

QByteArray Png(QSize size, const QColor& colour)
{
    QImage image(size, QImage::Format_RGB32);
    image.fill(colour);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

// The colour of the page of index in kBook.
QColor PageColour(int index)
{
    return QColor::fromHsv((index * 47) % 360, 200, 220);
}

// A font of a fixed pixel size on widget: what a pull shows about as high on
// every platform (code review, M27-05).
void UseFixedFont(QWidget& widget)
{
    QFont font = widget.font();
    font.setPixelSize(12);
    widget.setFont(font);
}

// An accent of its own on widget, a clear blue: what is drawn in it found
// (what a pull shows filling, M27-09).
constexpr QRgb kAccent = qRgb(0, 120, 215);

void UseAccent(QWidget& widget)
{
    QPalette palette = widget.palette();
    palette.setColor(QPalette::Accent, QColor(kAccent));
    widget.setPalette(palette);
}

// The pixels of shown in kAccent (lighter or darker, a little blended)
// between the rows from and to (both included): how many, and their middle
// column and row.
struct AccentPixels {
    int count = 0;
    double x = 0;
    double y = 0;
};

AccentPixels FindAccent(const QImage& shown, int from, int to)
{
    const int hue = QColor(kAccent).hsvHue();
    AccentPixels found;
    double sum = 0;
    double sum_y = 0;
    for (int y = std::max(std::min(from, to), 0);
         y <= std::min(std::max(from, to), shown.height() - 1); ++y) {
        for (int x = 0; x < shown.width(); ++x) {
            const QColor colour = shown.pixelColor(x, y);
            if (colour.hsvSaturation() >= 128 && std::abs(colour.hsvHue() - hue) <= 15) {
                ++found.count;
                sum += x;
                sum_y += y;
            }
        }
    }
    found.x = found.count > 0 ? sum / found.count : 0;
    found.y = found.count > 0 ? sum_y / found.count : 0;
    return found;
}

// The pixels of shown between the columns left and right and the rows top
// and bottom (all included) nearer colour than each of others: drawn in it.
int CountNearer(const QImage& shown, const QColor& colour, const QList<QColor>& others, int left,
                int right, int top, int bottom)
{
    const auto distance = [](const QColor& a, const QColor& b) {
        const int red = a.red() - b.red();
        const int green = a.green() - b.green();
        const int blue = a.blue() - b.blue();
        return red * red + green * green + blue * blue;
    };
    int count = 0;
    for (int y = std::max(top, 0); y <= std::min(bottom, shown.height() - 1); ++y) {
        for (int x = std::max(left, 0); x <= std::min(right, shown.width() - 1); ++x) {
            const QColor pixel = shown.pixelColor(x, y);
            const int near = distance(pixel, colour);
            if (std::all_of(others.cbegin(), others.cend(),
                            [&](const QColor& other) { return near < distance(pixel, other); })) {
                ++count;
            }
        }
    }
    return count;
}

// Where in rect of shown the pixels nearer colour than each of others are
// (drawn in it): the rows and columns from the first to the last of them;
// none, an empty rect.
QRect DrawnIn(const QImage& shown, const QColor& colour, const QList<QColor>& others,
              const QRect& rect)
{
    QRect drawn;
    const QRect in = rect.intersected(shown.rect());
    for (int y = in.top(); y <= in.bottom(); ++y) {
        for (int x = in.left(); x <= in.right(); ++x) {
            if (CountNearer(shown, colour, others, x, x, y, y) > 0) {
                drawn |= QRect(x, y, 1, 1);
            }
        }
    }
    return drawn;
}

// rect as text, for what a test says when it fails.
QString Where(const QRectF& rect)
{
    return QStringLiteral("%1, %2, %3 x %4")
        .arg(rect.x())
        .arg(rect.y())
        .arg(rect.width())
        .arg(rect.height());
}

// The first row of pixels wholly below an edge at y (logical pixels, as the
// panel draws it, a ratio of 1), and the last wholly above it.
int RowAfter(qreal y)
{
    return static_cast<int>(std::ceil(y));
}

int RowBefore(qreal y)
{
    return static_cast<int>(std::floor(y)) - 1;
}

// Which way the chevron between two books points, their rows top to bottom
// and columns left to right in shown: how much further right what is drawn
// near it is in its middle rows than a sixth of their height above and
// below them; more than 0, to the right.
double ChevronLean(const QImage& shown, QRgb background, int top, int bottom, int left, int right)
{
    const double height = bottom - top + 1;
    const double middle_y = (top + bottom) / 2.0;
    const double middle_x = (left + right) / 2.0;
    // The mean column of what is drawn between the books in the rows from
    // and to away from the middle row.
    const auto mean_x = [&](double from, double to) {
        double sum = 0;
        int count = 0;
        for (int y = static_cast<int>(std::ceil(middle_y + from));
             y <= static_cast<int>(std::floor(middle_y + to)); ++y) {
            for (int x = static_cast<int>(std::ceil(middle_x - height / 4));
                 x <= static_cast<int>(std::floor(middle_x + height / 4)); ++x) {
                if (shown.pixel(x, y) != background) {
                    sum += x;
                    ++count;
                }
            }
        }
        return count > 0 ? sum / count : middle_x;
    };
    const double arms =
        (mean_x(-height * 0.17, -height * 0.1) + mean_x(height * 0.1, height * 0.17)) / 2;
    return mean_x(-height * 0.04, height * 0.04) - arms;
}

QString PageName(int index)
{
    return QStringLiteral("%1.png").arg(index + 1, 3, 10, QLatin1Char('0'));
}

// The size page is drawn at: scaled to it, or decoded at it (a PNG shown at
// a quarter of its width, M18.5, 工作項目 3).
QSize DrawnSize(const LoadedPage& page)
{
    if (!page.scaled.isNull()) {
        return page.scaled.size();
    }
    return page.image ? page.image->image.size() : QSize();
}

VfsPath PagePath(int index)
{
    return VfsPath{JoinPath(kBook, PageName(index)), QString()};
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

// The error placeholders shown over panel.
QList<PageErrorView*> ErrorViews(const ReadingPanel& panel)
{
    QList<PageErrorView*> views;
    for (PageErrorView* view : panel.findChildren<PageErrorView*>()) {
        if (view->isVisible()) {
            views.append(view);
        }
    }
    return views;
}

// Turns the mouse wheel over panel by delta: 120 for a step, negative towards
// the user (down); with pixels, as Wayland gives them for a wheel too (M19).
// With a phase, a touchpad's gesture, which scrolls by itself (macOS,
// Wayland).
void Wheel(QAbstractScrollArea& panel, int delta, QPoint pixels = QPoint(),
           Qt::KeyboardModifiers modifiers = {}, Qt::ScrollPhase phase = Qt::NoScrollPhase)
{
    const QPointF position(10, 10);
    QWheelEvent event(position, panel.viewport()->mapToGlobal(position), pixels, QPoint(0, delta),
                      Qt::NoButton, modifiers, phase, false);
    QApplication::sendEvent(panel.viewport(), &event);
}

// Moves the mouse over panel's view to pos, no button held (QTest only moves
// the cursor then): what is under it lit.
void Hover(QAbstractScrollArea& panel, QPoint pos)
{
    QWidget* viewport = panel.viewport();
    QMouseEvent event(QEvent::MouseMove, QPointF(pos), QPointF(viewport->mapToGlobal(pos)),
                      Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &event);
}

// The time of panel's pull springing back: now, as the test moves it on.
void UseClock(ReadingPanel& panel, const qint64& now)
{
    panel.SetClockForTesting([&now] { return now; });
}

// The name of key as the program shows it.
QString KeyName(QKeyCombination key)
{
    return QKeySequence(key).toString(QKeySequence::NativeText);
}

// Presses (type) or lets go of key in panel's window as the system does:
// through the window, the shortcuts' override first, repeated when the
// system repeats a held key (M27-06). QTest::keyClick() on a widget sends
// the override to it alone, never repeated.
void SystemKey(ReadingPanel& panel, QEvent::Type type, Qt::Key key, bool repeated,
               Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
    qt_handleKeyEvent(panel.windowHandle(), type, key, modifiers, QString(), repeated);
}

// A key pressed (or repeated) at one of panel's shortcuts as the system
// gives it, with its physical key's native scan code: the shortcut's
// override, then the action triggered, as the shortcut does.
void ShortcutKeyPress(ReadingPanel& panel, KeyAction action, QKeyCombination key, quint32 scan,
                      bool repeated)
{
    QKeyEvent override(QEvent::ShortcutOverride, key.key(), key.keyboardModifiers(), scan, 0, 0,
                       QString(), repeated);
    QApplication::sendEvent(&panel, &override);
    panel.GetAction(action)->trigger();
}

// That key let go, as the system gives it (its key with the modifiers held
// then).
void ShortcutKeyRelease(ReadingPanel& panel, QKeyCombination key, quint32 scan)
{
    QKeyEvent release(QEvent::KeyRelease, key.key(), key.keyboardModifiers(), scan, 0, 0);
    QApplication::sendEvent(&panel, &release);
}

// A key held at an end pulls full in this long (M27-11), once held there
// this long, nothing shown before (M27-16).
constexpr qint64 kKeyPullFullMs = 500;
constexpr qint64 kKeyHoldMs = 200;

// Moves panel's clock (now) on as the event loop turns, until what its pull
// shows is back to nothing: for a spring back started at a step of the pull
// not known to the test (its timer's). Whether it got there.
bool PullBackAsTimeGoesOn(const ReadingPanel& panel, qint64& now)
{
    return QTest::qWaitFor(
        [&panel, &now] {
            now += 10;
            return panel.GetPullProgress() == 0.0;
        },
        kTimeoutMs);
}

// Where End puts the view of layout, view_height high: the last page's
// bottom at the view's, no higher than the first page's top (M27-13).
qint64 LastPageBottomScroll(const ReadingLayout& layout, qint64 view_height)
{
    return layout.ClampScroll(std::max<qint64>(layout.GetEndTop() - view_height, 0));
}

// Presses key in panel's window at an end, holds it until the pull is full
// (now, its clock, moved on) and lets go. Whether it was full.
bool HoldKeyFull(ReadingPanel& panel, qint64& now, Qt::Key key,
                 Qt::KeyboardModifiers modifiers = Qt::NoModifier)
{
    SystemKey(panel, QEvent::KeyPress, key, false, modifiers);
    now += kKeyHoldMs + kKeyPullFullMs;
    const bool full =
        QTest::qWaitFor([&panel] { return panel.GetPullProgress() == 1.0; }, kTimeoutMs);
    SystemKey(panel, QEvent::KeyRelease, key, false, modifiers);
    return full;
}

// Waits until panel knows the folders before and after its own (the one
// before is looked up after the one after): its blocks at the ends go on
// then (M27-02).
bool WaitForTheFoldersBeside(const ReadingPanel& panel)
{
    return QTest::qWaitFor([&panel] { return panel.GetStartText().contains(QLatin1Char('\n')); },
                           kTimeoutMs);
}

}  // namespace

class TestReadingPanel : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void showPage_listed_thatPageAtTheTopOfTheView();
    void showPage_beforeTheLocationIsListed_goesThereOnceListed();
    void showPage_notInTheListing_fromTheTopAndNoLongerLoading();
    void showPage_whileGoingToTheNextFolder_showsThatPage();
    void pull_sizesOfPagesAboveRead_stillPulled();
    void loading_pagesInView_scaledToTheColumnWidth();
    void loading_preloadPages_thoseAroundTooNearestFirst();
    void loading_pagesLoaded_keptInTheSharedCache();
    void sizesRead_pagesAbove_theViewStaysOnThePage();
    void setWidthPercent_narrower_theViewStaysOnThePage();
    void setScroll_outOfTheColumn_clamped();
    void scrollBar_theColumnByItsPixels_followingAndDragged();
    void currentPage_scrolled_thePageAtTheMiddleOfTheView();
    void currentPage_goneToAPageShorterThanHalfTheView_itUntilTheViewMoves();
    void currentPage_jumpsToPagesShorterThanHalfTheView_thePageJumpedTo();
    void currentPage_pageJumpedToDeleted_theOneNowInItsPlace();
    void refresh_viewInTheBlockBeforeTheFirstPage_thatPageFollowedListedLower();
    void refresh_viewInTheGapAboveAPageThenListedFirst_itsTop();
    void refresh_samePages_theViewKeptItsPagesNotReadAgain();
    void refresh_samePages_theFoldersBesideLookedUpAgain();
    void paint_pageLoaded_drawnInTheColumnOnTheBackground();
    void pageFailed_isAFailureNotLoadedAgain();
    void pageFailedForNow_notReadAgainWhileNear_butWhenNearAgain();
    void locationChanged_thePagesGo();
    void clear_stopsLoadingAndLetsThePagesGo();
    void clear_thenFewerPages_noCurrentPageOutsideTheList();
    void clear_thenLaidOutAgain_noCurrentPageTold();
    void cache_pageTurnedByThePreview_loadedUprightInstead();
    void bands_pageEnlarged_scaledNearTheViewAndLetGoFurther();
    void bands_bilinear_noneEnlargedAsItIsDrawn();
    void bands_widthChanged_scaledAgainAtIt();
    void loading_scrolled_morePreloadedTheWayItGoes();
    void scrollDown_aTenthOfTheView_andUpBack();
    void scrollDown_lowView_twentyPixels();
    void screenDown_aViewButATenth_andUpBack();
    void scrollToTopAndBottom_theEndsOfTheColumn();
    void scrollToBottom_columnShorterThanTheView_staysAtTheTop();
    void nextPage_theTopOfTheNextPage();
    void previousPage_thisPageThenTheOneBefore();
    void pageDownKey_aScreenDownAndPageUpBack();
    void smoothScrolling_scrollDown_glidesFromWhereItGoes();
    void smoothScrolling_far_mostOfTheWayAtOnce();
    void smoothScrolling_columnChangesOnTheWay_endsOnTheSamePlace();
    void smoothScrolling_turnedOff_theGlideEndsThereAtOnce();
    void wheel_aStep_theLinesOfTheSystem();
    void wheel_smallSteps_addUp();
    void wheel_mouseOverTheScrollBar_scrollsThePages();
    void wheel_pixels_scrollAsTheyCome();
    void wheel_wheelWithPixels_byItsSteps();
    void drag_scrollsWithTheMouseAndStopsWhenLetGo();
    void cursor_columnFits_aHandForTheBlockAbove();
    void pageFailed_errorPlaceholderOverItsBlock();
    void pageRead_pagesLoaded_toldNotTheBrokenOne();
    void doubleClick_left_asksForItsAction();
    void middleButton_asksForItsActionWhenPressed();
    void rightButton_withAnAction_asksForItAndOnlyShiftOpensTheMenu();
    void pageFailed_wideColumn_detailsUnderTheTitleInTheMiddle();
    void pageErrorView_anotherErrorNotShown_measuredWithItsOwnLines();
    void pageFailed_aBlockFittingItsErrorThatMovesWithIt();
    void pageFailed_locationLeftAndBack_reportedAgain();
    void pageFailed_dragBesideTheText_scrolls();
    void zoomIn_tenPercentTo100ThenTheZoomStepsTo400();
    void zoomOut_tenPercentNarrowerDownToTwenty();
    void zoomIn_betweenSteps_toTheStepsAround();
    void zoomKeys_ctrlAndKeypadPlus_widerAsCtrlEquals();
    void zoomKeys_plusAndMinusAlone_doNothing();
    void zoomKeys_globalKeysChanged_changeTheWidth();
    void shortcuts_keysFormerlyFixed_canBeRemoved();
    void zoomFit_asWideAsTheView();
    void chooseWidthPercent_asChosenWithinTheLimits();
    void wider_thanTheView_scrolledAcrossFromItsMiddle();
    void wheel_shiftNotWiderThanTheView_scrollsAsWithoutIt();
    void originalSize_pagesAsLargeAsTheyAre_loadedWhole();
    void originalSize_zoomInAndOut_fromThePageShown();
    void setShrinkOnly_narrowPages_asLargeAsTheyAreAtOnce();
    void pageBackground_eachColour_besideBetweenUnderAndAfterThePages_data();
    void pageBackground_eachColour_besideBetweenUnderAndAfterThePages();
    void ctrlWheel_widerAndNarrower_notScrolled();
    void animation_pageLoaded_isItsFirstFrame();
    void animation_middlePage_playsAlone();
    void animation_lowMemory_decodedWhilePlaying();
    void animation_middlePageStill_theNearestInViewPlays();
    void animation_playingStillInView_keepsPlayingTillAnotherIsAtTheMiddle();
    void animation_scrolledAwayAndBack_playsAgainFromItsKeptFrames();
    void animation_widthChanged_framesPreparedForTheNewWidth();
    void animation_enlarged_framesMadeLargerOnlyWhenTheWholePageIsInView();
    void animation_viewResized_framesMadeAgainOnceItRests();
    void animation_autoplayOff_firstFrameUntilPlayed();
    void animation_windowMinimized_pausesAndPlaysOn();
    void animation_windowNotShownBySystem_pausesAndPlaysOn();
    void animation_openedWhileMinimized_playsOnceRestored();
    void animation_playerWaits_panelSaysSo();
    void animation_cleared_closedWithItsFramesKept();
    void animation_frameShown_drawnInItsPage();
    void animationTooSlow_noticeSaysSoWithTheKey();
    void animationKeys_changedInTheirGroup_workHere();
    void animationDamaged_toldAndListed();
    void animation_pagesArriveOrTheLimitChanges_roomFollows();
    void animation_framesKeptForAnotherSize_leftInTheCache();
    void animationActions_keysOfTheReadingMode_workOnTheOnePlaying();
    void animationActions_noAnimation_disabled();
    void getAnimationFrameOf_thePagePlaying_itsFrameShown();
    void endBlock_belowTheLastPage_saysWhatComesNext();
    void endBlock_lastFolder_saysSo();
    void endBlock_resultsNoLongerBrowsed_theFolderBesideAgain();
    void endBlock_underTheMouse_litWithAPointingHand();
    void showPage_thisFolderAgain_blockNotLitUntilTheNextIsFound();
    void endBlock_mouseOntoAnErrorPlaceholder_notLit();
    void startBlock_aboveTheFirstPage_outOfViewUntilScrolledUp();
    void startBlock_mouseOnTheFirstPagesTopRow_neitherLitNorClicked();
    void blocks_longFolderNames_elidedOnALineAsDrawn();
    void blocks_chineseWords_aSpaceBeforeTheName();
    void goingOnPastTheEnd_clicked_nextFolderAtItsFirstPage();
    void goingOnPastTheEnd_clickedThenPressedAgain_notADoubleClick();
    void goingOnPastTheEnd_pathsResetWhileFinding_findsAgain();
    void goingOnPastTheEnd_firstPage_backToIt();
    void goingOnPastTheEnd_stay_staysThere();
    void goingOnPastTheEnd_lastFolder_neitherClickedNorPulled();
    void goingOnPastTheEnd_wheelAndTouchpad_stopAtTheEnds();
    void goingOnPastTheEnd_keysAtTheEnd_sayHowToGoOn();
    void goingOnPastTheEnd_keyPressedTwiceAtTheEnd_onlySaysHow();
    void goingOnPastTheEnd_keyHeldAtTheEnd_repeatsDoNothingLetGoSaysHow();
    void goingOnPastTheEnd_scrollActionWithoutAKey_onlySaysHow();
    void goingOnPastTheEnd_otherKeyWhileHeld_springsBack();
    void goingOnPastTheEnd_keyHeldFullFirstPageSet_backToIt();
    void goingOnPastTheEnd_heldThenGoneOnOrLeft_letGoDoesNothing();
    void goingOnBeforeTheStart_keysAtTheStart_sayHowToGoBack();
    void goingOnBeforeTheStart_keysAtTheStartLastPageSet_notTheFolderKey();
    void goingOnBeforeTheStart_keyHeldFullAtTheStart_previousFolder();
    void goingOnBeforeTheStart_noFolderBefore_theBlockSaysWhy();
    void goingOnBeforeTheStart_clicked_previousFolderAtItsFirstPage();
    void goingOnBeforeTheStart_lastPageSet_previousFolderAtItsLastPage();
    void goingOnBeforeTheStart_anotherLocationBeforeItIsListed_notTakenForIt();
    void goingOnBeforeTheStart_lastPageSet_itsSizeReadLateStillAtItsBottom();
    void goingOnBeforeTheStart_lastPageSet_listedAgainStillAtItsBottom();
    void goingOnBeforeTheStart_lastPageSet_thePagesAbovePreloaded();
    void keyPull_heldAtTheEnd_inAsHeldOnWhenLetGoFull();
    void keyPull_letGoBeforeFull_springsBackSaysHold();
    void keyPull_heldScrollingThere_onIntoThePull();
    void keyPull_scrolledThereGliding_pulledOnceThere();
    void keyPull_focusLostOrMousePressed_backLetGoNothing();
    void keyPull_upHeldAtTheStart_previousFolder();
    void keyPull_shiftLetGoFirst_spaceStillTheKeyHeld();
    void keyPull_keyShiftChanges_letGoAfterShiftAllTheSame();
    void keyPull_heldOnAfterBrokenOff_nothingUntilLetGo();
    void keyPull_pressedOnceScrollingThere_aScrollOnly();
    void keyPull_doubleClickedWhileHeld_springsBack();
    void keyPull_windowLeftFocusInAChild_springsBack();
    void keyPull_mousePressGoneUnseen_keysPullAgain();
    void keyPull_brokenOffFullThenPressedAgain_fromNothing();
    void keyPull_letGoThenPressedAgainSpringingBack_onFromThere();
    void keyPull_goingNowhereWhileHeld_springsBack();
    void keyPull_repeatedOnTheWayThere_pulledOnceThere();
    void keyPull_pressedThere_nothingUntilHeldAWhile();
    void keyPull_brokenOffHeldThere_springBackOnAsItWas();
    void keyPull_pageKeysHeldAtTheEnds_goOn();
    void keyPull_pageKeyGlidingThere_heldFromOnceThere();
    void pull_draggedFullAndLetGo_nextFolder();
    void pull_draggedDownBeforeTheStart_previousFolder();
    void pull_layerOverThePages_inFromTheBottomWithTheBooks();
    void pull_draggedDownBeforeTheStart_layerFromTheTopTheTextAboveIt();
    void pull_firstPageSet_aCircleFillingUpFromItsBottom();
    void pull_layerSurface_raisedOnDarkPagesTheirColourOnLight_data();
    void pull_layerSurface_raisedOnDarkPagesTheirColourOnLight();
    void pull_accentNotClearOnTheLayer_filledPartLinedInTheInk_data();
    void pull_accentNotClearOnTheLayer_filledPartLinedInTheInk();
    void pull_narrowView_layerAsWideAsTheViewAtMost_data();
    void pull_narrowView_layerAsWideAsTheViewAtMost();
    void pull_wordWiderThanTheColumn_columnAsWideAsTheWord();
    void pull_shortView_textLeftOutThenTheLayerSmaller();
    void pull_letGoBeforeFull_springsBack();
    void pull_letGoBeforeFull_layerOutAndTheBlockTextBack();
    void pull_letGoUnseen_springsBackNowhereGone();
    void pull_goingOnNoLongerWhileDragged_springsBack();
    void pull_scrolledAwayWhileDragged_springsBack();
    void pull_draggedBack_followsTheMouse();
    void nextFolder_noneBeside_toldWhy();
    void nextFolder_goneMeanwhileNotFound_theEndBlockSaysSo();
    void foldersChanged_theLocationsFolder_foldersBesideLookedUpAgain();
    void nextFolder_altDown_atOnceWithoutAPull();
    void shortcuts_keysOfTheReadingMode_scrollAndTurn();
    void arrowKeys_nextAndPreviousPage_notTurnedRightOrLeft();
    void shortcuts_severalKeysOfAnAction_eachWorks();
    void shortcuts_keysForTheWindow_askIt();
    void shortcuts_firstPageKey_shownInTheEndBlockAsItIs();
    void widthActions_checkedAsTheWidth_chooseIt();
    void isLoading_untilThePagesInViewArrive_thenPagesShown();
    void loadingChanged_pagesAskedForThenArrivedOrLeft_toldEachTime();
    void loadingChanged_folderSearchFindsNone_toldItEnded();
    void reload_readsAgainAndReportsTheFailuresAgain();
    void getPageAt_theColumnsPages_noneBeside();
    void contextMenu_asked_whereItWasAsked();
    void pageDeleted_theNextPageTakesItsPlace_putBackShownAgain();
    void pageDeleted_theNextPageTakesItsPlace_toldTheCurrentPageChanged();
    void scrollToBottom_thenPagesWider_currentPageInView();
    void mousePress_whileGlidingToAJump_currentPageWhereItStops();
    void pageFailedForNow_readLater_laidOutAtItsSize();
    void chooseWidthPercent_backBeforeTheOtherWidthArrived_keepsThePageForTheWidth();
    void debugOverlay_shown_thePagesInViewAndWhereTheyCameFrom();
    void debugOverlay_hidden_framesNotCounted();

private:
    // Navigates to folder and waits until it is listed.
    bool NavigateAndWait(const QString& folder = kBook);
    // A panel of size, shown off screen, sharing cache.
    std::unique_ptr<ReadingPanel> MakePanel(QSize size,
                                            std::shared_ptr<ImageCache> cache = nullptr);
    // Shows the page of index and waits until the pages' sizes are read and
    // the pages in view arrive.
    bool ShowAndSettle(ReadingPanel& panel, int index);
    // Lists kAnimations (made here first).
    bool NavigateToAnimations();
    // Shows the page of index of kAnimations at the middle of panel, lower
    // by below, and waits until the pages in view arrive.
    static bool ShowAndCenter(ReadingPanel& panel, int index, qint64 below = 0);
    // As ShowAndCenter(), scrolling only: the panel shows kAnimations.
    static bool CenterAndSettle(ReadingPanel& panel, int index, qint64 below = 0);
    // Scrolls panel to its end once the pages there arrived (the broken page
    // a block of its own height then, M14-02).
    static bool ScrollToTheEnd(ReadingPanel& panel);

    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ContentNavigator> navigator_;
    std::unique_ptr<ImageLoader> loader_;
    std::unique_ptr<TaskScheduler> scheduler_;
};

void TestReadingPanel::init()
{
    backend_ = std::make_unique<FakeBackend>();
    // Six pages 200x300, shown 100x150 in a column 100 wide; the fifth is
    // broken.
    QList<FakeBackend::Entry> entries;
    for (int i = 0; i < 6; ++i) {
        entries.append({PageName(i)});
        backend_->AddFile(PagePath(i).host, i == 4 ? QByteArray("not an image")
                                                   : Png(QSize(200, 300), PageColour(i)));
    }
    backend_->AddFolder(kBook, entries);
    backend_->AddFolder(kOther, {{QStringLiteral("001.png")}});
    backend_->AddFile(JoinPath(kOther, QStringLiteral("001.png")), Png(QSize(100, 100), Qt::red));
    backend_->AddFolder(kStrip, {{QStringLiteral("001.png")}});
    backend_->AddFile(JoinPath(kStrip, QStringLiteral("001.png")), Png(QSize(50, 2000), Qt::blue));
    backend_->AddFolder(kAnimation, {{QStringLiteral("001.gif")}});
    // Side by side, in this order: the folders beside each other.
    backend_->AddFolder(QStringLiteral("D:/"), {{QStringLiteral("animation"), NodeKind::Folder},
                                                {QStringLiteral("book"), NodeKind::Folder},
                                                {QStringLiteral("other"), NodeKind::Folder},
                                                {QStringLiteral("strip"), NodeKind::Folder}});
    backend_->AddFile(JoinPath(kAnimation, QStringLiteral("001.gif")),
                      ReadTestImage(QStringLiteral("qt/animation.gif")));
    vfs_ = std::make_unique<Vfs>(*backend_);
    navigator_ = std::make_unique<ContentNavigator>(*vfs_);
    loader_ = std::make_unique<ImageLoader>(*vfs_);
    scheduler_ = std::make_unique<TaskScheduler>(2);
}

void TestReadingPanel::cleanup()
{
    // The tasks use the loader and the file system: they finish first.
    scheduler_.reset();
    loader_.reset();
    navigator_.reset();
    vfs_.reset();
    backend_.reset();
}

bool TestReadingPanel::NavigateAndWait(const QString& folder)
{
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{folder, QString()});
    return ready.wait(kTimeoutMs);
}

std::unique_ptr<ReadingPanel> TestReadingPanel::MakePanel(QSize size,
                                                          std::shared_ptr<ImageCache> cache)
{
    auto panel =
        std::make_unique<ReadingPanel>(*navigator_, *loader_, *scheduler_, std::move(cache));
    panel->resize(size);
    panel->show();
    if (!QTest::qWaitForWindowExposed(panel.get())) {
        return nullptr;
    }
    return panel;
}

bool TestReadingPanel::ShowAndSettle(ReadingPanel& panel, int index)
{
    panel.ShowPage(PagePath(index));
    // The sizes read (all but the broken page's), the page at the middle
    // loaded.
    return QTest::qWaitFor(
        [&panel] {
            return !panel.GetLayout().IsEstimated(0) && panel.GetCurrentPage() >= 0 &&
                   panel.GetLoadedPage(panel.GetCurrentPage()) != nullptr;
        },
        kTimeoutMs);
}

bool TestReadingPanel::NavigateToAnimations()
{
    QList<FakeBackend::Entry> entries;
    for (int i = 0; i < 6; ++i) {
        entries.append({AnimationsPageName(i)});
        backend_->AddFile(JoinPath(kAnimations, AnimationsPageName(i)),
                          i % 2 == 1 ? ReadTestImage(QStringLiteral("qt/animation.gif"))
                                     : Png(QSize(64, 48), Qt::darkGray));
    }
    backend_->AddFolder(kAnimations, entries);
    return NavigateAndWait(kAnimations);
}

bool TestReadingPanel::ShowAndCenter(ReadingPanel& panel, int index, qint64 below)
{
    panel.ShowPage(VfsPath{JoinPath(kAnimations, AnimationsPageName(index)), QString()});
    if (!QTest::qWaitFor([&panel, index] { return panel.GetLoadedPage(index) != nullptr; },
                         kTimeoutMs)) {
        return false;
    }
    return CenterAndSettle(panel, index, below);
}

bool TestReadingPanel::CenterAndSettle(ReadingPanel& panel, int index, qint64 below)
{
    const ReadingLayout& layout = panel.GetLayout();
    panel.SetScroll(layout.GetPageTop(index) + layout.GetPageHeight(index) / 2 -
                    panel.viewport()->height() / 2 + below);
    return QTest::qWaitFor([&panel] { return !panel.IsLoading(); }, kTimeoutMs);
}

bool TestReadingPanel::ScrollToTheEnd(ReadingPanel& panel)
{
    panel.SetScroll(panel.GetLayout().GetMaxScroll());
    if (!QTest::qWaitFor([&panel] { return !panel.IsLoading(); }, kTimeoutMs)) {
        return false;
    }
    const qint64 end = panel.GetLayout().GetMaxScroll();
    panel.SetScroll(end);
    return panel.GetScroll() == end;
}

void TestReadingPanel::showPage_listed_thatPageAtTheTopOfTheView()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 2));
    QCOMPARE(panel->GetLayout().GetColumnWidth(), 100);
    QCOMPARE(panel->GetLayout().GetPageHeight(2), 150);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), 300, kTimeoutMs);  // 2 x 150
    QCOMPARE(panel->GetCurrentPage(), 2);
    QCOMPARE(panel->GetCurrentPath(), PagePath(2));
}

void TestReadingPanel::showPage_beforeTheLocationIsListed_goesThereOnceListed()
{
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{kBook, QString()});
    panel->ShowPage(PagePath(3));
    QCOMPARE(panel->GetPageCount(), 0);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageCount(), 6);
    QCOMPARE(panel->GetCurrentPage(), 3);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), panel->GetLayout().GetPageTop(3), kTimeoutMs);
}

void TestReadingPanel::showPage_notInTheListing_fromTheTopAndNoLongerLoading()
{
    // Asked for before the location was listed, and not in the listing (gone
    // meanwhile): the pages from where the view is, the top of the column,
    // and no longer loading once those in view arrive (code review).
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QSignalSpy shown(panel.get(), &ReadingPanel::PagesShown);
    navigator_->Navigate(VfsPath{kBook, QString()});
    panel->ShowPage(VfsPath{JoinPath(kBook, QStringLiteral("gone.png")), QString()});
    QVERIFY(panel->IsLoading());
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageCount(), 6);
    QCOMPARE(panel->GetScroll(), 0);
    QCOMPARE(panel->GetCurrentPage(), 0);
    QTRY_VERIFY_WITH_TIMEOUT(!panel->IsLoading(), kTimeoutMs);
    QCOMPARE(shown.count(), 1);
}

void TestReadingPanel::showPage_whileGoingToTheNextFolder_showsThatPage()
{
    // M23 (the full review), as in the preview mode: past the end the next
    // folder is listed, to open at its first page. A page asked for
    // meanwhile (an image opened from elsewhere, in the reading mode) is the
    // one shown, without the name of a folder gone to.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    backend_->Block(kOther);  // listing it waits
    const auto unblock = qScopeGuard([this] { backend_->Unblock(kOther); });
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    panel->NextFolder();
    QTRY_COMPARE_WITH_TIMEOUT(navigator_->GetLocation().host, kOther, kTimeoutMs);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{kBook, QString()});
    panel->ShowPage(PagePath(3));
    backend_->Unblock(kOther);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kBook);
    QCOMPARE(panel->GetCurrentPage(), 3);
    QCOMPARE(notices.count(), 0);
}

void TestReadingPanel::pull_sizesOfPagesAboveRead_stillPulled()
{
    // M23 (the full review): the sizes of the pages above the view arriving
    // move the view with them, to stay on what it shows; that was taken for
    // scrolling (going on past the end said to pause again and again while a
    // book's sizes were read). The pages pulled on past the end (M27-02:
    // dragged) stay pulled (M27-10: as far, what it shows where it was).
    // 001.png twice as high as the others; 002.png's size read last.
    backend_->AddFile(PagePath(0).host, Png(QSize(200, 600), PageColour(0)));
    backend_->AddFile(PagePath(4).host, Png(QSize(200, 300), PageColour(4)));
    backend_->BlockHeadRead(PagePath(1));
    const auto unblock = qScopeGuard([this] { backend_->UnblockHeadRead(PagePath(1)); });
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    panel->ShowPage(PagePath(5));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 170));  // 30 past the end: 0.6 of 50
    QCOMPARE(panel->GetPullProgress(), 0.6);
    const QRectF layer = panel->GetPullDrawn().layer;
    QVERIFY(!layer.isEmpty());
    QVERIFY(panel->GetLayout().IsEstimated(1));
    const qint64 scroll = panel->GetScroll();
    backend_->UnblockHeadRead(PagePath(1));
    QTRY_VERIFY_WITH_TIMEOUT(
        !panel->GetLayout().IsEstimated(0) && !panel->GetLayout().IsEstimated(1), kTimeoutMs);
    QVERIFY(panel->GetScroll() != scroll);  // with the pages above
    QCOMPARE(panel->GetScroll(), panel->GetLayout().GetMaxScroll());
    QCOMPARE(panel->GetPullProgress(), 0.6);
    QCOMPARE(panel->GetPullDrawn().layer, layer);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 170));
}

void TestReadingPanel::loading_pagesInView_scaledToTheColumnWidth()
{
    // 200x300 in a column 100 wide: scaled to 100x150, without the image.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    const LoadedPage* page = panel->GetLoadedPage(0);
    QVERIFY(page != nullptr);
    QCOMPARE(page->path, PagePath(0));
    QCOMPARE(page->size, QSize(200, 300));
    QCOMPARE(page->scaled.size(), QSize(100, 150));
    QCOMPARE(page->scaled.pixel(50, 75), PageColour(0).rgb());  // as 8-bit RGB
    QVERIFY(panel->GetLoadedPage(1) == nullptr);                // not in view, none preloaded
}

void TestReadingPanel::loading_preloadPages_thoseAroundTooNearestFirst()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->SetPreloadPages(1);
    QVERIFY(ShowAndSettle(*panel, 2));
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(3) != nullptr, kTimeoutMs);  // below
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(1) != nullptr, kTimeoutMs);  // above
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QVERIFY(panel->GetLoadedPage(0) == nullptr);
    QVERIFY(panel->GetLoadedPage(5) == nullptr);
}

void TestReadingPanel::loading_pagesLoaded_keptInTheSharedCache()
{
    // The cache the preview mode shares (載入與記憶體).
    QVERIFY(NavigateAndWait());
    const auto cache = std::make_shared<ImageCache>();
    const auto panel = MakePanel(QSize(100, 120), cache);
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 1));
    const VfsNode& node = panel->GetPages().at(1);
    QVERIFY(cache->Contains(ImageCache::KeyFor(node)));
    QCOMPARE(cache->Peek(ImageCache::KeyFor(node))->scaled.size(), QSize(100, 150));
}

void TestReadingPanel::sizesRead_pagesAbove_theViewStaysOnThePage()
{
    // Before the sizes are read the pages are estimated (an A4 page upright:
    // 100x141); once read, 150 high, the page at the top stays there.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->ShowPage(PagePath(3));
    QVERIFY(QTest::qWaitFor([&panel] { return !panel->GetLayout().IsEstimated(0); }, kTimeoutMs));
    QCOMPARE(panel->GetLayout().GetPageTop(3), 450);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), 450, kTimeoutMs);
    QCOMPARE(panel->GetCurrentPage(), 3);
}

void TestReadingPanel::setWidthPercent_narrower_theViewStaysOnThePage()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 2));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), 300, kTimeoutMs);
    QSignalSpy view_changed(panel.get(), &ReadingPanel::ViewChanged);
    panel->SetWidthPercent(50);  // 50 wide, pages 75 high
    QCOMPARE(panel->GetWidthPercent(), 50);
    QCOMPARE(panel->GetLayout().GetColumnWidth(), 50);
    QCOMPARE(panel->GetLayout().GetColumnLeft(), 25);
    QCOMPARE(panel->GetScroll(), 150);  // page 3's top, 2 x 75
    QVERIFY(view_changed.count() > 0);
    // Loaded again at the new width: a quarter of the page's 200, decoded at it.
    QTRY_COMPARE_WITH_TIMEOUT(DrawnSize(*panel->GetLoadedPage(2)), QSize(50, 75), kTimeoutMs);
}

void TestReadingPanel::setScroll_outOfTheColumn_clamped()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    // Above it, the block before the first page (M27-02).
    panel->SetScroll(-100000);
    QCOMPARE(panel->GetScroll(), -panel->GetLayout().GetOptions().start_height);
    panel->SetScroll(100000);
    QCOMPARE(panel->GetScroll(), panel->GetLayout().GetMaxScroll());
    // The end block below the last page.
    QCOMPARE(panel->GetLayout().GetMaxScroll(),
             6 * 150 + panel->GetLayout().GetOptions().end_height - 120);
}

void TestReadingPanel::scrollBar_theColumnByItsPixels_followingAndDragged()
{
    // docs/milestones/M29.5-tree-jump-redo.md, 設計重點 6, 6-1 B: drawn over
    // the pages (Qt's off), down the column from the block before the first
    // page to the end block, by its pixels; it follows the view, and dragged
    // or pressed, the view goes there. Nothing across: the pages fit.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    auto* down = panel->findChild<OverlayScrollBar*>(QStringLiteral("overlayVerticalScrollBar"));
    auto* across =
        panel->findChild<OverlayScrollBar*>(QStringLiteral("overlayHorizontalScrollBar"));
    QVERIFY(down != nullptr && across != nullptr);
    const ReadingLayout& layout = panel->GetLayout();
    QVERIFY(down->isVisible());
    QVERIFY(!across->isVisible());
    QCOMPARE(down->GetMaximum(), double(layout.GetMaxScroll() - layout.GetMinScroll()));
    QCOMPARE(down->GetPage(), 120.0);
    panel->SetScroll(300);
    QCOMPARE(down->GetValue(), double(300 - layout.GetMinScroll()));
    const QRect track = down->GetTrackRect();
    QTest::mousePress(down, Qt::LeftButton, {}, QPoint(track.center().x(), track.top()));
    QTest::mouseRelease(down, Qt::LeftButton, {}, QPoint(track.center().x(), track.top()));
    QCOMPARE(panel->GetScroll(), layout.GetMinScroll());
    QTest::mousePress(down, Qt::LeftButton, {}, QPoint(track.center().x(), track.bottom()));
    QTest::mouseRelease(down, Qt::LeftButton, {}, QPoint(track.center().x(), track.bottom()));
    QCOMPARE(panel->GetScroll(), layout.GetMaxScroll());
}

void TestReadingPanel::currentPage_scrolled_thePageAtTheMiddleOfTheView()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    QSignalSpy changed(panel.get(), &ReadingPanel::CurrentPageChanged);
    panel->SetScroll(89);  // the middle at 149: still page 1
    QCOMPARE(panel->GetCurrentPage(), 0);
    QCOMPARE(changed.count(), 0);
    panel->SetScroll(90);  // at 150: page 2
    QCOMPARE(panel->GetCurrentPage(), 1);
    QCOMPARE(changed.count(), 1);
}

void TestReadingPanel::currentPage_goneToAPageShorterThanHalfTheView_itUntilTheViewMoves()
{
    // Gone to, a page shorter than half the view has its top at the top of
    // the view and the line at the middle on a later page: the page gone to
    // is the current page while the view stays there, also laid out again;
    // moved, the page at the middle (code review).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));  // the pages 150 high
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 2));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), 300, kTimeoutMs);
    QCOMPARE(panel->GetLayout().GetCurrentPage(300), 3);  // the middle at 500
    QCOMPARE(panel->GetCurrentPage(), 2);
    QCOMPARE(panel->GetCurrentPath(), PagePath(2));
    panel->SetWidthPercent(80);  // the pages 120 high: the view on page 2
    QCOMPARE(panel->GetScroll(), panel->GetLayout().GetPageTop(2));
    QCOMPARE(panel->GetCurrentPage(), 2);
    QSignalSpy changed(panel.get(), &ReadingPanel::CurrentPageChanged);
    panel->SetScroll(panel->GetScroll() + 1);
    QCOMPARE(panel->GetCurrentPage(), 3);
    QCOMPARE(changed.count(), 1);
    panel->SetScroll(panel->GetScroll() - 1);  // back where the jump went: no jump now
    QCOMPARE(panel->GetCurrentPage(), 3);
}

void TestReadingPanel::currentPage_jumpsToPagesShorterThanHalfTheView_thePageJumpedTo()
{
    // → ←, Home and End: one page at a time, gliding too.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QCOMPARE(panel->GetCurrentPage(), 0);  // the middle at 200: page 1
    panel->NextPage();
    QCOMPARE(panel->GetScroll(), 150);
    QCOMPARE(panel->GetCurrentPage(), 1);
    panel->NextPage();
    QCOMPARE(panel->GetCurrentPage(), 2);
    panel->PreviousPage();
    QCOMPARE(panel->GetScroll(), 150);
    QCOMPARE(panel->GetCurrentPage(), 1);
    panel->ScrollToBottom();
    QCOMPARE(panel->GetCurrentPage(), 5);
    panel->ScrollToTop();
    QCOMPARE(panel->GetScroll(), 0);
    QCOMPARE(panel->GetCurrentPage(), 0);
    panel->SetSmoothScrolling(true);
    panel->NextPage();
    QCOMPARE(panel->GetCurrentPage(), 1);  // on its way there
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), 150, kTimeoutMs);
    QCOMPARE(panel->GetCurrentPage(), 1);
}

void TestReadingPanel::currentPage_pageJumpedToDeleted_theOneNowInItsPlace()
{
    // The page jumped to deleted (Delete): the next one takes its place at
    // the top of the view, and is the current page, to delete it in turn.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 2));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), 300, kTimeoutMs);
    QCOMPARE(panel->GetCurrentPage(), 2);
    QList<FakeBackend::Entry> entries;
    for (int i = 0; i < 6; ++i) {
        if (i != 2) {
            entries.append({PageName(i)});
        }
    }
    backend_->AddFolder(kBook, entries);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageCount(), 5);
    QCOMPARE(panel->GetScroll(), 300);
    QCOMPARE(panel->GetCurrentPage(), 2);
    QCOMPARE(panel->GetCurrentPath(), PagePath(3));
}

void TestReadingPanel::refresh_viewInTheBlockBeforeTheFirstPage_thatPageFollowedListedLower()
{
    // The view in the block before the first page (M27-02), a file listed
    // before that page (F5, or sorted again): the view follows the page, at
    // its top (code review: the part of the block was taken as a part of the
    // page's height, the view ending up a page above it).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->SetScroll(panel->GetLayout().GetMinScroll());
    QCOMPARE(panel->GetPageAt(QPoint(50, 1)), -1);  // the block
    const QString first = QStringLiteral("000.png");
    backend_->AddFile(JoinPath(kBook, first), Png(QSize(200, 300), Qt::white));
    QList<FakeBackend::Entry> entries{{first}};
    for (int i = 0; i < 6; ++i) {
        entries.append({PageName(i)});
    }
    backend_->AddFolder(kBook, entries);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageCount(), 7);
    QCOMPARE(panel->GetScroll(), panel->GetLayout().GetPageTop(1));
    QCOMPARE(panel->GetPageAt(QPoint(50, 1)), 1);  // the page that was first
}

void TestReadingPanel::refresh_viewInTheGapAboveAPageThenListedFirst_itsTop()
{
    // The view in the gap above a page, the pages before it gone: the page
    // is the first now, the block before it above it, no gap; the view at
    // its top, not in that block (code review, M27-02).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    panel->SetPageGap(10);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->SetScroll(panel->GetLayout().GetPageTop(1) - 5);
    QCOMPARE(panel->GetPageAt(QPoint(50, 6)), 1);
    QList<FakeBackend::Entry> entries;
    for (int i = 1; i < 6; ++i) {
        entries.append({PageName(i)});
    }
    backend_->AddFolder(kBook, entries);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageCount(), 5);
    QCOMPARE(panel->GetScroll(), 0);
    QCOMPARE(panel->GetPageAt(QPoint(50, 1)), 0);  // the page that was below the gap
}

void TestReadingPanel::refresh_samePages_theViewKeptItsPagesNotReadAgain()
{
    // docs/milestones/M28.5-left-bar.md, M28.5-19 (code review): listed
    // again with the same pages (a folder of the folder tree moved into the
    // folder shown, say), the view stays as it is: the animation playing is
    // not closed and started over, its pages not laid out and read again (F5
    // reads them again itself, Reload()). Pages changed: as before.
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 3));  // 004.gif
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    const AnimationPlayer& player = panel->GetAnimation();
    QTRY_VERIFY_WITH_TIMEOUT(player.GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    const int scroll = panel->GetScroll();
    QList<FakeBackend::Entry> entries;
    for (int i = 0; i < 6; ++i) {
        entries.append({AnimationsPageName(i)});
    }
    entries.append({QStringLiteral("extras"), NodeKind::Folder});
    backend_->AddFolder(kAnimations, entries);
    QSignalSpy states(&player, &AnimationPlayer::StateChanged);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(states.count(), 0);
    QCOMPARE(panel->GetAnimationPage(), 3);
    QCOMPARE(panel->GetScroll(), scroll);
    QCOMPARE(panel->GetPageCount(), 6);

    entries.removeFirst();  // 001.png gone
    backend_->AddFolder(kAnimations, entries);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageCount(), 5);
    QVERIFY(states.count() > 0);  // closed, to be opened again once laid out
}

void TestReadingPanel::refresh_samePages_theFoldersBesideLookedUpAgain()
{
    // M28.5-19 (code review): listed again with the same pages, the view as
    // it is, but the folders beside are looked up again: they may be others
    // (F5 after another program made one, a folder of the folder tree moved).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    const QString go_on =
        QStringLiteral("This is the last page\nClick here or drag the pages up to go to %1");
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetEndText(), go_on.arg(QStringLiteral("other")), kTimeoutMs);
    const QString made = QStringLiteral("D:/book 2");
    backend_->AddFolder(made, {{QStringLiteral("001.png")}});
    backend_->AddFile(JoinPath(made, QStringLiteral("001.png")), Png(QSize(100, 100), Qt::green));
    backend_->AddFolder(QStringLiteral("D:/"), {{QStringLiteral("animation"), NodeKind::Folder},
                                                {QStringLiteral("book"), NodeKind::Folder},
                                                {QStringLiteral("book 2"), NodeKind::Folder},
                                                {QStringLiteral("other"), NodeKind::Folder},
                                                {QStringLiteral("strip"), NodeKind::Folder}});
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetEndText(), go_on.arg(QStringLiteral("book 2")), kTimeoutMs);
}

void TestReadingPanel::paint_pageLoaded_drawnInTheColumnOnTheBackground()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(200, 120));
    QVERIFY(panel);
    panel->SetWidthPercent(50);  // 100 wide, from 50 to 150
    QVERIFY(ShowAndSettle(*panel, 0));
    const QImage shown = panel->viewport()->grab().toImage();
    const qreal ratio = shown.devicePixelRatio();
    const auto at = [&shown, ratio](int x, int y) {
        return shown.pixelColor(qRound(x * ratio), qRound(y * ratio));
    };
    QCOMPARE(at(100, 60).rgb(), PageColour(0).rgb());  // as 8-bit RGB
    QCOMPARE(at(10, 60).rgb(), panel->palette().color(QPalette::Base).rgb());
    QCOMPARE(at(190, 60).rgb(), panel->palette().color(QPalette::Base).rgb());
}

void TestReadingPanel::pageFailed_isAFailureNotLoadedAgain()
{
    // The fifth page is not an image: it fails, shown as a block, and stays
    // failed (the file itself is at fault) as the view moves.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->ShowPage(PagePath(4));
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(4) != nullptr, kTimeoutMs);
    QVERIFY(panel->GetLoadedPage(4)->error.has_value());
    panel->SetScroll(panel->GetScroll() + 1);
    QVERIFY(panel->GetLoadedPage(4) != nullptr);
    QVERIFY(panel->GetLoadedPage(4)->error.has_value());
}

void TestReadingPanel::pageFailedForNow_notReadAgainWhileNear_butWhenNearAgain()
{
    // A failure that may pass (the file could not be read; memory ran out):
    // shown as it is while the page stays near, not read again each time
    // the view moves (code review); read again when it comes near again.
    const QString folder = QStringLiteral("D:/unread");
    backend_->AddFolder(
        folder,
        {{QStringLiteral("001.png")}, {QStringLiteral("002.png")}, {QStringLiteral("003.png")}});
    backend_->AddFile(JoinPath(folder, QStringLiteral("001.png")), Png(QSize(200, 300), Qt::red));
    backend_->AddFile(JoinPath(folder, QStringLiteral("003.png")), Png(QSize(200, 300), Qt::blue));
    const VfsPath unread{JoinPath(folder, QStringLiteral("002.png")), QString()};
    QVERIFY(NavigateAndWait(folder));
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->SetPreloadPages(0);
    panel->ShowPage(VfsPath{JoinPath(folder, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(!panel->GetLayout().IsEstimated(0), kTimeoutMs);
    panel->SetScroll(panel->GetLayout().GetPageTop(1) + 10);
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(1) != nullptr, kTimeoutMs);
    QVERIFY(panel->GetLoadedPage(1)->error.has_value());
    QCOMPARE(panel->GetLoadedPage(1)->error->reason, LoadError::Reason::ReadFailed);
    QCOMPARE(backend_->GetReadCount(unread), 1);
    for (int step = 0; step < 4; ++step) {
        panel->SetScroll(panel->GetScroll() + 5);
        QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
        QCoreApplication::sendPostedEvents();
    }
    QCOMPARE(backend_->GetReadCount(unread), 1);
    QVERIFY(panel->GetLoadedPage(1)->error.has_value());
    QVERIFY(!panel->IsLoading());

    // Away (no longer near) and back: read again.
    panel->SetScroll(0);
    panel->SetScroll(panel->GetLayout().GetPageTop(1) + 10);
    QTRY_COMPARE_WITH_TIMEOUT(backend_->GetReadCount(unread), 2, kTimeoutMs);
}

void TestReadingPanel::locationChanged_thePagesGo()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 1));
    QSignalSpy changed(panel.get(), &ReadingPanel::CurrentPageChanged);
    navigator_->Navigate(VfsPath{kOther, QString()});
    QCOMPARE(panel->GetPageCount(), 0);
    QCOMPARE(panel->GetCurrentPage(), -1);
    QVERIFY(panel->GetLoadedPage(1) == nullptr);
    QCOMPARE(changed.count(), 1);
}

void TestReadingPanel::clear_stopsLoadingAndLetsThePagesGo()
{
    QVERIFY(NavigateAndWait());
    const auto cache = std::make_shared<ImageCache>();
    const auto panel = MakePanel(QSize(100, 120), cache);
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 1));
    panel->Clear();
    QVERIFY(panel->GetLoadedPage(1) == nullptr);
    QCOMPARE(cache->GetKeptBytes(), 0);
    // Moved meanwhile: nothing more loads.
    panel->SetScroll(600);
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QVERIFY(panel->GetLoadedPage(4) == nullptr);
    QVERIFY(panel->GetLoadedPage(5) == nullptr);
}

void TestReadingPanel::clear_thenFewerPages_noCurrentPageOutsideTheList()
{
    // Left at the last page (cleared), the list shorter meanwhile (M22): no
    // current page is given outside the list. The main window reads it when
    // the reading mode is entered again, before the page is shown.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 5));
    QCOMPARE(panel->GetCurrentPage(), 5);
    panel->Clear();
    QCOMPARE(panel->GetCurrentPage(), -1);  // none while it is not shown
    backend_->AddFolder(kBook, {{PageName(0)}, {PageName(1)}, {PageName(2)}});
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageCount(), 3);
    QCOMPARE(panel->GetCurrentPage(), -1);
}

void TestReadingPanel::clear_thenLaidOutAgain_noCurrentPageTold()
{
    // RD-05 (M31.5): left (cleared), the panel laid out again (the preview
    // mode's interpolation, the settings applied) worked out a current page
    // and told it: the main window took it for the page shown (the image
    // information's page, the history). None until a page is shown again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 2));
    panel->Clear();
    QSignalSpy current(panel.get(), &ReadingPanel::CurrentPageChanged);
    panel->SetInterpolation(Interpolation::NearestNeighbor);
    panel->SetWidthPercent(50);
    panel->resize(120, 140);
    QCoreApplication::processEvents();
    QCOMPARE(current.count(), 0);
    QCOMPARE(panel->GetCurrentPage(), -1);
}

void TestReadingPanel::cache_pageTurnedByThePreview_loadedUprightInstead()
{
    // The preview mode's page in the shared cache, scaled whole as wide as
    // the column but turned a quarter (auto-rotate, docs/milestones/
    // M27-display-and-switching.md; code review): its sides the other way
    // round, it was drawn squashed in the page's place, and never loaded.
    QVERIFY(NavigateAndWait());
    const auto cache = std::make_shared<ImageCache>();
    const auto panel = MakePanel(QSize(100, 120), cache);
    QVERIFY(panel);
    LoadedPage turned;
    turned.path = PagePath(0);
    turned.size = QSize(200, 300);
    turned.scaled = QImage(100, 67, QImage::Format_RGB32);  // 300x200 as the preview turned it
    turned.scaled.fill(Qt::black);
    turned.scaled_size = turned.scaled.size();
    turned.scaled_part = QRect(QPoint(0, 0), turned.scaled_size);
    turned.scaled_turns = 1;
    turned.interpolation = Resampler::Resolve(panel->GetInterpolation(), /*shrinking=*/true);
    cache->Insert(ImageCache::KeyFor(navigator_->GetImages().at(0)), std::move(turned));
    QVERIFY(ShowAndSettle(*panel, 0));
    const LoadedPage* page = panel->GetLoadedPage(0);
    QVERIFY(page != nullptr);
    QCOMPARE(page->scaled_turns, 0);
    QCOMPARE(DrawnSize(*page), QSize(100, 150));
}

void TestReadingPanel::bands_pageEnlarged_scaledNearTheViewAndLetGoFurther()
{
    // Enlarged with bicubic: its image kept, scaled a band at a time near the
    // view (a view above and below it), those further let go.
    QVERIFY(NavigateAndWait(kStrip));
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->SetInterpolation(Interpolation::Bicubic);
    panel->ShowPage(VfsPath{JoinPath(kStrip, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    const LoadedPage* page = panel->GetLoadedPage(0);
    QVERIFY(page->scaled.isNull());
    QCOMPARE(page->image->image.size(), QSize(50, 2000));
    QCOMPARE(panel->GetLayout().GetPageHeight(0), 4000);
    QTRY_VERIFY_WITH_TIMEOUT(panel->HasBand(0, 0), kTimeoutMs);
    QVERIFY(!panel->HasBand(0, 1));  // 1024 down, more than a view below

    panel->SetScroll(1500);  // band 1 in view; band 0 more than a view above
    QTRY_VERIFY_WITH_TIMEOUT(panel->HasBand(0, 1), kTimeoutMs);
    QVERIFY(!panel->HasBand(0, 0));
}

void TestReadingPanel::bands_bilinear_noneEnlargedAsItIsDrawn()
{
    QVERIFY(NavigateAndWait(kStrip));
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->ShowPage(VfsPath{JoinPath(kStrip, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QVERIFY(!panel->HasBand(0, 0));
}

void TestReadingPanel::bands_widthChanged_scaledAgainAtIt()
{
    QVERIFY(NavigateAndWait(kStrip));
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->SetInterpolation(Interpolation::Lanczos);
    panel->ShowPage(VfsPath{JoinPath(kStrip, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->HasBand(0, 0), kTimeoutMs);
    panel->SetWidthPercent(80);      // 80 wide: 80x3200
    QVERIFY(!panel->HasBand(0, 0));  // of the size before
    QTRY_VERIFY_WITH_TIMEOUT(panel->HasBand(0, 0), kTimeoutMs);
}

void TestReadingPanel::loading_scrolled_morePreloadedTheWayItGoes()
{
    // Two pages preloaded on the side it scrolls to, one on the other.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    panel->SetPreloadPages(2);
    QVERIFY(ShowAndSettle(*panel, 2));  // down, as it starts
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(3) != nullptr, kTimeoutMs);
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(4) != nullptr, kTimeoutMs);  // broken: failed
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(1) != nullptr, kTimeoutMs);
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QVERIFY(panel->GetLoadedPage(0) == nullptr);
    QVERIFY(panel->GetLoadedPage(5) == nullptr);

    panel->ScrollUp();  // 20 up: pages 1 and 2 in view
    QCOMPARE(panel->GetScroll(), 280);
    QVERIFY(panel->GetLoadedPage(4) == nullptr);  // let go
    QVERIFY(panel->GetLoadedPage(3) != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
}

void TestReadingPanel::scrollDown_aTenthOfTheView_andUpBack()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));  // six pages 150 high: 500 to scroll
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->ScrollDown();
    QCOMPARE(panel->GetScroll(), 40);
    panel->ScrollDown();
    QCOMPARE(panel->GetScroll(), 80);
    panel->ScrollUp();
    QCOMPARE(panel->GetScroll(), 40);
}

void TestReadingPanel::scrollDown_lowView_twentyPixels()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));  // a tenth is 12
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->ScrollDown();
    QCOMPARE(panel->GetScroll(), 20);
}

void TestReadingPanel::screenDown_aViewButATenth_andUpBack()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->ScreenDown();
    QCOMPARE(panel->GetScroll(), 360);
    // The bottom: the end block below the last page in view.
    const qint64 bottom = std::min<qint64>(720, panel->GetLayout().GetMaxScroll());
    panel->ScreenDown();
    QCOMPARE(panel->GetScroll(), bottom);
    panel->ScreenUp();
    QCOMPARE(panel->GetScroll(), bottom - 360);
}

void TestReadingPanel::scrollToTopAndBottom_theEndsOfTheColumn()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 2));
    panel->ScrollToBottom();
    // The last page's bottom at the view's (the broken page a block of its
    // own height, M14-02).
    QCOMPARE(panel->GetScroll(), panel->GetLayout().GetEndTop() - 400);
    panel->ScrollToTop();
    QCOMPARE(panel->GetScroll(), 0);
}

void TestReadingPanel::scrollToBottom_columnShorterThanTheView_staysAtTheTop()
{
    // A column shorter than the view: End leaves it at the first page's top,
    // the block before it out of view (code review: it went up into that
    // block, M27-02).
    QVERIFY(NavigateAndWait(kOther));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(panel->GetLayout().GetMinScroll() < 0);
    QCOMPARE(panel->GetLayout().GetMaxScroll(), 0);
    panel->ScrollToBottom();
    QCOMPARE(panel->GetScroll(), 0);
    QCOMPARE(panel->GetCurrentPage(), 0);
}

void TestReadingPanel::nextPage_theTopOfTheNextPage()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->SetScroll(20);
    panel->NextPage();
    QCOMPARE(panel->GetScroll(), 150);
    panel->NextPage();
    QCOMPARE(panel->GetScroll(), 300);
}

void TestReadingPanel::previousPage_thisPageThenTheOneBefore()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 2));
    panel->SetScroll(320);  // within page 2
    panel->PreviousPage();
    QCOMPARE(panel->GetScroll(), 300);  // its top
    panel->PreviousPage();
    QCOMPARE(panel->GetScroll(), 150);  // the one before
}

void TestReadingPanel::pageDownKey_aScreenDownAndPageUpBack()
{
    // Fixed before M26; keys of scrolling a screen since.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(Focus(*panel));
    QTest::keyClick(panel.get(), Qt::Key_PageDown);
    QCOMPARE(panel->GetScroll(), 360);
    QTest::keyClick(panel.get(), Qt::Key_PageUp);
    QCOMPARE(panel->GetScroll(), 0);
}

void TestReadingPanel::smoothScrolling_scrollDown_glidesFromWhereItGoes()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));  // smooth scrolling unless set
    panel->ScrollDown();
    panel->ScrollDown();  // from where the first goes
    QCOMPARE(panel->GetScrollTarget(), 80);
    QVERIFY(panel->GetScroll() < 80);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), 80, kTimeoutMs);
    QCOMPARE(panel->GetScrollTarget(), 80);
}

void TestReadingPanel::smoothScrolling_far_mostOfTheWayAtOnce()
{
    // From further than two views: at once to two views from there, then
    // gliding, not through all the pages between.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));  // 780 to scroll
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->ScrollToBottom();
    QCOMPARE(panel->GetScroll(), 540);
    QCOMPARE(panel->GetScrollTarget(), 780);
    // The broken page fails on the way, a block of its own height (M14-02):
    // the end where the column ends then.
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), panel->GetLayout().GetEndTop() - 120, kTimeoutMs);
}

void TestReadingPanel::smoothScrolling_columnChangesOnTheWay_endsOnTheSamePlace()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->NextPage();           // to 150, the top of page 1
    panel->SetWidthPercent(50);  // 50 wide: the pages 75 high
    QCOMPARE(panel->GetScrollTarget(), 75);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), 75, kTimeoutMs);
}

void TestReadingPanel::smoothScrolling_turnedOff_theGlideEndsThereAtOnce()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->ScreenDown();
    panel->SetSmoothScrolling(false);
    QCOMPARE(panel->GetScroll(), 360);
    QCOMPARE(panel->GetScrollTarget(), 360);
}

void TestReadingPanel::wheel_aStep_theLinesOfTheSystem()
{
    // A line as in the web browsers: 100 pixels for the 3 lines of Windows;
    // no more than a screen.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    const int lines = QApplication::wheelScrollLines();
    const qint64 step =
        lines > 0 ? std::min<qint64>(std::llround(lines * 100.0 / 3.0), 360) : qint64{360};
    Wheel(*panel, -120);
    QCOMPARE(panel->GetScroll(), step);
    Wheel(*panel, 120);
    QCOMPARE(panel->GetScroll(), 0);
    Wheel(*panel, -60);  // half a step, as touchpads turn it
    QCOMPARE(panel->GetScroll(), std::llround(static_cast<double>(step) / 2.0));
}

void TestReadingPanel::wheel_smallSteps_addUp()
{
    // RD-08 (M31.5): each small step (a touchpad's, a wheel set to a line)
    // was rounded by itself: under half a pixel each, they scrolled nothing.
    // They add up: as far as a step of the wheel together.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    const int lines = QApplication::wheelScrollLines();
    const auto restore = qScopeGuard([lines] { QApplication::setWheelScrollLines(lines); });
    QApplication::setWheelScrollLines(1);  // a step of 33 pixels
    for (int i = 0; i < 120; ++i) {
        Wheel(*panel, -1);  // a 120th of a step each: under a third of a pixel
    }
    QCOMPARE(panel->GetScroll(), 33);
}

void TestReadingPanel::wheel_mouseOverTheScrollBar_scrollsThePages()
{
    // docs/milestones/M30-startup-history.md, M30-06: the mouse on the
    // scroll bar drawn at the right edge (wide), the wheel turned: the pages
    // scroll, as with the mouse over them.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    auto* down = panel->findChild<OverlayScrollBar*>(QStringLiteral("overlayVerticalScrollBar"));
    QVERIFY(down != nullptr && down->isVisible());
    QWindow* window = panel->window()->windowHandle();
    QVERIFY(window != nullptr);
    const QPoint middle = panel->mapTo(panel->window(), QPoint(40, 60));
    const QPoint edge = panel->mapTo(panel->window(), QPoint(panel->width() - 3, 60));
    QTest::mouseMove(window, middle);
    QTest::mouseMove(window, edge);
    QTest::mouseMove(window, edge + QPoint(0, 2));
    QVERIFY(down->IsWide());
    const qint64 before = panel->GetScroll();
    QTest::wheelEvent(window, edge + QPoint(0, 2), QPoint(0, -120));
    QVERIFY(panel->GetScroll() > before);
}

void TestReadingPanel::wheel_pixels_scrollAsTheyCome()
{
    // A touchpad that scrolls by itself (macOS): at once, not gliding.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    Wheel(*panel, -15, QPoint(0, -30), {}, Qt::ScrollUpdate);
    QCOMPARE(panel->GetScroll(), 30);
    QCOMPARE(panel->GetScrollTarget(), 30);
}

void TestReadingPanel::wheel_wheelWithPixels_byItsSteps()
{
    // A wheel whose events have pixels too (Wayland, M19): by its steps, as
    // on Windows, not by its pixels.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    Wheel(*panel, -120);
    const qint64 step = panel->GetScroll();
    QVERIFY(step > 15);
    Wheel(*panel, 120);
    Wheel(*panel, -120, QPoint(0, -15));
    QCOMPARE(panel->GetScroll(), step);
}

void TestReadingPanel::drag_scrollsWithTheMouseAndStopsWhenLetGo()
{
    // The column follows the mouse, by a hand; let go, it stops (no inertia).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    QWidget* viewport = panel->viewport();
    QCOMPARE(viewport->cursor().shape(), Qt::OpenHandCursor);
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 300));
    QTest::mouseMove(viewport, QPoint(50, 240));  // 60 up: the column goes up with it
    QCOMPARE(panel->GetScroll(), 60);
    QCOMPARE(viewport->cursor().shape(), Qt::ClosedHandCursor);
    QTest::mouseMove(viewport, QPoint(50, 250));
    QCOMPARE(panel->GetScroll(), 50);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 250));
    QCOMPARE(panel->GetScroll(), 50);
    QCOMPARE(panel->GetScrollTarget(), 50);
    QCOMPARE(viewport->cursor().shape(), Qt::OpenHandCursor);
}

void TestReadingPanel::cursor_columnFits_aHandForTheBlockAbove()
{
    // A page 100x100 and the end block in a view 400 high: the column fits,
    // but the block before the first page is above it, to drag into view
    // (M27-02; no hand before). No pages: nothing to drag.
    QVERIFY(NavigateAndWait(kOther));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    const ReadingLayout& layout = panel->GetLayout();
    QCOMPARE(layout.GetMaxScroll(), 0);
    QCOMPARE(layout.GetMinScroll(), -layout.GetOptions().start_height);
    QCOMPARE(panel->viewport()->cursor().shape(), Qt::OpenHandCursor);
    backend_->AddFolder(QStringLiteral("D:/empty"), QList<FakeBackend::Entry>{});
    QVERIFY(NavigateAndWait(QStringLiteral("D:/empty")));
    QCOMPARE(panel->GetPageCount(), 0);
    QCOMPARE(panel->viewport()->cursor().shape(), Qt::ArrowCursor);
}

void TestReadingPanel::pageFailed_wideColumn_detailsUnderTheTitleInTheMiddle()
{
    // M16 (the owner), as in the preview mode: the details as wide as their
    // longest line, in the middle under the title; not from the left of a
    // column two thirds as wide as the block.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(1600, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 4));  // the broken page at the top
    QTRY_COMPARE_WITH_TIMEOUT(ErrorViews(*panel).size(), 1, kTimeoutMs);
    const PageErrorView* view = ErrorViews(*panel).first();
    const QWidget* details = view->findChild<QWidget*>(QStringLiteral("errorDetails"));
    QVERIFY(details != nullptr);
    QTRY_VERIFY(details->isVisible() && details->width() > 0);
    const QRect area(details->mapTo(view, QPoint(0, 0)), details->size());
    QVERIFY2(std::abs(area.center().x() - view->rect().center().x()) <= 1,
             qPrintable(QStringLiteral("%1 of %2").arg(area.center().x()).arg(view->width())));
    QVERIFY(area.width() < view->width() / 2);
}

void TestReadingPanel::pageErrorView_anotherErrorNotShown_measuredWithItsOwnLines()
{
    // The blocks of the pages that failed are measured with one view that is
    // never shown (GetErrorBlocks()); at the same width, the height of the
    // error before stayed (M16 code review): the details of a longer one cut.
    LoadError unknown;
    unknown.path = VfsPath{QStringLiteral("C:/漫畫/003.png"), QString()};
    unknown.reason = LoadError::Reason::UnknownFormat;
    LoadError corrupt;
    corrupt.path = VfsPath{QStringLiteral("C:/漫畫/007.jpg"), QString()};
    corrupt.reason = LoadError::Reason::Corrupt;
    corrupt.detected_format = QStringLiteral("JPEG");
    corrupt.decoder = QStringLiteral("libjpeg-turbo 3.2.1");
    corrupt.message = QStringLiteral("a long message of the decoder, ").repeated(12);
    PageErrorView measure;
    measure.SetError(unknown);
    const int before = measure.heightForWidth(300);
    measure.SetError(corrupt);
    PageErrorView fresh;
    fresh.SetError(corrupt);
    QVERIFY(fresh.heightForWidth(300) > before);
    QCOMPARE(measure.heightForWidth(300), fresh.heightForWidth(300));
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

void TestReadingPanel::doubleClick_left_asksForItsAction()
{
    // M16 (4.2-6): as the preview mode does with clicks not turning pages;
    // the action set for it since M26 (full screen before).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    QSignalSpy asked(panel.get(), &ReadingPanel::MouseActionRequested);
    QTest::mouseDClick(panel->viewport(), Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseRelease(panel->viewport(), Qt::LeftButton, {}, QPoint(50, 200));
    QCOMPARE(Inputs(asked), QList<MouseInput>{MouseInput::DoubleClick});
    QTest::mouseDClick(panel->viewport(), Qt::RightButton, {}, QPoint(50, 200));
    QTest::mouseRelease(panel->viewport(), Qt::RightButton, {}, QPoint(50, 200));
    QCOMPARE(Inputs(asked), QList<MouseInput>{MouseInput::DoubleClick});
}

void TestReadingPanel::middleButton_asksForItsActionWhenPressed()
{
    // docs/project_plan.md, 滑鼠操作 (M26): pressed, as the side buttons,
    // also the second of two quick presses (a double click).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    QSignalSpy asked(panel.get(), &ReadingPanel::MouseActionRequested);
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::MiddleButton, {}, QPoint(50, 200));
    QCOMPARE(Inputs(asked), QList<MouseInput>{MouseInput::MiddleClick});
    QTest::mouseRelease(viewport, Qt::MiddleButton, {}, QPoint(50, 200));
    QTest::mouseDClick(viewport, Qt::MiddleButton, {}, QPoint(50, 200));
    QTest::mouseRelease(viewport, Qt::MiddleButton, {}, QPoint(50, 200));
    QCOMPARE(Inputs(asked), (QList<MouseInput>{MouseInput::MiddleClick, MouseInput::MiddleClick}));
}

void TestReadingPanel::rightButton_withAnAction_asksForItAndOnlyShiftOpensTheMenu()
{
    // M26: let go, when the menu would come on Windows; Shift and the right
    // button, or the menu key, for the menu.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(panel->GetRightButtonOpensMenu());
    panel->SetRightButtonOpensMenu(false);
    QSignalSpy asked(panel.get(), &ReadingPanel::MouseActionRequested);
    QSignalSpy menu(panel.get(), &ReadingPanel::ContextMenuRequested);
    QWidget* viewport = panel->viewport();
    const QPoint at(50, 200);
    QTest::mousePress(viewport, Qt::RightButton, {}, at);
    QVERIFY(asked.isEmpty());
    QTest::mouseRelease(viewport, Qt::RightButton, {}, at);
    QCOMPARE(Inputs(asked), QList<MouseInput>{MouseInput::RightClick});
    QContextMenuEvent mouse(QContextMenuEvent::Mouse, at, viewport->mapToGlobal(at));
    QApplication::sendEvent(viewport, &mouse);
    QCOMPARE(menu.count(), 0);

    QTest::mousePress(viewport, Qt::RightButton, Qt::ShiftModifier, at);
    QTest::mouseRelease(viewport, Qt::RightButton, Qt::ShiftModifier, at);
    QContextMenuEvent shift(QContextMenuEvent::Mouse, at, viewport->mapToGlobal(at),
                            Qt::ShiftModifier);
    QApplication::sendEvent(viewport, &shift);
    QCOMPARE(asked.count(), 1);
    QCOMPARE(menu.count(), 1);
    QContextMenuEvent key(QContextMenuEvent::Keyboard, QPoint(), QPoint());
    QApplication::sendEvent(viewport, &key);
    QCOMPARE(menu.count(), 2);
    QCOMPARE(asked.count(), 1);
}

void TestReadingPanel::pageRead_pagesLoaded_toldNotTheBrokenOne()
{
    // M29-13: the pages read tell the window, as the preview mode's.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QSignalSpy read(panel.get(), &ReadingPanel::PageRead);
    QVERIFY(ShowAndSettle(*panel, 3));  // pages 3 to 5; 4 is broken
    QTRY_VERIFY_WITH_TIMEOUT(read.count() >= 2, kTimeoutMs);
    QStringList paths;
    for (const QList<QVariant>& args : std::as_const(read)) {
        paths << args.first().value<VfsPath>().host;
    }
    QVERIFY(paths.contains(PagePath(3).host));
    QVERIFY(!paths.contains(PagePath(4).host));
}

void TestReadingPanel::pageFailed_errorPlaceholderOverItsBlock()
{
    // The broken page, from 600: the preview mode's error placeholder over
    // its block (M14-02), in text that can be selected; reported once, for
    // the error list.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QSignalSpy failed(panel.get(), &ReadingPanel::PageFailed);
    QVERIFY(ShowAndSettle(*panel, 3));  // 450 to 850: pages 3 to 5
    QTRY_COMPARE_WITH_TIMEOUT(ErrorViews(*panel).size(), 1, kTimeoutMs);
    const PageErrorView* view = ErrorViews(*panel).first();
    const int block = static_cast<int>(panel->GetLayout().GetPageHeight(4));
    QCOMPARE(view->geometry(), QRect(0, 150, 100, block));
    QCOMPARE(view->GetError().path, PagePath(4));
    const auto* name = view->findChild<QLabel*>(QStringLiteral("errorName"));
    QVERIFY(name != nullptr);
    QCOMPARE(name->text(), QStringLiteral("005.png"));
    QVERIFY(name->textInteractionFlags().testFlag(Qt::TextSelectableByMouse));
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.first().first().value<LoadError>().path, PagePath(4));

    panel->SetScroll(300);  // 300 to 700: its top part in view
    QCOMPARE(ErrorViews(*panel).size(), 1);
    QCOMPARE(ErrorViews(*panel).first()->geometry(), QRect(0, 300, 100, block));
    panel->SetScroll(0);  // out of view
    QVERIFY(ErrorViews(*panel).isEmpty());
    panel->SetScroll(450);  // back: not reported again
    QCOMPARE(ErrorViews(*panel).size(), 1);
    QCOMPARE(failed.count(), 1);
}

void TestReadingPanel::pageFailed_aBlockFittingItsErrorThatMovesWithIt()
{
    // The fifth page fails: a block a little higher than its error, not as
    // high as the page before it (estimated from it until then); the error
    // over the whole block, moving with it (M14-02).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(300, 400));  // the pages 450 high
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 3));
    panel->SetScroll(panel->GetLayout().GetPageTop(4) - 100);
    QTRY_VERIFY_WITH_TIMEOUT(ErrorViews(*panel).size() == 1, kTimeoutMs);
    const ReadingLayout& layout = panel->GetLayout();
    QVERIFY(!layout.IsEstimated(4));
    const qint64 block = layout.GetPageHeight(4);
    QVERIFY(block < layout.GetPageHeight(3));
    const qreal ratio = panel->viewport()->devicePixelRatioF();
    PageErrorView* view = ErrorViews(*panel).first();
    QVERIFY(block / ratio >= view->heightForWidth(view->width()));  // the whole error fits
    const auto expected = [&] {
        return QRectF(layout.GetColumnLeft() / ratio,
                      static_cast<qreal>(layout.GetPageTop(4) - panel->GetScroll()) / ratio,
                      layout.GetColumnWidth() / ratio, static_cast<qreal>(block) / ratio)
            .toAlignedRect();
    };
    QCOMPARE(view->geometry(), expected());
    // Only its bottom in view: the error above, as the block is.
    panel->SetScroll(layout.GetPageTop(4) + block - 10);
    QCOMPARE(view->geometry(), expected());
    QVERIFY(view->geometry().top() < 0);
}

void TestReadingPanel::pageFailed_locationLeftAndBack_reportedAgain()
{
    // The errors of the location left are cleared from the list: reported
    // again once back.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QSignalSpy failed(panel.get(), &ReadingPanel::PageFailed);
    QVERIFY(ShowAndSettle(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, kTimeoutMs);
    QVERIFY(NavigateAndWait(kOther));
    QVERIFY(ErrorViews(*panel).isEmpty());
    QVERIFY(NavigateAndWait());
    QVERIFY(ShowAndSettle(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 2, kTimeoutMs);
}

void TestReadingPanel::pageFailed_dragBesideTheText_scrolls()
{
    // Beside its text, the placeholder is the panel's: dragged, it scrolls.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(ErrorViews(*panel).size(), 1, kTimeoutMs);
    PageErrorView* view = ErrorViews(*panel).first();
    QPoint beside(1, -1);
    for (int y = 0; y < view->height() && beside.y() < 0; ++y) {
        if (view->childAt(1, y) == nullptr) {
            beside.setY(y);
        }
    }
    QVERIFY(beside.y() >= 0);
    const QPoint at = view->mapTo(panel->viewport(), beside);
    QTest::mousePress(view, Qt::LeftButton, {}, beside);
    QTest::mouseMove(panel->viewport(), at - QPoint(0, 30));
    QCOMPARE(panel->GetScroll(), 480);
    QTest::mouseRelease(panel->viewport(), Qt::LeftButton, {}, at - QPoint(0, 30));
}

void TestReadingPanel::zoomIn_tenPercentTo100ThenTheZoomStepsTo400()
{
    // Told to be kept in the settings; set from the settings, not. Past the
    // view's width, the preview mode's zoom steps (M14-01: no wider than the
    // view before).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QSignalSpy changed(panel.get(), &ReadingPanel::WidthPercentChanged);
    panel->SetWidthPercent(70);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->ZoomIn();
    QCOMPARE(panel->GetWidthPercent(), 80);
    QCOMPARE(panel->GetLayout().GetColumnWidth(), 80);
    QCOMPARE(changed.count(), 1);
    panel->ZoomIn();
    panel->ZoomIn();
    QCOMPARE(panel->GetWidthPercent(), 100);
    QCOMPARE(changed.count(), 3);
    for (const int percent : {125, 150, 200, 300, 400}) {
        panel->ZoomIn();
        QCOMPARE(panel->GetWidthPercent(), percent);
    }
    QCOMPARE(panel->GetLayout().GetColumnWidth(), 400);
    QCOMPARE(changed.count(), 8);
    panel->ZoomIn();  // the widest already
    QCOMPARE(panel->GetWidthPercent(), 400);
    QCOMPARE(changed.count(), 8);
    panel->ZoomOut();
    QCOMPARE(panel->GetWidthPercent(), 300);
}

void TestReadingPanel::zoomOut_tenPercentNarrowerDownToTwenty()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QSignalSpy changed(panel.get(), &ReadingPanel::WidthPercentChanged);
    panel->SetWidthPercent(40);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->ZoomOut();
    QCOMPARE(panel->GetWidthPercent(), 30);
    panel->ZoomOut();
    QCOMPARE(panel->GetWidthPercent(), 20);
    QCOMPARE(panel->GetLayout().GetColumnWidth(), 20);
    panel->ZoomOut();  // the narrowest already
    QCOMPARE(panel->GetWidthPercent(), 20);
    QCOMPARE(changed.count(), 2);
}

void TestReadingPanel::zoomIn_betweenSteps_toTheStepsAround()
{
    // Typed in (75%): Ctrl+= and Ctrl+- go to the steps of 10% around it.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->ChooseWidthPercent(75);
    panel->ZoomIn();
    QCOMPARE(panel->GetWidthPercent(), 80);
    panel->ChooseWidthPercent(75);
    panel->ZoomOut();
    QCOMPARE(panel->GetWidthPercent(), 70);
    panel->ChooseWidthPercent(110);  // past 100%, the zoom steps around it
    panel->ZoomIn();
    QCOMPARE(panel->GetWidthPercent(), 125);
    panel->ChooseWidthPercent(110);
    panel->ZoomOut();
    QCOMPARE(panel->GetWidthPercent(), 100);
}

void TestReadingPanel::zoomKeys_ctrlAndKeypadPlus_widerAsCtrlEquals()
{
    // M23, as in the preview mode: Ctrl and the keypad's "+" did nothing
    // (Ctrl++, not Ctrl+=), its "-" did what Ctrl+- does.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetWidthPercent(70);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(Focus(*panel));
    QTest::keyClick(panel.get(), Qt::Key_Plus, Qt::ControlModifier | Qt::KeypadModifier);
    QCOMPARE(panel->GetWidthPercent(), 80);
    QTest::keyClick(panel.get(), Qt::Key_Minus, Qt::ControlModifier | Qt::KeypadModifier);
    QCOMPARE(panel->GetWidthPercent(), 70);
}

void TestReadingPanel::zoomKeys_plusAndMinusAlone_doNothing()
{
    // M26.5 (表 1), as in the preview and the thumbnail mode: zooming in and
    // out global, without + and - alone, of the keyboard or the keypad (M26
    // had them); Ctrl++ still.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetWidthPercent(70);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(Focus(*panel));
    // Checked after each: one zooming in and the next out would leave the
    // width as it was (M26.5 code review).
    QTest::keyClick(panel.get(), Qt::Key_Plus);
    QCOMPARE(panel->GetWidthPercent(), 70);
    QTest::keyClick(panel.get(), Qt::Key_Minus);
    QCOMPARE(panel->GetWidthPercent(), 70);
    QTest::keyClick(panel.get(), Qt::Key_Plus, Qt::KeypadModifier);
    QCOMPARE(panel->GetWidthPercent(), 70);
    QTest::keyClick(panel.get(), Qt::Key_Minus, Qt::KeypadModifier);
    QCOMPARE(panel->GetWidthPercent(), 70);
    QTest::keyClick(panel.get(), Qt::Key_Plus, Qt::ControlModifier);
    QCOMPARE(panel->GetWidthPercent(), 80);
}

void TestReadingPanel::zoomKeys_globalKeysChanged_changeTheWidth()
{
    // M26.5 (設計重點 1.1): zooming in and out is global, its keys set once
    // for the three modes; here the page width.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetWidthPercent(70);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(Focus(*panel));
    QVERIFY(
        shortcuts.SetShortcuts(KeyContext::Global, KeyAction::ZoomIn, {QKeySequence(Qt::Key_F7)}));
    QVERIFY(
        shortcuts.SetShortcuts(KeyContext::Global, KeyAction::ZoomOut, {QKeySequence(Qt::Key_F8)}));
    QTest::keyClick(panel.get(), Qt::Key_F7);
    QCOMPARE(panel->GetWidthPercent(), 80);
    QTest::keyClick(panel.get(), Qt::Key_F8);
    QTest::keyClick(panel.get(), Qt::Key_F8);
    QCOMPARE(panel->GetWidthPercent(), 60);
    // The keys before: no longer.
    QTest::keyClick(panel.get(), Qt::Key_Equal, Qt::ControlModifier);
    QCOMPARE(panel->GetWidthPercent(), 60);
}

void TestReadingPanel::shortcuts_keysFormerlyFixed_canBeRemoved()
{
    // M26: PageDown, PageUp and Esc were fixed before; taken off their
    // actions, they do nothing, the actions' other keys still work.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    QVERIFY(shortcuts.SetShortcuts(KeyContext::ReadingMode, KeyAction::PageDown,
                                   {QKeySequence(Qt::Key_Space)}));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::ReadingMode, KeyAction::PageUp,
                                   {QKeySequence(Qt::SHIFT | Qt::Key_Space)}));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::ReadingMode, KeyAction::LeaveMode, {}));
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(Focus(*panel));
    QSignalSpy leave(panel.get(), &ReadingPanel::LeaveRequested);
    QTest::keyClick(panel.get(), Qt::Key_PageDown);
    QTest::keyClick(panel.get(), Qt::Key_Escape);
    QCOMPARE(panel->GetScroll(), 0);
    QCOMPARE(leave.count(), 0);
    QTest::keyClick(panel.get(), Qt::Key_Space);
    QCOMPARE(panel->GetScroll(), 360);
    QTest::keyClick(panel.get(), Qt::Key_PageUp);
    QCOMPARE(panel->GetScroll(), 360);
}

void TestReadingPanel::zoomFit_asWideAsTheView()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QSignalSpy changed(panel.get(), &ReadingPanel::WidthPercentChanged);
    panel->SetWidthPercent(40);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->ZoomFit();
    QCOMPARE(panel->GetWidthPercent(), 100);
    QCOMPARE(panel->GetLayout().GetColumnWidth(), 100);
    QCOMPARE(changed.count(), 1);
    panel->ZoomFit();
    QCOMPARE(changed.count(), 1);
}

void TestReadingPanel::chooseWidthPercent_asChosenWithinTheLimits()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QSignalSpy changed(panel.get(), &ReadingPanel::WidthPercentChanged);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->ChooseWidthPercent(60);
    QCOMPARE(panel->GetWidthPercent(), 60);
    QCOMPARE(changed.count(), 1);
    panel->ChooseWidthPercent(60);
    QCOMPARE(changed.count(), 1);
    panel->ChooseWidthPercent(5);
    QCOMPARE(panel->GetWidthPercent(), 20);
    panel->ChooseWidthPercent(150);  // M14-01: wider than the view
    QCOMPARE(panel->GetWidthPercent(), 150);
    panel->ChooseWidthPercent(500);
    QCOMPARE(panel->GetWidthPercent(), 400);
    QCOMPARE(changed.count(), 4);
}

void TestReadingPanel::wider_thanTheView_scrolledAcrossFromItsMiddle()
{
    // 200% of a view 100 wide: the pages 200 wide, from the middle at first;
    // dragged or the wheel with Shift (or a wheel across), they scroll across
    // (M14-01). Wider again: the middle of the view stays on the same point.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->SetWidthPercent(200);
    const ReadingLayout& layout = panel->GetLayout();
    QCOMPARE(layout.GetContentWidth(), 200);
    QCOMPARE(layout.GetMaxScrollX(), 100);
    QCOMPARE(panel->GetScrollX(), 50);
    QCOMPARE(panel->viewport()->cursor().shape(), Qt::OpenHandCursor);

    const QPoint start(50, 200);
    QTest::mousePress(panel->viewport(), Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(panel->viewport(), start + QPoint(-30, 0));
    QTest::mouseMove(panel->viewport(), start + QPoint(-40, -10));
    QTest::mouseRelease(panel->viewport(), Qt::LeftButton, Qt::NoModifier,
                        start + QPoint(-40, -10));
    QCOMPARE(panel->GetScrollX(), 90);
    QCOMPARE(panel->GetScroll(), 10);

    Wheel(*panel, 120, QPoint(), Qt::ShiftModifier);  // a step left
    QVERIFY(panel->GetScrollX() < 90);
    QCOMPARE(panel->GetScroll(), 10);  // not down
    const qint64 across = panel->GetScrollX();
    QWheelEvent wheel(QPointF(10, 10), panel->viewport()->mapToGlobal(QPointF(10, 10)), QPoint(),
                      QPoint(-120, 0), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(panel->viewport(), &wheel);  // a wheel across: right
    QVERIFY(panel->GetScrollX() > across);

    panel->SetScrollX(0);         // at the left: its middle is 50 of 200
    panel->SetWidthPercent(400);  // 400 wide: 100 of 400 in the middle
    QCOMPARE(panel->GetScrollX(), 50);
    panel->SetWidthPercent(100);  // as wide as the view: not across
    QCOMPARE(panel->GetScrollX(), 0);
    QCOMPARE(layout.GetMaxScrollX(), 0);
}

void TestReadingPanel::originalSize_pagesAsLargeAsTheyAre_loadedWhole()
{
    // M14-01: each page as large as its image (200 x 300 here: wider than the
    // view, from the middle across), loaded whole and not scaled; M back to
    // the percent kept, and Ctrl+1 to it again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetWidthPercent(80);
    QVERIFY(ShowAndSettle(*panel, 0));
    QSignalSpy changed(panel.get(), &ReadingPanel::WidthPercentChanged);
    panel->GetAction(KeyAction::SwitchDisplayMode)->trigger();  // M
    QVERIFY(panel->IsOriginalSize());
    QCOMPARE(changed.count(), 1);
    const ReadingLayout& layout = panel->GetLayout();
    QCOMPARE(layout.GetPageWidth(0), 200);  // a pixel of the image for each of the screen
    QCOMPARE(layout.GetPageHeight(0), 300);
    QCOMPARE(layout.GetContentWidth(), 200);
    QCOMPARE(panel->GetScrollX(), layout.GetMaxScrollX() / 2);
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr &&
                                 panel->GetLoadedPage(0)->scaled.isNull() &&
                                 panel->GetLoadedPage(0)->image.has_value() &&
                                 panel->GetLoadedPage(0)->image->image.width() == 200,
                             kTimeoutMs);
    QVERIFY(panel->GetAction(KeyAction::ZoomOriginal)->isChecked());
    panel->GetAction(KeyAction::SwitchDisplayMode)->trigger();  // M again
    QVERIFY(!panel->IsOriginalSize());
    QCOMPARE(panel->GetWidthPercent(), 80);
    QCOMPARE(layout.GetPageWidth(0), 80);
    panel->GetAction(KeyAction::ZoomOriginal)->trigger();  // Ctrl+1
    QVERIFY(panel->IsOriginalSize());
    QCOMPARE(changed.count(), 3);
    panel->SetOriginalSize(false);  // from the settings: not told
    QCOMPARE(changed.count(), 3);
}

void TestReadingPanel::originalSize_zoomInAndOut_fromThePageShown()
{
    // Ctrl+= and Ctrl+- in the original size: the percent from the width of
    // the page shown (200 of a view 100 wide: 200%), then the step after it.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->ChooseOriginalSize();
    panel->ZoomIn();
    QVERIFY(!panel->IsOriginalSize());
    QCOMPARE(panel->GetWidthPercent(), 300);
    panel->ChooseOriginalSize();
    panel->ZoomOut();
    QCOMPARE(panel->GetWidthPercent(), 150);
}

void TestReadingPanel::setShrinkOnly_narrowPages_asLargeAsTheyAreAtOnce()
{
    // M27 (設計重點 1): the pages 200×300 enlarged to a column 400 wide;
    // only shrinking, each as large as it is in the middle of the view at
    // once, the view still at the top of the page shown; not told (from the
    // settings). Not set, as wide as the column again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 300));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 2));
    const ReadingLayout& layout = panel->GetLayout();
    const int view = panel->viewport()->width();
    QCOMPARE(layout.GetPageWidth(2), view);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), layout.GetPageTop(2), kTimeoutMs);
    QSignalSpy view_changed(panel.get(), &ReadingPanel::ViewChanged);
    QSignalSpy width_changed(panel.get(), &ReadingPanel::WidthPercentChanged);
    panel->SetShrinkOnly(true);
    QVERIFY(panel->IsShrinkOnly());
    QCOMPARE(layout.GetPageWidth(2), 200);
    QCOMPARE(layout.GetPageHeight(2), 300);
    QCOMPARE(panel->GetScroll(), 600);  // page 2's top, 2 x 300
    QCOMPARE(panel->GetCurrentPage(), 2);
    QVERIFY(view_changed.count() > 0);
    QCOMPARE(width_changed.count(), 0);
    QCOMPARE(panel->GetWidthPercent(), 100);
    // In the middle across: nothing beside it (its edges count as on it).
    const int left = (view - 200) / 2;
    QCOMPARE(panel->GetPageAt(QPoint(left - 1, 10)), -1);
    QCOMPARE(panel->GetPageAt(QPoint(left, 10)), 2);
    QCOMPARE(panel->GetPageAt(QPoint(left + 200, 10)), 2);
    QCOMPARE(panel->GetPageAt(QPoint(left + 201, 10)), -1);
    panel->SetShrinkOnly(false);
    QCOMPARE(layout.GetPageWidth(2), view);
    QCOMPARE(panel->GetScroll(), layout.GetPageTop(2));
}

void TestReadingPanel::pageBackground_eachColour_besideBetweenUnderAndAfterThePages_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<QColor>("custom");
    QTest::addColumn<QColor>("text");   // none: the palette's
    QTest::addColumn<QColor>("block");  // none: the palette's

    using Kind = PageBackground::Kind;
    QTest::newRow("theme") << static_cast<int>(Kind::Theme) << QColor() << QColor() << QColor();
    QTest::newRow("black") << static_cast<int>(Kind::Black) << QColor() << DarkTheme().text
                           << QColor(0x07, 0x07, 0x07);
    QTest::newRow("white") << static_cast<int>(Kind::White) << QColor() << LightTheme().text
                           << QColor(0xF8, 0xF8, 0xF8);
    QTest::newRow("gray") << static_cast<int>(Kind::Gray) << QColor() << QColor(0x00, 0x00, 0x00)
                          << QColor(0x79, 0x79, 0x79);
    QTest::newRow("custom") << static_cast<int>(Kind::Custom) << QColor(0x33, 0x66, 0x99)
                            << QColor(0xFF, 0xFF, 0xFF) << QColor(0x3A, 0x6D, 0xA0);
}

void TestReadingPanel::pageBackground_eachColour_besideBetweenUnderAndAfterThePages()
{
    // M27 (設計重點 2): beside the column, between the pages and in the end
    // block; under the page that failed a little lighter or darker, its
    // error and the end's text by the colour's lightness. At once; the
    // theme's as before.
    QFETCH(int, kind);
    QFETCH(QColor, custom);
    QFETCH(QColor, text);
    QFETCH(QColor, block);
    const PageBackground background{.kind = static_cast<PageBackground::Kind>(kind),
                                    .custom = custom};
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(200, 400));
    QVERIFY(panel);
    panel->SetWidthPercent(50);  // 100 wide, from 50 to 150; the pages 150 high
    panel->SetPageGap(10);
    QVERIFY(ShowAndSettle(*panel, 3));  // 480 at the top, the failed page's block from 640
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), 480, kTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(ErrorViews(*panel).size(), 1, kTimeoutMs);
    panel->SetPageBackground(background);
    QCOMPARE(panel->GetPageBackground(), background);
    const QPalette& palette = panel->palette();
    const std::optional<QColor> set = background.GetColor();
    const QColor colour = set ? *set : palette.color(QPalette::Base);
    if (!text.isValid()) {
        text = palette.color(QPalette::Text);
        block = palette.color(QPalette::AlternateBase);
    }
    const PageColors colors = panel->GetPageColors();
    QCOMPARE(colors.background, colour);
    QCOMPARE(colors.text, text);
    QCOMPARE(colors.block, block);

    QImage shown = panel->viewport()->grab().toImage();
    const auto at = [&shown](int x, int y) {
        const qreal ratio = shown.devicePixelRatio();
        return shown.pixelColor(qRound(x * ratio), qRound(y * ratio)).rgb();
    };
    QCOMPARE(at(10, 60), colour.rgb());    // beside the column
    QCOMPARE(at(100, 155), colour.rgb());  // between pages 3 and 4
    QCOMPARE(at(52, 162), block.rgb());    // under the error, at its corner
    const auto* reason =
        ErrorViews(*panel).first()->findChild<QLabel*>(QStringLiteral("errorReason"));
    QVERIFY(reason != nullptr);
    QCOMPARE(reason->palette().color(QPalette::WindowText), text);

    QVERIFY(ScrollToTheEnd(*panel));
    const ReadingLayout& layout = panel->GetLayout();
    const int end_top = static_cast<int>(layout.GetEndTop() - panel->GetScroll());
    shown = panel->viewport()->grab().toImage();
    QCOMPARE(at(2, end_top + 1), colour.rgb());  // the end block, above its text
}

void TestReadingPanel::wheel_shiftNotWiderThanTheView_scrollsAsWithoutIt()
{
    // Shift with the wheel scrolls across only when the pages are wider than
    // the view (M14-01, code review); otherwise down and up, as before.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    Wheel(*panel, -120, QPoint(), Qt::ShiftModifier);
    QVERIFY(panel->GetScroll() > 0);
    QCOMPARE(panel->GetScrollX(), 0);
}

void TestReadingPanel::ctrlWheel_widerAndNarrower_notScrolled()
{
    // A step of the width for each step of the wheel, away from the user
    // wider; a touchpad's small steps add up to one.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QSignalSpy changed(panel.get(), &ReadingPanel::WidthPercentChanged);
    panel->SetWidthPercent(50);
    QVERIFY(ShowAndSettle(*panel, 0));
    Wheel(*panel, 120, QPoint(), Qt::ControlModifier);
    QCOMPARE(panel->GetWidthPercent(), 60);
    Wheel(*panel, -240, QPoint(), Qt::ControlModifier);
    QCOMPARE(panel->GetWidthPercent(), 40);
    Wheel(*panel, 60, QPoint(), Qt::ControlModifier);
    QCOMPARE(panel->GetWidthPercent(), 40);
    Wheel(*panel, 60, QPoint(), Qt::ControlModifier);
    QCOMPARE(panel->GetWidthPercent(), 50);
    QCOMPARE(changed.count(), 4);
    QCOMPARE(panel->GetScrollTarget(), 0);
}

void TestReadingPanel::animation_pageLoaded_isItsFirstFrame()
{
    // As in the thumbnails: what the animations not playing show (M16.5,
    // 閱讀模式的動畫; M14: all of them); in a column as wide as it, as it is.
    QVERIFY(NavigateAndWait(kAnimation));
    const auto panel = MakePanel(QSize(64, 100));
    QVERIFY(panel);
    panel->ShowPage(VfsPath{JoinPath(kAnimation, QStringLiteral("001.gif")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    const LoadedPage* page = panel->GetLoadedPage(0);
    QVERIFY(!page->error);
    QVERIFY(page->image.has_value());
    // Premultiplied: what is see-through compares alike whatever its colour.
    const QImage first = LoadReference(QStringLiteral("reference/qt-animation-1.png"));
    QCOMPARE(page->image->image.convertToFormat(QImage::Format_ARGB32_Premultiplied),
             first.convertToFormat(QImage::Format_ARGB32_Premultiplied));
}

void TestReadingPanel::animation_middlePage_playsAlone()
{
    // docs/milestones/M16.5-loading-and-reading-animation.md, 閱讀模式的動畫:
    // one at a time, the page at the middle of the view; the others in view
    // as loaded, their first frame.
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 3));  // 004.gif, between 003.png and 005.png
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    const AnimationPlayer& player = panel->GetAnimation();
    QCOMPARE(player.GetPath().host, JoinPath(kAnimations, QStringLiteral("004.gif")));
    QTRY_VERIFY_WITH_TIMEOUT(player.GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    QVERIFY(panel->IsAnimated());
}

void TestReadingPanel::animation_lowMemory_decodedWhilePlaying()
{
    // docs/milestones/M19-linux-cross-platform.md, 系統記憶體不足時: memory
    // low on the cache shared with the preview mode (the window sets it,
    // then tells the reading mode), the frames take no room beyond the pages
    // kept: decoded while the animation plays (M12).
    QVERIFY(NavigateToAnimations());
    const auto cache = std::make_shared<ImageCache>();
    const auto panel = MakePanel(QSize(64, 150), cache);
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 3));  // 004.gif
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    const AnimationPlayer& player = panel->GetAnimation();
    QVERIFY(player.GetMemoryLimit() > 0);

    cache->SetLowMemory(true);
    panel->UpdateAnimationRoom();
    QCOMPARE(player.GetMemoryLimit(), 0);
    cache->SetLowMemory(false);
    panel->UpdateAnimationRoom();
    QVERIFY(player.GetMemoryLimit() > 0);
}

void TestReadingPanel::animation_middlePageStill_theNearestInViewPlays()
{
    // A still at the middle: the animation in view nearest to it plays.
    // From one playing out of view, so that it is not kept (code review: it
    // was the one at the middle before).
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 5));  // 006.gif
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 5, kTimeoutMs);
    QVERIFY(CenterAndSettle(*panel, 2, 4));  // 003.png, nearer 004.gif than 002.gif
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    QVERIFY(CenterAndSettle(*panel, 5));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 5, kTimeoutMs);
    QVERIFY(CenterAndSettle(*panel, 2, -4));  // nearer 002.gif
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 1, kTimeoutMs);
}

void TestReadingPanel::animation_playingStillInView_keepsPlayingTillAnotherIsAtTheMiddle()
{
    // Not changed by scrolling a little: the one playing stays while it is in
    // view and the middle is no other animation.
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 1));  // 002.gif
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 1, kTimeoutMs);
    QVERIFY(CenterAndSettle(*panel, 2, 4));  // 003.png: 004.gif nearer, 002.gif in view
    QCOMPARE(panel->GetAnimationPage(), 1);
    QVERIFY(CenterAndSettle(*panel, 3));  // 004.gif at the middle
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
}

void TestReadingPanel::animation_scrolledAwayAndBack_playsAgainFromItsKeptFrames()
{
    // The one left goes back to its first frame, its frames kept in the page
    // cache: back there, it plays again from them.
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 100));
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 1));  // 002.gif
    QTRY_VERIFY_WITH_TIMEOUT(
        panel->GetAnimationPage() == 1 && panel->GetAnimation().GetReadyCount() == 5, kTimeoutMs);
    QVERIFY(CenterAndSettle(*panel, 5));  // 006.gif
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 5, kTimeoutMs);
    QVERIFY(CenterAndSettle(*panel, 1));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 1, kTimeoutMs);
    QVERIFY(panel->GetAnimation().IsFromCache());
}

void TestReadingPanel::animation_widthChanged_framesPreparedForTheNewWidth()
{
    // The frames are made for the page as shown: smaller with the column.
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    QVERIFY(panel->GetAnimation().GetTarget().size.isEmpty());  // at 100%: as decoded
    panel->SetWidthPercent(50);
    QVERIFY(CenterAndSettle(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    QTRY_COMPARE(panel->GetAnimation().GetTarget().size, QSize(32, 24));
}

void TestReadingPanel::animation_enlarged_framesMadeLargerOnlyWhenTheWholePageIsInView()
{
    // Enlarged by an interpolation that enlarges beforehand: as in the
    // preview mode, its frames are made that large only when the whole page
    // is in view; otherwise kept as decoded and enlarged as drawn (code
    // review: a small animation in a wide column made huge frames).
    QVERIFY(NavigateToAnimations());
    for (const int height : {150, 100}) {
        const auto panel = MakePanel(QSize(160, height));  // 004.gif shown 160x120
        QVERIFY(panel);
        panel->SetInterpolation(Interpolation::Lanczos);
        QVERIFY(ShowAndCenter(*panel, 3));
        QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
        const QSize target = panel->GetAnimation().GetTarget().size;
        QCOMPARE(target, height == 150 ? QSize(160, 120) : QSize());
    }
}

void TestReadingPanel::animation_viewResized_framesMadeAgainOnceItRests()
{
    // The window's edge dragged: its frames are made for the new size once
    // the size rests, as in the preview mode (M12), not at each step, which
    // drops the frames made (code review: it stalled while dragged).
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    panel->SetWidthPercent(50);  // shrunk: made for its size
    QVERIFY(ShowAndCenter(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    const AnimationPlayer& player = panel->GetAnimation();
    QTRY_COMPARE(player.GetTarget().size, QSize(32, 24));
    for (const int width : {60, 56}) {  // the same page at the middle
        panel->resize(width, 150);
        QCOMPARE(panel->GetAnimationPage(), 3);
        QCOMPARE(player.GetTarget().size, QSize(32, 24));  // not at once
    }
    QTRY_COMPARE(player.GetTarget().size, QSize(28, 21));  // once it rests
}

void TestReadingPanel::animation_autoplayOff_firstFrameUntilPlayed()
{
    // The settings of the animations are the preview mode's (動畫 tab).
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    panel->SetAnimationAutoplay(false);
    QVERIFY(ShowAndCenter(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    // Nothing decoded until asked (M12): the page shows its first frame.
    AnimationPlayer& player = panel->GetAnimation();
    QVERIFY(!player.IsPlaying());
    QCOMPARE(player.GetFrameIndex(), 0);
    player.Play();
    QVERIFY(player.IsPlaying());
    QTRY_VERIFY_WITH_TIMEOUT(player.GetShownFrame() != nullptr, kTimeoutMs);
}

void TestReadingPanel::animation_windowMinimized_pausesAndPlaysOn()
{
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 3));
    AnimationPlayer& player = panel->GetAnimation();
    QTRY_VERIFY_WITH_TIMEOUT(player.GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    panel->setWindowState(Qt::WindowMinimized);
    QCOMPARE(player.GetState(), AnimationPlayer::State::Paused);
    panel->setWindowState(Qt::WindowNoState);
    QVERIFY(player.IsPlaying());
}

void TestReadingPanel::animation_windowNotShownBySystem_pausesAndPlaysOn()
{
    // M19 (P3): Wayland does not tell the program it was minimized, but the
    // desktop stops showing the window (QWindow::isExposed()): paused so too.
    // Here the window hidden.
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 3));
    AnimationPlayer& player = panel->GetAnimation();
    QTRY_VERIFY_WITH_TIMEOUT(player.GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    panel->hide();
    QTRY_COMPARE(player.GetState(), AnimationPlayer::State::Paused);
    panel->show();
    QVERIFY(QTest::qWaitForWindowExposed(panel.get()));
    QTRY_VERIFY(player.IsPlaying());
}

void TestReadingPanel::animation_openedWhileMinimized_playsOnceRestored()
{
    // Chosen while minimized (its page arrived, the folder listed again): it
    // does not play until the window is back (code review).
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    panel->setWindowState(Qt::WindowMinimized);
    QVERIFY(ShowAndCenter(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    AnimationPlayer& player = panel->GetAnimation();
    QVERIFY(!player.IsPlaying());
    panel->setWindowState(Qt::WindowNoState);
    QVERIFY(player.IsPlaying());
}

void TestReadingPanel::animation_playerWaits_panelSaysSo()
{
    // Waiting for its frames: the window's loading indicator (載入提示).
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    QSignalSpy waiting(panel.get(), &ReadingPanel::AnimationWaitingChanged);
    emit panel->GetAnimation().IndicatorChanged();
    QCOMPARE(waiting.count(), 1);
    QCOMPARE(panel->IsAnimationWaiting(), panel->GetAnimation().IsIndicatorShown());
}

void TestReadingPanel::animation_cleared_closedWithItsFramesKept()
{
    // Another mode: the animation closes, its frames kept with its page.
    QVERIFY(NavigateToAnimations());
    const auto cache = std::make_shared<ImageCache>();
    const auto panel = MakePanel(QSize(64, 150), cache);
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 3));
    QTRY_VERIFY_WITH_TIMEOUT(
        panel->GetAnimationPage() == 3 && panel->GetAnimation().GetReadyCount() == 5, kTimeoutMs);
    panel->Clear();
    QVERIFY(!panel->GetAnimation().IsOpen());
    QCOMPARE(panel->GetAnimationPage(), -1);
    QVERIFY(!panel->IsAnimated());
    QVERIFY(cache->HasFrames(ImageCache::KeyFor(navigator_->GetImages().at(3))));
}

void TestReadingPanel::animation_pagesArriveOrTheLimitChanges_roomFollows()
{
    // Its frames have what the page cache has left beside the pages kept
    // (M12, 記憶體與快取): also once pages kept arrive after it opened, and
    // once the limit changes (code review: only when it opened).
    QVERIFY(NavigateToAnimations());
    const auto cache = std::make_shared<ImageCache>();
    const auto panel = MakePanel(QSize(64, 150), cache);
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    QVERIFY(QTest::qWaitFor([&panel] { return !panel->IsLoading(); }, kTimeoutMs));
    const AnimationPlayer& player = panel->GetAnimation();
    QVERIFY2(player.GetMemoryLimit() <= cache->GetMaxBytes() - cache->GetKeptBytes(),
             qPrintable(QStringLiteral("%1 of %2, %3 kept")
                            .arg(player.GetMemoryLimit())
                            .arg(cache->GetMaxBytes())
                            .arg(cache->GetKeptBytes())));
    cache->SetMaxBytes(cache->GetKeptBytes() + 1000);
    panel->UpdateAnimationRoom();
    QVERIFY(player.GetMemoryLimit() <= 1000);
}

void TestReadingPanel::animation_framesKeptForAnotherSize_leftInTheCache()
{
    // Frames kept for another size (the preview mode's) are of no use here:
    // left in the page cache for it, not taken and dropped (code review: the
    // preview mode decoded them again).
    QVERIFY(NavigateToAnimations());
    const auto cache = std::make_shared<ImageCache>();
    const auto panel = MakePanel(QSize(64, 150), cache);
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    QVERIFY(CenterAndSettle(*panel, 5));  // its frames kept with its page
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 5, kTimeoutMs);
    const ImageCache::Key key = ImageCache::KeyFor(navigator_->GetImages().at(3));
    QVERIFY(cache->Peek(key) != nullptr);
    KeptFrames kept;  // as if for the preview mode, at another size
    kept.target.size = QSize(13, 10);
    kept.frames.append(PreparedFrame{QImage(13, 10, QImage::Format_RGB32), 100});
    kept.frame_count = 5;
    cache->SetFrames(key, std::move(kept));
    QVERIFY(CenterAndSettle(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    QVERIFY(!panel->GetAnimation().IsFromCache());
    QVERIFY(cache->HasFrames(key));
}

void TestReadingPanel::animation_frameShown_drawnInItsPage()
{
    // The frame shown in place of the page's first one, 1:1 at its size
    // (code review: no test drew one).
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    panel->SetAnimationAutoplay(false);
    QVERIFY(ShowAndCenter(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    AnimationPlayer& player = panel->GetAnimation();
    player.NextFrame();
    QTRY_VERIFY_WITH_TIMEOUT(player.GetShownFrame() != nullptr && player.GetFrameIndex() == 1,
                             kTimeoutMs);
    const QImage view = panel->viewport()->grab().toImage();
    const ReadingLayout& layout = panel->GetLayout();
    const QRect place(0, static_cast<int>(layout.GetPageTop(3) - panel->GetScroll()),
                      layout.GetPageWidth(3), static_cast<int>(layout.GetPageHeight(3)));
    QCOMPARE(place.size(), QSize(64, 48));
    // The second frame over the view's background, within rounding.
    const QImage second = LoadReference(QStringLiteral("reference/qt-animation-2.png"));
    const QImage drawn = view.copy(place).convertToFormat(QImage::Format_RGB32);
    QImage expected(second.size(), QImage::Format_RGB32);
    expected.fill(panel->palette().color(QPalette::Base));
    QPainter painter(&expected);
    painter.drawImage(0, 0, second);
    painter.end();
    int unlike = 0;
    for (int y = 0; y < expected.height(); ++y) {
        for (int x = 0; x < expected.width(); ++x) {
            const QColor a = drawn.pixelColor(x, y);
            const QColor b = expected.pixelColor(x, y);
            if (std::abs(a.red() - b.red()) > 2 || std::abs(a.green() - b.green()) > 2 ||
                std::abs(a.blue() - b.blue()) > 2) {
                ++unlike;
            }
        }
    }
    QCOMPARE(unlike, 0);
}

void TestReadingPanel::animationTooSlow_noticeSaysSoWithTheKey()
{
    // As in the preview mode (M12, 解碼跟不上時), with the reading mode's key.
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndCenter(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    emit panel->GetAnimation().TooSlowToPlay(59.6, 27.1);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Decoding cannot keep up with this animation (60 frames a second "
                            "needed, about 27 decoded), so it does not play by itself. Press P "
                            "to play it."));
}

void TestReadingPanel::animationKeys_changedInTheirGroup_workHere()
{
    // M26.5 (設計重點 1.2): the animation's keys are one group of the preview
    // and the reading mode, set once for both; the tooltips and the notices
    // say them.
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndCenter(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    const AnimationPlayer& player = panel->GetAnimation();
    QTRY_VERIFY_WITH_TIMEOUT(player.GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    QVERIFY(shortcuts.SetShortcuts(KeyContext::Animation, KeyAction::ToggleAnimation,
                                   {QKeySequence(Qt::Key_O)}));
    QCOMPARE(panel->GetAction(KeyAction::ToggleAnimation)->toolTip(), QStringLiteral("Pause (O)"));
    QVERIFY(Focus(*panel));
    QTest::keyClick(panel.get(), Qt::Key_P);  // no longer its key
    QCOMPARE(player.GetState(), AnimationPlayer::State::Playing);
    QTest::keyClick(panel.get(), Qt::Key_O);
    QCOMPARE(player.GetState(), AnimationPlayer::State::Paused);
    QTest::keyClick(panel.get(), Qt::Key_O);
    QVERIFY(player.IsPlaying());
    QVERIFY(shortcuts.SetShortcuts(KeyContext::Animation, KeyAction::ToggleAnimationLoop,
                                   {QKeySequence(Qt::SHIFT | Qt::Key_L)}));
    QCOMPARE(panel->GetAction(KeyAction::ToggleAnimationLoop)->toolTip(),
             QStringLiteral("Loop (%1)")
                 .arg(QKeySequence(Qt::SHIFT | Qt::Key_L).toString(QKeySequence::NativeText)));
}

void TestReadingPanel::animationDamaged_toldAndListed()
{
    // As in the preview mode (M24-01): a toast says why, and the error list
    // has it (PageFailed()).
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    QVERIFY(ShowAndCenter(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QSignalSpy failed(panel.get(), &ReadingPanel::PageFailed);
    LoadError error;
    error.path = panel->GetAnimation().GetPath();
    error.stage = LoadError::Stage::Decode;
    error.reason = LoadError::Reason::Corrupt;
    error.message = QStringLiteral("frame 3 cannot be decoded: damaged");
    emit panel->GetAnimation().Damaged(error, 2);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(
        notices.last().at(0).toString(),
        QStringLiteral("Frame 3 of the animation is damaged: only the 2 frames before it play"));
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.last().at(0).value<LoadError>().path, error.path);
}

void TestReadingPanel::animationActions_keysOfTheReadingMode_workOnTheOnePlaying()
{
    // As in the preview mode (M12, M13-03), keys of the reading mode: play or
    // pause, a frame on, the speed, autoplay; the speed, autoplay and loop
    // shared with the preview mode (AnimationSettingsChanged()).
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QAction* toggle = panel->GetAction(KeyAction::ToggleAnimation);
    QVERIFY(toggle);
    QCOMPARE(toggle->shortcut(), QKeySequence(QStringLiteral("P")));
    QCOMPARE(panel->GetAction(KeyAction::NextFrame)->shortcut(), QKeySequence(QStringLiteral(".")));
    QVERIFY(ShowAndCenter(*panel, 3));
    AnimationPlayer& player = panel->GetAnimation();
    QTRY_VERIFY_WITH_TIMEOUT(player.GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    QVERIFY(toggle->isEnabled());
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QSignalSpy settings(panel.get(), &ReadingPanel::AnimationSettingsChanged);
    toggle->trigger();
    QVERIFY(!player.IsPlaying());
    panel->GetAction(KeyAction::NextFrame)->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(notices.count(), 1, kTimeoutMs);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Frame: %1 / 5").arg(player.GetFrameIndex() + 1));
    panel->GetAction(KeyAction::SpeedUpAnimation)->trigger();
    QCOMPARE(panel->GetAnimationSpeed(), 1.25);
    QCOMPARE(notices.last().at(0).toString(), QStringLiteral("Playback speed: 1.25×"));
    QCOMPARE(settings.count(), 1);
    QAction* autoplay = panel->GetAction(KeyAction::ToggleAnimationAutoplay);
    QVERIFY(autoplay->isCheckable() && autoplay->isChecked());
    autoplay->trigger();
    QVERIFY(!panel->GetAnimationAutoplay());
    QCOMPARE(notices.last().at(0).toString(), QStringLiteral("Autoplay: off"));
    QCOMPARE(settings.count(), 2);
    panel->SetAnimationAutoplay(true);  // as the preview mode's: told no more
    QVERIFY(autoplay->isChecked());
    QCOMPARE(settings.count(), 2);
}

void TestReadingPanel::animationActions_noAnimation_disabled()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(!panel->IsAnimated());
    for (const KeyAction action :
         {KeyAction::ToggleAnimation, KeyAction::NextFrame, KeyAction::PreviousFrame}) {
        QVERIFY(!panel->GetAction(action)->isEnabled());
    }
}

void TestReadingPanel::getAnimationFrameOf_thePagePlaying_itsFrameShown()
{
    // What the file operations copy (Ctrl+Shift+C): the frame shown, as in the
    // preview mode; 0 for a page not playing.
    QVERIFY(NavigateToAnimations());
    const auto panel = MakePanel(QSize(64, 150));
    QVERIFY(panel);
    panel->SetAnimationAutoplay(false);
    QVERIFY(ShowAndCenter(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetAnimationPage(), 3, kTimeoutMs);
    AnimationPlayer& player = panel->GetAnimation();
    QSignalSpy frames(&player, &AnimationPlayer::FrameChanged);
    player.NextFrame();
    QTRY_VERIFY_WITH_TIMEOUT(player.GetFrameIndex() == 1, kTimeoutMs);
    const VfsPath playing{JoinPath(kAnimations, QStringLiteral("004.gif")), QString()};
    QCOMPARE(panel->GetAnimationFrameOf(playing), 1);
    const VfsPath other{JoinPath(kAnimations, QStringLiteral("002.gif")), QString()};
    QCOMPARE(panel->GetAnimationFrameOf(other), 0);
}

void TestReadingPanel::endBlock_belowTheLastPage_saysWhatComesNext()
{
    // The block after the last page (一本的結尾; M27-02, 圖 1): once the
    // next folder is found, how to go on, by what going on past the last
    // page does; to the next folder, its name in that line (M27-04, the
    // owner: two lines, no longer the name on a line of its own), no key
    // (the notice at the end tells it); back to the first page, its key.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    const int end = panel->GetLayout().GetOptions().end_height;
    QVERIFY(end > 0);
    QCOMPARE(panel->GetLayout().GetHeight(), 900 + end);
    const QString last = QStringLiteral("This is the last page");
    const QString next = last + QStringLiteral("\nClick here or drag the pages up to go to other");
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetEndText(), next, kTimeoutMs);
    panel->SetGoOnKeys({.next_folder = QStringLiteral("Alt+Down"),
                        .previous_folder = QStringLiteral("Alt+Up"),
                        .first_page = QStringLiteral("Home")});
    QCOMPARE(panel->GetEndText(), next);
    panel->SetAtLastPage(AtLastPage::FirstPage);
    QCOMPARE(panel->GetEndText(),
             last + QStringLiteral(
                        "\nClick here or drag the pages up to go back to the first page (Home)"));
    panel->SetGoOnKeys({});
    QCOMPARE(
        panel->GetEndText(),
        last + QStringLiteral("\nClick here or drag the pages up to go back to the first page"));
    panel->SetAtLastPage(AtLastPage::Stay);
    QCOMPARE(panel->GetEndText(), last);
}

void TestReadingPanel::endBlock_lastFolder_saysSo()
{
    QVERIFY(NavigateAndWait(kStrip));  // the last in D:/
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->ShowPage(VfsPath{JoinPath(kStrip, QStringLiteral("001.png")), QString()});
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetEndText(),
                              QStringLiteral("This is the last page\nThis is the last folder"),
                              kTimeoutMs);
}

void TestReadingPanel::endBlock_resultsNoLongerBrowsed_theFolderBesideAgain()
{
    // docs/milestones/M29-search-covers-sort.md, M29-14: the last of the
    // search results browsed says so at its end; no longer browsed (the
    // tag's ×), the folder beside is looked up again.
    QVERIFY(NavigateAndWait(QStringLiteral("D:/")));
    navigator_->SetHistoryTag(9);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->OpenResult(9, QStringLiteral("o"),
                           {VfsPath{kStrip, QString()}, VfsPath{kOther, QString()}},
                           VfsPath{kOther, QString()});
    QVERIFY(ready.wait(kTimeoutMs));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QTRY_COMPARE_WITH_TIMEOUT(
        panel->GetEndText(),
        QStringLiteral("This is the last page\nThis is the last search result"), kTimeoutMs);
    navigator_->StopBrowsingResults();
    QTRY_COMPARE_WITH_TIMEOUT(
        panel->GetEndText(),
        QStringLiteral("This is the last page\nClick here or drag the pages up to go to strip"),
        kTimeoutMs);
}

void TestReadingPanel::endBlock_underTheMouse_litWithAPointingHand()
{
    // M27-02: the block that goes on, under the mouse, is lit (the colour of
    // the pages being loaded, here on grey) and the pointer a pointing hand;
    // not once the mouse leaves it, nor going nowhere (staying at the last
    // page). A view wide enough for its text: its corner on the background.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    panel->SetPageBackground(PageBackground{.kind = PageBackground::Kind::Gray});
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const int end = panel->GetLayout().GetOptions().end_height;
    const QPoint on_block(200, 400 - end / 2);
    const QPoint corner(1, 400 - end + 1);  // of the block
    const PageColors colors = panel->GetPageColors();
    QVERIFY(colors.block != colors.background);
    QWidget* viewport = panel->viewport();
    const auto pixel = [viewport, corner] {
        const QImage shown = viewport->grab().toImage();
        return shown.pixelColor((QPointF(corner) * shown.devicePixelRatio()).toPoint()).rgb();
    };
    QCOMPARE(pixel(), colors.background.rgb());
    Hover(*panel, on_block);
    QCOMPARE(viewport->cursor().shape(), Qt::PointingHandCursor);
    QCOMPARE(pixel(), colors.block.rgb());
    Hover(*panel, QPoint(200, 100));  // a page
    QCOMPARE(viewport->cursor().shape(), Qt::OpenHandCursor);
    QCOMPARE(pixel(), colors.background.rgb());
    Hover(*panel, on_block);
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(viewport, &leave);
    QCOMPARE(viewport->cursor().shape(), Qt::OpenHandCursor);
    QCOMPARE(pixel(), colors.background.rgb());
    panel->SetAtLastPage(AtLastPage::Stay);
    Hover(*panel, on_block);
    QCOMPARE(viewport->cursor().shape(), Qt::OpenHandCursor);
    QCOMPARE(pixel(), colors.background.rgb());
}

void TestReadingPanel::showPage_thisFolderAgain_blockNotLitUntilTheNextIsFound()
{
    // A page of the folder shown again (typed in the location bar, say), the
    // mouse over the block after the last page: the folders beside are
    // looked up again, the block not lit until the next one is found (code
    // review: it stayed lit meanwhile, M27-02).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QWidget* viewport = panel->viewport();
    Hover(*panel, QPoint(50, 400 - panel->GetLayout().GetOptions().end_height / 2));
    QCOMPARE(viewport->cursor().shape(), Qt::PointingHandCursor);
    panel->ShowPage(PagePath(5));
    QCOMPARE(panel->GetScroll(), panel->GetLayout().GetMaxScroll());
    QCOMPARE(panel->GetEndText(), QStringLiteral("This is the last page"));  // being found
    QCOMPARE(viewport->cursor().shape(), Qt::OpenHandCursor);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QCOMPARE(viewport->cursor().shape(), Qt::PointingHandCursor);
}

void TestReadingPanel::endBlock_mouseOntoAnErrorPlaceholder_notLit()
{
    // The mouse from the lit block after the last page straight onto the
    // text over a page that could not be read (moved quickly, or the last
    // page broken): the block no longer lit. The view sees no Leave then,
    // nor moves over the text (code review: the block stayed lit with a
    // pointing hand, M27-02).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 600));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QTRY_COMPARE_WITH_TIMEOUT(ErrorViews(*panel).size(), 1, kTimeoutMs);  // the fifth page's
    QWidget* viewport = panel->viewport();
    Hover(*panel, QPoint(50, 600 - panel->GetLayout().GetOptions().end_height / 2));
    QCOMPARE(viewport->cursor().shape(), Qt::PointingHandCursor);
    PageErrorView* placeholder = ErrorViews(*panel).constFirst();
    const QPointF on_it = QRectF(placeholder->rect()).center();
    QEnterEvent enter(on_it, placeholder->mapTo(viewport, on_it), placeholder->mapToGlobal(on_it));
    QApplication::sendEvent(placeholder, &enter);
    QCOMPARE(viewport->cursor().shape(), Qt::OpenHandCursor);
}

void TestReadingPanel::startBlock_aboveTheFirstPage_outOfViewUntilScrolledUp()
{
    // M27-02 (the owner): a block before the first page, as high as the one
    // after the last, says what came before (圖 2). A folder is shown from
    // the top of its first page, the block above it, out of view; scrolled
    // up (the wheel here), it comes in view, the scrolling stopping at its
    // top. Home, the top of the first page again; ← there, the block; →
    // from it, the first page's top.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    const ReadingLayout& layout = panel->GetLayout();
    const int start = layout.GetOptions().start_height;
    QVERIFY(start > 0);
    QCOMPARE(start, layout.GetOptions().end_height);
    QCOMPARE(layout.GetMinScroll(), -start);
    QCOMPARE(panel->GetScroll(), 0);
    QTRY_COMPARE_WITH_TIMEOUT(
        panel->GetStartText(),
        QStringLiteral("This is the first page\nClick here or drag the pages down to go to "
                       "animation"),
        kTimeoutMs);
    for (int step = 0; step < 5; ++step) {
        Wheel(*panel, 120);
    }
    QCOMPARE(panel->GetScroll(), -start);
    QCOMPARE(panel->GetPageAt(QPoint(50, start / 2)), -1);  // the block
    QCOMPARE(panel->GetPageAt(QPoint(50, start + 1)), 0);
    QCOMPARE(panel->GetCurrentPage(), 0);
    panel->ScrollToTop();
    QCOMPARE(panel->GetScroll(), 0);
    panel->PreviousPage();
    QCOMPARE(panel->GetScroll(), -start);
    QCOMPARE(panel->GetCurrentPage(), 0);
    panel->NextPage();
    QCOMPARE(panel->GetScroll(), 0);
    QCOMPARE(panel->GetCurrentPage(), 0);
    // Going nowhere but to the next folder: what it is only.
    panel->SetAtLastPage(AtLastPage::FirstPage);
    QCOMPARE(panel->GetStartText(), QStringLiteral("This is the first page"));
}

void TestReadingPanel::startBlock_mouseOnTheFirstPagesTopRow_neitherLitNorClicked()
{
    // At the first page's top, the block before it ends just above the view:
    // the view's top row is the page's, not lit, a click there going nowhere
    // (code review: it was the block's bottom edge, M27-02). A row up, the
    // block's.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QCOMPARE(panel->GetScroll(), 0);
    QWidget* viewport = panel->viewport();
    Hover(*panel, QPoint(50, 0));
    QCOMPARE(viewport->cursor().shape(), Qt::OpenHandCursor);
    QTest::mouseClick(viewport, Qt::LeftButton, {}, QPoint(50, 0));
    QVERIFY(!navigator_->IsFindingFolder());
    QCOMPARE(navigator_->GetLocation().host, kBook);
    panel->SetScroll(-1);
    Hover(*panel, QPoint(50, 0));
    QCOMPARE(viewport->cursor().shape(), Qt::PointingHandCursor);
}

void TestReadingPanel::blocks_longFolderNames_elidedOnALineAsDrawn()
{
    // The folders beside with long names: as drawn, each name is elided in
    // the middle (code review: it wrapped, the block, six lines high,
    // cutting off its first and last lines, M27-02), in the line that goes
    // there (M27-04): in a wide view, that line within its width; in a
    // narrow one (the rest of the line wider than two thirds of it), the
    // name on a line of its own at most. The texts as they are, the whole
    // names.
    const QString before = QString(300, QLatin1Char('a'));
    const QString after = QString(300, QLatin1Char('n'));
    backend_->AddFolder(QStringLiteral("D:/"), {{before, NodeKind::Folder},
                                                {QStringLiteral("book"), NodeKind::Folder},
                                                {after, NodeKind::Folder}});
    for (const QString& name : {before, after}) {
        const QString folder = JoinPath(QStringLiteral("D:/"), name);
        backend_->AddFolder(folder, {{QStringLiteral("001.png")}});
        backend_->AddFile(JoinPath(folder, QStringLiteral("001.png")),
                          Png(QSize(100, 100), Qt::red));
    }
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(panel->GetEndText().contains(after));
    QVERIFY(panel->GetStartText().contains(before));
    const QFontMetricsF metrics(panel->font());
    const QString up = QStringLiteral("Click here or drag the pages up to go to ");
    const QString down = QStringLiteral("Click here or drag the pages down to go to ");
    for (const qreal width : {1000.0, 150.0}) {
        for (const auto& [text, rest] : {std::pair(panel->GetEndText(width), up),
                                         std::pair(panel->GetStartText(width), down)}) {
            const QStringList lines = text.split(QLatin1Char('\n'));
            QCOMPARE(lines.size(), 2);
            QVERIFY2(lines.at(1).startsWith(rest), qPrintable(lines.at(1)));
            const QString name = lines.at(1).mid(rest.size());
            QVERIFY2(name.contains(QChar(0x2026)), qPrintable(name));
            QVERIFY(metrics.horizontalAdvance(width > 500 ? lines.at(1) : name) <= width);
        }
    }
}

void TestReadingPanel::blocks_chineseWords_aSpaceBeforeTheName()
{
    // M27-07 (the owner): in Chinese, a space between 前往 and the folder's
    // name, in both blocks.
    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral(":/i18n/tsuzuku_zh_TW.qm")));
    QCoreApplication::installTranslator(&translator);
    const auto remove =
        qScopeGuard([&translator] { QCoreApplication::removeTranslator(&translator); });
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetEndText(),
                              QStringLiteral("這是最後一頁\n點擊此處，或往上拖曳頁面，前往 other"),
                              kTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(
        panel->GetStartText(),
        QStringLiteral("這是第一頁\n點擊此處，或往下拖曳頁面，前往 animation"), kTimeoutMs);
}

void TestReadingPanel::goingOnPastTheEnd_clicked_nextFolderAtItsFirstPage()
{
    // M27-02 (the owner): the block after the last page clicked goes on (as
    // pulled full before, and before M27 scrolled on after a pause): the
    // next folder, at the top of its first page (the block before it above,
    // out of view), its name told.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(ScrollToTheEnd(*panel));
    const QPoint on_block(50, 400 - panel->GetLayout().GetOptions().end_height / 2);
    QCOMPARE(panel->GetPageAt(on_block), -1);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QTest::mouseClick(panel->viewport(), Qt::LeftButton, {}, on_block);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kOther);
    QCOMPARE(panel->GetPageCount(), 1);
    QCOMPARE(panel->GetScroll(), 0);
    QVERIFY(panel->GetLayout().GetMinScroll() < 0);
    QCOMPARE(panel->GetCurrentPage(), 0);
    QVERIFY(!notices.isEmpty());
    QCOMPARE(notices.last().at(0).toString(), QStringLiteral("other"));
}

void TestReadingPanel::goingOnPastTheEnd_clickedThenPressedAgain_notADoubleClick()
{
    // M27-02 (the owner): the second press of a double click on the block
    // that went on is not a double click (full screen by default); a double
    // click after it is one again.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QSignalSpy asked(panel.get(), &ReadingPanel::MouseActionRequested);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QWidget* viewport = panel->viewport();
    const QPoint on_block(50, 400 - panel->GetLayout().GetOptions().end_height / 2);
    QTest::mouseClick(viewport, Qt::LeftButton, {}, on_block);
    QTest::mouseDClick(viewport, Qt::LeftButton, {}, on_block);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, on_block);
    QCOMPARE(asked.count(), 0);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kOther);
    QTest::mouseClick(viewport, Qt::LeftButton, {}, QPoint(50, 50));
    QTest::mouseDClick(viewport, Qt::LeftButton, {}, QPoint(50, 50));
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 50));
    QCOMPARE(Inputs(asked), QList<MouseInput>{MouseInput::DoubleClick});
}

void TestReadingPanel::goingOnPastTheEnd_pathsResetWhileFinding_findsAgain()
{
    // Changing the encoding of names (ResetPathsInArchives()) drops the
    // search for the next folder; in a folder, nothing is listed again: told,
    // the panel waits for none (not loading), and its block clicked again
    // (M27-02; pulled full before), it finds the next folder again
    // (docs/milestones/M24-core-fixes.md).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const QPoint on_block(50, 400 - panel->GetLayout().GetOptions().end_height / 2);
    backend_->Block(QStringLiteral("D:/"));  // the search waits for the parent
    const auto unblock = qScopeGuard([this] { backend_->Unblock(QStringLiteral("D:/")); });
    QTest::mouseClick(panel->viewport(), Qt::LeftButton, {}, on_block);
    QVERIFY(navigator_->IsFindingFolder());
    QVERIFY(panel->IsLoading());
    navigator_->ResetPathsInArchives();
    QVERIFY(!navigator_->IsFindingFolder());
    QVERIFY(!panel->IsLoading());
    QTest::mouseClick(panel->viewport(), Qt::LeftButton, {}, on_block);
    QVERIFY(navigator_->IsFindingFolder());
}

void TestReadingPanel::goingOnPastTheEnd_firstPage_backToIt()
{
    // Back to the first page set: the block after the last page clicked, or
    // the pages pulled full and let go, back to the top of the first page,
    // told.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    panel->SetAtLastPage(AtLastPage::FirstPage);
    QVERIFY(ShowAndSettle(*panel, 0));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(ScrollToTheEnd(*panel));
    QWidget* viewport = panel->viewport();
    QTest::mouseClick(viewport, Qt::LeftButton, {},
                      QPoint(50, 400 - panel->GetLayout().GetOptions().end_height / 2));
    QCOMPARE(panel->GetScroll(), 0);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.first().at(0).toString(), QStringLiteral("Back to the first page"));
    QVERIFY(ScrollToTheEnd(*panel));
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 50));  // full
    QCOMPARE(panel->GetPullText(), QStringLiteral("Release to go back to the first page"));
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 50));
    QCOMPARE(panel->GetScroll(), 0);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(panel->GetPullDrawn().layer.isEmpty());
    QCOMPARE(notices.count(), 2);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::goingOnPastTheEnd_stay_staysThere()
{
    // Staying at the last page set: the block after it goes nowhere. A
    // click, the pages dragged on (they stop at the end, as before M27), a
    // key or the wheel at the end: nothing goes on or is said; the block
    // says it is the last page.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    panel->SetAtLastPage(AtLastPage::Stay);
    QVERIFY(ShowAndSettle(*panel, 0));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QWidget* viewport = panel->viewport();
    QTest::mouseClick(viewport, Qt::LeftButton, {},
                      QPoint(50, 400 - panel->GetLayout().GetOptions().end_height / 2));
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 50));
    QCOMPARE(panel->GetScroll(), end);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(panel->GetPullDrawn().layer.isEmpty());
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 50));
    panel->NextPage();
    panel->ScreenDown();
    panel->ScrollDown();
    Wheel(*panel, -120);
    QCOMPARE(panel->GetScroll(), end);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(!navigator_->IsFindingFolder());
    QCOMPARE(notices.count(), 0);
    QCOMPARE(panel->GetEndText(), QStringLiteral("This is the last page"));
}

void TestReadingPanel::goingOnPastTheEnd_lastFolder_neitherClickedNorPulled()
{
    // The last folder: nothing next, the end block says so (設計重點 7.4).
    // Its block clicked, the pages dragged on, a key at the end: nothing more.
    QVERIFY(NavigateAndWait(kStrip));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    panel->ShowPage(VfsPath{JoinPath(kStrip, QStringLiteral("001.png")), QString()});
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetEndText(),
                              QStringLiteral("This is the last page\nThis is the last folder"),
                              kTimeoutMs);
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QWidget* viewport = panel->viewport();
    QTest::mouseClick(viewport, Qt::LeftButton, {},
                      QPoint(50, 400 - panel->GetLayout().GetOptions().end_height / 2));
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 50));
    QCOMPARE(panel->GetScroll(), end);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(panel->GetPullDrawn().layer.isEmpty());
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 50));
    panel->ScreenDown();
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(!navigator_->IsFindingFolder());
    QCOMPARE(notices.count(), 0);
}

void TestReadingPanel::goingOnPastTheEnd_wheelAndTouchpad_stopAtTheEnds()
{
    // M27-02 (the owner): the wheel (its events with pixels too, Wayland,
    // M19) and a touchpad's swipes (macOS, Wayland) stop at the ends,
    // however long they go on: nothing pulled, nowhere gone, nothing said
    // (before: on to the next folder, after a pause).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    const ReadingLayout& layout = panel->GetLayout();
    for (int i = 0; i < 20; ++i) {
        Wheel(*panel, -120);
        Wheel(*panel, -120, QPoint(0, -15));
        Wheel(*panel, -15, QPoint(0, -30), {}, Qt::ScrollUpdate);
    }
    QCOMPARE(panel->GetScroll(), layout.GetMaxScroll());
    for (int i = 0; i < 20; ++i) {
        Wheel(*panel, 120);
        Wheel(*panel, 120, QPoint(0, 15));
        Wheel(*panel, 15, QPoint(0, 30), {}, Qt::ScrollUpdate);
    }
    QCOMPARE(panel->GetScroll(), layout.GetMinScroll());  // the block before the first page
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(!navigator_->IsFindingFolder());
    QCOMPARE(notices.count(), 0);
}

void TestReadingPanel::goingOnPastTheEnd_keysAtTheEnd_sayHowToGoOn()
{
    // M27-02 (the owner): a key scrolling on at the end (↓, Space, PageDown,
    // →) stays there, and a notice says how to go on; going nowhere
    // (staying at the last page), nothing. Gliding there (smooth scrolling,
    // the default), it scrolls on until the view goes to the end; that
    // press let go on the way says nothing. M27-11 (the owner): the key
    // scrolling down, held (each press here let go at once, before it pulls:
    // M27-16; → as they, M27-15; pressed twice in M27-06); without it, the
    // key of going on, as before (without that either, its block).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    qint64 now = 0;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    const auto press = [&panel](Qt::Key key) {
        QTest::keyClick(panel.get(), key);
    };
    const QString next =
        QStringLiteral("Hold %1 to go to the next folder").arg(KeyName(Qt::Key_Down));
    for (const Qt::Key key : {Qt::Key_Down, Qt::Key_Space, Qt::Key_PageDown, Qt::Key_Right}) {
        press(key);
        QCOMPARE(panel->GetScrollTarget(), end);
        QVERIFY(!notices.isEmpty());
        QCOMPARE(notices.last().at(0).toString(), next);
    }
    QCOMPARE(notices.count(), 4);
    QVERIFY(!navigator_->IsFindingFolder());
    panel->SetAtLastPage(AtLastPage::FirstPage);
    press(Qt::Key_Down);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go back to the first page").arg(KeyName(Qt::Key_Down)));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::ReadingMode, KeyAction::ScrollDown,
                                   {QKeySequence(Qt::Key_J)}));
    press(Qt::Key_Space);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold J to go back to the first page"));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::ReadingMode, KeyAction::ScrollDown, {}));
    press(Qt::Key_Space);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Press %1 to go back to the first page").arg(KeyName(Qt::Key_Home)));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::ReadingMode, KeyAction::ScrollToTop, {}));
    press(Qt::Key_Space);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Click the block at the end to go back to the first page"));
    QCOMPARE(notices.count(), 8);
    panel->SetAtLastPage(AtLastPage::Stay);
    press(Qt::Key_Space);
    QCOMPARE(notices.count(), 8);
    QCOMPARE(panel->GetScrollTarget(), end);
    QVERIFY(shortcuts.SetShortcuts(KeyContext::ReadingMode, KeyAction::ScrollDown,
                                   {QKeySequence(Qt::Key_Down)}));
    panel->SetAtLastPage(AtLastPage::NextFolder);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    panel->SetScroll(end - 50);
    press(Qt::Key_Down);  // gliding to 10 short of the end
    press(Qt::Key_Down);  // to the end
    QCOMPARE(panel->GetScrollTarget(), end);
    QCOMPARE(notices.count(), 8);
    press(Qt::Key_Down);
    QCOMPARE(notices.count(), 9);
    QCOMPARE(notices.last().at(0).toString(), next);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::goingOnPastTheEnd_keyPressedTwiceAtTheEnd_onlySaysHow()
{
    // M27-11 (the owner): at the end, the keys scrolling down (↓; Space,
    // PageDown) pressed twice in a row no longer go on (M27-06): each press,
    // let go before full, says how. Held full and let go, any of them goes
    // on, as the block clicked (M27-02): PageDown here.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 0;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QTest::keyClick(panel.get(), Qt::Key_Down);
    QTest::keyClick(panel.get(), Qt::Key_Space);  // within the double-click time
    QCOMPARE(notices.count(), 2);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go to the next folder").arg(KeyName(Qt::Key_Down)));
    QCOMPARE(panel->GetScroll(), end);
    QVERIFY(!navigator_->IsFindingFolder());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(panel->windowHandle());
    QVERIFY(HoldKeyFull(*panel, now, Qt::Key_PageDown));
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kOther);
    QCOMPARE(panel->GetScroll(), 0);
    QCOMPARE(panel->GetCurrentPage(), 0);
    QCOMPARE(notices.count(), 3);  // the folder's name, nothing of the keys
    QCOMPARE(notices.last().at(0).toString(), QStringLiteral("other"));
}

void TestReadingPanel::goingOnPastTheEnd_keyHeldAtTheEnd_repeatsDoNothingLetGoSaysHow()
{
    // M27-11 (the owner): a key held at the end pulls; the system's repeats
    // of it, however fast, do nothing more (X11 and Wayland send a release
    // before each, marked repeated too: not let go); let go before full, how
    // to go on said once, nowhere gone. Sent as the system sends them
    // (through the window, the shortcuts' override first: whether repeated,
    // and which key, there only).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 0;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    for (int i = 0; i < 5; ++i) {
        SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, true);  // X11, Wayland
        SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, true);    // held
    }
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    QCOMPARE(panel->GetScroll(), end);
    QCOMPARE(notices.count(), 0);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go to the next folder").arg(KeyName(Qt::Key_Down)));
    now += 200;  // sprung back
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    QCOMPARE(panel->GetScroll(), end);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::goingOnPastTheEnd_scrollActionWithoutAKey_onlySaysHow()
{
    // The action scrolling down triggered without a key (a mouse button set
    // to it, M26), after a key was held, whatever that key does: no key to
    // hold, so each trigger at the end says how at once, pulls nothing and
    // never goes on (M27-11; code review, M27-06: the key held before is
    // not taken for it, which would pull and say nothing until let go).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 0;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_A, false);  // no key of the reading mode
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_A, true);   // held
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_A, false);
    QCoreApplication::processEvents();  // the keys done with before the mouse
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QAction* scroll_down = panel->GetAction(KeyAction::ScrollDown);
    QVERIFY(scroll_down);
    const QString hold =
        QStringLiteral("Hold %1 to go to the next folder").arg(KeyName(Qt::Key_Down));
    scroll_down->trigger();
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(), hold);
    scroll_down->trigger();
    QCOMPARE(notices.count(), 2);
    QCOMPARE(notices.last().at(0).toString(), hold);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(!navigator_->IsFindingFolder());
    // A key scrolling nothing pressed just before, its override not yet
    // done with (the next turn of the event loop): not taken for the
    // action's key either (code review, M27-11: a mouse button's action
    // handled in the same turn as Ctrl pulled, Ctrl the key held).
    QKeyEvent control(QEvent::ShortcutOverride, Qt::Key_Control, Qt::ControlModifier);
    QApplication::sendEvent(panel.get(), &control);
    scroll_down->trigger();
    QCOMPARE(notices.count(), 3);
    QCOMPARE(notices.last().at(0).toString(), hold);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::goingOnPastTheEnd_otherKeyWhileHeld_springsBack()
{
    // M27-11: a key's pull under way, another key: → (turning; M27-15: held
    // there first, as a press at the end, M27-16: let go before it pulls, it
    // says how) or ↑ (scrolling away) springs it back, nowhere gone; the key
    // held let go after it does nothing more.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 0;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Right, false);
    QCOMPARE(panel->GetPullProgress(), 0.5);  // springing back from there
    QCOMPARE(notices.count(), 0);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Right, false);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go to the next folder").arg(KeyName(Qt::Key_Down)));
    now += 200;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(panel->GetScroll(), end);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Up, false);
    QVERIFY(panel->GetScroll() < end);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Up, false);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    now += 200;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    QCOMPARE(notices.count(), 1);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::goingOnPastTheEnd_keyHeldFullFirstPageSet_backToIt()
{
    // Back to the first page set: a key scrolling down held full at the end
    // and let go goes back to the top of the first page, told, as the block
    // clicked (M27-11; pressed twice in M27-06). A press says how.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    panel->SetAtLastPage(AtLastPage::FirstPage);
    qint64 now = 0;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QTest::keyClick(panel.get(), Qt::Key_Down);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go back to the first page").arg(KeyName(Qt::Key_Down)));
    QVERIFY(panel->windowHandle());
    QVERIFY(HoldKeyFull(*panel, now, Qt::Key_Down));
    QCOMPARE(panel->GetScroll(), 0);
    QCOMPARE(notices.count(), 2);
    QCOMPARE(notices.last().at(0).toString(), QStringLiteral("Back to the first page"));
    QCOMPARE(panel->GetPullProgress(), 0.0);
}

void TestReadingPanel::goingOnPastTheEnd_heldThenGoneOnOrLeft_letGoDoesNothing()
{
    // A key held at the end, then the panel gone on (Alt+↓, the menu) or
    // left meanwhile: the pull goes with its pages, and the key let go
    // after it does nothing, says nothing (M27-11; code review, M27-06: a
    // press before it was not the first of two). At the next folder (its
    // column within the view, at its end at once), a press pulls anew.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 0;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    // At the end of other, its sizes read, going on held full.
    const auto at_the_end = [&panel] {
        return QTest::qWaitFor(
                   [&panel] {
                       return !panel->GetLayout().IsEstimated(0) &&
                              panel->GetScroll() == panel->GetLayout().GetMaxScroll();
                   },
                   kTimeoutMs) &&
               WaitForTheFoldersBeside(*panel);
    };
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    panel->NextFolder();  // Alt+↓, the menu
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kOther);
    QVERIFY(at_the_end());
    QCOMPARE(panel->GetPullProgress(), 0.0);
    const qsizetype told = notices.count();  // the folder's name
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), told);
    QVERIFY(!navigator_->IsFindingFolder());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);  // anew
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    panel->Clear();  // the reading mode left
    QCOMPARE(panel->GetPullProgress(), 0.0);
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QVERIFY(at_the_end());
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), told);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(!navigator_->IsFindingFolder());
    QCOMPARE(panel->GetScroll(), panel->GetLayout().GetMaxScroll());
}

void TestReadingPanel::goingOnBeforeTheStart_keysAtTheStart_sayHowToGoBack()
{
    // The same up at the start (↑, PageUp, ←), the block before the first
    // page in view: the key scrolling up, held (M27-11; each press here let
    // go at once, before full; pressed twice in M27-06). Going nowhere but
    // to the next folder (back to the first page set), nothing.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 0;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    const qint64 start = panel->GetLayout().GetMinScroll();
    QTest::keyClick(panel.get(), Qt::Key_Left);  // the block before the first page
    QCOMPARE(panel->GetScroll(), start);
    QCOMPARE(notices.count(), 0);
    const QString previous =
        QStringLiteral("Hold %1 to go to the previous folder").arg(KeyName(Qt::Key_Up));
    for (const Qt::Key key : {Qt::Key_Up, Qt::Key_PageUp, Qt::Key_Left}) {
        QTest::keyClick(panel.get(), key);
        QCOMPARE(panel->GetScroll(), start);
        QVERIFY(!notices.isEmpty());
        QCOMPARE(notices.last().at(0).toString(), previous);
    }
    QCOMPARE(notices.count(), 3);
    QVERIFY(!navigator_->IsFindingFolder());
    panel->SetAtLastPage(AtLastPage::FirstPage);
    QTest::keyClick(panel.get(), Qt::Key_Up);
    QTest::keyClick(panel.get(), Qt::Key_Up);
    QCOMPARE(notices.count(), 3);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::goingOnBeforeTheStart_keysAtTheStartLastPageSet_notTheFolderKey()
{
    // The previous folder gone to at its last page (M27-01), the notice at
    // the start does not say the folder's key: it goes to its first page
    // (實作時的決定 62, the owner: B). The key scrolling up held (M27-11:
    // as the block clicked; pressed twice in M27-06); without one, to click
    // the block. At its first page, the folder's key then.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    panel->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    qint64 now = 0;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    const qint64 start = panel->GetLayout().GetMinScroll();
    panel->SetScroll(start);
    QTest::keyClick(panel.get(), Qt::Key_Up);
    QCOMPARE(panel->GetScroll(), start);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go to the previous folder").arg(KeyName(Qt::Key_Up)));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::ReadingMode, KeyAction::ScrollUp, {}));
    QTest::keyClick(panel.get(), Qt::Key_PageUp);
    QCOMPARE(notices.count(), 2);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Click the block at the start to go to the previous folder"));
    panel->SetPreviousFolderPage(PreviousFolderPage::FirstPage);
    QTest::keyClick(panel.get(), Qt::Key_PageUp);
    QCOMPARE(notices.count(), 3);
    QCOMPARE(
        notices.last().at(0).toString(),
        QStringLiteral("Press %1 to go to the previous folder").arg(KeyName(Qt::ALT | Qt::Key_Up)));
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::goingOnBeforeTheStart_keyHeldFullAtTheStart_previousFolder()
{
    // M27-11: the same up at the start (↑; Shift+Space, PageUp): a press says
    // how; Shift+Space held full and let go, the previous folder, as its
    // block clicked: at its last page so set (M27-01), at its bottom
    // (M27-13).
    QVERIFY(NavigateAndWait(kOther));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    panel->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    qint64 now = 0;
    UseClock(*panel, now);
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    panel->SetScroll(panel->GetLayout().GetMinScroll());
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QTest::keyClick(panel.get(), Qt::Key_Up);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go to the previous folder").arg(KeyName(Qt::Key_Up)));
    QVERIFY(!navigator_->IsFindingFolder());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(panel->windowHandle());
    QVERIFY(HoldKeyFull(*panel, now, Qt::Key_Space, Qt::ShiftModifier));
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kBook);
    QCOMPARE(panel->GetCurrentPage(), 5);
    QCOMPARE(panel->GetScroll(), LastPageBottomScroll(panel->GetLayout(), 400));
}

void TestReadingPanel::goingOnBeforeTheStart_noFolderBefore_theBlockSaysWhy()
{
    // The only folder of its parent: nothing before it (known; looked up
    // after the next one). The block before the first page says so (設計
    // 重點 7.4; M27-02: a notice before, as there was no block), and goes
    // nowhere: clicked, the pages dragged on, a key at the start: nothing
    // more.
    backend_->AddFolder(QStringLiteral("E:/"), {{QStringLiteral("only"), NodeKind::Folder}});
    const QString only = QStringLiteral("E:/only");
    backend_->AddFolder(only, {{PageName(0)}, {PageName(1)}, {PageName(2)}});
    for (int i = 0; i < 3; ++i) {
        backend_->AddFile(JoinPath(only, PageName(i)), Png(QSize(200, 300), PageColour(i)));
    }
    QVERIFY(NavigateAndWait(only));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    panel->ShowPage(VfsPath{JoinPath(only, PageName(0)), QString()});
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetStartText(),
                              QStringLiteral("This is the first page\nThis is the first folder"),
                              kTimeoutMs);
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    panel->SetScroll(panel->GetLayout().GetMinScroll());
    const qint64 start = panel->GetScroll();
    QVERIFY(start < 0);
    QWidget* viewport = panel->viewport();
    QTest::mouseClick(viewport, Qt::LeftButton, {},
                      QPoint(50, panel->GetLayout().GetOptions().start_height / 2));
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 350));
    QCOMPARE(panel->GetScroll(), start);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(panel->GetPullDrawn().layer.isEmpty());
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 350));
    panel->ScrollUp();
    panel->ScreenUp();
    panel->PreviousPage();
    QCOMPARE(panel->GetScroll(), start);
    QVERIFY(!navigator_->IsFindingFolder());
    QCOMPARE(notices.count(), 0);
}

void TestReadingPanel::goingOnBeforeTheStart_clicked_previousFolderAtItsFirstPage()
{
    // M27-02 (the owner): the block before the first page (scrolled into
    // view) clicked goes to the previous folder, at its first page (as in
    // the preview mode, M7-03; unless set, M27-01), its name told.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    panel->SetScroll(panel->GetLayout().GetMinScroll());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QTest::mouseClick(panel->viewport(), Qt::LeftButton, {},
                      QPoint(50, panel->GetLayout().GetOptions().start_height / 2));
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kAnimation);
    QCOMPARE(panel->GetScroll(), 0);
    QCOMPARE(panel->GetCurrentPage(), 0);
    QVERIFY(!notices.isEmpty());
    QCOMPARE(notices.last().at(0).toString(), QStringLiteral("animation"));
}

void TestReadingPanel::goingOnBeforeTheStart_anotherLocationBeforeItIsListed_notTakenForIt()
{
    // RD-03 (M31.5): the folder before found and gone to, another location
    // gone to before it was listed (the folder tree): that one was taken for
    // it, at its last page and its name shown. Gone to as any location now.
    QVERIFY(NavigateAndWait(kStrip));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    panel->ShowPage(VfsPath{JoinPath(kStrip, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QSignalSpy changed(navigator_.get(), &ContentNavigator::LocationChanged);
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    panel->SetScroll(panel->GetLayout().GetMinScroll());
    QTest::mouseClick(panel->viewport(), Qt::LeftButton, {},
                      QPoint(50, panel->GetLayout().GetOptions().start_height / 2));
    QVERIFY(changed.wait(kTimeoutMs));  // the folder before gone to, not listed yet
    QCOMPARE(navigator_->GetLocation().host, kOther);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{kBook, QString()});
    QTRY_VERIFY_WITH_TIMEOUT(
        navigator_->GetLocation().host == kBook && !navigator_->IsListing() && !ready.isEmpty(),
        kTimeoutMs);
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPageCount(), 6, kTimeoutMs);
    QCoreApplication::processEvents();
    QCOMPARE(panel->GetScroll(), 0);  // at its top, not its last page's bottom
    QVERIFY(notices.isEmpty());
}

void TestReadingPanel::goingOnBeforeTheStart_lastPageSet_previousFolderAtItsLastPage()
{
    // M27-01: set, the previous folder (the book, before "other") opens at
    // its last page, at its bottom as End goes (M27-13; its top before):
    // that page the current one, as when it is gone to. Its block clicked
    // (M27-02).
    QVERIFY(NavigateAndWait(kOther));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(panel->GetStartText().endsWith(QStringLiteral(" to go to book")));
    const auto click_the_start = [&panel] {
        panel->SetScroll(panel->GetLayout().GetMinScroll());
        QTest::mouseClick(panel->viewport(), Qt::LeftButton, {},
                          QPoint(50, panel->GetLayout().GetOptions().start_height / 2));
    };
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    click_the_start();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kBook);
    QCOMPARE(panel->GetCurrentPage(), 5);
    const ReadingLayout& layout = panel->GetLayout();
    QCOMPARE(panel->GetScroll(), LastPageBottomScroll(layout, 400));
    QCOMPARE(panel->GetScroll() + 400, layout.GetEndTop());  // its bottom at the view's
    QVERIFY(panel->GetScroll() < layout.GetMaxScroll());     // the block after it below

    // The first page otherwise, as before.
    panel->SetPreviousFolderPage(PreviousFolderPage::FirstPage);
    QVERIFY(NavigateAndWait(kOther));
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    click_the_start();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kBook);
    QCOMPARE(panel->GetCurrentPage(), 0);
    QCOMPARE(panel->GetScroll(), 0);
}

void TestReadingPanel::goingOnBeforeTheStart_lastPageSet_itsSizeReadLateStillAtItsBottom()
{
    // M27-13: at the previous folder's last page, its bottom held while the
    // view stays there: the last page's size read after the view went there
    // (twice as high as estimated), the view another height, the bottom
    // still at the view's. Scrolled from there, the view stays on what it
    // shows, as anywhere (its top).
    backend_->AddFile(PagePath(5).host, Png(QSize(200, 600), PageColour(5)));
    backend_->BlockHeadRead(PagePath(5));
    const auto unblock = qScopeGuard([this] { backend_->UnblockHeadRead(PagePath(5)); });
    QVERIFY(NavigateAndWait(kOther));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    panel->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QCOMPARE(panel->viewport()->height(), 400);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    panel->SetScroll(panel->GetLayout().GetMinScroll());
    QTest::mouseClick(panel->viewport(), Qt::LeftButton, {},
                      QPoint(50, panel->GetLayout().GetOptions().start_height / 2));
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kBook);
    const ReadingLayout& layout = panel->GetLayout();
    QVERIFY(layout.IsEstimated(5));
    QCOMPARE(panel->GetScroll(), LastPageBottomScroll(layout, 400));
    const qint64 estimated = panel->GetScroll();
    backend_->UnblockHeadRead(PagePath(5));
    QTRY_VERIFY_WITH_TIMEOUT(!layout.IsEstimated(5), kTimeoutMs);
    QCOMPARE(layout.GetPageHeight(5), 300);  // 150 estimated
    QCOMPARE(panel->GetScroll(), LastPageBottomScroll(layout, 400));
    QVERIFY(panel->GetScroll() > estimated);
    QCOMPARE(panel->GetCurrentPage(), 5);
    panel->resize(100, 300);
    QTRY_COMPARE_WITH_TIMEOUT(panel->viewport()->height(), 300, kTimeoutMs);
    QCOMPARE(panel->GetScroll(), LastPageBottomScroll(layout, 300));
    const qint64 scrolled = panel->GetScroll() - 30;
    panel->SetScroll(scrolled);
    panel->resize(100, 350);
    QTRY_COMPARE_WITH_TIMEOUT(panel->viewport()->height(), 350, kTimeoutMs);
    QCOMPARE(panel->GetScroll(), scrolled);  // not the bottom, 20 lower
}

void TestReadingPanel::goingOnBeforeTheStart_lastPageSet_listedAgainStillAtItsBottom()
{
    // Code review (M27-13): at the previous folder's last page, at its
    // bottom, the folder listed again (F5) while the view stays there: at
    // the bottom of its last page still, that page the current one (the
    // page at the middle of the view is the one above it, the last page
    // lower than half the view).
    QVERIFY(NavigateAndWait(kOther));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    panel->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    panel->SetScroll(panel->GetLayout().GetMinScroll());
    QTest::mouseClick(panel->viewport(), Qt::LeftButton, {},
                      QPoint(50, panel->GetLayout().GetOptions().start_height / 2));
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kBook);
    const ReadingLayout& layout = panel->GetLayout();
    QTRY_VERIFY_WITH_TIMEOUT(!layout.IsEstimated(5), kTimeoutMs);
    QCOMPARE(panel->GetScroll(), LastPageBottomScroll(layout, 400));
    QCOMPARE(panel->GetCurrentPage(), 5);
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetCurrentPage(), 5);
    QCOMPARE(panel->GetScroll(), LastPageBottomScroll(layout, 400));
}

void TestReadingPanel::goingOnBeforeTheStart_lastPageSet_thePagesAbovePreloaded()
{
    // Code review (M27-13): at the previous folder's last page, at its
    // bottom, nothing below it: the pages preloaded are those above it, as
    // many as set (half as many before, as gone to its top, the way on
    // down).
    QVERIFY(NavigateAndWait(kOther));
    const auto panel = MakePanel(QSize(100, 120));  // the last page alone in view
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    panel->SetPreloadPages(2);
    panel->SetPreviousFolderPage(PreviousFolderPage::LastPage);
    qint64 now = 1000;
    UseClock(*panel, now);
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    panel->SetScroll(panel->GetLayout().GetMinScroll());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(panel->windowHandle());
    QVERIFY(HoldKeyFull(*panel, now, Qt::Key_Up));
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kBook);
    QCOMPARE(panel->GetCurrentPage(), 5);
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(4) != nullptr, kTimeoutMs);  // broken: failed
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(3) != nullptr, kTimeoutMs);
}

void TestReadingPanel::pull_draggedFullAndLetGo_nextFolder()
{
    // M27-02 (the owner): the pages dragged up on past the end pull (圖 1);
    // the progress is full an eighth of the view past it (M27-10; a quarter
    // before), what letting go does said then. The pages stay where they are
    // (M27-10: a layer over them shows the pull; they followed the drag
    // before). Let go full: the next folder, the layer gone at once.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 175));  // 25 past the end: half of 50
    QCOMPARE(panel->GetScroll(), end);
    QCOMPARE(panel->GetPullProgress(), 0.5);
    QVERIFY(!panel->GetPullDrawn().layer.isEmpty());
    QVERIFY(panel->GetPullText().isEmpty());
    QTest::mouseMove(viewport, QPoint(50, 140));  // 60: full
    QCOMPARE(panel->GetScroll(), end);
    QCOMPARE(panel->GetPullProgress(), 1.0);
    QCOMPARE(panel->GetPullText(), QStringLiteral("Release to go to the next folder"));
    QVERIFY(!navigator_->IsFindingFolder());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 140));
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(panel->GetPullDrawn().layer.isEmpty());
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kOther);
    QCOMPARE(panel->GetScroll(), 0);
    QCOMPARE(panel->GetCurrentPage(), 0);
}

void TestReadingPanel::pull_draggedDownBeforeTheStart_previousFolder()
{
    // The same down before the start (圖 2), the block before the first page
    // in view: the previous folder.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    panel->SetScroll(panel->GetLayout().GetMinScroll());
    const qint64 start = panel->GetScroll();
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 225));  // down
    QCOMPARE(panel->GetScroll(), start);
    QCOMPARE(panel->GetPullProgress(), 0.5);
    QTest::mouseMove(viewport, QPoint(50, 260));
    QCOMPARE(panel->GetScroll(), start);
    QCOMPARE(panel->GetPullText(), QStringLiteral("Release to go to the previous folder"));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 260));
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kAnimation);
    QCOMPARE(panel->GetScroll(), 0);
    QCOMPARE(panel->GetPullProgress(), 0.0);
}

void TestReadingPanel::pull_layerOverThePages_inFromTheBottomWithTheBooks()
{
    // 圖 1 (M27-10, the owner: the icon in as the pull goes on): the pages
    // dragged on past the end stay where they are, the end block's text
    // fading out (gone by a fifth of full); a layer comes in over them from
    // the bottom of the view, quickly at first, slower on. On it two books
    // side by side, this one › the next (M27-09), the accent on this one at
    // first, moving through the chevron onto the next one as it is pulled
    // (the owner: A; before, the next one filled up from its bottom once the
    // pages had moved as far as they went). Full, an eighth of the view past
    // the end: the next one alone in the accent, what letting go does below
    // the layer, the two in the middle of the block as seen (the owner: from
    // the block's top to the layer as far as from the text's glyphs to the
    // view's bottom). On the pages' background (設計重點 7.8, here grey), the
    // layer of its colour, raised by its outline and shadow. The view wide:
    // the text of letting go on a line, whatever the platform's font.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(800, 800));
    QVERIFY(panel);
    UseFixedFont(*panel);
    UseAccent(*panel);
    panel->SetSmoothScrolling(false);
    const PageBackground gray{.kind = PageBackground::Kind::Gray};
    panel->SetPageBackground(gray);
    const QColor background = *gray.GetColor();
    const QColor ink = ColorsOfPages(gray.GetColor(), panel->palette()).text;
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QWidget* viewport = panel->viewport();
    const int height = viewport->height();
    const int width = viewport->width();
    const qreal line = QFontMetricsF(panel->font()).height();
    // The end block at the bottom of the view, its text in it; the pages
    // above it, and above the layer's shadow over it (3 pixels at most).
    const int block_top = height - panel->GetLayout().GetOptions().end_height;
    const QImage before = viewport->grab().toImage();
    QVERIFY(!DrawnIn(before, ink, {background}, QRect(0, block_top, width, height - block_top))
                 .isEmpty());
    const QRect pages(0, 0, width, block_top - 4);
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(200, 600));
    const auto drag_to = [&](int past) {
        QTest::mouseMove(viewport, QPoint(200, 600 - past));
    };
    const int full = static_cast<int>(height * PullMeter::kFullRatio);

    // A tenth of full (started as a drag first, past the system's distance:
    // 10 offscreen, a tenth of full here; code review): the pages where they
    // were, the layer coming in at the bottom of the view.
    drag_to(std::max(QApplication::startDragDistance(), full / 10));
    drag_to(full / 10);
    QCOMPARE(panel->GetPullProgress(), 0.1);
    QCOMPARE(panel->GetScroll(), end);
    const ReadingPanel::PullDrawn coming = panel->GetPullDrawn();
    QVERIFY2(coming.layer.top() < height && coming.layer.bottom() > height,
             qPrintable(Where(coming.layer)));
    QVERIFY(coming.text.isEmpty());
    QCOMPARE(viewport->grab().toImage().copy(pages), before.copy(pages));

    // A fifth: the block's text gone, the layer further in.
    drag_to(full / 5);
    const ReadingPanel::PullDrawn faded = panel->GetPullDrawn();
    QVERIFY2(faded.layer.top() < coming.layer.top(), qPrintable(Where(faded.layer)));
    const QImage fading = viewport->grab().toImage();
    QCOMPARE(fading.copy(pages), before.copy(pages));
    const int above_layer = RowBefore(faded.layer.top());
    QCOMPARE(
        DrawnIn(fading, ink, {background}, QRect(0, block_top, width, above_layer - block_top + 1)),
        QRect());

    // A third: the accent on this book, left of the chevron.
    drag_to(full / 3);
    const ReadingPanel::PullDrawn third = panel->GetPullDrawn();
    const AccentPixels on_this = FindAccent(viewport->grab().toImage(), RowAfter(third.icon.top()),
                                            std::min(RowBefore(third.icon.bottom()), height - 1));
    QVERIFY2(
        on_this.count > 0 && on_this.x < third.icon.center().x() - third.icon.height() / 4,
        qPrintable(
            QStringLiteral("%1 %2; %3").arg(on_this.count).arg(on_this.x).arg(Where(third.icon))));

    // Half: the layer all in view, still coming in; the accent about the
    // chevron.
    drag_to(full / 2);
    const ReadingPanel::PullDrawn half = panel->GetPullDrawn();
    QVERIFY2(half.layer.bottom() <= height && half.layer.top() < third.layer.top(),
             qPrintable(Where(half.layer)));
    const AccentPixels between = FindAccent(viewport->grab().toImage(), RowAfter(half.icon.top()),
                                            RowBefore(half.icon.bottom()));
    QVERIFY2(
        between.count > 0 && std::abs(between.x - half.icon.center().x()) < half.icon.height() / 8,
        qPrintable(
            QStringLiteral("%1 %2; %3").arg(between.count).arg(between.x).arg(Where(half.icon))));

    // Full: the next book alone in the accent, the chevron pointing to it;
    // the layer 3.7 lines high (the icon 2.5, 0.6 of room around it) across
    // the middle of the view, the books 2.1 times as wide as high.
    drag_to(full + 20);
    QCOMPARE(panel->GetPullProgress(), 1.0);
    QCOMPARE(panel->GetScroll(), end);
    QCOMPARE(panel->GetPullText(), QStringLiteral("Release to go to the next folder"));
    const ReadingPanel::PullDrawn there = panel->GetPullDrawn();
    const QImage shown = viewport->grab().toImage();
    QCOMPARE(shown.copy(pages), before.copy(pages));
    const QString where = Where(there.layer) + QStringLiteral("; ") + Where(there.icon);
    QVERIFY2(std::abs(there.layer.center().x() - width / 2.0) < 0.5 &&
                 std::abs(there.layer.height() - 3.7 * line) < 0.5 &&
                 std::abs(there.icon.height() - 2.5 * line) < 0.5 &&
                 std::abs(there.icon.width() - 2.1 * there.icon.height()) < 0.5 &&
                 there.layer.contains(there.icon),
             qPrintable(where));
    const int icon_top = RowAfter(there.icon.top());
    const int icon_bottom = RowBefore(there.icon.bottom());
    const AccentPixels next = FindAccent(shown, icon_top, icon_bottom);
    QVERIFY2(
        next.count > between.count && next.x > there.icon.center().x() + there.icon.height() / 4,
        qPrintable(QStringLiteral("%1 %2; %3").arg(next.count).arg(next.x).arg(where)));
    QCOMPARE(DrawnIn(shown, QColor(kAccent), {background, ink},
                     QRect(0, icon_top, static_cast<int>(there.icon.center().x()),
                           icon_bottom - icon_top + 1)),
             QRect());
    const double lean = ChevronLean(shown, background.rgb(), icon_top, icon_bottom,
                                    qRound(there.icon.left()), qRound(there.icon.right()));
    QVERIFY2(lean > 1.5, qPrintable(QString::number(lean)));
    // Drawn there: its outline across its top; above its shadow, as before.
    const int top_row = static_cast<int>(std::floor(there.layer.top()));
    QVERIFY(shown.pixelColor(width / 2, top_row) != background);
    QCOMPARE(shown.pixelColor(width / 2, top_row - 5), before.pixelColor(width / 2, top_row - 5));

    // What letting go does below the layer, drawn there; it and the layer in
    // the middle of the block as seen, the text by the bottom of the font's
    // glyphs (the boxes the tests' font draws offscreen stop short of it).
    QVERIFY2(!there.text.isEmpty() && there.text.top() > there.layer.bottom(),
             qPrintable(Where(there.text)));
    const int below_layer = RowAfter(there.layer.bottom());
    const QRect glyphs =
        DrawnIn(shown, ink, {background}, QRect(0, below_layer, width, height - below_layer));
    QVERIFY2(!glyphs.isEmpty() && glyphs.top() >= there.text.top() - 1 &&
                 glyphs.bottom() <= there.text.bottom() + 1,
             qPrintable(QStringLiteral("%1 to %2; %3")
                            .arg(glyphs.top())
                            .arg(glyphs.bottom())
                            .arg(Where(there.text))));
    const QFontMetricsF metrics(panel->font());
    const qreal glyphs_bottom = there.text.top() + metrics.ascent() +
                                metrics.tightBoundingRect(panel->GetPullText()).bottom();
    const qreal above = there.layer.top() - block_top;
    const qreal under = height - glyphs_bottom;
    QVERIFY2(
        above > line / 4 && std::abs(above - under) < 0.01,
        qPrintable(QStringLiteral("%1 above the layer, %2 below the text").arg(above).arg(under)));

    // Dragged back: nothing pulled, nothing over the pages.
    drag_to(0);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(panel->GetPullDrawn().layer.isEmpty());
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(200, 600));
    QCOMPARE(viewport->grab().toImage(), before);
}

void TestReadingPanel::pull_draggedDownBeforeTheStart_layerFromTheTopTheTextAboveIt()
{
    // The same down before the start (圖 2), the other way round (M27-10):
    // the layer in from the top of the view, the previous book on the left,
    // the accent on this one (on the right) at first, moving left; full,
    // what letting go does above the layer, the two in the middle of the
    // block before the first page (the view wide, the text on a line).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(800, 800));
    QVERIFY(panel);
    UseFixedFont(*panel);
    UseAccent(*panel);
    panel->SetSmoothScrolling(false);
    const PageBackground gray{.kind = PageBackground::Kind::Gray};
    panel->SetPageBackground(gray);
    const QColor background = *gray.GetColor();
    const QColor ink = ColorsOfPages(gray.GetColor(), panel->palette()).text;
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    panel->SetScroll(panel->GetLayout().GetMinScroll());
    const qint64 start = panel->GetScroll();
    QWidget* viewport = panel->viewport();
    const int height = viewport->height();
    const int width = viewport->width();
    const qreal line = QFontMetricsF(panel->font()).height();
    // The start block at the top of the view; the pages below it, and below
    // the layer's shadow (5 pixels at most).
    const int block_bottom = panel->GetLayout().GetOptions().start_height;
    const QImage before = viewport->grab().toImage();
    QVERIFY(!DrawnIn(before, ink, {background}, QRect(0, 0, width, block_bottom)).isEmpty());
    const QRect pages(0, block_bottom + 6, width, height - block_bottom - 6);
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(200, 200));
    const auto drag_to = [&](int past) {
        QTest::mouseMove(viewport, QPoint(200, 200 + past));
    };
    const int full = static_cast<int>(height * PullMeter::kFullRatio);

    // A tenth of full, started as a drag first (as at the end).
    drag_to(std::max(QApplication::startDragDistance(), full / 10));
    drag_to(full / 10);
    QCOMPARE(panel->GetPullProgress(), 0.1);
    QCOMPARE(panel->GetScroll(), start);
    const ReadingPanel::PullDrawn coming = panel->GetPullDrawn();
    QVERIFY2(coming.layer.top() < 0 && coming.layer.bottom() > 0, qPrintable(Where(coming.layer)));
    QCOMPARE(viewport->grab().toImage().copy(pages), before.copy(pages));

    // A fifth: the block's text gone below the layer.
    drag_to(full / 5);
    const ReadingPanel::PullDrawn faded = panel->GetPullDrawn();
    QVERIFY2(faded.layer.bottom() > coming.layer.bottom(), qPrintable(Where(faded.layer)));
    const QImage fading = viewport->grab().toImage();
    QCOMPARE(fading.copy(pages), before.copy(pages));
    const int below_layer = RowAfter(faded.layer.bottom());
    QCOMPARE(DrawnIn(fading, ink, {background},
                     QRect(0, below_layer, width, block_bottom - below_layer)),
             QRect());

    // A third: the accent on this book, right of the chevron.
    drag_to(full / 3);
    const ReadingPanel::PullDrawn third = panel->GetPullDrawn();
    const AccentPixels on_this =
        FindAccent(viewport->grab().toImage(), std::max(RowAfter(third.icon.top()), 0),
                   RowBefore(third.icon.bottom()));
    QVERIFY2(
        on_this.count > 0 && on_this.x > third.icon.center().x() + third.icon.height() / 4,
        qPrintable(
            QStringLiteral("%1 %2; %3").arg(on_this.count).arg(on_this.x).arg(Where(third.icon))));

    // Full: the previous book alone in the accent, the chevron pointing to
    // it; what letting go does above the layer, the two in the middle of the
    // block as seen.
    drag_to(full + 20);
    QCOMPARE(panel->GetPullProgress(), 1.0);
    QCOMPARE(panel->GetScroll(), start);
    QCOMPARE(panel->GetPullText(), QStringLiteral("Release to go to the previous folder"));
    const ReadingPanel::PullDrawn there = panel->GetPullDrawn();
    const QImage shown = viewport->grab().toImage();
    QCOMPARE(shown.copy(pages), before.copy(pages));
    const QString where = Where(there.layer) + QStringLiteral("; ") + Where(there.icon);
    QVERIFY2(
        std::abs(there.layer.center().x() - width / 2.0) < 0.5 && there.layer.contains(there.icon),
        qPrintable(where));
    const int icon_top = RowAfter(there.icon.top());
    const int icon_bottom = RowBefore(there.icon.bottom());
    const AccentPixels previous = FindAccent(shown, icon_top, icon_bottom);
    QVERIFY2(
        previous.count > 0 && previous.x < there.icon.center().x() - there.icon.height() / 4,
        qPrintable(QStringLiteral("%1 %2; %3").arg(previous.count).arg(previous.x).arg(where)));
    const int middle = static_cast<int>(std::ceil(there.icon.center().x()));
    QCOMPARE(DrawnIn(shown, QColor(kAccent), {background, ink},
                     QRect(middle, icon_top, width - middle, icon_bottom - icon_top + 1)),
             QRect());
    const double lean = ChevronLean(shown, background.rgb(), icon_top, icon_bottom,
                                    qRound(there.icon.left()), qRound(there.icon.right()));
    QVERIFY2(lean < -1.5, qPrintable(QString::number(lean)));
    QVERIFY2(!there.text.isEmpty() && there.text.bottom() < there.layer.top(),
             qPrintable(Where(there.text)));
    const int above_layer = RowBefore(there.layer.top());
    const QRect glyphs = DrawnIn(shown, ink, {background}, QRect(0, 0, width, above_layer + 1));
    QVERIFY2(!glyphs.isEmpty() && glyphs.top() >= there.text.top() - 1 &&
                 glyphs.bottom() <= there.text.bottom() + 1,
             qPrintable(QStringLiteral("%1 to %2; %3")
                            .arg(glyphs.top())
                            .arg(glyphs.bottom())
                            .arg(Where(there.text))));
    const QFontMetricsF metrics(panel->font());
    const qreal glyphs_top =
        there.text.top() + metrics.ascent() + metrics.tightBoundingRect(panel->GetPullText()).top();
    const qreal below = block_bottom - there.layer.bottom();
    QVERIFY2(
        below > line / 4 && std::abs(below - glyphs_top) < 0.01,
        qPrintable(
            QStringLiteral("%1 below the layer, %2 above the text").arg(below).arg(glyphs_top)));
    drag_to(0);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(200, 200));
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QCOMPARE(viewport->grab().toImage(), before);
}

void TestReadingPanel::pull_firstPageSet_aCircleFillingUpFromItsBottom()
{
    // Back to the first page set (M27-09): staying in this folder, the pull
    // past the end shows no books but an arrow up to a line, on a layer that
    // is a circle (M27-10), filling up from its bottom in the accent as it
    // is pulled; full, all of it, what letting go does below it.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 800));
    QVERIFY(panel);
    UseFixedFont(*panel);
    UseAccent(*panel);
    panel->SetSmoothScrolling(false);
    panel->SetAtLastPage(AtLastPage::FirstPage);
    const PageBackground gray{.kind = PageBackground::Kind::Gray};
    panel->SetPageBackground(gray);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(ScrollToTheEnd(*panel));
    QWidget* viewport = panel->viewport();
    const int height = viewport->height();
    const int width = viewport->width();
    const int full = static_cast<int>(height * PullMeter::kFullRatio);
    const QPoint from(200, 600);
    QTest::mousePress(viewport, Qt::LeftButton, {}, from);
    QTest::mouseMove(viewport, from - QPoint(0, full / 2));
    const ReadingPanel::PullDrawn half = panel->GetPullDrawn();
    const QString where = Where(half.layer) + QStringLiteral("; ") + Where(half.icon);
    QVERIFY2(std::abs(half.layer.width() - half.layer.height()) < 0.01 &&
                 std::abs(half.icon.width() - half.icon.height()) < 0.01 &&
                 half.layer.contains(half.icon) && half.layer.bottom() <= height,
             qPrintable(where));
    // Half: the circle half filled, from its bottom.
    const AccentPixels filling = FindAccent(viewport->grab().toImage(), RowAfter(half.layer.top()),
                                            RowBefore(half.layer.bottom()));
    QVERIFY2(filling.count > 0 && filling.y > half.layer.center().y() + half.layer.height() / 8,
             qPrintable(QStringLiteral("%1 %2; %3").arg(filling.count).arg(filling.y).arg(where)));
    // Full: all of it, what letting go does below it.
    QTest::mouseMove(viewport, from - QPoint(0, full + 20));
    QCOMPARE(panel->GetPullText(), QStringLiteral("Release to go back to the first page"));
    const ReadingPanel::PullDrawn there = panel->GetPullDrawn();
    QVERIFY2(!there.text.isEmpty() && there.text.top() > there.layer.bottom(),
             qPrintable(Where(there.text)));
    const AccentPixels filled = FindAccent(viewport->grab().toImage(), RowAfter(there.layer.top()),
                                           RowBefore(there.layer.bottom()));
    QVERIFY2(filled.count > filling.count && std::abs(filled.x - width / 2.0) < 2 &&
                 std::abs(filled.y - there.layer.center().y()) < there.layer.height() / 16,
             qPrintable(QStringLiteral("%1 %2 %3; %4")
                            .arg(filled.count)
                            .arg(filled.x)
                            .arg(filled.y)
                            .arg(Where(there.layer))));
    QTest::mouseMove(viewport, from);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, from);
    QCOMPARE(panel->GetPullProgress(), 0.0);
}

void TestReadingPanel::pull_layerSurface_raisedOnDarkPagesTheirColourOnLight_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<bool>("dark");
    QTest::newRow("black") << static_cast<int>(PageBackground::Kind::Black) << true;
    QTest::newRow("white") << static_cast<int>(PageBackground::Kind::White) << false;
}

void TestReadingPanel::pull_layerSurface_raisedOnDarkPagesTheirColourOnLight()
{
    // The layer (M27-10, the drawings the owner chose): on dark pages a
    // little lighter than they are (towards the text's colour); on light
    // ones their colour; raised by a faint outline in the text's colour and
    // a soft shadow below it.
    QFETCH(int, kind);
    QFETCH(bool, dark);
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 800));
    QVERIFY(panel);
    UseFixedFont(*panel);
    panel->SetSmoothScrolling(false);
    const PageBackground pages{.kind = static_cast<PageBackground::Kind>(kind)};
    panel->SetPageBackground(pages);
    const QColor background = *pages.GetColor();
    const QColor ink = ColorsOfPages(pages.GetColor(), panel->palette()).text;
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QWidget* viewport = panel->viewport();
    const int full = static_cast<int>(viewport->height() * PullMeter::kFullRatio);
    const QPoint from(200, 600);
    QTest::mousePress(viewport, Qt::LeftButton, {}, from);
    QTest::mouseMove(viewport, from - QPoint(0, full + 20));
    const ReadingPanel::PullDrawn there = panel->GetPullDrawn();
    const QImage shown = viewport->grab().toImage();
    // Inside it, beside the icon (in the room at its round left end).
    const QColor inside = shown.pixelColor(qRound((there.layer.left() + there.icon.left()) / 2),
                                           qRound(there.layer.center().y()));
    const int middle = viewport->width() / 2;
    const QColor outline =
        shown.pixelColor(middle, static_cast<int>(std::floor(there.layer.top())));
    const QColor shadow = shown.pixelColor(middle, RowAfter(there.layer.bottom()) + 1);
    const QString colours =
        QStringLiteral("%1 %2 %3 on %4, %5")
            .arg(inside.name(), outline.name(), shadow.name(), background.name(), ink.name());
    if (dark) {
        QVERIFY2(inside.lightness() > background.lightness() + 8 &&
                     inside.lightness() < ink.lightness() / 2,
                 qPrintable(colours));
        QVERIFY2(outline.lightness() > inside.lightness(), qPrintable(colours));
    } else {
        QVERIFY2(inside == background, qPrintable(colours));
        QVERIFY2(outline.lightness() < background.lightness(), qPrintable(colours));
        QVERIFY2(shadow.lightness() < background.lightness(), qPrintable(colours));
    }
    QTest::mouseMove(viewport, from);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, from);
}

void TestReadingPanel::pull_accentNotClearOnTheLayer_filledPartLinedInTheInk_data()
{
    QTest::addColumn<int>("kind");
    QTest::addColumn<QColor>("custom");
    QTest::addColumn<QColor>("accent");
    QTest::addColumn<bool>("first_page");
    QTest::addColumn<bool>("lined");
    using Kind = PageBackground::Kind;
    const QColor accent(kAccent);
    const ThemeColors& dark = DarkTheme();
    // The accent's contrast on the layer (WCAG): 1 (the pages' colour), 1.14
    // (as the pages: gray), 4.2 (a little lighter than black) and 3.0 (the
    // dark theme's pages a little lighter, its accent; 2.9 on the layer a
    // little lighter still, the chevron not lit as the accent went through
    // it, unlike the drawings the owner chose).
    QTest::newRow("books, the accent's colour")
        << static_cast<int>(Kind::Custom) << accent << accent << false << true;
    QTest::newRow("books, gray") << static_cast<int>(Kind::Gray) << QColor() << accent << false
                                 << true;
    QTest::newRow("books, black") << static_cast<int>(Kind::Black) << QColor() << accent << false
                                  << false;
    QTest::newRow("books, the dark theme's")
        << static_cast<int>(Kind::Custom) << dark.content << dark.accent << false << false;
    QTest::newRow("arrow, the accent's colour")
        << static_cast<int>(Kind::Custom) << accent << accent << true << true;
    QTest::newRow("arrow, black") << static_cast<int>(Kind::Black) << QColor() << accent << true
                                  << false;
    QTest::newRow("arrow, the dark theme's")
        << static_cast<int>(Kind::Custom) << dark.content << dark.accent << true << false;
}

void TestReadingPanel::pull_accentNotClearOnTheLayer_filledPartLinedInTheInk()
{
    // The accent not clear on the layer (under WCAG's 3:1 for graphics; code
    // review, M27-09: on a colour of one's own like the accent the next book
    // went from view as it filled; M27-10: on the layer, of the pages'
    // colour or a little lighter): the part a pull fills outlined and lined
    // in the text's colour, seen when full. The accent clear (on black, on
    // the dark theme's pages): all of that part the accent, its lines the
    // layer's colour, as before; half way, the chevron in the accent going
    // through it (the owner: A).
    QFETCH(int, kind);
    QFETCH(QColor, custom);
    QFETCH(QColor, accent);
    QFETCH(bool, first_page);
    QFETCH(bool, lined);
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 800));
    QVERIFY(panel);
    UseFixedFont(*panel);
    QPalette palette = panel->palette();
    palette.setColor(QPalette::Accent, accent);
    panel->setPalette(palette);
    panel->SetSmoothScrolling(false);
    if (first_page) {
        panel->SetAtLastPage(AtLastPage::FirstPage);
    }
    const PageBackground pages{.kind = static_cast<PageBackground::Kind>(kind), .custom = custom};
    panel->SetPageBackground(pages);
    const QColor background = *pages.GetColor();
    const QColor ink = ColorsOfPages(pages.GetColor(), panel->palette()).text;
    QVERIFY(ShowAndSettle(*panel, 0));
    if (!first_page) {
        QVERIFY(WaitForTheFoldersBeside(*panel));
    }
    QVERIFY(ScrollToTheEnd(*panel));
    QWidget* viewport = panel->viewport();
    const int full = static_cast<int>(viewport->height() * PullMeter::kFullRatio);
    const QPoint from(200, 600);
    QTest::mousePress(viewport, Qt::LeftButton, {}, from);
    if (!first_page && !lined) {
        QTest::mouseMove(viewport, from - QPoint(0, full / 2));
        QCOMPARE(panel->GetPullProgress(), 0.5);
        const QRectF icon = panel->GetPullDrawn().icon;
        // The chevron's columns, in the middle between the books.
        const qreal chevron = icon.height() * 0.1;
        const int lit =
            CountNearer(viewport->grab().toImage(), accent, {ink, background},
                        qRound(icon.center().x() - chevron), qRound(icon.center().x() + chevron),
                        RowAfter(icon.top()), RowBefore(icon.bottom()));
        QVERIFY2(lit > 0, qPrintable(Where(icon)));
    }
    QTest::mouseMove(viewport, from - QPoint(0, full + 20));
    QCOMPARE(panel->GetPullProgress(), 1.0);
    const ReadingPanel::PullDrawn there = panel->GetPullDrawn();
    // Where it filled: the next book (right of the chevron); the circle.
    const QRectF part =
        first_page ? there.layer
                   : QRectF(QPointF(there.icon.left() + there.icon.width() * 0.6, there.icon.top()),
                            there.icon.bottomRight());
    const int inked =
        CountNearer(viewport->grab().toImage(), ink, {accent, background}, qRound(part.left()),
                    qRound(part.right()), qRound(part.top()), qRound(part.bottom()));
    if (lined) {
        QVERIFY2(inked > part.height(), qPrintable(QString::number(inked)));
    } else {
        QCOMPARE(inked, 0);
    }
    QTest::mouseMove(viewport, from);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, from);
    QCOMPARE(panel->GetPullProgress(), 0.0);
}

void TestReadingPanel::pull_narrowView_layerAsWideAsTheViewAtMost_data()
{
    QTest::addColumn<bool>("first_page");
    QTest::addColumn<int>("width");
    // Both narrower than the layer (the font 12 pixels, its lines that high
    // or more: the books' 84 wide or more, the circle 44).
    QTest::newRow("books") << false << 40;
    QTest::newRow("arrow") << true << 20;
}

void TestReadingPanel::pull_narrowView_layerAsWideAsTheViewAtMost()
{
    // A view narrower than the layer (code review, M27-09: none of the icon
    // cut at its sides): the layer as wide as the view, the icon and the
    // room on it smaller as they were; the books' twice as wide as high and
    // less (the room), the circle as wide as high. Whole in view, full; what
    // letting go does below it, on several lines (code review, M27-08: the
    // block's text longer than the block then, its lines beyond it cut;
    // faded now), in a column as wide as the view at most: its words wider
    // than the view cut at its sides, as the block's (code review, M27-10;
    // pull_wordWiderThanTheColumn_columnAsWideAsTheWord).
    QFETCH(bool, first_page);
    QFETCH(int, width);
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(width, 800));
    QVERIFY(panel);
    UseFixedFont(*panel);
    panel->SetSmoothScrolling(false);
    if (first_page) {
        panel->SetAtLastPage(AtLastPage::FirstPage);
    }
    const PageBackground gray{.kind = PageBackground::Kind::Gray};
    panel->SetPageBackground(gray);
    const QColor background = *gray.GetColor();
    QVERIFY(ShowAndSettle(*panel, 0));
    if (!first_page) {
        QVERIFY(WaitForTheFoldersBeside(*panel));
    }
    QVERIFY(ScrollToTheEnd(*panel));
    QWidget* viewport = panel->viewport();
    const int height = viewport->height();
    const int full = static_cast<int>(height * PullMeter::kFullRatio);
    const QPoint from(width / 2, height - 20);
    QTest::mousePress(viewport, Qt::LeftButton, {}, from);
    QTest::mouseMove(viewport, from - QPoint(0, full + 20));
    QCOMPARE(panel->GetPullProgress(), 1.0);
    const ReadingPanel::PullDrawn there = panel->GetPullDrawn();
    const QString where = Where(there.layer) + QStringLiteral("; ") + Where(there.icon) +
                          QStringLiteral("; ") + Where(there.text);
    QVERIFY2(there.layer.left() > -0.01 && there.layer.right() < width + 0.01 &&
                 there.layer.width() > width - 0.5 && there.layer.contains(there.icon),
             qPrintable(where));
    if (first_page) {
        QVERIFY2(std::abs(there.layer.width() - there.layer.height()) < 0.01, qPrintable(where));
    } else {
        QVERIFY2(there.layer.width() > 1.8 * there.layer.height() &&
                     std::abs(there.icon.width() - 2.1 * there.icon.height()) < 0.01,
                 qPrintable(where));
    }
    QVERIFY2(there.layer.top() >= 0 && there.layer.bottom() <= height && !there.text.isEmpty() &&
                 there.text.top() > there.layer.bottom() && there.text.bottom() <= height &&
                 there.text.left() > -0.01 && there.text.right() < width + 0.01,
             qPrintable(where));
    // Drawn as wide as the view: its outline at both sides.
    const QImage shown = viewport->grab().toImage();
    const int middle = qRound(there.layer.center().y());
    QVERIFY(shown.pixelColor(0, middle) != background);
    QVERIFY(shown.pixelColor(width - 1, middle) != background);
    QTest::mouseMove(viewport, from);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, from);
    QCOMPARE(panel->GetPullProgress(), 0.0);
}

void TestReadingPanel::pull_wordWiderThanTheColumn_columnAsWideAsTheWord()
{
    // The text of letting go in a column a line in from each side of the
    // view; a word wider than that (a narrow view, a large font, English):
    // the column as wide as the word, the word drawn whole, not cut at its
    // sides (code review, M27-10). As wide as the view at most
    // (pull_narrowView_layerAsWideAsTheViewAtMost).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 800));
    QVERIFY(panel);
    UseFixedFont(*panel);
    panel->SetSmoothScrolling(false);
    const PageBackground gray{.kind = PageBackground::Kind::Gray};
    panel->SetPageBackground(gray);
    const QColor background = *gray.GetColor();
    const QColor ink = ColorsOfPages(gray.GetColor(), panel->palette()).text;
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QWidget* viewport = panel->viewport();
    const QFontMetricsF metrics(panel->font());
    const qreal line = metrics.height();
    // Pulled full at the end from the middle of the view: the text, where
    // it is drawn and the view then (dragged back before it is let go:
    // nowhere gone).
    QString text;
    ReadingPanel::PullDrawn drawn;
    QImage shown;
    const auto pull_full = [&] {
        if (!ScrollToTheEnd(*panel)) {
            return false;
        }
        const int height = viewport->height();
        const int past = std::max(static_cast<int>(std::ceil(height * PullMeter::kFullRatio)),
                                  QApplication::startDragDistance()) +
                         2;
        const QPoint from(viewport->width() / 2, height / 2);
        QTest::mousePress(viewport, Qt::LeftButton, {}, from);
        QTest::mouseMove(viewport, from - QPoint(0, past));
        const bool full = panel->GetPullProgress() == 1.0;
        text = panel->GetPullText();
        drawn = panel->GetPullDrawn();
        shown = viewport->grab().toImage();
        QTest::mouseMove(viewport, from);
        QTest::mouseRelease(viewport, Qt::LeftButton, {}, from);
        return full && !text.isEmpty();
    };
    QVERIFY(pull_full());
    qreal widest = 0;
    for (const QString& word : text.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        widest = std::max(widest, metrics.horizontalAdvance(word));
    }
    // A line wider than the widest word: the column a line narrower.
    const int width = static_cast<int>(std::ceil(widest + line));
    panel->resize(width + panel->width() - viewport->width(), panel->height());
    QVERIFY(QTest::qWaitFor([&] { return viewport->width() == width; }, kTimeoutMs));
    QVERIFY(pull_full());
    const QString where =
        QStringLiteral("%1 wide at most in %2: %3").arg(widest).arg(width).arg(Where(drawn.text));
    QVERIFY2(drawn.text.width() > widest - 1 && drawn.text.left() > -0.01 &&
                 drawn.text.right() < width + 0.01,
             qPrintable(where));
    // Drawn whole: its glyphs (boxes in the tests' environment, inside their
    // advances) about as wide as the word. The text over the block alone,
    // nothing else drawn there.
    const int block_top = viewport->height() - panel->GetLayout().GetOptions().end_height;
    QVERIFY2(drawn.text.top() >= block_top, qPrintable(where));
    const int top = RowAfter(drawn.text.top());
    const QRect glyphs = DrawnIn(shown, ink, {background},
                                 QRect(0, top, width, RowBefore(drawn.text.bottom()) - top + 1));
    QVERIFY2(glyphs.width() > widest - line / 2,
             qPrintable(where + QStringLiteral("; glyphs ") + Where(glyphs)));
}

void TestReadingPanel::pull_shortView_textLeftOutThenTheLayerSmaller()
{
    // A view too short for all a pull shows (the font large, the view short;
    // code review, M27-05, M27-08; M27-10): no text of letting go first, the
    // layer as large as it is, in the middle of the view; shorter than the
    // layer, the layer smaller, a quarter of a line from the view's edges.
    // The pull full all the same, letting go going on.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 800));
    QVERIFY(panel);
    UseFixedFont(*panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QWidget* viewport = panel->viewport();
    const qreal line = QFontMetricsF(panel->font()).height();
    // Pulled full at the end: what is drawn then (dragged back before it is
    // let go: nowhere gone); nothing if not full.
    const auto pull_full = [&] {
        ReadingPanel::PullDrawn drawn;
        if (!ScrollToTheEnd(*panel)) {
            return drawn;
        }
        // Full, and as far as a drag starts at least.
        const int height = viewport->height();
        const int past = std::max(static_cast<int>(std::ceil(height * PullMeter::kFullRatio)),
                                  QApplication::startDragDistance()) +
                         2;
        const QPoint from(200, height - 2);
        QTest::mousePress(viewport, Qt::LeftButton, {}, from);
        QTest::mouseMove(viewport, from - QPoint(0, past));
        if (panel->GetPullProgress() == 1.0 && !panel->GetPullText().isEmpty()) {
            drawn = panel->GetPullDrawn();
        }
        QTest::mouseMove(viewport, from);
        QTest::mouseRelease(viewport, Qt::LeftButton, {}, from);
        return drawn;
    };
    const auto make_view = [&](int view) {
        panel->resize(panel->width(), view + panel->height() - viewport->height());
        return QTest::qWaitFor([&] { return viewport->height() == view; }, kTimeoutMs);
    };
    const ReadingPanel::PullDrawn all = pull_full();
    QVERIFY2(!all.layer.isEmpty() && !all.text.isEmpty(),
             qPrintable(Where(all.layer) + QStringLiteral("; ") + Where(all.text)));
    // As high as the layer, the gap below it and two pixels: no text.
    const int no_text = static_cast<int>(all.text.top() - all.layer.top()) + 2;
    QVERIFY(make_view(no_text));
    const ReadingPanel::PullDrawn alone = pull_full();
    QVERIFY2(!alone.layer.isEmpty() && alone.text.isEmpty() &&
                 std::abs(alone.layer.height() - all.layer.height()) < 0.01 &&
                 std::abs(alone.layer.width() - all.layer.width()) < 0.01 &&
                 alone.layer.top() > line / 4 - 0.01 &&
                 alone.layer.bottom() < no_text - line / 4 + 0.01 &&
                 std::abs(alone.layer.center().y() - no_text / 2.0) < 0.01,
             qPrintable(QStringLiteral("%1 high: %2").arg(no_text).arg(Where(alone.layer))));
    // Half as high as the layer: smaller, as wide for its height.
    const int short_view = static_cast<int>(all.layer.height() / 2);
    QVERIFY(make_view(short_view));
    const ReadingPanel::PullDrawn smaller = pull_full();
    QVERIFY2(!smaller.layer.isEmpty() && smaller.text.isEmpty() &&
                 smaller.layer.height() < all.layer.height() / 2 &&
                 smaller.layer.top() > line / 4 - 0.01 &&
                 smaller.layer.bottom() < short_view - line / 4 + 0.01 &&
                 std::abs(smaller.layer.width() / smaller.layer.height() -
                          all.layer.width() / all.layer.height()) < 0.01,
             qPrintable(QStringLiteral("%1 high: %2").arg(short_view).arg(Where(smaller.layer))));
}

void TestReadingPanel::keyPull_heldAtTheEnd_inAsHeldOnWhenLetGoFull()
{
    // M27-11 (the owner; pressed twice in M27-06): ↓ pressed at the end
    // and held, nothing shown for 0.2 s (M27-16), then pulls on past it as
    // a drag, full in 0.5 s, its repeats nothing more; let go full, on to
    // the next folder, nothing said of the keys.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    QVERIFY(panel->GetPullText().isEmpty());
    for (int i = 0; i < 3; ++i) {
        SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, true);  // held
    }
    QCOMPARE(panel->GetScroll(), end);
    QCOMPARE(panel->GetPullProgress(), 0.5);
    now += kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 1.0, kTimeoutMs);
    QCOMPARE(panel->GetPullText(), QStringLiteral("Release to go to the next folder"));
    QVERIFY(!navigator_->IsFindingFolder());
    QCOMPARE(notices.count(), 0);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kOther);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    for (const QList<QVariant>& notice : std::as_const(notices)) {
        QVERIFY2(!notice.at(0).toString().startsWith(QStringLiteral("Hold")),
                 qPrintable(notice.at(0).toString()));
    }
}

void TestReadingPanel::keyPull_letGoBeforeFull_springsBackSaysHold()
{
    // Let go before full: back as a drag let go, how to go on said (the key
    // held), nowhere gone. → (the next page) pressed and let go, the same
    // (M27-15; let go before it pulls, nothing shown: M27-16).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    QCOMPARE(notices.count(), 0);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(panel->GetPullProgress(), 0.5);  // from where it was
    const QString hold =
        QStringLiteral("Hold %1 to go to the next folder").arg(KeyName(Qt::Key_Down));
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(), hold);
    now += 100;  // half the time: an eighth of the way left
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0625, kTimeoutMs);
    now += 100;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    QCOMPARE(panel->GetScroll(), end);
    QVERIFY(!navigator_->IsFindingFolder());
    QTest::keyClick(panel.get(), Qt::Key_Right);
    QCOMPARE(notices.count(), 2);
    QCOMPARE(notices.last().at(0).toString(), hold);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    panel->SetAtLastPage(AtLastPage::FirstPage);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 3);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go back to the first page").arg(KeyName(Qt::Key_Down)));
    QVERIFY(!navigator_->IsFindingFolder());
    QCOMPARE(panel->GetScroll(), end);
}

void TestReadingPanel::keyPull_heldScrollingThere_onIntoThePull()
{
    // A key held scrolling to the end pulls on from there, as one press
    // (the owner): held there a while from the press that got there, as a
    // press there (M27-16; not from the next repeat), its repeats nothing
    // more; full and let go, on.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    panel->SetScroll(end - 50);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    QCOMPARE(panel->GetScroll(), end - 10);
    now += kKeyPullFullMs / 2;                                // before the end: not counted
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, true);  // held: to the end
    QCOMPARE(panel->GetScroll(), end);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    for (int i = 0; i < 3; ++i) {
        SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, true);
    }
    QCOMPARE(panel->GetScroll(), end);
    QCOMPARE(panel->GetPullProgress(), 0.5);
    now += kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 1.0, kTimeoutMs);
    QCOMPARE(panel->GetPullText(), QStringLiteral("Release to go to the next folder"));
    QCOMPARE(notices.count(), 0);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kOther);
}

void TestReadingPanel::keyPull_scrolledThereGliding_pulledOnceThere()
{
    // Scrolling smoothly (the default), the view gliding to the end: held
    // there (M27-16) from when it is there, the time before not counted. Let go
    // once there before full: back, how to go on said; let go on the way:
    // a press scrolling there, nothing pulled nor said.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    panel->SetScroll(end - 50);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, true);  // held: going to the end
    QCOMPARE(panel->GetScrollTarget(), end);
    QVERIFY(panel->GetScroll() < end);
    now += kKeyPullFullMs;  // on the way: not counted
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), end, kTimeoutMs);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go to the next folder").arg(KeyName(Qt::Key_Down)));
    now += 200;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    panel->SetScroll(end - 30);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);  // going to the end
    QCOMPARE(panel->GetScrollTarget(), end);
    QVERIFY(panel->GetScroll() < end);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);  // on the way
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), end, kTimeoutMs);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QCOMPARE(notices.count(), 1);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::keyPull_focusLostOrMousePressed_backLetGoNothing()
{
    // The focus gone while held (its key let go where the panel does not see
    // it): back as let go, not on; the mouse pressed: back at once, and its
    // key repeated meanwhile pulls nothing (the pages the mouse's). Its key
    // let go after it does nothing, says nothing.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 1.0, kTimeoutMs);
    panel->clearFocus();
    QCOMPARE(panel->GetPullProgress(), 1.0);  // springing back from there
    now += 200;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    QVERIFY(Focus(*panel));
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 0);
    QVERIFY(!navigator_->IsFindingFolder());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 1.0, kTimeoutMs);
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 50));
    QCOMPARE(panel->GetPullProgress(), 0.0);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, true);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 50));
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 0);  // pulled, let go before full, it would say how
    QVERIFY(!navigator_->IsFindingFolder());
    QCOMPARE(panel->GetScroll(), end);
}

void TestReadingPanel::keyPull_upHeldAtTheStart_previousFolder()
{
    // The same up at the start (↑): pressed, how to go on said; held (0.2 s
    // first, M27-16), the layer in from the top, full in 0.5 s with the text
    // of letting go, and let go, the previous folder at its first page (the
    // default).
    QVERIFY(NavigateAndWait(kOther));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    panel->SetScroll(panel->GetLayout().GetMinScroll());
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Up, false);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Up, false);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go to the previous folder").arg(KeyName(Qt::Key_Up)));
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Up, false);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    const QRectF half = panel->GetPullDrawn().layer;
    QVERIFY(!half.isEmpty());
    QVERIFY(panel->GetPullText().isEmpty());
    now += kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 1.0, kTimeoutMs);
    QCOMPARE(panel->GetPullText(), QStringLiteral("Release to go to the previous folder"));
    QVERIFY2(half.bottom() < panel->GetPullDrawn().layer.bottom(),
             "on its way in from the top at half");
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Up, false);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kBook);
    QCOMPARE(panel->GetCurrentPage(), 0);
}

void TestReadingPanel::keyPull_shiftLetGoFirst_spaceStillTheKeyHeld()
{
    // Code review (M27-11): the key held is known by its physical key (the
    // system's scan code), not by Qt's key. Shift+Space held full at the
    // start, Shift let go before Space: Windows sends Space's next repeat as
    // a new press without Shift, not marked repeated (scrolling a screen
    // down): still the key held, nothing scrolled; Space let go, the
    // previous folder.
    QVERIFY(NavigateAndWait(kOther));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    panel->SetScroll(panel->GetLayout().GetMinScroll());
    const qint64 start = panel->GetScroll();
    constexpr quint32 kSpace = 0x39;
    ShortcutKeyPress(*panel, KeyAction::PageUp, Qt::SHIFT | Qt::Key_Space, kSpace, false);
    now += kKeyHoldMs + kKeyPullFullMs;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 1.0, kTimeoutMs);
    ShortcutKeyPress(*panel, KeyAction::PageDown, QKeyCombination(Qt::Key_Space), kSpace, false);
    QCOMPARE(panel->GetScroll(), start);
    QCOMPARE(panel->GetPullProgress(), 1.0);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    ShortcutKeyRelease(*panel, QKeyCombination(Qt::Key_Space), kSpace);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kBook);
}

void TestReadingPanel::keyPull_keyShiftChanges_letGoAfterShiftAllTheSame()
{
    // Code review (M27-11): a key that Shift changes set to scroll down
    // ("!", Shift+1 on a US layout), held full at the end, let go after
    // Shift: its key is "1" then; the same physical key, let go all the
    // same: on to the next folder (it stayed pulled, and a press after it
    // went on at once).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(shortcuts.SetShortcuts(KeyContext::ReadingMode, KeyAction::ScrollDown,
                                   {QKeySequence(Qt::SHIFT | Qt::Key_Exclam)}));
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    constexpr quint32 kOne = 0x02;
    ShortcutKeyPress(*panel, KeyAction::ScrollDown, Qt::SHIFT | Qt::Key_Exclam, kOne, false);
    now += kKeyHoldMs + kKeyPullFullMs;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 1.0, kTimeoutMs);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    ShortcutKeyRelease(*panel, QKeyCombination(Qt::Key_1), kOne);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kOther);
}

void TestReadingPanel::keyPull_heldOnAfterBrokenOff_nothingUntilLetGo()
{
    // Code review (M27-11): a pull broken off (the mouse pressed and let go
    // on the pages) while its key is still held: the system's repeats of it
    // after that pull nothing (實作時的決定 69: a press starts a pull, not a
    // repeat), and its key let go says nothing.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 50));
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 50));
    QCOMPARE(panel->GetPullProgress(), 0.0);
    for (int i = 0; i < 3; ++i) {
        SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, true);  // held on
    }
    now += kKeyHoldMs + kKeyPullFullMs;
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 0);  // pulling, let go before full, it would say how
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::keyPull_pressedOnceScrollingThere_aScrollOnly()
{
    // Code review (M27-11): a press scrolling to the end, let go before it
    // pulls, is a scroll only (實作時的決定 56), smooth scrolling or not: no
    // layer, nothing said (the layer peeked and the notice came with smooth
    // scrolling off). Held there a while, it pulls (M27-16: the system
    // repeating it or not; from its first repeat before).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    panel->SetScroll(end - 30);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);  // to the end
    QCOMPARE(panel->GetScroll(), end);
    now += kKeyHoldMs / 2;
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QCOMPARE(notices.count(), 0);
    panel->SetScroll(end - 30);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    QCOMPARE(panel->GetScroll(), end);
    now += kKeyHoldMs + kKeyPullFullMs / 2;  // held, not repeated
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go to the next folder").arg(KeyName(Qt::Key_Down)));
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::keyPull_doubleClickedWhileHeld_springsBack()
{
    // Code review (M27-11): the second press of a double click (Qt's double
    // click event, not a press) breaks a key's pull off as a press does.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    QWidget* viewport = panel->viewport();
    QMouseEvent second(QEvent::MouseButtonDblClick, QPointF(50, 50),
                       QPointF(viewport->mapToGlobal(QPoint(50, 50))), Qt::LeftButton,
                       Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &second);
    QCOMPARE(panel->GetPullProgress(), 0.5);  // springing back from there
    now += kKeyPullFullMs;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 0);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::keyPull_windowLeftFocusInAChild_springsBack()
{
    // Code review (M27-11): the focus in a child of the panel (as the text of
    // a page that could not be read, selectable with the mouse), its window
    // left while a key pulls: the child loses the focus, not the panel, and
    // the key is let go where the panel does not see it: back all the same,
    // and the key let go after it does nothing (it stayed pulled before).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    auto* child = new QWidget(panel->viewport());
    child->setFocusPolicy(Qt::ClickFocus);
    child->setGeometry(0, 0, 10, 10);
    child->show();
    child->setFocus();
    QVERIFY(child->hasFocus());
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    QWidget other;
    other.resize(50, 50);
    other.show();
    other.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&other));
    now += kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    QVERIFY(Focus(*panel));
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 0);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::keyPull_mousePressGoneUnseen_keysPullAgain()
{
    // Code review (M27-11): the mouse pressed on the pages, then the focus
    // gone (a dialog came up, the mouse let go there): the press done with
    // when the focus goes, so that the keys at the end pull again; they did
    // nothing, said nothing, until the mouse moved over the pages.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 50));
    QWidget dialog;  // up while the mouse is held, let go there
    dialog.resize(50, 50);
    dialog.show();
    dialog.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    QTest::mouseRelease(&dialog, Qt::LeftButton, {}, QPoint(10, 10));
    dialog.hide();
    QVERIFY(Focus(*panel));
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 1);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::keyPull_brokenOffFullThenPressedAgain_fromNothing()
{
    // Code review (M27-11): a pull broken off full (the focus gone) springs
    // back; the key pressed again meanwhile pulls from nothing, not on from
    // where that spring back is (full at once: let go, it went on): held
    // there a while first (M27-16), the spring back going on meanwhile.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 1.0, kTimeoutMs);
    panel->clearFocus();  // springing back from full
    QVERIFY(Focus(*panel));
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);  // let go unseen before
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    QCOMPARE(panel->GetPullProgress(), 1.0);  // that spring back
    now += kKeyHoldMs;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    now += kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 1);  // let go before full
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::keyPull_letGoThenPressedAgainSpringingBack_onFromThere()
{
    // M27-11 (code review: no test of it): let go before full, then pressed
    // again while it springs back: the pull goes on from where the spring
    // back is (實作時的決定 69), not from nothing, at once (not held there
    // first, M27-16).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    now += 100;  // springing back: an eighth of the way left
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0625, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    QVERIFY2(panel->GetPullProgress() > 0.05,  // 0.0625, up to the pixel
             qPrintable(QString::number(panel->GetPullProgress())));
    now += kKeyPullFullMs / 2;
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetPullProgress() > 0.5, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 2);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::keyPull_goingNowhereWhileHeld_springsBack()
{
    // M27-11 (code review: no test of it): while a key pulls, going on there
    // no longer possible (staying at the last page set here): back, its key
    // let go after it nothing (it pulled on, full, and went nowhere).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    panel->SetAtLastPage(AtLastPage::Stay);
    QVERIFY(PullBackAsTimeGoesOn(*panel, now));
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 0);
    QCOMPARE(panel->GetPullProgress(), 0.0);
}

void TestReadingPanel::keyPull_repeatedOnTheWayThere_pulledOnceThere()
{
    // M27-11 (code review: no test of it): pressed scrolling to the end, its
    // system repeat while the view glides there (smooth scrolling): held, the
    // pull counted once the view is there (the time before not), as one
    // press; the repeat does not start it again (as a press at the end).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    panel->SetScroll(end - 30);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);  // going to the end
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, true);   // held, on the way
    QCOMPARE(panel->GetScrollTarget(), end);
    QVERIFY(panel->GetScroll() < end);
    now += kKeyPullFullMs;  // on the way: not counted
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), end, kTimeoutMs);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 1);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::keyPull_pressedThere_nothingUntilHeldAWhile()
{
    // M27-16 (the owner: a press at an end, no pull): pressed at the end,
    // nothing of the key shown until it is held there 0.2 s, a spring back
    // there (a drag let go) going on meanwhile; let go before, how to go on
    // said only. Held, the pull from nothing once held there 0.2 s, full
    // 0.5 s after; let go, on.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 175));  // half full
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 175));
    QCOMPARE(panel->GetPullProgress(), 0.5);  // springing back from there
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    QCOMPARE(panel->GetPullProgress(), 0.5);
    now += 100;  // half the spring back's time: an eighth of the way left
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0625, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go to the next folder").arg(KeyName(Qt::Key_Down)));
    QCOMPARE(panel->GetPullProgress(), 0.0625);  // the spring back, on as it was
    now += 100;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    now += kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 1.0, kTimeoutMs);
    QCOMPARE(panel->GetScroll(), end);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kOther);
    QCOMPARE(notices.count(), 2);  // the folder's name
}

void TestReadingPanel::keyPull_brokenOffHeldThere_springBackOnAsItWas()
{
    // Code review (M27-16): a key held at the end, not pulling yet, broken
    // off (the focus gone): what is shown there, a drag's spring back, goes
    // on as it was (it started over from there, fast again); the key let go
    // after it does nothing.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 175));  // half full
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 175));
    QCOMPARE(panel->GetPullProgress(), 0.5);  // springing back from there
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Down, false);
    now += 100;  // half the spring back's time: an eighth of the way left
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0625, kTimeoutMs);
    panel->clearFocus();
    QCOMPARE(panel->GetPullProgress(), 0.0625);
    now += 50;  // three quarters of its time: a sixty-fourth of the way left
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0078125, kTimeoutMs);
    now += 50;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    QVERIFY(Focus(*panel));
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Down, false);
    QCOMPARE(notices.count(), 0);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::keyPull_pageKeysHeldAtTheEnds_goOn()
{
    // M27-15 (the owner): → and ← (the next and the previous page) held at
    // the ends pull as the keys scrolling do: → at the end, held full, its
    // repeats turning nothing, and let go, the next folder; there, ← from
    // its first page to the block before it, held there full and let go,
    // back. The page slider's wheel (no key to hold) only says how.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    panel->NextPage();  // the page slider's wheel
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go to the next folder").arg(KeyName(Qt::Key_Down)));
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(panel->windowHandle());
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Right, false);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Right, true);  // held
    QCOMPARE(panel->GetScroll(), end);
    now += kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 1.0, kTimeoutMs);
    QCOMPARE(panel->GetPullText(), QStringLiteral("Release to go to the next folder"));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Right, false);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kOther);
    QTRY_VERIFY_WITH_TIMEOUT(!panel->GetLayout().IsEstimated(0), kTimeoutMs);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QCOMPARE(panel->GetScroll(), 0);  // its first page's top
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Left, false);
    QCOMPARE(panel->GetScroll(), panel->GetLayout().GetMinScroll());
    now += kKeyHoldMs + kKeyPullFullMs;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 1.0, kTimeoutMs);
    QCOMPARE(panel->GetPullText(), QStringLiteral("Release to go to the previous folder"));
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Left, false);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kBook);
    QCOMPARE(panel->GetCurrentPage(), 0);
    QCOMPARE(notices.count(), 3);  // the folders' names, nothing of the keys
}

void TestReadingPanel::keyPull_pageKeyGlidingThere_heldFromOnceThere()
{
    // Code review (M27-15): → turning to the end, scrolling smoothly (the
    // default): held there from when the view is there, the time gliding
    // not counted, as a key scrolling there (M27-16); let go once it pulls,
    // before full, how to go on said.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    qint64 now = 1000;
    UseClock(*panel, now);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(Focus(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    QVERIFY(panel->windowHandle());
    panel->SetScroll(end - 50);  // the next page's top past the end: to the end
    SystemKey(*panel, QEvent::KeyPress, Qt::Key_Right, false);
    QCOMPARE(panel->GetScrollTarget(), end);
    QVERIFY(panel->GetScroll() < end);
    now += kKeyHoldMs + kKeyPullFullMs;  // on the way: not counted
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetScroll(), end, kTimeoutMs);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    now += kKeyHoldMs + kKeyPullFullMs / 2;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.5, kTimeoutMs);
    SystemKey(*panel, QEvent::KeyRelease, Qt::Key_Right, false);
    QCOMPARE(notices.count(), 1);
    QCOMPARE(notices.last().at(0).toString(),
             QStringLiteral("Hold %1 to go to the next folder").arg(KeyName(Qt::Key_Down)));
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::pull_letGoBeforeFull_springsBack()
{
    // Let go before it is full: back over 0.2 s, fast at first (圖 1 的 4;
    // M27-10: what it shows, the pages where they were), nowhere gone.
    // Pressed again meanwhile, back at once.
    qint64 now = 1000;
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    UseClock(*panel, now);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 170));  // 30: not full
    QCOMPARE(panel->GetPullProgress(), 0.6);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 170));
    QCOMPARE(panel->GetPullProgress(), 0.6);  // from where it was
    QVERIFY(panel->GetPullText().isEmpty());
    now += 100;  // half the time: an eighth of the way left
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.075, kTimeoutMs);
    now += 100;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    QVERIFY(panel->GetPullDrawn().layer.isEmpty());
    QCOMPARE(panel->GetScroll(), end);
    QVERIFY(!navigator_->IsFindingFolder());
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 170));
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 170));
    QCOMPARE(panel->GetPullProgress(), 0.6);
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 50));  // a page
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(panel->GetPullDrawn().layer.isEmpty());
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 50));
    QCOMPARE(panel->GetScroll(), end);
}

void TestReadingPanel::pull_letGoBeforeFull_layerOutAndTheBlockTextBack()
{
    // Let go before it is full (M27-10): the layer goes back out of the view
    // as it came, the block's text comes back; nothing else changed, nowhere
    // gone (M27-08: the icon was gone at once as the pages moved back).
    qint64 now = 1000;
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(400, 800));
    QVERIFY(panel);
    UseFixedFont(*panel);
    UseClock(*panel, now);
    panel->SetSmoothScrolling(false);
    const PageBackground gray{.kind = PageBackground::Kind::Gray};
    panel->SetPageBackground(gray);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QWidget* viewport = panel->viewport();
    const int height = viewport->height();
    const QImage before = viewport->grab().toImage();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(200, 600));
    QTest::mouseMove(viewport, QPoint(200, 520));  // 80 of 100: not full
    const QRectF pulled = panel->GetPullDrawn().layer;
    QVERIFY(!pulled.isEmpty() && pulled.bottom() <= height);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(200, 520));
    QCOMPARE(panel->GetPullDrawn().layer, pulled);  // from where it was
    now += 20;
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetPullDrawn().layer.top() > pulled.top(), kTimeoutMs);
    const QRectF going = panel->GetPullDrawn().layer;
    QVERIFY2(going.top() < height && going.left() == pulled.left(), qPrintable(Where(going)));
    now += 200;
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetPullDrawn().layer.isEmpty(), kTimeoutMs);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QCOMPARE(viewport->grab().toImage(), before);
    QCOMPARE(panel->GetScroll(), end);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::pull_letGoUnseen_springsBackNowhereGone()
{
    // Pulled full and let go where the panel did not see it (a menu or a
    // dialog came up while it was held): at the next move it springs back,
    // nowhere gone; pressed again before any move, back at once, the click
    // going nowhere either (code review: the pull went on then, later,
    // M27-02).
    qint64 now = 1000;
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    UseClock(*panel, now);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 140));  // 60: full
    QCOMPARE(panel->GetPullProgress(), 1.0);
    Hover(*panel, QPoint(50, 150));  // moved, no button held
    QVERIFY(!navigator_->IsFindingFolder());
    QCOMPARE(panel->GetPullProgress(), 1.0);  // springing back from there
    QVERIFY(panel->GetPullText().isEmpty());
    now += 200;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    QCOMPARE(panel->GetScroll(), end);
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 140));
    QCOMPARE(panel->GetPullProgress(), 1.0);
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 100));
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 100));
    QVERIFY(!navigator_->IsFindingFolder());
    QCOMPARE(navigator_->GetLocation().host, kBook);
    QCOMPARE(panel->GetScroll(), end);
}

void TestReadingPanel::pull_goingOnNoLongerWhileDragged_springsBack()
{
    // Pulled, and going on no longer while the drag holds it on past the end
    // (here staying at the last page; F5 looking for the next folder again):
    // at the next move it springs back from where it was, not at once (code
    // review, M27-02).
    qint64 now = 1000;
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    UseClock(*panel, now);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 170));  // 30
    QCOMPARE(panel->GetPullProgress(), 0.6);
    panel->SetAtLastPage(AtLastPage::Stay);
    QTest::mouseMove(viewport, QPoint(50, 160));
    QCOMPARE(panel->GetScroll(), end);
    QCOMPARE(panel->GetPullProgress(), 0.6);  // springing back from there
    now += 200;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 160));
    QCOMPARE(panel->GetScroll(), end);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::pull_scrolledAwayWhileDragged_springsBack()
{
    // Pulled, the view scrolled away from the end while the drag holds the
    // pages (↑ here), or from the start (the wheel): it springs back from
    // where it was, nowhere gone (實作時的決定 36; code review: its test went
    // with the pull by scrolling, M27-02).
    qint64 now = 1000;
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    UseClock(*panel, now);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 170));  // 30
    QCOMPARE(panel->GetPullProgress(), 0.6);
    QVERIFY(panel->GetPullDrawn().layer.center().y() > 200);  // at the bottom
    panel->ScrollUp();
    QVERIFY(panel->GetScroll() < end);
    QCOMPARE(panel->GetPullProgress(), 0.6);  // springing back from there
    now += 200;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 170));
    QVERIFY(!navigator_->IsFindingFolder());
    const qint64 start = panel->GetLayout().GetMinScroll();
    panel->SetScroll(start);
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 230));  // 30
    QCOMPARE(panel->GetPullProgress(), 0.6);
    QVERIFY(panel->GetPullDrawn().layer.center().y() < 200);  // at the top
    Wheel(*panel, -120);
    QVERIFY(panel->GetScroll() > start);
    QCOMPARE(panel->GetPullProgress(), 0.6);
    now += 200;
    QTRY_COMPARE_WITH_TIMEOUT(panel->GetPullProgress(), 0.0, kTimeoutMs);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 230));
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::pull_draggedBack_followsTheMouse()
{
    // Dragged back while pulled: pulled less, then the pages scroll with the
    // mouse again; let go there, nowhere gone.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY(ScrollToTheEnd(*panel));
    const qint64 end = panel->GetScroll();
    QWidget* viewport = panel->viewport();
    QTest::mousePress(viewport, Qt::LeftButton, {}, QPoint(50, 200));
    QTest::mouseMove(viewport, QPoint(50, 100));  // 100: full
    QCOMPARE(panel->GetPullProgress(), 1.0);
    QTest::mouseMove(viewport, QPoint(50, 180));  // back to 20
    QCOMPARE(panel->GetPullProgress(), 0.4);
    QCOMPARE(panel->GetScroll(), end);
    QTest::mouseMove(viewport, QPoint(50, 260));  // 60 within the column
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QCOMPARE(panel->GetScroll(), end - 60);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, QPoint(50, 260));
    QCOMPARE(panel->GetScroll(), end - 60);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(!navigator_->IsFindingFolder());
}

void TestReadingPanel::nextFolder_noneBeside_toldWhy()
{
    QVERIFY(NavigateAndWait(kStrip));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->ShowPage(VfsPath{JoinPath(kStrip, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    panel->NextFolder();
    QTRY_VERIFY_WITH_TIMEOUT(!notices.isEmpty(), kTimeoutMs);
    QCOMPARE(notices.last().at(0).toString(), QStringLiteral("This is the last folder"));
    QCOMPARE(navigator_->GetLocation().host, kStrip);
}

void TestReadingPanel::nextFolder_goneMeanwhileNotFound_theEndBlockSaysSo()
{
    // RD-04 (M31.5): the folder after gone meanwhile (deleted elsewhere):
    // Alt+↓ found none and said so, but the block at the end went on
    // naming it, and a click and a pull there did nothing. As found now.
    QVERIFY(NavigateAndWait(kOther));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY2(panel->GetEndText().contains(QStringLiteral("strip")),
             qPrintable(panel->GetEndText()));
    backend_->AddFolder(QStringLiteral("D:/"), {{QStringLiteral("animation"), NodeKind::Folder},
                                                {QStringLiteral("book"), NodeKind::Folder},
                                                {QStringLiteral("other"), NodeKind::Folder}});
    QSignalSpy notices(panel.get(), &ReadingPanel::NoticeShown);
    panel->NextFolder();
    QTRY_VERIFY_WITH_TIMEOUT(!notices.isEmpty(), kTimeoutMs);
    QCOMPARE(notices.last().at(0).toString(), QStringLiteral("This is the last folder"));
    QVERIFY2(!panel->GetEndText().contains(QStringLiteral("strip")),
             qPrintable(panel->GetEndText()));
}

void TestReadingPanel::foldersChanged_theLocationsFolder_foldersBesideLookedUpAgain()
{
    // RD-04 (M31.5): the folders beside changed by the program itself (one
    // made, renamed or deleted beside the location): the blocks at the ends
    // named those found before. The main window tells which folders changed:
    // the location's own folder among them, looked up again.
    QVERIFY(NavigateAndWait(kOther));
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->ShowPage(VfsPath{JoinPath(kOther, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QVERIFY(WaitForTheFoldersBeside(*panel));
    QVERIFY2(panel->GetEndText().contains(QStringLiteral("strip")),
             qPrintable(panel->GetEndText()));
    backend_->AddFolder(QStringLiteral("D:/"), {{QStringLiteral("animation"), NodeKind::Folder},
                                                {QStringLiteral("book"), NodeKind::Folder},
                                                {QStringLiteral("other"), NodeKind::Folder},
                                                {QStringLiteral("rest"), NodeKind::Folder},
                                                {QStringLiteral("strip"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/rest"), {{QStringLiteral("001.png")}});
    panel->FoldersChanged({QStringLiteral("E:/elsewhere")});  // not the location's
    QVERIFY(panel->GetEndText().contains(QStringLiteral("strip")));
    panel->FoldersChanged({QStringLiteral("D:/")});
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetEndText().contains(QStringLiteral("rest")), kTimeoutMs);
}

void TestReadingPanel::nextFolder_altDown_atOnceWithoutAPull()
{
    // Alt+↓ and Alt+↑ (M26.5) go at once, wherever the view is, without a
    // pull (設計重點 7.7).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(Focus(*panel));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QTest::keyClick(panel.get(), Qt::Key_Down, Qt::AltModifier);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kOther);
    QCOMPARE(panel->GetScroll(), 0);
    QTest::keyClick(panel.get(), Qt::Key_Up, Qt::AltModifier);
    QCOMPARE(panel->GetPullProgress(), 0.0);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(navigator_->GetLocation().host, kBook);
}

void TestReadingPanel::shortcuts_keysOfTheReadingMode_scrollAndTurn()
{
    // The reading mode's keys (快速鍵), as set; PageDown always.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(Focus(*panel));
    QTest::keyClick(panel.get(), Qt::Key_Down);
    QCOMPARE(panel->GetScroll(), 40);
    QTest::keyClick(panel.get(), Qt::Key_Right);
    QCOMPARE(panel->GetScroll(), 150);
    QTest::keyClick(panel.get(), Qt::Key_Space);
    QCOMPARE(panel->GetScroll(), 510);
    QTest::keyClick(panel.get(), Qt::Key_Left);
    QCOMPARE(panel->GetScroll(), 450);
    QTest::keyClick(panel.get(), Qt::Key_Home);
    QCOMPARE(panel->GetScroll(), 0);
    QTest::keyClick(panel.get(), Qt::Key_End);
    QCOMPARE(panel->GetScroll(), 500);
    QTest::keyClick(panel.get(), Qt::Key_Minus, Qt::ControlModifier);
    QCOMPARE(panel->GetWidthPercent(), 90);
    QTest::keyClick(panel.get(), Qt::Key_0, Qt::ControlModifier);
    QCOMPARE(panel->GetWidthPercent(), 100);
    QVERIFY(shortcuts.SetShortcuts(KeyContext::ReadingMode, KeyAction::ScrollDown,
                                   {QKeySequence(Qt::Key_J)}));
    QTest::keyClick(panel.get(), Qt::Key_Home);
    QTest::keyClick(panel.get(), Qt::Key_J);
    QCOMPARE(panel->GetScroll(), 40);
}

void TestReadingPanel::arrowKeys_nextAndPreviousPage_notTurnedRightOrLeft()
{
    // M26.5 (設計重點 3.2): → and ← are the next and the previous page, as
    // before. "Turn Page Left to Right" and "Turn Page Right to Left", and
    // the setting of which way they turn, are the preview mode's only.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(Focus(*panel));
    QVERIFY(panel->GetAction(KeyAction::TurnPageRight) == nullptr);
    QVERIFY(panel->GetAction(KeyAction::TurnPageLeft) == nullptr);
    QCOMPARE(panel->GetAction(KeyAction::NextImage)->shortcut(), QKeySequence(Qt::Key_Right));
    QCOMPARE(panel->GetAction(KeyAction::PreviousImage)->shortcut(), QKeySequence(Qt::Key_Left));
    QTest::keyClick(panel.get(), Qt::Key_Right);
    QCOMPARE(panel->GetScroll(), 150);  // the top of the next page
    QTest::keyClick(panel.get(), Qt::Key_Right);
    QCOMPARE(panel->GetScroll(), 300);
    QTest::keyClick(panel.get(), Qt::Key_Left);
    QCOMPARE(panel->GetScroll(), 150);
}

void TestReadingPanel::shortcuts_severalKeysOfAnAction_eachWorks()
{
    // M26 (設計重點 1.1): the second and the third key of an action work as
    // its first does.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    panel->SetSmoothScrolling(false);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(Focus(*panel));
    QVERIFY(shortcuts.SetShortcuts(
        KeyContext::ReadingMode, KeyAction::ScrollDown,
        {QKeySequence(Qt::Key_Down), QKeySequence(Qt::Key_J), QKeySequence(Qt::Key_K)}));
    QTest::keyClick(panel.get(), Qt::Key_Down);
    QCOMPARE(panel->GetScroll(), 40);
    QTest::keyClick(panel.get(), Qt::Key_J);
    QCOMPARE(panel->GetScroll(), 80);
    QTest::keyClick(panel.get(), Qt::Key_K);
    QCOMPARE(panel->GetScroll(), 120);
}

void TestReadingPanel::shortcuts_keysForTheWindow_askIt()
{
    // What the window does: the page slider by the keys, the interpolation
    // shared with the preview mode, the width typed in, the control bars,
    // leaving.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    QVERIFY(shortcuts.SetShortcuts(KeyContext::ReadingMode, KeyAction::InputZoom,
                                   {QKeySequence(Qt::Key_Z)}));
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(Focus(*panel));
    QSignalSpy go_to_page(panel.get(), &ReadingPanel::GoToPageRequested);
    QSignalSpy interpolation(panel.get(), &ReadingPanel::InterpolationCycleRequested);
    QSignalSpy input(panel.get(), &ReadingPanel::ZoomInputRequested);
    QSignalSpy bars(panel.get(), &ReadingPanel::ControlBarsToggleRequested);
    QSignalSpy leave(panel.get(), &ReadingPanel::LeaveRequested);
    QTest::keyClick(panel.get(), Qt::Key_G, Qt::ControlModifier);
    QTest::keyClick(panel.get(), Qt::Key_I);
    QTest::keyClick(panel.get(), Qt::Key_Z);
    QTest::keyClick(panel.get(), Qt::Key_Tab);
    QTest::keyClick(panel.get(), Qt::Key_Escape);
    QCOMPARE(go_to_page.count(), 1);
    QCOMPARE(interpolation.count(), 1);
    QCOMPARE(input.count(), 1);
    QCOMPARE(bars.count(), 1);
    QCOMPARE(leave.count(), 1);
}

void TestReadingPanel::shortcuts_firstPageKey_shownInTheEndBlockAsItIs()
{
    // Back to the first page set, its key in the block after the last page
    // (M27-02), as it is: Home, changed. The keys of the folders beside are
    // not in the blocks, whatever they are (M27-04, the owner: two lines;
    // the notice at an end tells them): Alt+Down and Alt+Up (M26.5-02), the
    // global keys since M26.5.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    QVERIFY(ShowAndSettle(*panel, 0));
    QVERIFY(WaitForTheFoldersBeside(*panel));
    const QString next =
        QStringLiteral("This is the last page\nClick here or drag the pages up to go to other");
    const QString previous = QStringLiteral(
        "This is the first page\nClick here or drag the pages down to go to animation");
    QCOMPARE(panel->GetEndText(), next);
    QCOMPARE(panel->GetStartText(), previous);
    QVERIFY(shortcuts.SetShortcuts(KeyContext::Global, KeyAction::NextFolder,
                                   {QKeySequence(Qt::CTRL | Qt::Key_N)}));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::Global, KeyAction::PreviousFolder,
                                   {QKeySequence(Qt::CTRL | Qt::Key_P)}));
    QCOMPARE(panel->GetEndText(), next);
    QCOMPARE(panel->GetStartText(), previous);
    panel->SetAtLastPage(AtLastPage::FirstPage);
    const auto first = [](const QKeySequence& key) {
        return QStringLiteral(
                   "This is the last page\nClick here or drag the pages up to go back "
                   "to the first page (%1)")
            .arg(key.toString(QKeySequence::NativeText));
    };
    QCOMPARE(panel->GetEndText(), first(QKeySequence(Qt::Key_Home)));
    QVERIFY(shortcuts.SetShortcuts(KeyContext::ReadingMode, KeyAction::ScrollToTop,
                                   {QKeySequence(Qt::CTRL | Qt::Key_Home)}));
    QCOMPARE(panel->GetEndText(), first(QKeySequence(Qt::CTRL | Qt::Key_Home)));
}

void TestReadingPanel::widthActions_checkedAsTheWidth_chooseIt()
{
    // The page width's menu (圖 4): 100% (the key of fitting) to 50%, the
    // width's checked; another width, none.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    KeyboardShortcutManager shortcuts;
    panel->SetShortcuts(shortcuts);
    // The original size, 200% and 150% before it (M14-01).
    const QList<QAction*> widths = panel->GetWidthActions();
    QCOMPARE(widths.size(), 9);
    QCOMPARE(widths.at(0), panel->GetAction(KeyAction::ZoomOriginal));
    QCOMPARE(widths.at(1)->text(), QStringLiteral("200%"));
    QCOMPARE(widths.at(2)->text(), QStringLiteral("150%"));
    QCOMPARE(widths.at(3), panel->GetAction(KeyAction::ZoomFit));
    QVERIFY(widths.at(3)->isChecked());
    QCOMPARE(widths.at(4)->text(), QStringLiteral("90%"));
    QCOMPARE(widths.last()->text(), QStringLiteral("50%"));
    panel->SetWidthPercent(80);
    QVERIFY(widths.at(5)->isChecked());
    panel->SetWidthPercent(75);
    for (const QAction* action : widths) {
        QVERIFY(!action->isChecked());
    }
    QSignalSpy changed(panel.get(), &ReadingPanel::WidthPercentChanged);
    widths.at(7)->trigger();
    QCOMPARE(panel->GetWidthPercent(), 60);
    QVERIFY(widths.at(7)->isChecked());
    widths.at(2)->trigger();
    QCOMPARE(panel->GetWidthPercent(), 150);
    QVERIFY(widths.at(2)->isChecked());
    widths.at(0)->trigger();
    QVERIFY(panel->IsOriginalSize());
    QVERIFY(widths.at(0)->isChecked());
    QCOMPARE(changed.count(), 3);
}

void TestReadingPanel::isLoading_untilThePagesInViewArrive_thenPagesShown()
{
    // While the location is listed and until the pages in view arrive
    // (loaded, or failed): what opening the reading mode waits for
    // (--screenshot).
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(!panel->IsLoading());  // nothing asked for
    QSignalSpy shown(panel.get(), &ReadingPanel::PagesShown);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{kBook, QString()});
    panel->ShowPage(PagePath(1));
    QVERIFY(panel->IsLoading());  // not listed yet
    QVERIFY(ready.wait(kTimeoutMs));
    QTRY_VERIFY_WITH_TIMEOUT(!shown.isEmpty(), kTimeoutMs);
    QVERIFY(!panel->IsLoading());
    QVERIFY(panel->GetLoadedPage(panel->GetCurrentPage()) != nullptr);
    panel->Clear();
    QVERIFY(!panel->IsLoading());
}

void TestReadingPanel::loadingChanged_pagesAskedForThenArrivedOrLeft_toldEachTime()
{
    // The window's loading indicator waits for the pages in view (docs/
    // milestones/M16.5-loading-and-reading-animation.md, 載入提示): told
    // when they are waited for, and when they are there or the mode is left.
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QSignalSpy changed(panel.get(), &ReadingPanel::LoadingChanged);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{kBook, QString()});
    panel->ShowPage(PagePath(1));
    QVERIFY(panel->IsLoading());
    QCOMPARE(changed.count(), 1);
    QVERIFY(ready.wait(kTimeoutMs));
    QTRY_VERIFY_WITH_TIMEOUT(!panel->IsLoading(), kTimeoutMs);
    QCOMPARE(changed.count(), 2);
    panel->Clear();
    QCOMPARE(changed.count(), 2);  // nothing was waited for
    navigator_->Refresh();
    panel->ShowPage(PagePath(1));
    QVERIFY(panel->IsLoading());  // listed again
    QCOMPARE(changed.count(), 3);
    panel->Clear();  // another mode
    QVERIFY(!panel->IsLoading());
    QCOMPARE(changed.count(), 4);
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(changed.count(), 4);
}

void TestReadingPanel::loadingChanged_folderSearchFindsNone_toldItEnded()
{
    // The next folder searched for is waited for, and so is its end with
    // none (code review: the indicator turned on after it).
    QVERIFY(NavigateAndWait(kStrip));  // the last folder
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    panel->ShowPage(VfsPath{JoinPath(kStrip, QStringLiteral("001.png")), QString()});
    QTRY_VERIFY_WITH_TIMEOUT(!panel->IsLoading() && panel->GetLoadedPage(0) != nullptr, kTimeoutMs);
    QSignalSpy changed(panel.get(), &ReadingPanel::LoadingChanged);
    QSignalSpy not_found(navigator_.get(), &ContentNavigator::FolderNotFound);
    panel->NextFolder();
    QVERIFY(panel->IsLoading());
    QCOMPARE(changed.count(), 1);
    QVERIFY(not_found.wait(kTimeoutMs));
    QVERIFY(!panel->IsLoading());
    QCOMPARE(changed.count(), 2);
}

void TestReadingPanel::reload_readsAgainAndReportsTheFailuresAgain()
{
    // Refreshed (F5): the files may have changed, and the error list was
    // cleared.
    QVERIFY(NavigateAndWait());
    const auto cache = std::make_shared<ImageCache>();
    const auto panel = MakePanel(QSize(100, 400), cache);
    QVERIFY(panel);
    QSignalSpy failed(panel.get(), &ReadingPanel::PageFailed);
    QVERIFY(ShowAndSettle(*panel, 3));
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, kTimeoutMs);
    const ImageCache::Key key = ImageCache::KeyFor(panel->GetPages().at(3));
    QVERIFY(cache->Contains(key));
    panel->Reload();
    QVERIFY(!cache->Contains(key));
    QVERIFY(panel->IsLoading());
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 2, kTimeoutMs);
    QTRY_VERIFY_WITH_TIMEOUT(cache->Contains(key), kTimeoutMs);
}

void TestReadingPanel::getPageAt_theColumnsPages_noneBeside()
{
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(200, 400));
    QVERIFY(panel);
    panel->SetWidthPercent(50);  // a column 100 wide in the middle: pages 150 high
    QVERIFY(ShowAndSettle(*panel, 0));
    QCOMPARE(panel->GetPageAt(QPoint(100, 10)), 0);
    QCOMPARE(panel->GetPageAt(QPoint(100, 160)), 1);
    QCOMPARE(panel->GetPageAt(QPoint(20, 10)), -1);  // beside the column
    // At the bottom: the last page, then the end block.
    panel->SetScroll(panel->GetLayout().GetMaxScroll());
    const int end = panel->GetLayout().GetOptions().end_height;  // physical: 1 per logical here
    QCOMPARE(panel->GetPageAt(QPoint(100, 400 - end - 1)), 5);
    QCOMPARE(panel->GetPageAt(QPoint(100, 400 - end + 1)), -1);
}

void TestReadingPanel::contextMenu_asked_whereItWasAsked()
{
    // The window makes it; from the keyboard, in the middle of the view.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    QSignalSpy asked(panel.get(), &ReadingPanel::ContextMenuRequested);
    QWidget* viewport = panel->viewport();
    const QPoint at(30, 40);
    QContextMenuEvent mouse(QContextMenuEvent::Mouse, at, viewport->mapToGlobal(at));
    QApplication::sendEvent(viewport, &mouse);
    QContextMenuEvent keyboard(QContextMenuEvent::Keyboard, QPoint(), QPoint());
    QApplication::sendEvent(viewport, &keyboard);
    QCOMPARE(asked.count(), 2);
    QCOMPARE(asked.at(0).first().toPoint(), viewport->mapToGlobal(at));
    QCOMPARE(asked.at(1).first().toPoint(), viewport->mapToGlobal(viewport->rect().center()));
}

void TestReadingPanel::pageDeleted_theNextPageTakesItsPlace_putBackShownAgain()
{
    // docs/milestones/M14-reading-mode.md, 檔案操作: a page deleted goes from
    // the column, the page after it in its place, the rest where it was; put
    // back (undone), it is shown again at its place, as the window asks.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 2));
    QCOMPARE(panel->GetScroll(), 300);
    QList<FakeBackend::Entry> all;
    QList<FakeBackend::Entry> without;
    for (int i = 0; i < 6; ++i) {
        all.append({PageName(i)});
        if (i != 2) {
            without.append({PageName(i)});
        }
    }
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    backend_->AddFolder(kBook, without);  // 003.png deleted
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageCount(), 5);
    QCOMPARE(panel->GetScroll(), 300);
    QCOMPARE(panel->GetCurrentPath(), PagePath(3));
    QCOMPARE(panel->GetLayout().GetPageTop(1), 150);  // above it, as it was

    backend_->AddFolder(kBook, all);  // put back
    panel->ShowPage(PagePath(2));     // not listed yet: once it is
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetPageCount(), 6);
    QCOMPARE(panel->GetCurrentPath(), PagePath(2));
    QCOMPARE(panel->GetScroll(), 300);
}

void TestReadingPanel::pageDeleted_theNextPageTakesItsPlace_toldTheCurrentPageChanged()
{
    // M23 (the full review): the current page is another, at the same
    // index: told, as the window follows it (the location field, the
    // history, the image information), which followed only the index.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 2));
    QList<FakeBackend::Entry> without;
    for (int i = 0; i < 6; ++i) {
        if (i != 2) {
            without.append({PageName(i)});
        }
    }
    QSignalSpy changed(panel.get(), &ReadingPanel::CurrentPageChanged);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    backend_->AddFolder(kBook, without);  // 003.png deleted
    navigator_->Refresh();
    QVERIFY(ready.wait(kTimeoutMs));
    QCOMPARE(panel->GetCurrentPage(), 2);
    QCOMPARE(panel->GetCurrentPath(), PagePath(3));
    QCOMPARE(changed.count(), 1);
}

void TestReadingPanel::scrollToBottom_thenPagesWider_currentPageInView()
{
    // M23 (the full review): End, then wider pages (Ctrl+=): the view stays
    // on the page at its top, the last page goes below it, and it stayed the
    // current page (the status bar, the page Delete deletes). Six pages of
    // 200×300: 100×150 at 50%, as wide as the view at 100%.
    backend_->AddFile(PagePath(4).host, Png(QSize(200, 300), PageColour(4)));
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(200, 400));
    QVERIFY(panel);
    panel->SetSmoothScrolling(false);
    panel->SetWidthPercent(50);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->ScrollToBottom();
    QCOMPARE(panel->GetCurrentPage(), 5);
    panel->SetWidthPercent(100);
    const qint64 scroll = panel->GetScroll();
    const qint64 view = panel->viewport()->height();
    QVERIFY(panel->GetLayout().GetPageTop(5) >= scroll + view);  // below the view
    const auto [first, last] = panel->GetLayout().GetPagesBetween(scroll, scroll + view);
    const int current = panel->GetCurrentPage();
    QVERIFY2(
        current >= first && current <= last,
        qPrintable(QStringLiteral("page %1, in view %2 to %3").arg(current).arg(first).arg(last)));
}

void TestReadingPanel::mousePress_whileGlidingToAJump_currentPageWhereItStops()
{
    // M23 (the full review): a press stops the glide where it is; the
    // current page stayed the page it glided to (the status bar, the page
    // Delete deletes).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->ScrollToBottom();  // smooth: gliding there
    QVERIFY(panel->GetScrollTarget() != panel->GetScroll());
    QCOMPARE(panel->GetCurrentPage(), 5);
    const QPointF at(50, 60);
    QMouseEvent press(QEvent::MouseButtonPress, at, panel->viewport()->mapToGlobal(at),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(panel->viewport(), &press);
    const qint64 scroll = panel->GetScroll();
    QCOMPARE(panel->GetScrollTarget(), scroll);  // stopped
    QCOMPARE(panel->GetCurrentPage(), panel->GetLayout().GetCurrentPage(scroll));
    QVERIFY(panel->GetCurrentPage() != 5);
    QMouseEvent release(QEvent::MouseButtonRelease, at, panel->viewport()->mapToGlobal(at),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(panel->viewport(), &release);
}

void TestReadingPanel::pageFailedForNow_readLater_laidOutAtItsSize()
{
    // M23 (the full review): a page that could not be read for now (memory
    // ran out) is a block as high as its error. Read again once it came near
    // again, it stayed squeezed into that block: its size, as read from its
    // header, was known already. 300×450 in a column 300 wide.
    backend_->SetReadError(PagePath(1).host, VfsError::Kind::OutOfMemory);
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(300, 400));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    panel->SetScroll(panel->GetLayout().GetPageTop(1) + 10);
    QTRY_VERIFY_WITH_TIMEOUT(
        panel->GetLoadedPage(1) != nullptr && panel->GetLoadedPage(1)->error.has_value(),
        kTimeoutMs);
    QVERIFY(panel->GetLayout().GetPageHeight(1) < 450);  // its error's block
    backend_->ClearReadError(PagePath(1).host);
    panel->SetScroll(0);  // away from it: let go of
    QVERIFY(panel->GetLoadedPage(1) == nullptr);
    panel->SetScroll(panel->GetLayout().GetPageTop(1) + 10);
    QTRY_VERIFY_WITH_TIMEOUT(
        panel->GetLoadedPage(1) != nullptr && !panel->GetLoadedPage(1)->error.has_value(),
        kTimeoutMs);
    QCOMPARE(panel->GetLayout().GetPageHeight(1), 450);
}

void TestReadingPanel::chooseWidthPercent_backBeforeTheOtherWidthArrived_keepsThePageForTheWidth()
{
    // M23 (the full review): a step narrower and back before the page for
    // the narrower column arrived: it arrived anyway and took the place of
    // the page as wide as the column, drawn enlarged until scrolled.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    QCOMPARE(DrawnSize(*panel->GetLoadedPage(0)), QSize(100, 150));
    const int reads = backend_->GetReadCount(PagePath(0));
    backend_->BlockRead(PagePath(0));
    const auto unblock = qScopeGuard([this] { backend_->UnblockRead(PagePath(0)); });
    panel->SetWidthPercent(50);
    QTRY_COMPARE_WITH_TIMEOUT(backend_->GetReadCount(PagePath(0)), reads + 1, kTimeoutMs);
    panel->SetWidthPercent(100);
    backend_->UnblockRead(PagePath(0));
    // Arrived: read, decoded, and handed over through the event loop.
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QVERIFY(scheduler_->WaitForIdle(kTimeoutMs));
    QCoreApplication::sendPostedEvents();
    QVERIFY(panel->GetLoadedPage(0) != nullptr);
    QCOMPARE(DrawnSize(*panel->GetLoadedPage(0)), QSize(100, 150));
}

void TestReadingPanel::debugOverlay_shown_thePagesInViewAndWhereTheyCameFrom()
{
    // F12 (docs/milestones/M14-reading-mode.md, 測試的做法): in the top left
    // of the view while shown; the pages in view read for it, then from the
    // cache once back.
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    auto* overlay = panel->findChild<DebugOverlay*>();
    QVERIFY(overlay != nullptr);
    QVERIFY(!overlay->isVisible());
    panel->SetDebugOverlayVisible(true);
    QVERIFY(overlay->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(!overlay->GetLines().isEmpty(), kTimeoutMs);
    DebugOverlay::ReadingInfo info = panel->GetDebugInfo();
    QCOMPARE(info.current, 0);
    QCOMPARE(info.page_count, 6);
    QCOMPARE(info.column_width, 100);
    QCOMPARE(info.pages.size(), 1);  // 0 to 120: page 0
    QCOMPARE(info.pages.first().index, 0);
    QCOMPARE(info.pages.first().source, DebugOverlay::Source::Read);
    QVERIFY(info.pages.first().scaled);
    QCOMPARE(info.sizes_read.total, 6);
    QVERIFY(info.page_cache.has_value());

    panel->SetScroll(300);  // page 2, read
    QTRY_VERIFY_WITH_TIMEOUT(panel->GetLoadedPage(2) != nullptr, kTimeoutMs);
    panel->SetScroll(0);  // back: from the cache
    info = panel->GetDebugInfo();
    QCOMPARE(info.pages.first().source, DebugOverlay::Source::Cache);
    panel->SetDebugOverlayVisible(false);
    QVERIFY(!overlay->isVisible());
}

void TestReadingPanel::debugOverlay_hidden_framesNotCounted()
{
    // The frames drawn while the view moves are counted while the overlay
    // shows them, not kept meanwhile (code review).
    QVERIFY(NavigateAndWait());
    const auto panel = MakePanel(QSize(100, 120));
    QVERIFY(panel);
    QVERIFY(ShowAndSettle(*panel, 0));
    for (int scroll = 10; scroll <= 50; scroll += 10) {
        panel->SetScroll(scroll);
        panel->viewport()->repaint();
    }
    panel->SetDebugOverlayVisible(true);
    QCOMPARE(panel->GetDebugInfo().frames_per_second, 0);
    panel->SetScroll(60);
    panel->viewport()->repaint();
    QCOMPARE(panel->GetDebugInfo().frames_per_second, 1);
    panel->SetDebugOverlayVisible(false);
    panel->SetScroll(70);
    panel->viewport()->repaint();
    panel->SetDebugOverlayVisible(true);
    QCOMPARE(panel->GetDebugInfo().frames_per_second, 0);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestReadingPanel)
#include "test_ReadingPanel.moc"
