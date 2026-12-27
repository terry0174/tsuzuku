#include <QContextMenuEvent>
#include <QLabel>
#include <QListView>
#include <QPointingDevice>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QStringListModel>
#include <QTest>

#include <memory>

#include "ui/OverlayScrollBar.h"

namespace tsuzuku {

// The scroll bar drawn over what it scrolls (docs/milestones/
// M29.5-tree-jump-redo.md, 設計重點 6, M29-16).
class TestOverlayScrollBar : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void cleanupTestCase();

    void place_alongTheContentsEdgeTakingNoRoom();
    void range_nothingToScroll_notThere();
    void setValue_scrolled_thinForAWhileThenFades();
    void setValue_sameValue_staysHidden();
    void hover_wideAtOnceFadesAfterLeaving();
    void knob_lengthAndPlaceFollowTheRange();
    void pressOnTheTrack_jumpsThere();
    void dragTheKnob_valuesAlongTheTrack();
    void otherButtonsAndTheWheel_goToTheContent();
    void mouseOverTheContent_letThroughUntilNearTheEdge();
    void contextMenu_theContents();
    void follow_aScrollBarsRangeAndValueBothWays();
    void horizontal_alongTheBottom();
    void suppressed_notThereUntilLetGo();
    // docs/milestones/M30-startup-history.md, M30-06.
    void wheel_overTheBarOfAList_scrollsTheList();
    void mouseMove_onceOnTheEdgeThenBackOnTheContent_letsGo();
    void mouseLeave_fromTheEdgeOutOfTheContent_letsGo();
    void mouseMove_fromTheListOntoTheBar_staysWide();
    void drag_windowDeactivated_letsGo();
    void drag_releaseLostThenMovedWithoutTheButton_letsGoWithoutScrolling();
    void drag_barMovedMeanwhile_followsTheMouseOnly();
    void mouseMove_lastColumnOfAScreenAt200Percent_takenByTheBar();
    void mouseMove_synthesizedFromATouch_notTaken();
    void tap_onTheEdgeOfAList_listNotJumped();
    void quietChange_backWhereItWas_notShown();
    void quietChange_movedAfterAll_shown();
    void isAnyInUse_whileDraggedOrUnderTheMouseInThatWindow();
    void paint_darkThemeOverAWhitePage_itsEdgeStandsOut();
    // The code review of the second delivery.
    void release_ofAPressNotSentOn_notSentToTheContent();
    void mouseMove_overTheWidgetsOfAScrollAreasPage_takenByTheBar();
    void mouseMove_overAnotherWidget_letsGo();

private:
    // The touch screen of the tests that tap (QTest::createTouchDevice()): one
    // for all of them, made at the first and deleted after the last, as
    // Qt's documentation has it; one each was left to the end, a leak to
    // the sanitizers (M30-23).
    QPointingDevice* TouchScreen();
    QPointingDevice* touch_screen_ = nullptr;
    // A list of 500 items with the bar over its viewport, as the thumbnails
    // have it (ThumbnailPanel), shown; the mouse moved in its window.
    struct List {
        QStringListModel model;
        QListView view;
        OverlayScrollBar* bar = nullptr;
        QPoint Middle() const { return {100, 200}; }
        QPoint OnTheEdge() const { return {view.viewport()->width() - 3, 200}; }
        QWindow* Window() { return view.windowHandle(); }
    };
    static std::unique_ptr<List> ShowList();
    // A move sent to the content at pos (its own place), no button held.
    void MoveOverContent(
        QPointF pos, Qt::MouseEventSource source = Qt::MouseEventNotSynthesized,
        const QPointingDevice* device = QPointingDevice::primaryPointingDevice()) const;

    // The content in a parent, the bar along its right edge.
    std::unique_ptr<QWidget> parent_;
    QWidget* content_ = nullptr;
    OverlayScrollBar* bar_ = nullptr;
};

std::unique_ptr<TestOverlayScrollBar::List> TestOverlayScrollBar::ShowList()
{
    auto list = std::make_unique<List>();
    QStringList items;
    for (int i = 0; i < 500; ++i) {
        items << QStringLiteral("item %1").arg(i);
    }
    list->model.setStringList(items);
    list->view.setModel(&list->model);
    list->view.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->view.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->bar = new OverlayScrollBar(Qt::Vertical, list->view.viewport(), &list->view);
    list->bar->Follow(list->view.verticalScrollBar());
    list->view.resize(300, 400);
    list->view.show();
    if (!QTest::qWaitForWindowExposed(&list->view)) {
        return nullptr;
    }
    return list;
}

void TestOverlayScrollBar::MoveOverContent(QPointF pos, Qt::MouseEventSource source,
                                           const QPointingDevice* device) const
{
    QMouseEvent move(
        QEvent::MouseMove, pos, content_->window()->mapFromGlobal(content_->mapToGlobal(pos)),
        content_->mapToGlobal(pos), Qt::NoButton, Qt::NoButton, Qt::NoModifier, source, device);
    QCoreApplication::sendEvent(content_, &move);
}

void TestOverlayScrollBar::cleanupTestCase()
{
    delete touch_screen_;  // unregistered as it goes
    touch_screen_ = nullptr;
}

QPointingDevice* TestOverlayScrollBar::TouchScreen()
{
    if (touch_screen_ == nullptr) {
        touch_screen_ = QTest::createTouchDevice();
    }
    return touch_screen_;
}

void TestOverlayScrollBar::init()
{
    parent_ = std::make_unique<QWidget>();
    parent_->resize(300, 400);
    content_ = new QWidget(parent_.get());
    content_->setGeometry(10, 20, 200, 300);
    bar_ = new OverlayScrollBar(Qt::Vertical, content_, parent_.get());
    parent_->show();
    QVERIFY(QTest::qWaitForWindowExposed(parent_.get()));
}

void TestOverlayScrollBar::cleanup()
{
    parent_.reset();
}

void TestOverlayScrollBar::place_alongTheContentsEdgeTakingNoRoom()
{
    // Over the content, along its right edge, as thick as the wide bar and
    // its insets; the content as wide as it was.
    bar_->SetRange(1000, 300);
    const QRect strip = bar_->geometry();
    QCOMPARE(strip.right(), content_->geometry().right());
    QCOMPARE(strip.top(), content_->geometry().top());
    QCOMPARE(strip.height(), content_->height());
    QCOMPARE(strip.width(), OverlayScrollBar::kWideWidth + 2 * OverlayScrollBar::kInset);
    QCOMPARE(content_->width(), 200);
    // The content moved or resized: along it still.
    content_->setGeometry(0, 0, 250, 350);
    QTRY_COMPARE(bar_->geometry().right(), 249);
    QCOMPARE(bar_->geometry().height(), 350);
}

void TestOverlayScrollBar::range_nothingToScroll_notThere()
{
    // Nothing to scroll: not there, the mouse reaches the content's edge.
    bar_->SetRange(0, 300);
    QVERIFY(!bar_->isVisible());
    bar_->SetRange(1000, 300);
    QVERIFY(bar_->isVisible());
    QCOMPARE(bar_->GetOpacity(), 0.0);  // there, not drawn
    bar_->SetRange(0, 300);
    QVERIFY(!bar_->isVisible());
}

void TestOverlayScrollBar::setValue_scrolled_thinForAWhileThenFades()
{
    bar_->SetRange(1000, 300);
    bar_->SetValue(100);
    QCOMPARE(bar_->GetOpacity(), 1.0);
    QVERIFY(!bar_->IsWide());
    QCOMPARE(bar_->GetValue(), 100.0);
    // About a second after, gone.
    QTRY_COMPARE_WITH_TIMEOUT(bar_->GetOpacity(), 0.0, 5000);
    QVERIFY(bar_->isVisible());  // still there for the mouse
}

void TestOverlayScrollBar::setValue_sameValue_staysHidden()
{
    bar_->SetRange(1000, 300);
    bar_->SetValue(0);
    QCOMPARE(bar_->GetOpacity(), 0.0);  // not scrolled
}

void TestOverlayScrollBar::hover_wideAtOnceFadesAfterLeaving()
{
    bar_->SetRange(1000, 300);
    QEnterEvent enter(QPointF(5, 50), QPointF(5, 50), bar_->mapToGlobal(QPointF(5, 50)));
    QCoreApplication::sendEvent(bar_, &enter);
    QVERIFY(bar_->IsWide());
    QCOMPARE(bar_->GetOpacity(), 1.0);
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(bar_, &leave);
    QVERIFY(!bar_->IsWide());
    QCOMPARE(bar_->GetOpacity(), 1.0);  // for a while
    QTRY_COMPARE_WITH_TIMEOUT(bar_->GetOpacity(), 0.0, 5000);
}

void TestOverlayScrollBar::knob_lengthAndPlaceFollowTheRange()
{
    // As long as the part in view is of the whole, at least kMinKnob; from
    // the top of the track at 0 to its bottom at the maximum.
    bar_->SetRange(900, 300);  // a quarter in view
    const QRect track = bar_->GetTrackRect();
    QCOMPARE(track.top(), OverlayScrollBar::kInset);
    QCOMPARE(track.bottom(), bar_->height() - 1 - OverlayScrollBar::kInset);
    QRectF knob = bar_->GetKnobRect();
    QVERIFY(qAbs(knob.height() - track.height() / 4.0) < 1.0);
    QVERIFY(qAbs(knob.top() - track.top()) < 0.5);
    bar_->SetValue(900);
    knob = bar_->GetKnobRect();
    QVERIFY(qAbs(knob.bottom() - (track.bottom() + 1)) < 0.5);
    bar_->SetRange(100000, 300);  // a sliver: the least
    QCOMPARE(bar_->GetKnobRect().height(), double(OverlayScrollBar::kMinKnob));
}

void TestOverlayScrollBar::pressOnTheTrack_jumpsThere()
{
    // 5-3 B: there at once, the knob's middle under the mouse.
    bar_->SetRange(900, 300);
    QSignalSpy requested(bar_, &OverlayScrollBar::ValueRequested);
    const QRect track = bar_->GetTrackRect();
    const QPoint bottom(track.center().x(), track.bottom());
    QTest::mousePress(bar_, Qt::LeftButton, Qt::NoModifier, bottom);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested.last().first().toDouble(), 900.0);
    QVERIFY(bar_->IsWide());
    QTest::mouseRelease(bar_, Qt::LeftButton, Qt::NoModifier, bottom);
    // The middle: half way, within a pixel of the bar's travel.
    const double travel = track.height() - bar_->GetKnobRect().height();
    QTest::mousePress(bar_, Qt::LeftButton, Qt::NoModifier,
                      QPoint(track.center().x(), track.center().y()));
    QVERIFY(qAbs(requested.last().first().toDouble() - 450.0) <= 900.0 / travel + 0.01);
    QTest::mouseRelease(bar_, Qt::LeftButton);
}

void TestOverlayScrollBar::dragTheKnob_valuesAlongTheTrack()
{
    bar_->SetRange(900, 300);
    QSignalSpy requested(bar_, &OverlayScrollBar::ValueRequested);
    const QRectF knob = bar_->GetKnobRect();
    const QPoint grip = knob.center().toPoint();
    QTest::mousePress(bar_, Qt::LeftButton, Qt::NoModifier, grip);
    QCOMPARE(requested.count(), 0);  // on the knob: no jump
    const double travel = bar_->GetTrackRect().height() - knob.height();
    QMouseEvent move(QEvent::MouseMove, QPointF(grip.x(), grip.y() + travel / 2),
                     bar_->mapToGlobal(QPointF(grip.x(), grip.y() + travel / 2)), Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(bar_, &move);
    QVERIFY(requested.count() >= 1);
    QVERIFY(qAbs(requested.last().first().toDouble() - 450.0) < 900.0 / travel + 1);
    QTest::mouseRelease(bar_, Qt::LeftButton);
}

void TestOverlayScrollBar::otherButtonsAndTheWheel_goToTheContent()
{
    // Not the bar's: sent on to the content, where they are (M30-06: let go
    // on to the bar's parent, the scroll area holding the content dropped
    // them).
    struct Seen : QObject {
        QList<QEvent::Type> types;
        QList<QPointF> places;
        bool eventFilter(QObject* /*watched*/, QEvent* event) override
        {
            if (event->type() == QEvent::MouseButtonPress ||
                event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::Wheel) {
                types.append(event->type());
                places.append(static_cast<QSinglePointEvent*>(event)->position());
            }
            return false;
        }
    } seen;
    content_->installEventFilter(&seen);
    bar_->SetRange(900, 300);
    QSignalSpy requested(bar_, &OverlayScrollBar::ValueRequested);
    const QPointF at(5, 50);
    const QPointF in_content = content_->mapFromGlobal(bar_->mapToGlobal(at));
    QMouseEvent right(QEvent::MouseButtonPress, at, bar_->mapToGlobal(at), Qt::RightButton,
                      Qt::RightButton, Qt::NoModifier);
    QCoreApplication::sendEvent(bar_, &right);
    QMouseEvent released(QEvent::MouseButtonRelease, at, bar_->mapToGlobal(at), Qt::RightButton,
                         Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(bar_, &released);
    QWheelEvent wheel(at, bar_->mapToGlobal(at), QPoint(), QPoint(0, -120), Qt::NoButton,
                      Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(bar_, &wheel);
    QCOMPARE(seen.types, (QList<QEvent::Type>{QEvent::MouseButtonPress, QEvent::MouseButtonRelease,
                                              QEvent::Wheel}));
    for (const QPointF& place : std::as_const(seen.places)) {
        QCOMPARE(place, in_content);
    }
    QCOMPARE(requested.count(), 0);
    QVERIFY(!bar_->IsWide());  // not dragged
    content_->removeEventFilter(&seen);
}

void TestOverlayScrollBar::mouseOverTheContent_letThroughUntilNearTheEdge()
{
    // Not drawn, it takes no click: the content's, to its edge (code review:
    // a press there jumped the content, unseen). The mouse moved over the
    // content to the strip: drawn wide, and the mouse its; left, let through
    // again.
    bar_->SetRange(900, 300);
    QVERIFY(bar_->testAttribute(Qt::WA_TransparentForMouseEvents));
    QVERIFY(content_->hasMouseTracking());  // its moves seen
    const auto move = [this](QPoint pos) {
        QMouseEvent event(QEvent::MouseMove, pos, content_->mapToGlobal(pos), Qt::NoButton,
                          Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(content_, &event);
    };
    move(QPoint(100, 100));  // the middle
    QVERIFY(bar_->testAttribute(Qt::WA_TransparentForMouseEvents));
    QCOMPARE(bar_->GetOpacity(), 0.0);
    move(QPoint(content_->width() - 3, 100));  // over the strip
    QVERIFY(!bar_->testAttribute(Qt::WA_TransparentForMouseEvents));
    QVERIFY(bar_->IsWide());
    QCOMPARE(bar_->GetOpacity(), 1.0);
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(bar_, &leave);
    QVERIFY(bar_->testAttribute(Qt::WA_TransparentForMouseEvents));
    QVERIFY(!bar_->IsWide());
    // A button held (a drag of the content): not its.
    QMouseEvent held(QEvent::MouseMove, QPointF(content_->width() - 3, 100),
                     content_->mapToGlobal(QPointF(content_->width() - 3, 100)), Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(content_, &held);
    QVERIFY(bar_->testAttribute(Qt::WA_TransparentForMouseEvents));
}

void TestOverlayScrollBar::contextMenu_theContents()
{
    // Right-clicked over the bar: the content's menu (code review: its
    // scroll area dropped it).
    struct Menus : QObject {
        int asked = 0;
        bool eventFilter(QObject*, QEvent* event) override
        {
            asked += event->type() == QEvent::ContextMenu;
            return false;
        }
    } menus;
    content_->installEventFilter(&menus);
    bar_->SetRange(900, 300);
    QContextMenuEvent menu(QContextMenuEvent::Mouse, QPoint(5, 50),
                           bar_->mapToGlobal(QPoint(5, 50)));
    QCoreApplication::sendEvent(bar_, &menu);
    QCOMPARE(menus.asked, 1);
}

void TestOverlayScrollBar::follow_aScrollBarsRangeAndValueBothWays()
{
    // A scroll area's own bar, hidden: followed, and set when dragged.
    QScrollBar native(Qt::Vertical);
    native.setRange(0, 500);
    native.setPageStep(250);
    native.setValue(100);
    bar_->Follow(&native);
    QCOMPARE(bar_->GetMaximum(), 500.0);
    QCOMPARE(bar_->GetPage(), 250.0);
    QCOMPARE(bar_->GetValue(), 100.0);
    native.setRange(0, 800);
    QCOMPARE(bar_->GetMaximum(), 800.0);
    native.setValue(300);
    QCOMPARE(bar_->GetValue(), 300.0);
    QCOMPARE(bar_->GetOpacity(), 1.0);  // scrolled
    const QRect track = bar_->GetTrackRect();
    QTest::mousePress(bar_, Qt::LeftButton, Qt::NoModifier,
                      QPoint(track.center().x(), track.bottom()));
    QCOMPARE(native.value(), 800);
    QTest::mouseRelease(bar_, Qt::LeftButton);
}

void TestOverlayScrollBar::horizontal_alongTheBottom()
{
    auto* across = new OverlayScrollBar(Qt::Horizontal, content_, parent_.get());
    across->SetRange(400, 200);
    const QRect strip = across->geometry();
    QCOMPARE(strip.bottom(), content_->geometry().bottom());
    QCOMPARE(strip.left(), content_->geometry().left());
    QCOMPARE(strip.width(), content_->width());
    QCOMPARE(strip.height(), OverlayScrollBar::kWideWidth + 2 * OverlayScrollBar::kInset);
}

void TestOverlayScrollBar::suppressed_notThereUntilLetGo()
{
    // The folder tree's loading look (M28.5-15): no scroll bars meanwhile.
    bar_->SetRange(1000, 300);
    bar_->SetSuppressed(true);
    QVERIFY(!bar_->isVisible());
    bar_->SetValue(200);
    QVERIFY(!bar_->isVisible());
    bar_->SetSuppressed(false);
    QVERIFY(bar_->isVisible());
}

void TestOverlayScrollBar::wheel_overTheBarOfAList_scrollsTheList()
{
    // M30-06: the mouse on the bar (wide), the wheel turned: the list
    // scrolls, as with the mouse beside the bar.
    std::unique_ptr<List> list = ShowList();
    QVERIFY(list != nullptr);
    QTest::mouseMove(list->Window(), list->Middle());
    QTest::mouseMove(list->Window(), list->OnTheEdge());  // the content's: the bar takes the mouse
    QTest::mouseMove(list->Window(), list->OnTheEdge() + QPoint(0, 2));  // the bar's
    QVERIFY(list->bar->IsWide());
    QCOMPARE(list->view.verticalScrollBar()->value(), 0);
    QTest::wheelEvent(list->Window(), list->OnTheEdge() + QPoint(0, 2), QPoint(0, -120));
    QVERIFY(list->view.verticalScrollBar()->value() > 0);
}

void TestOverlayScrollBar::mouseMove_onceOnTheEdgeThenBackOnTheContent_letsGo()
{
    // M30-06: one move on the strip (the bar takes the mouse), the next back
    // on the content before the bar had one of its own: let go, not left
    // wide.
    bar_->SetRange(900, 300);
    MoveOverContent(QPointF(100, 100));
    MoveOverContent(QPointF(content_->width() - 3, 100));
    QVERIFY(bar_->IsWide());
    MoveOverContent(QPointF(100, 100));
    QVERIFY(!bar_->IsWide());
    QVERIFY(bar_->testAttribute(Qt::WA_TransparentForMouseEvents));
    QTRY_COMPARE_WITH_TIMEOUT(bar_->GetOpacity(), 0.0, 5000);
}

void TestOverlayScrollBar::mouseLeave_fromTheEdgeOutOfTheContent_letsGo()
{
    // M30-06: one move on the strip, then the mouse out of the window (the
    // content told it left, the bar never entered): let go.
    bar_->SetRange(900, 300);
    MoveOverContent(QPointF(content_->width() - 3, 100));
    QVERIFY(bar_->IsWide());
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(content_, &leave);
    QTRY_VERIFY(!bar_->IsWide());
    QVERIFY(bar_->testAttribute(Qt::WA_TransparentForMouseEvents));
}

void TestOverlayScrollBar::mouseMove_fromTheListOntoTheBar_staysWide()
{
    // The other way (M30-06): from the content onto the bar, which is told
    // the mouse entered it right after the content is told it left: the
    // bar's still.
    std::unique_ptr<List> list = ShowList();
    QVERIFY(list != nullptr);
    QTest::mouseMove(list->Window(), list->Middle());
    QTest::mouseMove(list->Window(), list->OnTheEdge());
    QTest::mouseMove(list->Window(), list->OnTheEdge() + QPoint(0, 2));
    QCoreApplication::processEvents();
    QVERIFY(list->bar->IsWide());
    QVERIFY(!list->bar->testAttribute(Qt::WA_TransparentForMouseEvents));
}

void TestOverlayScrollBar::drag_windowDeactivated_letsGo()
{
    // M30-06: dragged, then the window no longer the active one (Alt+Tab, a
    // dialog): the release may not come; let go.
    bar_->SetRange(900, 300);
    QTest::mousePress(bar_, Qt::LeftButton, Qt::NoModifier, bar_->GetKnobRect().center().toPoint());
    QVERIFY(bar_->IsWide());
    QEvent deactivated(QEvent::WindowDeactivate);
    QCoreApplication::sendEvent(bar_, &deactivated);
    QVERIFY(!bar_->IsWide());
    QVERIFY(bar_->testAttribute(Qt::WA_TransparentForMouseEvents));
}

void TestOverlayScrollBar::drag_releaseLostThenMovedWithoutTheButton_letsGoWithoutScrolling()
{
    // M30-06: dragged, the release gone elsewhere (a dialog came up and
    // went): a move without the button is not a drag.
    bar_->SetRange(900, 300);
    const QPoint grip = bar_->GetKnobRect().center().toPoint();
    QTest::mousePress(bar_, Qt::LeftButton, Qt::NoModifier, grip);
    QSignalSpy requested(bar_, &OverlayScrollBar::ValueRequested);
    const QPointF moved(grip.x(), grip.y() + 60);
    QMouseEvent move(QEvent::MouseMove, moved, bar_->mapToGlobal(moved), Qt::NoButton, Qt::NoButton,
                     Qt::NoModifier);
    QCoreApplication::sendEvent(bar_, &move);
    QCOMPARE(requested.count(), 0);
    QVERIFY(!bar_->IsWide());
}

void TestOverlayScrollBar::drag_barMovedMeanwhile_followsTheMouseOnly()
{
    // M30-06: dragged, and the bar moves with its content meanwhile (an
    // auto-hidden control bar floating out): the mouse not moved, no value
    // asked for but the one it was at; moved, as far as the mouse.
    bar_->SetRange(900, 300);
    bar_->SetValue(450);
    const QPoint grip = bar_->GetKnobRect().center().toPoint();
    const QPointF pressed_at = bar_->mapToGlobal(QPointF(grip));
    QTest::mousePress(bar_, Qt::LeftButton, Qt::NoModifier, grip);
    QSignalSpy requested(bar_, &OverlayScrollBar::ValueRequested);
    content_->move(content_->x(), content_->y() + 40);
    QTRY_COMPARE(bar_->geometry().top(), content_->geometry().top());
    const auto move_to = [this](QPointF global) {
        const QPointF local = bar_->mapFromGlobal(global);
        QMouseEvent move(QEvent::MouseMove, local, global, Qt::NoButton, Qt::LeftButton,
                         Qt::NoModifier);
        QCoreApplication::sendEvent(bar_, &move);
    };
    move_to(pressed_at);
    QCOMPARE(requested.count(), 1);
    QVERIFY(qAbs(requested.last().first().toDouble() - 450.0) < 1.0);
    const double travel = bar_->GetTrackRect().height() - bar_->GetKnobRect().height();
    move_to(pressed_at + QPointF(0, travel / 9));  // a ninth of the way: 100 more
    QVERIFY(qAbs(requested.last().first().toDouble() - 550.0) < 900.0 / travel + 1);
    QTest::mouseRelease(bar_, Qt::LeftButton);
}

void TestOverlayScrollBar::mouseMove_lastColumnOfAScreenAt200Percent_takenByTheBar()
{
    // M30-06: on a screen scaled 200%, the last column of pixels is at
    // width - 0.5 in the content: on the strip.
    bar_->SetRange(900, 300);
    MoveOverContent(QPointF(content_->width() - 0.5, 100));
    QVERIFY(bar_->IsWide());
}

void TestOverlayScrollBar::mouseMove_synthesizedFromATouch_notTaken()
{
    // M30-06: a tap on a touch screen moves the mouse there first (no
    // button), then presses: the content's, not the bar's (it jumped the
    // content, the bar unseen).
    bar_->SetRange(900, 300);
    const QPointingDevice* screen = TouchScreen();
    MoveOverContent(QPointF(content_->width() - 3, 100), Qt::MouseEventSynthesizedByQt, screen);
    QVERIFY(!bar_->IsWide());
    QVERIFY(bar_->testAttribute(Qt::WA_TransparentForMouseEvents));
    MoveOverContent(QPointF(content_->width() - 3, 100), Qt::MouseEventSynthesizedBySystem);
    QVERIFY(!bar_->IsWide());
    // Moved there by Qt for the mouse (the cursor set): the mouse's.
    MoveOverContent(QPointF(content_->width() - 3, 100), Qt::MouseEventSynthesizedByQt);
    QVERIFY(bar_->IsWide());
}

void TestOverlayScrollBar::tap_onTheEdgeOfAList_listNotJumped()
{
    // M30-06, as a touch screen does it: the list stays where it is.
    std::unique_ptr<List> list = ShowList();
    QVERIFY(list != nullptr);
    QPointingDevice* screen = TouchScreen();
    const QPoint at = list->OnTheEdge() + QPoint(0, 100);
    QTest::touchEvent(list->Window(), screen).press(0, at, list->Window());
    QTest::touchEvent(list->Window(), screen).release(0, at, list->Window());
    QCoreApplication::processEvents();
    QCOMPARE(list->view.verticalScrollBar()->value(), 0);
    QVERIFY(!list->bar->IsWide());
}

void TestOverlayScrollBar::quietChange_backWhereItWas_notShown()
{
    // M30-06: the folder tree's scrollTo() goes to the start of the column
    // and back: drawn there, but not shown for it.
    bar_->SetRange(900, 300);
    bar_->SetValue(300);
    QTRY_COMPARE_WITH_TIMEOUT(bar_->GetOpacity(), 0.0, 5000);
    bar_->BeginQuietChange();
    bar_->SetValue(0);
    QCOMPARE(bar_->GetValue(), 0.0);
    bar_->SetValue(300);
    bar_->EndQuietChange();
    QCOMPARE(bar_->GetOpacity(), 0.0);
}

void TestOverlayScrollBar::quietChange_movedAfterAll_shown()
{
    bar_->SetRange(900, 300);
    bar_->BeginQuietChange();
    bar_->SetValue(500);
    QCOMPARE(bar_->GetOpacity(), 0.0);  // not yet
    bar_->EndQuietChange();
    QCOMPARE(bar_->GetOpacity(), 1.0);
}

void TestOverlayScrollBar::isAnyInUse_whileDraggedOrUnderTheMouseInThatWindow()
{
    // M30-06: the auto-hidden control bars wait while it is used.
    bar_->SetRange(900, 300);
    QVERIFY(!OverlayScrollBar::IsAnyInUse(parent_.get()));
    MoveOverContent(QPointF(content_->width() - 3, 100));  // under the mouse
    QVERIFY(OverlayScrollBar::IsAnyInUse(parent_.get()));
    QWidget other;
    QVERIFY(!OverlayScrollBar::IsAnyInUse(&other));  // another window's
    MoveOverContent(QPointF(100, 100));
    QVERIFY(!OverlayScrollBar::IsAnyInUse(parent_.get()));
    const QPoint grip = bar_->GetKnobRect().center().toPoint();
    QTest::mousePress(bar_, Qt::LeftButton, Qt::NoModifier, grip);  // dragged
    QVERIFY(OverlayScrollBar::IsAnyInUse(parent_.get()));
    QTest::mouseRelease(bar_, Qt::LeftButton, Qt::NoModifier, grip);
    QVERIFY(!OverlayScrollBar::IsAnyInUse(parent_.get()));
}

void TestOverlayScrollBar::paint_darkThemeOverAWhitePage_itsEdgeStandsOut()
{
    // M30-06: the dark theme's light gray bar (the default theme here) over a
    // white page is seen by its dark edge: dark enough.
    QPalette white = content_->palette();
    white.setColor(QPalette::Window, Qt::white);
    content_->setPalette(white);
    content_->setAutoFillBackground(true);
    bar_->SetRange(900, 300);
    bar_->SetValue(300);  // drawn, thin
    QCOMPARE(bar_->GetOpacity(), 1.0);
    const QImage image = parent_->grab().toImage();
    const qreal ratio = image.devicePixelRatio();
    const int y = qRound(bar_->mapTo(parent_.get(), bar_->GetKnobRect().center()).y() * ratio);
    int darkest = 255;
    for (int x = qRound(bar_->x() * ratio); x < qRound((bar_->x() + bar_->width()) * ratio); ++x) {
        darkest = std::min(darkest, qGray(image.pixel(x, y)));
    }
    QVERIFY2(darkest <= 100, qPrintable(QString::number(darkest)));
}

void TestOverlayScrollBar::release_ofAPressNotSentOn_notSentToTheContent()
{
    // Dragged, the window deactivated (no longer dragged), then the release
    // comes: the content never had its press, nor does it get the release
    // (a list would take it for a click); nor a stray one.
    struct Releases : QObject {
        int count = 0;
        bool eventFilter(QObject* /*watched*/, QEvent* event) override
        {
            count += event->type() == QEvent::MouseButtonRelease;
            return false;
        }
    } releases;
    content_->installEventFilter(&releases);
    bar_->SetRange(900, 300);
    const QPoint grip = bar_->GetKnobRect().center().toPoint();
    QTest::mousePress(bar_, Qt::LeftButton, Qt::NoModifier, grip);
    QEvent deactivated(QEvent::WindowDeactivate);
    QCoreApplication::sendEvent(bar_, &deactivated);
    QTest::mouseRelease(bar_, Qt::LeftButton, Qt::NoModifier, grip);
    QTest::mouseRelease(bar_, Qt::RightButton, Qt::NoModifier, grip);
    QCOMPARE(releases.count, 0);
    // A press sent on: its release too.
    QTest::mousePress(bar_, Qt::RightButton, Qt::NoModifier, grip);
    QTest::mouseRelease(bar_, Qt::RightButton, Qt::NoModifier, grip);
    QCOMPARE(releases.count, 1);
    content_->removeEventFilter(&releases);
}

void TestOverlayScrollBar::mouseMove_overTheWidgetsOfAScrollAreasPage_takenByTheBar()
{
    // A scroll area whose page covers its viewport (the settings' pages, the
    // welcome screen): the moves go to the page's widgets, which do not
    // track the mouse; over the strip, the bar takes the mouse all the same
    // (code review).
    QScrollArea area;
    area.setWidgetResizable(true);
    auto* page = new QLabel(QStringLiteral("a page"));
    page->setMinimumHeight(2000);
    area.setWidget(page);
    area.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* bar = new OverlayScrollBar(Qt::Vertical, area.viewport(), &area);
    bar->Follow(area.verticalScrollBar());
    area.resize(300, 400);
    area.show();
    QVERIFY(QTest::qWaitForWindowExposed(&area));
    QVERIFY(bar->isVisible());
    const QPoint edge = area.viewport()->mapTo(&area, QPoint(area.viewport()->width() - 3, 200));
    QTest::mouseMove(area.windowHandle(), QPoint(100, 200));
    QTest::mouseMove(area.windowHandle(), edge);
    QVERIFY(bar->IsWide());
}

void TestOverlayScrollBar::mouseMove_overAnotherWidget_letsGo()
{
    // Under the mouse, then the mouse over something else (the window's
    // edge took the bar's move, say): let go, the control bars not held back
    // (code review).
    auto* other = new QWidget(parent_.get());
    other->setGeometry(230, 20, 50, 50);
    other->show();
    bar_->SetRange(900, 300);
    MoveOverContent(QPointF(content_->width() - 3, 100));
    QVERIFY(bar_->IsWide());
    QMouseEvent move(QEvent::MouseMove, QPointF(10, 10), other->mapToGlobal(QPointF(10, 10)),
                     Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(other, &move);
    QVERIFY(!bar_->IsWide());
    QVERIFY(!OverlayScrollBar::IsAnyInUse(parent_.get()));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestOverlayScrollBar)
#include "test_OverlayScrollBar.moc"
