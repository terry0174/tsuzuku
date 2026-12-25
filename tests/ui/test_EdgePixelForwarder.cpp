#include <QContextMenuEvent>
#include <QMouseEvent>
#include <QTest>
#include <QWheelEvent>
#include <QWidget>

#include <memory>

#include "ui/EdgePixelForwarder.h"

namespace tsuzuku {

namespace {

// Which events of the mouse a widget got, and where.
class Recorder : public QWidget {
public:
    using QWidget::QWidget;

    QList<QEvent::Type> types;
    QList<QPointF> places;

    // The types but the moves and the leaving (Qt moves the mouse to where a
    // button is pressed or let go first, and tells the widget it left as the
    // mouse comes to the last column), and where each was.
    QList<QEvent::Type> Buttons() const
    {
        QList<QEvent::Type> found;
        for (const QEvent::Type type : types) {
            if (type != QEvent::MouseMove && type != QEvent::Leave) {
                found.append(type);
            }
        }
        return found;
    }
    QPointF PlaceOf(QEvent::Type type) const { return places.at(types.indexOf(type)); }

protected:
    bool event(QEvent* event) override
    {
        switch (event->type()) {
            case QEvent::MouseButtonPress:
            case QEvent::MouseButtonRelease:
            case QEvent::MouseButtonDblClick:
            case QEvent::MouseMove:
            case QEvent::Wheel:
                types.append(event->type());
                places.append(static_cast<QSinglePointEvent*>(event)->position());
                event->accept();
                return true;
            case QEvent::ContextMenu:
                types.append(event->type());
                places.append(QPointF(static_cast<QContextMenuEvent*>(event)->pos()));
                event->accept();
                return true;
            case QEvent::Leave:
                types.append(event->type());
                places.append(QPointF());
                break;
            default:
                break;
        }
        return QWidget::event(event);
    }
};

}  // namespace

// The mouse on the last column (row) of pixels of a window, between whole
// pixels as on a screen scaled more than 100% (docs/milestones/
// M30-startup-history.md, M30-06).
class TestEdgePixelForwarder : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void qt_lastColumnBetweenPixels_theWindowGetsIt();
    void wheel_lastColumn_theWidgetThere();
    void wheel_lastRow_theWidgetThere();
    void click_lastColumn_pressAndReleaseThere();
    void press_lastColumnThenDraggedInside_followsThePress();
    void move_lastColumnThenOutOfTheWindow_theWidgetToldItLeft();
    void contextMenu_rightButtonOnTheLastColumn_theWidgets();
    void elsewhere_untouched();

private:
    // A window 200 × 100, a widget filling it; forwarded or not.
    void Show(bool forwarded);
    // The window system gives the window the mouse at pos (QtTest's own way,
    // here between pixels); presses far apart in time: no double clicks.
    void Mouse(QPointF pos, Qt::MouseButtons state, Qt::MouseButton button, QEvent::Type type);
    QWindow* Handle() const { return window_->windowHandle(); }

    std::unique_ptr<Recorder> window_;
    Recorder* child_ = nullptr;
    int timestamp_ = 0;
};

void TestEdgePixelForwarder::init()
{
    timestamp_ = 0;
}

void TestEdgePixelForwarder::cleanup()
{
    window_.reset();
}

void TestEdgePixelForwarder::Show(bool forwarded)
{
    window_ = std::make_unique<Recorder>();
    window_->resize(200, 100);
    child_ = new Recorder(window_.get());
    child_->setGeometry(0, 0, 200, 100);
    child_->setMouseTracking(true);
    window_->setMouseTracking(true);
    if (forwarded) {
        new EdgePixelForwarder(window_.get());
    }
    window_->show();
    QVERIFY(QTest::qWaitForWindowExposed(window_.get()));
}

void TestEdgePixelForwarder::Mouse(QPointF pos, Qt::MouseButtons state, Qt::MouseButton button,
                                   QEvent::Type type)
{
    timestamp_ += 10000;
    qt_handleMouseEvent(Handle(), pos, Handle()->mapToGlobal(pos), state, button, type,
                        Qt::NoModifier, timestamp_);
    QCoreApplication::processEvents();
}

void TestEdgePixelForwarder::qt_lastColumnBetweenPixels_theWindowGetsIt()
{
    // Why (the control): Qt 6.12 finds no child at width - 1 < x < width,
    // and the window itself gets the mouse.
    Show(false);
    QTest::wheelEvent(Handle(), QPointF(199.5, 50), QPoint(0, -120));
    QVERIFY(child_->types.isEmpty());
    QCOMPARE(window_->types, QList<QEvent::Type>{QEvent::Wheel});
}

void TestEdgePixelForwarder::wheel_lastColumn_theWidgetThere()
{
    Show(true);
    QTest::wheelEvent(Handle(), QPointF(199.5, 50), QPoint(0, -120));
    QCOMPARE(child_->types, QList<QEvent::Type>{QEvent::Wheel});
    QCOMPARE(child_->places.first(), QPointF(199, 50));  // the last whole pixel
    QVERIFY(window_->types.isEmpty());
}

void TestEdgePixelForwarder::wheel_lastRow_theWidgetThere()
{
    Show(true);
    QTest::wheelEvent(Handle(), QPointF(60, 99.4), QPoint(0, -120));
    QCOMPARE(child_->types, QList<QEvent::Type>{QEvent::Wheel});
    QCOMPARE(child_->places.first(), QPointF(60, 99));
}

void TestEdgePixelForwarder::click_lastColumn_pressAndReleaseThere()
{
    Show(true);
    Mouse(QPointF(199.67, 40), Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress);
    Mouse(QPointF(199.67, 40), Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease);
    QCOMPARE(child_->Buttons(),
             (QList<QEvent::Type>{QEvent::MouseButtonPress, QEvent::MouseButtonRelease}));
    QCOMPARE(child_->PlaceOf(QEvent::MouseButtonPress), QPointF(199, 40));
    QVERIFY(window_->types.isEmpty());
}

void TestEdgePixelForwarder::press_lastColumnThenDraggedInside_followsThePress()
{
    // The window has the mouse once pressed there (Qt's grab): its moves
    // and release, wherever they are, are the widget's.
    Show(true);
    Mouse(QPointF(199.5, 40), Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress);
    Mouse(QPointF(120, 45), Qt::LeftButton, Qt::NoButton, QEvent::MouseMove);
    Mouse(QPointF(100, 50), Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease);
    QCOMPARE(child_->Buttons(),
             (QList<QEvent::Type>{QEvent::MouseButtonPress, QEvent::MouseButtonRelease}));
    QVERIFY(child_->places.contains(QPointF(120, 45)));  // the move
    QCOMPARE(child_->PlaceOf(QEvent::MouseButtonRelease), QPointF(100, 50));
    QVERIFY(window_->types.isEmpty());
}

void TestEdgePixelForwarder::move_lastColumnThenOutOfTheWindow_theWidgetToldItLeft()
{
    Show(true);
    Mouse(QPointF(199.5, 40), Qt::NoButton, Qt::NoButton, QEvent::MouseMove);
    QVERIFY(child_->types.contains(QEvent::MouseMove));
    child_->types.clear();
    QEvent leave(QEvent::Leave);
    QCoreApplication::sendEvent(window_.get(), &leave);
    QCOMPARE(child_->types, QList<QEvent::Type>{QEvent::Leave});
}

void TestEdgePixelForwarder::contextMenu_rightButtonOnTheLastColumn_theWidgets()
{
    Show(true);
    Mouse(QPointF(199.5, 40), Qt::RightButton, Qt::RightButton, QEvent::MouseButtonPress);
    Mouse(QPointF(199.5, 40), Qt::NoButton, Qt::RightButton, QEvent::MouseButtonRelease);
    QCOMPARE(child_->types.count(QEvent::ContextMenu), 1);
    QVERIFY(!window_->types.contains(QEvent::ContextMenu));
}

void TestEdgePixelForwarder::elsewhere_untouched()
{
    // Not on the last column: as ever, the widget's once.
    Show(true);
    QTest::wheelEvent(Handle(), QPointF(100, 50), QPoint(0, -120));
    Mouse(QPointF(198.9, 40), Qt::LeftButton, Qt::LeftButton, QEvent::MouseButtonPress);
    Mouse(QPointF(198.9, 40), Qt::NoButton, Qt::LeftButton, QEvent::MouseButtonRelease);
    QCOMPARE(child_->Buttons(), (QList<QEvent::Type>{QEvent::Wheel, QEvent::MouseButtonPress,
                                                     QEvent::MouseButtonRelease}));
    QCOMPARE(child_->PlaceOf(QEvent::Wheel), QPointF(100, 50));
    QCOMPARE(child_->PlaceOf(QEvent::MouseButtonPress), QPointF(198.9, 40));
    QVERIFY(window_->types.isEmpty());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestEdgePixelForwarder)
#include "test_EdgePixelForwarder.moc"
