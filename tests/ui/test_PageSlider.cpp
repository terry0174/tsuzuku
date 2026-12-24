#include <QApplication>
#include <QHBoxLayout>
#include <QSignalSpy>
#include <QTest>
#include <QWheelEvent>

#include <memory>

#include "ui/PageSlider.h"

namespace tsuzuku {

// The page slider while the keys operate it (跳頁, Ctrl+G): the wheel and the
// mouse (docs/milestones/M29.5-tree-jump-redo.md, M29.5-01).
class TestPageSlider : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void wheel_whileTheKeysOperateIt_aStepOfTheWheelMovesAPosition();
    void wheel_touchpadDownOrUp_whileTheKeysOperateIt_movesNothing();
    void wheel_tiltedSideways_whileTheKeysOperateIt_aStepMovesAPositionRightOn();
    void wheel_touchpadSideways_whileTheKeysOperateIt_aPositionForEachThousand();
    void wheel_withCtrl_whileTheKeysOperateIt_movesNothing();
    void stopSwipe_theRestOfTheSwipe_movesNothingUntilAPause();
    void keyPressed_whileTheKeysOperateIt_theSwipeMovesNoMore();
    void mouseDragged_whileTheKeysOperateIt_letGoTheKeysOperateItThere();
    void escape_whileTheKeysOperateItAndItIsDragged_cancelsBoth();
    void enter_whileTheKeysOperateItAndItIsDragged_acceptsOnceTheDragEnded();
    void wheel_notWhileTheKeysOperateIt_aStepTurnsAPageATouchpadNone();

private:
    // A wheel event at time: angle as QWheelEvent::angleDelta() (y towards
    // the user negative, x to the right negative).
    void Wheel(QPoint angle, quint64 time, Qt::KeyboardModifiers modifiers = {});
    // A touchpad's swipe: count events of angle, 10 ms apart, from time. The
    // time after it.
    quint64 Swipe(QPoint angle, int count, quint64 time);
    // The slider's x of position, the middle of the handle there.
    QPoint PointOf(int position) const;

    std::unique_ptr<QWidget> window_;
    PageSlider* slider_ = nullptr;
};

void TestPageSlider::init()
{
    window_ = std::make_unique<QWidget>();
    auto* layout = new QHBoxLayout(window_.get());
    slider_ = new PageSlider(window_.get());
    layout->addWidget(slider_);
    slider_->setRange(1, 20);
    slider_->setValue(5);
    window_->resize(420, 60);
    window_->show();
    window_->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
    QVERIFY(slider_->StartKeyboard());
}

void TestPageSlider::cleanup()
{
    window_.reset();
    slider_ = nullptr;
}

void TestPageSlider::Wheel(QPoint angle, quint64 time, Qt::KeyboardModifiers modifiers)
{
    const QPointF position(10, 10);
    QWheelEvent event(position, slider_->mapToGlobal(position), QPoint(), angle, Qt::NoButton,
                      modifiers, Qt::NoScrollPhase, false);
    event.setTimestamp(time);
    QApplication::sendEvent(slider_, &event);
}

quint64 TestPageSlider::Swipe(QPoint angle, int count, quint64 time)
{
    for (int i = 0; i < count; ++i) {
        Wheel(angle, time);
        time += 10;
    }
    return time;
}

QPoint TestPageSlider::PointOf(int position) const
{
    const int span = slider_->maximum() - slider_->minimum();
    // The handle's middle goes from half its width to the width less that:
    // near enough at a twentieth of the width a position, from either end.
    const int margin = slider_->height() / 2;
    const int x = margin + (slider_->width() - 2 * margin) * (position - slider_->minimum()) / span;
    return {x, slider_->height() / 2};
}

void TestPageSlider::wheel_whileTheKeysOperateIt_aStepOfTheWheelMovesAPosition()
{
    // As → and ←: a position for each step, towards the user (down) on; the
    // value (the page shown) does not change meanwhile.
    QSignalSpy moved(slider_, &PageSlider::KeyboardMoved);
    QSignalSpy turned(slider_, &PageSlider::PagesTurned);
    Wheel(QPoint(0, -120), 1000);
    QCOMPARE(slider_->sliderPosition(), 6);
    Wheel(QPoint(0, -240), 1500);  // two steps at once
    QCOMPARE(slider_->sliderPosition(), 8);
    Wheel(QPoint(0, 120), 2000);
    QCOMPARE(slider_->sliderPosition(), 7);
    QCOMPARE(moved.count(), 3);
    QCOMPARE(moved.last().first().toInt(), 7);
    QCOMPARE(slider_->value(), 5);
    QCOMPARE(turned.count(), 0);  // not the pages
    QVERIFY(slider_->IsKeyboardActive());
}

void TestPageSlider::wheel_touchpadDownOrUp_whileTheKeysOperateIt_movesNothing()
{
    // Small steps, a touchpad's (M23, M26-02): down and up nothing.
    QSignalSpy moved(slider_, &PageSlider::KeyboardMoved);
    const quint64 time = Swipe(QPoint(0, -30), 20, 1000);  // down 600
    Swipe(QPoint(0, 40), 20, time + 300);                  // up 800
    QCOMPARE(moved.count(), 0);
    QCOMPARE(slider_->sliderPosition(), 5);
    // The wheel after them, a swipe of its own: as ever.
    Wheel(QPoint(0, -120), time + 1000);
    QCOMPARE(slider_->sliderPosition(), 6);
}

void TestPageSlider::wheel_tiltedSideways_whileTheKeysOperateIt_aStepMovesAPositionRightOn()
{
    // The wheel tilted (whole steps across): a position each, to the right
    // (negative) on, as the slider and the thumbnails go.
    Wheel(QPoint(-120, 0), 1000);
    QCOMPARE(slider_->sliderPosition(), 6);
    Wheel(QPoint(-120, 0), 1200);
    QCOMPARE(slider_->sliderPosition(), 7);
    Wheel(QPoint(120, 0), 1400);
    QCOMPARE(slider_->sliderPosition(), 6);
}

void TestPageSlider::wheel_touchpadSideways_whileTheKeysOperateIt_aPositionForEachThousand()
{
    // A touchpad across: by its amount, a position for each
    // kTouchpadDeltasPerPosition, to the right (negative) on.
    QCOMPARE(PageSlider::kTouchpadDeltasPerPosition, 1000);
    quint64 time = Swipe(QPoint(-40, 0), 24, 1000);  // 960
    QCOMPARE(slider_->sliderPosition(), 5);
    time = Swipe(QPoint(-40, 0), 2, time);  // 1040
    QCOMPARE(slider_->sliderPosition(), 6);
    time = Swipe(QPoint(-40, 0), 25, time);  // 2040
    QCOMPARE(slider_->sliderPosition(), 7);
    // To the left, another swipe: back.
    Swipe(QPoint(50, 0), 20, time + 300);  // 1000
    QCOMPARE(slider_->sliderPosition(), 6);
}

void TestPageSlider::wheel_withCtrl_whileTheKeysOperateIt_movesNothing()
{
    // A pinch of a touchpad, Ctrl with the wheel: nothing.
    QSignalSpy moved(slider_, &PageSlider::KeyboardMoved);
    Wheel(QPoint(0, -120), 1000, Qt::ControlModifier);
    Wheel(QPoint(-120, 0), 1500, Qt::ControlModifier);
    QCOMPARE(moved.count(), 0);
    QCOMPARE(slider_->sliderPosition(), 5);
}

void TestPageSlider::stopSwipe_theRestOfTheSwipe_movesNothingUntilAPause()
{
    // A press meanwhile: what is left of the swipe (its inertia) moves no
    // more; after a pause, a swipe moves again.
    quint64 time = Swipe(QPoint(-50, 0), 20, 1000);  // 1000
    QCOMPARE(slider_->sliderPosition(), 6);
    slider_->StopSwipe();
    time = Swipe(QPoint(-50, 0), 40, time);  // 2000 more, the same swipe
    QCOMPARE(slider_->sliderPosition(), 6);
    Swipe(QPoint(-50, 0), 20, time + 150);  // a new one
    QCOMPARE(slider_->sliderPosition(), 7);
}

void TestPageSlider::keyPressed_whileTheKeysOperateIt_theSwipeMovesNoMore()
{
    quint64 time = Swipe(QPoint(-50, 0), 10, 1000);  // 500
    QTest::keyClick(slider_, Qt::Key_Right);
    QCOMPARE(slider_->sliderPosition(), 6);
    time = Swipe(QPoint(-50, 0), 20, time);  // 1000 more, the same swipe
    QCOMPARE(slider_->sliderPosition(), 6);
    Swipe(QPoint(-50, 0), 20, time + 150);
    QCOMPARE(slider_->sliderPosition(), 7);
}

void TestPageSlider::mouseDragged_whileTheKeysOperateIt_letGoTheKeysOperateItThere()
{
    // The mouse drags the handle as the keys move it: let go, the keys
    // operate it still, at the position let go; the page is not gone to
    // until Enter.
    QSignalSpy moved(slider_, &PageSlider::KeyboardMoved);
    QSignalSpy released(slider_, &QAbstractSlider::sliderReleased);
    QSignalSpy accepted(slider_, &PageSlider::KeyboardAccepted);
    QSignalSpy canceled(slider_, &PageSlider::KeyboardCanceled);
    QTest::mousePress(slider_, Qt::LeftButton, {}, PointOf(5));
    QVERIFY(slider_->isSliderDown());
    QVERIFY(slider_->IsKeyboardActive());
    QTest::mouseMove(slider_, PointOf(16));
    QTest::mouseRelease(slider_, Qt::LeftButton, {}, PointOf(16));
    QVERIFY(!slider_->isSliderDown());
    QVERIFY(slider_->IsKeyboardActive());
    QVERIFY(slider_->hasFocus());
    QCOMPARE(released.count(), 0);
    QCOMPARE(accepted.count(), 0);
    QCOMPARE(canceled.count(), 0);
    const int position = slider_->sliderPosition();
    QVERIFY2(position >= 14 && position <= 18, qPrintable(QString::number(position)));
    QVERIFY(!moved.isEmpty());
    QCOMPARE(moved.last().first().toInt(), position);
    QCOMPARE(slider_->value(), 5);
    // The keys from there.
    QTest::keyClick(slider_, Qt::Key_Right);
    QCOMPARE(slider_->sliderPosition(), position + 1);
    QTest::keyClick(slider_, Qt::Key_Return);
    QCOMPARE(accepted.count(), 1);
    QCOMPARE(accepted.first().first().toInt(), position + 1);
}

void TestPageSlider::escape_whileTheKeysOperateItAndItIsDragged_cancelsBoth()
{
    QSignalSpy canceled(slider_, &PageSlider::KeyboardCanceled);
    QSignalSpy drag_canceled(slider_, &PageSlider::DragCanceled);
    QSignalSpy released(slider_, &QAbstractSlider::sliderReleased);
    QTest::mousePress(slider_, Qt::LeftButton, {}, PointOf(5));
    QTest::mouseMove(slider_, PointOf(12));
    QTest::keyClick(slider_, Qt::Key_Escape);
    QVERIFY(!slider_->IsKeyboardActive());
    QVERIFY(!slider_->isSliderDown());
    QCOMPARE(canceled.count(), 1);
    QCOMPARE(drag_canceled.count(), 0);  // once, as the keys'
    QCOMPARE(slider_->sliderPosition(), 5);
    // The rest of the drag is not followed, nor its release.
    QTest::mouseMove(slider_, PointOf(18));
    QTest::mouseRelease(slider_, Qt::LeftButton, {}, PointOf(18));
    QCOMPARE(slider_->sliderPosition(), 5);
    QCOMPARE(slider_->value(), 5);
    QCOMPARE(released.count(), 0);
}

void TestPageSlider::enter_whileTheKeysOperateItAndItIsDragged_acceptsOnceTheDragEnded()
{
    // Code review (M29.5-01): Enter while the mouse drags it goes where the
    // handle is, once; the rest of the drag and its release go nowhere (the
    // release went to a second page).
    QSignalSpy accepted(slider_, &PageSlider::KeyboardAccepted);
    QSignalSpy released(slider_, &QAbstractSlider::sliderReleased);
    QTest::mousePress(slider_, Qt::LeftButton, {}, PointOf(5));
    QTest::mouseMove(slider_, PointOf(12));
    const int position = slider_->sliderPosition();
    QTest::keyClick(slider_, Qt::Key_Return);
    QCOMPARE(accepted.count(), 1);
    QCOMPARE(accepted.first().first().toInt(), position);
    QVERIFY(!slider_->IsKeyboardActive());
    QVERIFY(!slider_->isSliderDown());
    QTest::mouseMove(slider_, PointOf(18));
    QTest::mouseRelease(slider_, Qt::LeftButton, {}, PointOf(18));
    QCOMPARE(accepted.count(), 1);
    QCOMPARE(released.count(), 0);
}

void TestPageSlider::wheel_notWhileTheKeysOperateIt_aStepTurnsAPageATouchpadNone()
{
    // The wheel over it turns the pages, a page a step (M7-05); a touchpad's
    // swipe none (docs/milestones/M29.5-tree-jump-redo.md, M29.5-05); across
    // nothing.
    slider_->CancelKeyboard();
    QSignalSpy turned(slider_, &PageSlider::PagesTurned);
    Wheel(QPoint(0, -120), 1000);
    QCOMPARE(turned.count(), 1);
    QCOMPARE(turned.last().first().toInt(), 1);
    Wheel(QPoint(0, 240), 1500);
    QCOMPARE(turned.count(), 2);
    QCOMPARE(turned.last().first().toInt(), -2);
    const quint64 time = Swipe(QPoint(0, -30), 20, 2000);
    Swipe(QPoint(-40, 0), 30, time + 300);
    QCOMPARE(turned.count(), 2);
    Wheel(QPoint(-120, 0), time + 1000);
    QCOMPARE(turned.count(), 2);
    QCOMPARE(slider_->value(), 5);  // turned by the owner, not the slider
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestPageSlider)
#include "test_PageSlider.moc"
