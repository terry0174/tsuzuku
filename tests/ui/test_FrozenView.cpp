#include <QImage>
#include <QPalette>
#include <QStackedWidget>
#include <QTest>
#include <QVBoxLayout>

#include "ui/FrozenView.h"

namespace tsuzuku {

namespace {

// A page of one colour.
QWidget* Page(const QColor& colour)
{
    auto* page = new QWidget;
    page->setAutoFillBackground(true);
    QPalette palette = page->palette();
    palette.setColor(QPalette::Window, colour);
    page->setPalette(palette);
    return page;
}

// The colour at point of widget as it is drawn.
QColor ColourAt(QWidget& widget, const QPoint& point)
{
    return widget.grab().toImage().pixelColor(point);
}

}  // namespace

class TestFrozenView : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void freeze_pageTurnedTo_theOldStaysOverIt();
    void thaw_frozen_theParentAsItIs();
    void freeze_timeout_thawsByItself();
    void freeze_again_keepsWhatIsShownForTheNewTimeout();
    void freeze_parentResized_coversItWhereTheStillEndsThePageShows();
    void freeze_mouse_goesThroughToThePageUnder();
    void freeze_parentNotShown_nothing();
    void freeze_parentMoved_theStillStaysWhereItWasInTheWindow();

private:
    // A red page and a blue one, the red shown, 200 × 100.
    QStackedWidget* stack_ = nullptr;
    FrozenView* frozen_ = nullptr;
};

void TestFrozenView::init()
{
    stack_ = new QStackedWidget;
    stack_->addWidget(Page(Qt::red));
    stack_->addWidget(Page(Qt::blue));
    frozen_ = new FrozenView(stack_);
    stack_->resize(200, 100);
    stack_->show();
    QVERIFY(QTest::qWaitForWindowExposed(stack_));
}

void TestFrozenView::cleanup()
{
    delete stack_;
    stack_ = nullptr;
    frozen_ = nullptr;
}

void TestFrozenView::freeze_pageTurnedTo_theOldStaysOverIt()
{
    QVERIFY(!frozen_->IsFrozen());
    QCOMPARE(ColourAt(*stack_, QPoint(100, 50)), QColor(Qt::red));
    frozen_->Freeze(60000);
    QVERIFY(frozen_->IsFrozen());
    // The stack raises the page it turns to; the still stays over it.
    stack_->setCurrentIndex(1);
    QCOMPARE(ColourAt(*stack_, QPoint(100, 50)), QColor(Qt::red));
    QCOMPARE(ColourAt(*stack_, QPoint(1, 1)), QColor(Qt::red));
    QCOMPARE(ColourAt(*stack_, QPoint(198, 98)), QColor(Qt::red));
}

void TestFrozenView::thaw_frozen_theParentAsItIs()
{
    frozen_->Freeze(60000);
    stack_->setCurrentIndex(1);
    frozen_->Thaw();
    QVERIFY(!frozen_->IsFrozen());
    QCOMPARE(ColourAt(*stack_, QPoint(100, 50)), QColor(Qt::blue));
}

void TestFrozenView::freeze_timeout_thawsByItself()
{
    frozen_->Freeze(50);
    stack_->setCurrentIndex(1);
    QVERIFY(frozen_->IsFrozen());
    QTRY_VERIFY(!frozen_->IsFrozen());
    QCOMPARE(ColourAt(*stack_, QPoint(100, 50)), QColor(Qt::blue));
}

void TestFrozenView::freeze_again_keepsWhatIsShownForTheNewTimeout()
{
    // Frozen again (the mode switched back before the page was shown): the
    // still stays, not the page under it, until the new timeout.
    frozen_->Freeze(60000);
    stack_->setCurrentIndex(1);
    frozen_->Freeze(1);
    QCOMPARE(ColourAt(*stack_, QPoint(100, 50)), QColor(Qt::red));
    QTRY_VERIFY(!frozen_->IsFrozen());
    QCOMPARE(ColourAt(*stack_, QPoint(100, 50)), QColor(Qt::blue));
}

void TestFrozenView::freeze_parentResized_coversItWhereTheStillEndsThePageShows()
{
    frozen_->Freeze(60000);
    stack_->setCurrentIndex(1);
    stack_->resize(300, 150);
    QCOMPARE(frozen_->geometry(), stack_->rect());
    QCOMPARE(ColourAt(*stack_, QPoint(100, 50)), QColor(Qt::red));
    QCOMPARE(ColourAt(*stack_, QPoint(250, 125)), QColor(Qt::blue));
}

void TestFrozenView::freeze_mouse_goesThroughToThePageUnder()
{
    frozen_->Freeze(60000);
    stack_->setCurrentIndex(1);
    QCOMPARE(stack_->childAt(100, 50), stack_->widget(1));
}

void TestFrozenView::freeze_parentNotShown_nothing()
{
    stack_->hide();
    frozen_->Freeze(60000);
    QVERIFY(!frozen_->IsFrozen());
}

void TestFrozenView::freeze_parentMoved_theStillStaysWhereItWasInTheWindow()
{
    // M16 code review: switched while the bars floated over the page, the
    // bars go and the views move up; the still was drawn from their new top,
    // the page jumping up. A bar of 20 above a stack of 200 × 100 goes.
    QWidget window;
    auto* layout = new QVBoxLayout(&window);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* bar = new QWidget;
    bar->setFixedHeight(20);
    layout->addWidget(bar);
    auto* stack = new QStackedWidget;
    stack->addWidget(Page(Qt::red));
    stack->addWidget(Page(Qt::blue));
    layout->addWidget(stack);
    auto* frozen = new FrozenView(stack);
    window.resize(200, 120);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QTRY_COMPARE(stack->geometry(), QRect(0, 20, 200, 100));
    frozen->Freeze(60000);
    stack->setCurrentIndex(1);
    bar->hide();
    QTRY_COMPARE(stack->geometry(), QRect(0, 0, 200, 120));
    // The still 20 down in the stack, where it was; above it, the page.
    QCOMPARE(ColourAt(*stack, QPoint(100, 10)), QColor(Qt::blue));
    QCOMPARE(ColourAt(*stack, QPoint(100, 30)), QColor(Qt::red));
    QCOMPARE(ColourAt(*stack, QPoint(100, 115)), QColor(Qt::red));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestFrozenView)
#include "test_FrozenView.moc"
