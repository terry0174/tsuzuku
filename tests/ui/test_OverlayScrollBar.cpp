#include <QContextMenuEvent>
#include <QScrollBar>
#include <QSignalSpy>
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

private:
    // The content in a parent, the bar along its right edge.
    std::unique_ptr<QWidget> parent_;
    QWidget* content_ = nullptr;
    OverlayScrollBar* bar_ = nullptr;
};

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
    // Not the bar's: on to the widget under it (its parent here).
    bar_->SetRange(900, 300);
    QSignalSpy requested(bar_, &OverlayScrollBar::ValueRequested);
    QMouseEvent right(QEvent::MouseButtonPress, QPointF(5, 50), bar_->mapToGlobal(QPointF(5, 50)),
                      Qt::RightButton, Qt::RightButton, Qt::NoModifier);
    QCoreApplication::sendEvent(bar_, &right);
    QVERIFY(!right.isAccepted());
    QCOMPARE(requested.count(), 0);
    QWheelEvent wheel(QPointF(5, 50), bar_->mapToGlobal(QPointF(5, 50)), QPoint(), QPoint(0, -120),
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(bar_, &wheel);
    QVERIFY(!wheel.isAccepted());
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

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestOverlayScrollBar)
#include "test_OverlayScrollBar.moc"
