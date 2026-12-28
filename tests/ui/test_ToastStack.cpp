#include <QApplication>
#include <QCursor>
#include <QFontMetrics>
#include <QImage>
#include <QPointer>
#include <QScopeGuard>
#include <QTest>
#include <QWheelEvent>
#include <QWidget>

#include <algorithm>
#include <memory>

#include "ui/Appearance.h"
#include "ui/Theme.h"
#include "ui/ToastStack.h"

namespace tsuzuku {

class TestToastStack : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void show_text_isAtTheBottomRightOfTheAnchor();
    void show_several_stackTheNewestAtTheBottom();
    void show_sameText_isNotShownTwiceAndStartsItsTimeOver();
    void show_moreThanTheMaximum_dropsTheOldest();
    void show_moreThanTheMaximum_keepsTheOnesThatStay();
    void show_sameTextAnotherLifetime_keepsTheLonger();
    void show_longText_wrapsWithinTheAnchor();
    void show_textsOfAnyLength_shareOneWidth();
    void show_roomOnTheLeftKept_toastsRightOfIt();
    void paint_shortText_leftEdgeThickerInTheBorderColour();
    void paint_eachFontSize_thickLeftEdgeAndTheTextClearOfIt();
    void show_timed_goesAwayAfterItsTime();
    void show_untilRemoved_staysUntilRemoved();
    void clearHints_dropsTheTimedOnes();
    void click_removesItAndTheOnesAboveMoveDown();
    void anchorResized_movesThem();
    void wheel_overAToast_goesToWhatIsUnderIt();

private:
    std::unique_ptr<QWidget> window_;
    QWidget* anchor_ = nullptr;  // the content: the window but a bar below it
};

void TestToastStack::init()
{
    window_ = std::make_unique<QWidget>();
    window_->resize(600, 400);
    anchor_ = new QWidget(window_.get());
    anchor_->setGeometry(0, 0, 600, 360);
    window_->show();
    QVERIFY(QTest::qWaitForWindowExposed(window_.get()));
}

void TestToastStack::cleanup()
{
    window_.reset();
}

void TestToastStack::show_text_isAtTheBottomRightOfTheAnchor()
{
    // docs/milestones/M9.5-keyboard.md, 提示: over the bottom-right corner of
    // the content, in its window, moving nothing.
    ToastStack stack(anchor_);
    stack.Show(QStringLiteral("This is the last folder"));
    QCOMPARE(stack.GetTexts(), QStringList{QStringLiteral("This is the last folder")});
    QCOMPARE(stack.GetToasts().size(), 1);
    QWidget* toast = stack.GetToasts().first();
    QCOMPARE(toast->parentWidget(), window_.get());
    QVERIFY(toast->isVisible());
    const QRect area = anchor_->geometry();
    QVERIFY(area.contains(toast->geometry()));
    QVERIFY(area.right() - toast->geometry().right() < 40);
    QVERIFY(area.bottom() - toast->geometry().bottom() < 40);
    QCOMPARE(anchor_->geometry(), QRect(0, 0, 600, 360));
}

void TestToastStack::show_several_stackTheNewestAtTheBottom()
{
    ToastStack stack(anchor_);
    stack.Show(QStringLiteral("First"));
    stack.Show(QStringLiteral("Second, a longer one"));
    QCOMPARE(stack.GetTexts(),
             (QStringList{QStringLiteral("First"), QStringLiteral("Second, a longer one")}));
    const QList<QWidget*> toasts = stack.GetToasts();
    QVERIFY(toasts[0]->geometry().bottom() < toasts[1]->geometry().top());  // above, apart
    QCOMPARE(toasts[0]->geometry().right(), toasts[1]->geometry().right());
}

void TestToastStack::show_sameText_isNotShownTwiceAndStartsItsTimeOver()
{
    // Pressed again and again: one hint, in its place, shown as long as from
    // the last time.
    ToastStack stack(anchor_);
    stack.SetTimedMs(10000);
    stack.Show(QStringLiteral("This is the last folder"));
    stack.Show(QStringLiteral("Copied"));
    QTRY_VERIFY(stack.GetRemainingMs(QStringLiteral("This is the last folder")) < 9800);
    stack.Show(QStringLiteral("This is the last folder"));
    QCOMPARE(stack.GetTexts(),
             (QStringList{QStringLiteral("This is the last folder"), QStringLiteral("Copied")}));
    QVERIFY(stack.GetRemainingMs(QStringLiteral("This is the last folder")) > 9800);
}

void TestToastStack::show_moreThanTheMaximum_dropsTheOldest()
{
    ToastStack stack(anchor_);
    QStringList texts;
    for (int i = 1; i <= ToastStack::kMaxCount + 1; ++i) {
        stack.Show(QString::number(i));
        texts << QString::number(i);
    }
    texts.removeFirst();
    QCOMPARE(stack.GetTexts(), texts);
    QCOMPARE(stack.GetToasts().size(), ToastStack::kMaxCount);
}

void TestToastStack::show_moreThanTheMaximum_keepsTheOnesThatStay()
{
    // A notice waiting to be read, or "Loading…", is not pushed out by hints:
    // the oldest timed one goes.
    ToastStack stack(anchor_);
    stack.Show(QStringLiteral("The settings file could not be read"),
               ToastStack::Lifetime::UntilClicked);
    stack.Show(QStringLiteral("Loading…"), ToastStack::Lifetime::UntilRemoved);
    QStringList texts{QStringLiteral("The settings file could not be read"),
                      QStringLiteral("Loading…")};
    for (int i = 1; i <= ToastStack::kMaxCount; ++i) {
        stack.Show(QString::number(i));
        texts << QString::number(i);
    }
    texts.removeAll(QStringLiteral("1"));
    texts.removeAll(QStringLiteral("2"));
    QCOMPARE(stack.GetTexts(), texts);
}

void TestToastStack::show_sameTextAnotherLifetime_keepsTheLonger()
{
    ToastStack stack(anchor_);
    stack.SetTimedMs(100);
    stack.Show(QStringLiteral("Loading…"), ToastStack::Lifetime::UntilRemoved);
    stack.Show(QStringLiteral("Loading…"));
    QCOMPARE(stack.GetRemainingMs(QStringLiteral("Loading…")), -1);  // not timed
    stack.ClearHints();
    QCOMPARE(stack.GetTexts(), QStringList{QStringLiteral("Loading…")});
    stack.Show(QStringLiteral("Copied"));
    stack.Show(QStringLiteral("Copied"), ToastStack::Lifetime::UntilClicked);
    stack.ClearHints();
    QCOMPARE(stack.GetTexts(), (QStringList{QStringLiteral("Loading…"), QStringLiteral("Copied")}));
}

void TestToastStack::show_longText_wrapsWithinTheAnchor()
{
    // A long name, with spaces or without: in lines, not wider than the
    // content.
    anchor_->setGeometry(0, 0, 300, 360);
    ToastStack stack(anchor_);
    stack.Show(QStringLiteral("Copied \"%1\"").arg(QString(150, u'a')));
    stack.Show(QStringLiteral("已複製「%1」").arg(QString(60, u'長')));
    for (QWidget* toast : stack.GetToasts()) {
        QVERIFY(anchor_->geometry().contains(toast->geometry()));
        QVERIFY(toast->height() > 2 * QFontMetrics(toast->font()).height());
    }
}

void TestToastStack::show_textsOfAnyLength_shareOneWidth()
{
    // The owner's choice (M9.5-03): one width for all, the text from the
    // left, as high as its lines.
    ToastStack stack(anchor_);
    stack.Show(QStringLiteral("Vol 2"));
    stack.Show(
        QStringLiteral("The settings file could not be read, so the defaults are used. "
                       "The old file was renamed to settings.json.bad-20261120-101010."));
    const QList<QWidget*> toasts = stack.GetToasts();
    QCOMPARE(toasts[0]->width(), toasts[1]->width());
    QCOMPARE(toasts[0]->geometry().left(), toasts[1]->geometry().left());
    QVERIFY(toasts[0]->height() < toasts[1]->height());
    QVERIFY(anchor_->geometry().contains(toasts[1]->geometry()));
}

void TestToastStack::show_roomOnTheLeftKept_toastsRightOfIt()
{
    // The loading indicator's corner (docs/milestones/
    // M16.5-loading-and-reading-animation.md): in narrow content, the toasts
    // stay right of it instead of covering it (code review).
    anchor_->setGeometry(0, 0, 300, 360);
    ToastStack stack(anchor_);
    stack.SetLeftRoom(52);
    stack.Show(QStringLiteral("Copied \"%1\"").arg(QString(150, u'a')));
    QWidget* toast = stack.GetToasts().first();
    QVERIFY2(toast->geometry().left() >= 12 + 52, qPrintable(QString::number(toast->x())));
    QVERIFY(anchor_->geometry().contains(toast->geometry()));
}

void TestToastStack::paint_shortText_leftEdgeThickerInTheBorderColour()
{
    // M16 (the owner): in the one width, a short text leaves the right of a
    // hint empty. Its left edge, thicker, says the text reads from there; in
    // the colour of the other edges (M16-03: the theme's accent before), which
    // are as before.
    ToastStack stack(anchor_);
    stack.Show(QStringLiteral("Vol 2"));
    QWidget* toast = stack.GetToasts().first();
    const QImage image = toast->grab().toImage();
    const int middle = image.height() / 2;
    const auto near = [](QColor colour, QColor expected) {
        return std::abs(colour.red() - expected.red()) <= 8 &&
               std::abs(colour.green() - expected.green()) <= 8 &&
               std::abs(colour.blue() - expected.blue()) <= 8;
    };
    const ThemeColors& colours = CurrentTheme();
    for (const int x : {1, 2, 3}) {
        QVERIFY2(near(image.pixelColor(x, middle), colours.tooltip_border),
                 qPrintable(QString::number(x)));
    }
    QVERIFY(near(image.pixelColor(image.width() - 1, middle), colours.tooltip_border));
    for (const int x : {image.width() - 3, image.width() - 4}) {  // thin there
        QVERIFY(near(image.pixelColor(x, middle), colours.tooltip_background));
    }
}

void TestToastStack::paint_eachFontSize_thickLeftEdgeAndTheTextClearOfIt()
{
    // M16-04 (the owner): the left edge about twice as thick as at first: at
    // least 8 pixels, two fifths of a line with a larger font. The text keeps
    // its distance from it, also when it is that thick.
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    const int system = qRound(QApplication::font().pointSizeF());
    const auto near = [](QColor colour, QColor expected) {
        return std::abs(colour.red() - expected.red()) <= 8 &&
               std::abs(colour.green() - expected.green()) <= 8 &&
               std::abs(colour.blue() - expected.blue()) <= 8;
    };
    const ThemeColors& colours = CurrentTheme();
    for (const int size : {0, system * 3}) {
        ApplyFontSize(size);
        ToastStack stack(anchor_);
        stack.Show(QStringLiteral("Vol 2"));
        QWidget* toast = stack.GetToasts().first();
        const QImage image = toast->grab().toImage();
        const int edge = std::max(8, QFontMetrics(toast->font()).height() * 2 / 5);
        const int middle = image.height() / 2;
        const QString where = QStringLiteral("size %1, edge %2").arg(size).arg(edge);
        QVERIFY2(near(image.pixelColor(edge - 1, middle), colours.tooltip_border),
                 qPrintable(where));
        QVERIFY2(near(image.pixelColor(edge, middle), colours.tooltip_background),
                 qPrintable(where));
        // Where the text starts: the first column after the edge with a pixel
        // far from the background, between the top and bottom edges.
        int text_left = -1;
        for (int x = edge; x < image.width() && text_left < 0; ++x) {
            for (int y = 2; y < image.height() - 2; ++y) {
                const int lightness = image.pixelColor(x, y).lightness();
                if (std::abs(lightness - colours.tooltip_background.lightness()) > 60) {
                    text_left = x;
                    break;
                }
            }
        }
        QVERIFY2(text_left >= edge + 8,
                 qPrintable(QStringLiteral("%1: the text from %2").arg(where).arg(text_left)));
    }
}

void TestToastStack::show_timed_goesAwayAfterItsTime()
{
    ToastStack stack(anchor_);
    stack.SetTimedMs(100);
    stack.Show(QStringLiteral("Copied"));
    const QPointer<QWidget> toast = stack.GetToasts().first();
    QTRY_VERIFY(stack.GetTexts().isEmpty());  // faded out
    QTRY_VERIFY(toast.isNull());
}

void TestToastStack::show_untilRemoved_staysUntilRemoved()
{
    // "Loading…": until the page is shown.
    ToastStack stack(anchor_);
    stack.SetTimedMs(100);
    stack.Show(QStringLiteral("Loading…"), ToastStack::Lifetime::UntilRemoved);
    stack.Show(QStringLiteral("Vol 2"));
    QTRY_COMPARE(stack.GetTexts(), QStringList{QStringLiteral("Loading…")});
    QCOMPARE(stack.GetRemainingMs(QStringLiteral("Loading…")), -1);
    stack.Remove(QStringLiteral("Loading…"));
    QVERIFY(stack.GetTexts().isEmpty());
}

void TestToastStack::clearHints_dropsTheTimedOnes()
{
    // Another location: the hints of the one left go. A notice to read stays,
    // and so does "Loading…": its page removes it when shown.
    ToastStack stack(anchor_);
    stack.Show(QStringLiteral("The settings file could not be read"),
               ToastStack::Lifetime::UntilClicked);
    stack.Show(QStringLiteral("This is the last folder"));
    stack.Show(QStringLiteral("Loading…"), ToastStack::Lifetime::UntilRemoved);
    stack.ClearHints();
    QCOMPARE(stack.GetTexts(), (QStringList{QStringLiteral("The settings file could not be read"),
                                            QStringLiteral("Loading…")}));
}

void TestToastStack::click_removesItAndTheOnesAboveMoveDown()
{
    // They take the mouse: a click removes one at once (the owner's choice).
    ToastStack stack(anchor_);
    stack.Show(QStringLiteral("The settings file could not be read"),
               ToastStack::Lifetime::UntilClicked);
    stack.Show(QStringLiteral("Copied"));
    const QList<QWidget*> toasts = stack.GetToasts();
    QCOMPARE(toasts[1]->cursor().shape(), Qt::PointingHandCursor);
    const int bottom = toasts[1]->geometry().bottom();
    QTest::mouseClick(toasts[1], Qt::LeftButton);
    QCOMPARE(stack.GetTexts(), QStringList{QStringLiteral("The settings file could not be read")});
    QCOMPARE(toasts[0]->geometry().bottom(), bottom);
    QTest::mouseClick(toasts[0], Qt::LeftButton);
    QVERIFY(stack.GetTexts().isEmpty());
}

void TestToastStack::anchorResized_movesThem()
{
    // The window, or the bars around the content, change its size.
    ToastStack stack(anchor_);
    stack.Show(QStringLiteral("Copied"));
    QWidget* toast = stack.GetToasts().first();
    const int right = anchor_->geometry().right() - toast->geometry().right();
    const int bottom = anchor_->geometry().bottom() - toast->geometry().bottom();
    anchor_->setGeometry(0, 0, 400, 300);
    QCOMPARE(anchor_->geometry().right() - toast->geometry().right(), right);
    QCOMPARE(anchor_->geometry().bottom() - toast->geometry().bottom(), bottom);
}

void TestToastStack::wheel_overAToast_goesToWhatIsUnderIt()
{
    // R2-U109 (M31.5): the wheel over a hint went nowhere: Qt hands it on to
    // the parents, and the page under the hint is not one. The page did not
    // scroll for the seconds the hint was under the mouse.
    struct Page : QWidget {
        using QWidget::QWidget;
        int wheels = 0;

    protected:
        void wheelEvent(QWheelEvent* event) override
        {
            ++wheels;
            event->accept();
        }
    };
    auto* page = new Page(anchor_);
    page->setGeometry(anchor_->rect());
    page->show();
    ToastStack stack(anchor_);
    stack.Show(QStringLiteral("Hint"));
    QWidget* toast = stack.GetToasts().first();
    const QPointF at = QRectF(toast->rect()).center();
    QWheelEvent wheel(at, toast->mapToGlobal(at), QPoint(), QPoint(0, -120), Qt::NoButton,
                      Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(toast, &wheel);
    QCOMPARE(page->wheels, 1);
    QVERIFY(wheel.isAccepted());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestToastStack)
#include "test_ToastStack.moc"
