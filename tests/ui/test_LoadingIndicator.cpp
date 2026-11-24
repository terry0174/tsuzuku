#include <QColor>
#include <QImage>
#include <QTest>
#include <QWidget>

#include <cstdlib>
#include <memory>

#include "ui/Appearance.h"
#include "ui/LoadingIndicator.h"
#include "ui/Theme.h"

namespace tsuzuku {

class TestLoadingIndicator : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void setWaiting_shorterThanTheDelay_notShown();
    void setWaiting_longerThanTheDelay_shownUntilNothingIsWaitedFor();
    void setWaiting_animation_shownAtOnce();
    void setWaiting_sameWaitAgain_staysOneWait();
    void setWaiting_handedToAnotherInOnePass_staysOneWait();
    void setWaiting_contentMovesOrResizes_atItsBottomLeft();
    void setWaiting_contentCoveredAndRaised_drawnOverIt();
    void construct_clickOnIt_goesThrough();

private:
    LoadingIndicator* Indicator() const;

    std::unique_ptr<QWidget> window_;
    QWidget* content_ = nullptr;  // the anchor: the window but a bar below it
};

void TestLoadingIndicator::init()
{
    window_ = std::make_unique<QWidget>();
    window_->resize(600, 400);
    content_ = new QWidget(window_.get());
    content_->setGeometry(0, 0, 600, 360);
    new LoadingIndicator(content_);
    window_->show();
    QVERIFY(QTest::qWaitForWindowExposed(window_.get()));
}

void TestLoadingIndicator::cleanup()
{
    window_.reset();
}

LoadingIndicator* TestLoadingIndicator::Indicator() const
{
    return window_->findChild<LoadingIndicator*>(QStringLiteral("loadingIndicator"));
}

void TestLoadingIndicator::setWaiting_shorterThanTheDelay_notShown()
{
    // docs/milestones/M16.5-loading-and-reading-animation.md, 載入提示: a
    // quick one does not flash it.
    LoadingIndicator* indicator = Indicator();
    QVERIFY(indicator);
    indicator->SetWaiting(LoadingIndicator::Wait::Page, true);
    QVERIFY(indicator->IsWaiting());
    QVERIFY(!indicator->IsShown());
    QVERIFY(indicator->GetDelayTimer().isActive());
    QCOMPARE(indicator->GetDelayTimer().interval(), LoadingIndicator::kDelayMs);
    indicator->SetWaiting(LoadingIndicator::Wait::Page, false);
    QVERIFY(!indicator->IsWaiting());
    QTRY_VERIFY(!indicator->GetDelayTimer().isActive());  // nothing to show it later
    QVERIFY(!indicator->IsShown());
}

void TestLoadingIndicator::setWaiting_longerThanTheDelay_shownUntilNothingIsWaitedFor()
{
    // One indicator for all that is waited for: shown once something has
    // been waited for 0.2 s, until nothing is.
    LoadingIndicator* indicator = Indicator();
    QVERIFY(indicator);
    indicator->SetWaiting(LoadingIndicator::Wait::Navigation, true);
    QTRY_VERIFY(indicator->IsShown());
    QVERIFY(indicator->isVisible());
    indicator->SetWaiting(LoadingIndicator::Wait::FileOperation, true);
    indicator->SetWaiting(LoadingIndicator::Wait::Navigation, false);
    QVERIFY(indicator->IsShown());  // the file operation still goes on
    indicator->SetWaiting(LoadingIndicator::Wait::FileOperation, false);
    QTRY_VERIFY(!indicator->IsShown());  // once no other wait follows at once
    QVERIFY(!indicator->isVisible());
}

void TestLoadingIndicator::setWaiting_animation_shownAtOnce()
{
    // The animation says it waits once it has waited its own 0.2 s
    // (AnimationPlayer::kIndicatorDelayMs): not 0.2 s more.
    LoadingIndicator* indicator = Indicator();
    QVERIFY(indicator);
    indicator->SetWaiting(LoadingIndicator::Wait::Animation, true);
    QVERIFY(indicator->IsShown());
    indicator->SetWaiting(LoadingIndicator::Wait::Animation, false);
    QTRY_VERIFY(!indicator->IsShown());
}

void TestLoadingIndicator::setWaiting_sameWaitAgain_staysOneWait()
{
    // Said again while it goes on: still one wait, ended by one end; the
    // time counts from its start.
    LoadingIndicator* indicator = Indicator();
    QVERIFY(indicator);
    indicator->SetWaiting(LoadingIndicator::Wait::Page, true);
    // Some time gone first: a delay started again would have more left.
    QTRY_VERIFY(indicator->GetDelayTimer().remainingTime() < LoadingIndicator::kDelayMs - 50);
    const int remaining = indicator->GetDelayTimer().remainingTime();
    indicator->SetWaiting(LoadingIndicator::Wait::Page, true);
    QVERIFY(indicator->GetDelayTimer().remainingTime() <= remaining);
    QTRY_VERIFY(indicator->IsShown());
    indicator->SetWaiting(LoadingIndicator::Wait::Page, false);
    QTRY_VERIFY(!indicator->IsShown());
    QCOMPARE(window_->findChildren<LoadingIndicator*>().size(), 1);
}

void TestLoadingIndicator::setWaiting_handedToAnotherInOnePass_staysOneWait()
{
    // A folder listed, then its page loaded: one wait, the time counted from
    // the first, shown on (code review: it went, and came back 0.2 s later).
    LoadingIndicator* indicator = Indicator();
    QVERIFY(indicator);
    indicator->SetWaiting(LoadingIndicator::Wait::Navigation, true);
    QTRY_VERIFY(indicator->GetDelayTimer().remainingTime() < LoadingIndicator::kDelayMs - 50);
    const int remaining = indicator->GetDelayTimer().remainingTime();
    indicator->SetWaiting(LoadingIndicator::Wait::Navigation, false);
    indicator->SetWaiting(LoadingIndicator::Wait::Page, true);
    QVERIFY(indicator->GetDelayTimer().isActive());
    QVERIFY(indicator->GetDelayTimer().remainingTime() <= remaining);
    QTRY_VERIFY(indicator->IsShown());
    indicator->SetWaiting(LoadingIndicator::Wait::Page, false);
    indicator->SetWaiting(LoadingIndicator::Wait::FileOperation, true);
    QCoreApplication::processEvents();
    QVERIFY(indicator->IsShown());
    indicator->SetWaiting(LoadingIndicator::Wait::FileOperation, false);
    QTRY_VERIFY(!indicator->IsShown());
}

void TestLoadingIndicator::setWaiting_contentMovesOrResizes_atItsBottomLeft()
{
    // As the toasts are at the bottom right (M12, 圖 5): 12 pixels from the
    // edges of the content, also when it changes.
    LoadingIndicator* indicator = Indicator();
    QVERIFY(indicator);
    QCOMPARE(indicator->parentWidget(), window_.get());
    indicator->SetWaiting(LoadingIndicator::Wait::Animation, true);
    QCOMPARE(indicator->geometry().left(), 12);
    QCOMPARE(indicator->geometry().bottom(), 360 - 12 - 1);
    content_->setGeometry(20, 30, 400, 300);
    QCOMPARE(indicator->geometry().left(), 20 + 12);
    QCOMPARE(indicator->geometry().bottom(), 30 + 300 - 12 - 1);
}

void TestLoadingIndicator::setWaiting_contentCoveredAndRaised_drawnOverIt()
{
    // Over the content and what is over it: the view as it was before a
    // mode switch (FrozenView), drawn over the content.
    auto* cover = new QWidget(content_);
    cover->setAutoFillBackground(true);
    QPalette palette = cover->palette();
    palette.setColor(QPalette::Window, Qt::red);
    cover->setPalette(palette);
    cover->setGeometry(content_->rect());
    cover->show();
    content_->raise();  // above the indicator until it shows
    LoadingIndicator* indicator = Indicator();
    QVERIFY(indicator);
    indicator->SetWaiting(LoadingIndicator::Wait::Animation, true);
    const QImage image = window_->grab().toImage();
    // Inside the indicator, away from its arc: its background.
    const QPoint inside = indicator->geometry().topLeft() + QPoint(4, 4);
    const QColor colour = image.pixelColor(inside);
    const QColor expected = CurrentTheme().tooltip_background;
    QVERIFY2(std::abs(colour.red() - expected.red()) <= 8 &&
                 std::abs(colour.green() - expected.green()) <= 8 &&
                 std::abs(colour.blue() - expected.blue()) <= 8,
             qPrintable(colour.name()));
}

void TestLoadingIndicator::construct_clickOnIt_goesThrough()
{
    LoadingIndicator* indicator = Indicator();
    QVERIFY(indicator);
    QVERIFY(indicator->testAttribute(Qt::WA_TransparentForMouseEvents));
    QVERIFY(!indicator->IsShown());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestLoadingIndicator)
#include "test_LoadingIndicator.moc"
