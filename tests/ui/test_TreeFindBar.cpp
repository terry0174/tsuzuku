#include <QAction>
#include <QFont>
#include <QLabel>
#include <QLineEdit>
#include <QSignalSpy>
#include <QStyle>
#include <QStyleOptionFrame>
#include <QTest>
#include <QToolButton>

#include <algorithm>
#include <memory>

#include "ui/SidePanel.h"
#include "ui/TreeFindBar.h"

namespace tsuzuku {

namespace {

// The width the field's text has, as QLineEdit lays it out (Qt 6.12:
// initStyleOption(), paintEvent(): the style's contents, but the text
// margins and 2 at each side).
int TextRoom(const QLineEdit* field)
{
    QStyleOptionFrame option;
    option.initFrom(field);
    option.rect = field->contentsRect();
    option.lineWidth = field->style()->pixelMetric(QStyle::PM_DefaultFrameWidth, &option, field);
    option.midLineWidth = 0;
    option.state |= QStyle::State_Sunken;
    option.features = QStyleOptionFrame::None;
    const QRect contents =
        field->style()->subElementRect(QStyle::SE_LineEditContents, &option, field);
    const QMargins margins = field->textMargins();
    return contents.width() - margins.left() - margins.right() - 2 * 2;
}

constexpr const char* kButtonNames[] = {"treeFindPreviousButton", "treeFindNextButton",
                                        "treeFindCloseButton"};

}  // namespace

// The find bar of the folder tree (docs/milestones/M29.5-tree-jump-redo.md,
// 設計重點 2, 圖 2).
class TestTreeFindBar : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void construct_hiddenAFieldAndThreeButtonsWithoutTheKeys();
    void open_showsItWithTheTextSelected();
    void typing_textChangedTheArrowsEnabledWithAText();
    void nextKeys_nextRequested_notTheWindowsShortcuts();
    void previousKeys_previousRequested_notTheWindowsShortcuts();
    void escape_closeRequested_notTheWindowsShortcut();
    void buttons_requestWhatTheySay();
    void setNoMatch_fieldFramedArrowsDisabled();
    void close_hidesClearsAndUnframesWithoutTextChanged();
    void setIconSide_theButtonsIcons();
    void setCount_inTheFieldAtItsRightWhileItHasAText();
    void upDown_goThroughTheHistory_theTextTypedBackAfterTheNewest();
    void upDown_anEntryAsTheTextShown_passedBy();
    void textUsed_enterAPauseOrTheFieldLeft_typedOnTakesThePlace();
    void upDown_anEntryEditedThen_fromTheNewestAgain();
    void open_whileOpen_whatWasTypedStillUsed();
    void rows_wideEnough_oneRowTheCountInTheField();
    void rows_narrower_twoRowsTheCountAndButtonsUnder();
    void getOneRowWidth_sixCjkCharactersBesideTheLongestCountKept();
    void setCount_anyLength_rowsStayAsTheWidthSays();
    void heightForWidth_twoRowsTallerAllInside();
    void minimumSizeHint_twoRowsCountKeptALongerOneTold();
    void iconsOrFont_larger_oneRowFromWider();
    void inSidePanel_widthChanged_rowsAndHeightFollow();
    void partResized_placedAgainThePanelTold();
    void closedWhilePartsChanged_openedPlacedAgain();
    void layOut_placed_asksForNoMoreLayouts();

private:
    QLineEdit* Field() const { return bar_->GetField(); }
    QToolButton* Button(const char* name) const
    {
        return bar_->findChild<QToolButton*>(QLatin1String(name));
    }
    QLabel* CountInField() const
    {
        return Field()->findChild<QLabel*>(QStringLiteral("treeFindCount"));
    }
    QLabel* CountUnder() const
    {
        return bar_->findChild<QLabel*>(QStringLiteral("treeFindCountUnder"));
    }
    // As a panel's layout sizes it: as tall as its height for the width.
    void SizeBar(int width) const
    {
        const int height = bar_->heightForWidth(width);
        bar_->resize(width, height > 0 ? height : bar_->sizeHint().height());
    }
    // As seen: the three buttons right of the field on its row, inside the
    // bar.
    bool ButtonsBesideTheField() const
    {
        const QRect field = Field()->geometry();
        return std::all_of(std::begin(kButtonNames), std::end(kButtonNames), [&](const char* name) {
            const QRect button = Button(name)->geometry();
            return button.left() > field.right() && button.center().y() >= field.top() &&
                   button.center().y() <= field.bottom() && bar_->rect().contains(button);
        });
    }
    // Or under the field, inside the bar; the field as wide as the bar but
    // its sides.
    bool ButtonsUnderTheField() const
    {
        const QRect field = Field()->geometry();
        return field.right() >= Button("treeFindCloseButton")->geometry().right() &&
               std::all_of(std::begin(kButtonNames), std::end(kButtonNames), [&](const char* name) {
                   const QRect button = Button(name)->geometry();
                   return button.top() > field.bottom() && bar_->rect().contains(button);
               });
    }
    QAction* AddAction(const QList<QKeySequence>& keys, Qt::ShortcutContext context)
    {
        auto* action = new QAction(window_.get());
        action->setShortcuts(keys);
        action->setShortcutContext(context);
        window_->addAction(action);
        return action;
    }

    std::unique_ptr<QWidget> window_;
    TreeFindBar* bar_ = nullptr;
};

void TestTreeFindBar::init()
{
    window_ = std::make_unique<QWidget>();
    window_->resize(300, 200);
    bar_ = new TreeFindBar(window_.get());
    bar_->resize(300, bar_->sizeHint().height());
    window_->show();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
}

void TestTreeFindBar::cleanup()
{
    window_.reset();
}

void TestTreeFindBar::construct_hiddenAFieldAndThreeButtonsWithoutTheKeys()
{
    // Hidden until Ctrl+F; the keys stay in the field, as the search bar's.
    QVERIFY(!bar_->isVisible());
    QVERIFY(Field() != nullptr);
    QVERIFY(Field()->text().isEmpty());
    for (const char* name :
         {"treeFindPreviousButton", "treeFindNextButton", "treeFindCloseButton"}) {
        QToolButton* button = Button(name);
        QVERIFY2(button != nullptr, name);
        QVERIFY(!button->icon().isNull());
        QCOMPARE(button->focusPolicy(), Qt::NoFocus);
    }
    QCOMPARE(Button("treeFindPreviousButton")->toolTip(), QStringLiteral("Previous (Shift+Enter)"));
    QCOMPARE(Button("treeFindNextButton")->toolTip(), QStringLiteral("Next (Enter)"));
    QCOMPARE(Button("treeFindCloseButton")->toolTip(), QStringLiteral("Close (Esc)"));
    // Without a text, nothing to go to.
    QVERIFY(!Button("treeFindPreviousButton")->isEnabled());
    QVERIFY(!Button("treeFindNextButton")->isEnabled());
    QVERIFY(Button("treeFindCloseButton")->isEnabled());
}

void TestTreeFindBar::open_showsItWithTheTextSelected()
{
    Field()->setText(QStringLiteral("vol"));
    bar_->Open();
    QVERIFY(bar_->isVisible());
    QTRY_VERIFY(Field()->hasFocus());
    QCOMPARE(Field()->selectedText(), QStringLiteral("vol"));
}

void TestTreeFindBar::typing_textChangedTheArrowsEnabledWithAText()
{
    bar_->Open();
    QSignalSpy changed(bar_, &TreeFindBar::TextChanged);
    QTest::keyClicks(Field(), QStringLiteral("vo"));
    QCOMPARE(changed.count(), 2);
    QCOMPARE(changed.last().first().toString(), QStringLiteral("vo"));
    QCOMPARE(bar_->GetText(), QStringLiteral("vo"));
    QVERIFY(Button("treeFindPreviousButton")->isEnabled());
    QVERIFY(Button("treeFindNextButton")->isEnabled());
    // Spaces only: nothing to go to.
    Field()->setText(QStringLiteral("  "));
    QVERIFY(!Button("treeFindNextButton")->isEnabled());
}

void TestTreeFindBar::nextKeys_nextRequested_notTheWindowsShortcuts()
{
    // Enter and F3: the next one (設計重點 2.3; Down goes through the history
    // since M29.5-07); the window's shortcuts with them do nothing meanwhile
    // (the tree opens with Enter, the thumbnails move with Down).
    QAction* window_keys = AddAction(
        {QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_F3), QKeySequence(Qt::Key_Down)},
        Qt::WindowShortcut);
    QSignalSpy triggered(window_keys, &QAction::triggered);
    bar_->Open();
    QTRY_VERIFY(Field()->hasFocus());
    QSignalSpy next(bar_, &TreeFindBar::NextRequested);
    QSignalSpy previous(bar_, &TreeFindBar::PreviousRequested);
    QTest::keyClick(Field(), Qt::Key_Return);
    QTest::keyClick(Field(), Qt::Key_Enter, Qt::KeypadModifier);
    QTest::keyClick(Field(), Qt::Key_F3);
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(next.count(), 3);
    QCOMPARE(previous.count(), 0);
    QCOMPARE(triggered.count(), 0);
}

void TestTreeFindBar::previousKeys_previousRequested_notTheWindowsShortcuts()
{
    QAction* window_keys =
        AddAction({QKeySequence(Qt::SHIFT | Qt::Key_Return), QKeySequence(Qt::SHIFT | Qt::Key_F3),
                   QKeySequence(Qt::Key_Up)},
                  Qt::WindowShortcut);
    QSignalSpy triggered(window_keys, &QAction::triggered);
    bar_->Open();
    QTRY_VERIFY(Field()->hasFocus());
    QSignalSpy next(bar_, &TreeFindBar::NextRequested);
    QSignalSpy previous(bar_, &TreeFindBar::PreviousRequested);
    QTest::keyClick(Field(), Qt::Key_Return, Qt::ShiftModifier);
    QTest::keyClick(Field(), Qt::Key_F3, Qt::ShiftModifier);
    QTest::keyClick(Field(), Qt::Key_Up);  // the history since M29.5-07
    QCOMPARE(previous.count(), 2);
    QCOMPARE(next.count(), 0);
    QCOMPARE(triggered.count(), 0);
}

void TestTreeFindBar::escape_closeRequested_notTheWindowsShortcut()
{
    QAction* window_escape = AddAction({QKeySequence(Qt::Key_Escape)}, Qt::WindowShortcut);
    QSignalSpy triggered(window_escape, &QAction::triggered);
    bar_->Open();
    QTRY_VERIFY(Field()->hasFocus());
    QSignalSpy close_requested(bar_, &TreeFindBar::CloseRequested);
    QTest::keyClick(Field(), Qt::Key_Escape);
    QCOMPARE(close_requested.count(), 1);
    QCOMPARE(triggered.count(), 0);
}

void TestTreeFindBar::buttons_requestWhatTheySay()
{
    bar_->Open();
    QTest::keyClicks(Field(), QStringLiteral("vol"));
    QSignalSpy next(bar_, &TreeFindBar::NextRequested);
    QSignalSpy previous(bar_, &TreeFindBar::PreviousRequested);
    QSignalSpy close_requested(bar_, &TreeFindBar::CloseRequested);
    QTest::mouseClick(Button("treeFindNextButton"), Qt::LeftButton);
    QTest::mouseClick(Button("treeFindPreviousButton"), Qt::LeftButton);
    QTest::mouseClick(Button("treeFindCloseButton"), Qt::LeftButton);
    QCOMPARE(next.count(), 1);
    QCOMPARE(previous.count(), 1);
    QCOMPARE(close_requested.count(), 1);
    QVERIFY(Field()->hasFocus());  // the keys stayed in the field
}

void TestTreeFindBar::setNoMatch_fieldFramedArrowsDisabled()
{
    // 設計重點 2.5: no folder matches, the field framed in the error colour
    // (the style sheet's QLineEdit[noMatch="true"]), as VS Code's.
    bar_->Open();
    QTest::keyClicks(Field(), QStringLiteral("zzz"));
    QVERIFY(!bar_->IsNoMatch());
    QVERIFY(!Field()->property("noMatch").toBool());
    bar_->SetNoMatch(true);
    QVERIFY(bar_->IsNoMatch());
    QVERIFY(Field()->property("noMatch").toBool());
    QVERIFY(!Button("treeFindPreviousButton")->isEnabled());
    QVERIFY(!Button("treeFindNextButton")->isEnabled());
    bar_->SetNoMatch(false);
    QVERIFY(!Field()->property("noMatch").toBool());
    QVERIFY(Button("treeFindNextButton")->isEnabled());
}

void TestTreeFindBar::close_hidesClearsAndUnframesWithoutTextChanged()
{
    bar_->Open();
    QTest::keyClicks(Field(), QStringLiteral("zzz"));
    bar_->SetNoMatch(true);
    QSignalSpy changed(bar_, &TreeFindBar::TextChanged);
    bar_->Close();
    QVERIFY(!bar_->isVisible());
    QVERIFY(Field()->text().isEmpty());
    QVERIFY(!bar_->IsNoMatch());
    QVERIFY(!Field()->property("noMatch").toBool());
    QCOMPARE(changed.count(), 0);
}

void TestTreeFindBar::setIconSide_theButtonsIcons()
{
    bar_->SetIconSide(24);
    for (const char* name :
         {"treeFindPreviousButton", "treeFindNextButton", "treeFindCloseButton"}) {
        QCOMPARE(Button(name)->iconSize(), QSize(24, 24));
    }
}

void TestTreeFindBar::setCount_inTheFieldAtItsRightWhileItHasAText()
{
    // docs/milestones/M29.5-tree-jump-redo.md, M29.5-03: "2/8", "-/8" for
    // none of them selected, "0/0" for none; in the field at its right, the
    // text kept clear of it (on one row, M31.5: wide enough for it); not
    // while the field is empty, nor after Close().
    SizeBar(bar_->GetOneRowWidth());
    bar_->Open();
    QTest::keyClicks(Field(), QStringLiteral("ab"));
    QCOMPARE(bar_->GetCountText(), QString());  // not counted yet
    bar_->SetCount(2, 8);
    QCOMPARE(bar_->GetCountText(), QStringLiteral("2/8"));
    auto* count = Field()->findChild<QLabel*>(QStringLiteral("treeFindCount"));
    QVERIFY(count != nullptr);
    QVERIFY(count->isVisible());
    const QRect place = count->geometry();
    QVERIFY2(place.right() < Field()->width() && place.left() > Field()->width() / 2,
             qPrintable(QStringLiteral("%1-%2 of %3")
                            .arg(place.left())
                            .arg(place.right())
                            .arg(Field()->width())));
    QVERIFY(Field()->textMargins().right() > count->width());
    bar_->SetCount(0, 8);
    QCOMPARE(bar_->GetCountText(), QStringLiteral("-/8"));
    bar_->SetCount(0, 0);
    QCOMPARE(bar_->GetCountText(), QStringLiteral("0/0"));
    // Wider: at its right still.
    const int gap = Field()->width() - count->geometry().right();
    bar_->resize(bar_->width() + 60, bar_->height());
    QTRY_COMPARE(Field()->width() - count->geometry().right(), gap);
    Field()->clear();
    QCOMPARE(bar_->GetCountText(), QString());
    QCOMPARE(Field()->textMargins().right(), 0);
    QTest::keyClicks(Field(), QStringLiteral("a"));
    QCOMPARE(bar_->GetCountText(), QStringLiteral("0/0"));  // until counted again
    bar_->Close();
    QCOMPARE(bar_->GetCountText(), QString());
    bar_->Open();
    QTest::keyClicks(Field(), QStringLiteral("a"));
    QCOMPARE(bar_->GetCountText(), QString());
}

void TestTreeFindBar::upDown_goThroughTheHistory_theTextTypedBackAfterTheNewest()
{
    // docs/milestones/M29.5-tree-jump-redo.md, M29.5-07: as the thumbnails'
    // search bar (M29-07): Up the one before, Down the one after, past the
    // newest the text typed; each found as typed (TextChanged()).
    bar_->SetHistory({QStringLiteral("c"), QStringLiteral("b"), QStringLiteral("a")});
    bar_->Open();
    QTRY_VERIFY(Field()->hasFocus());
    QTest::keyClicks(Field(), QStringLiteral("x"));
    QSignalSpy changed(bar_, &TreeFindBar::TextChanged);
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("c"));
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("b"));
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(Field()->text(), QStringLiteral("c"));
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(Field()->text(), QStringLiteral("x"));
    QTest::keyClick(Field(), Qt::Key_Down);  // the text typed: nothing after it
    QCOMPARE(Field()->text(), QStringLiteral("x"));
    QCOMPARE(changed.count(), 4);
    for (int i = 0; i < 4; ++i) {
        QTest::keyClick(Field(), Qt::Key_Up);
    }
    QCOMPARE(Field()->text(), QStringLiteral("a"));  // the oldest
}

void TestTreeFindBar::upDown_anEntryAsTheTextShown_passedBy()
{
    // M29.5-07, as M29-19: the text typed is often the newest entry (kept as
    // typing paused): one Up goes to the one before it.
    bar_->SetHistory({QStringLiteral("vol"), QStringLiteral("bonus")});
    bar_->Open();
    QTRY_VERIFY(Field()->hasFocus());
    QTest::keyClicks(Field(), QStringLiteral("vol"));
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("bonus"));
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(Field()->text(), QStringLiteral("vol"));
}

void TestTreeFindBar::textUsed_enterAPauseOrTheFieldLeft_typedOnTakesThePlace()
{
    // M29.5-07, as the thumbnails' search (M29-06): kept as typing pauses
    // (the text typed on from it then takes its place), with Enter or F3
    // (and stays), and as the field is left. (QTest types ASCII only.)
    bar_->Open();
    QTRY_VERIFY(Field()->hasFocus());
    QSignalSpy used(bar_, &TreeFindBar::TextUsed);
    QTest::keyClicks(Field(), QStringLiteral("vo"));
    QTRY_COMPARE(used.count(), 1);
    QCOMPARE(used.at(0).at(0).toString(), QStringLiteral("vo"));
    QCOMPARE(used.at(0).at(1).toString(), QString());
    bar_->SetHistory({QStringLiteral("vo")});  // as the history tells it
    QTest::keyClicks(Field(), QStringLiteral("l"));
    QTRY_COMPARE(used.count(), 2);
    QCOMPARE(used.at(1).at(0).toString(), QStringLiteral("vol"));
    QCOMPARE(used.at(1).at(1).toString(), QStringLiteral("vo"));  // in its place
    bar_->SetHistory({QStringLiteral("vol")});
    QTest::keyClick(Field(), Qt::Key_Return);
    QCOMPARE(used.count(), 3);
    QCOMPARE(used.at(2).at(0).toString(), QStringLiteral("vol"));
    // Typed on after Enter: kept apart, not in its place.
    QTest::keyClicks(Field(), QStringLiteral("2"));
    QTRY_COMPARE(used.count(), 4);
    QCOMPARE(used.at(3).at(0).toString(), QStringLiteral("vol2"));
    QCOMPARE(used.at(3).at(1).toString(), QString());
    // The field left, typed again: kept at once.
    QTest::keyClicks(Field(), QStringLiteral("3"));
    window_->setFocus();
    QCOMPARE(used.count(), 5);
    QCOMPARE(used.at(4).at(0).toString(), QStringLiteral("vol23"));
}

void TestTreeFindBar::upDown_anEntryEditedThen_fromTheNewestAgain()
{
    // Code review (M29.5-07): typed on an entry shown, the history starts
    // from the newest again, as the thumbnails' (the edit was lost).
    bar_->SetHistory({QStringLiteral("x"), QStringLiteral("a"), QStringLiteral("b")});
    bar_->Open();
    QTRY_VERIFY(Field()->hasFocus());
    QTest::keyClick(Field(), Qt::Key_Up);
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("a"));
    QTest::keyClicks(Field(), QStringLiteral("z"));
    QTest::keyClick(Field(), Qt::Key_Down);  // the text typed: nothing after it
    QCOMPARE(Field()->text(), QStringLiteral("az"));
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("x"));
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(Field()->text(), QStringLiteral("az"));
}

void TestTreeFindBar::open_whileOpen_whatWasTypedStillUsed()
{
    // Code review (M29.5-07): Ctrl+F again while the bar is open selects its
    // text; what was typed is still used as typing pauses, in place of the
    // text it was typed on from, as the thumbnails' (a search begins only
    // when the bar was closed).
    bar_->Open();
    QTRY_VERIFY(Field()->hasFocus());
    QSignalSpy used(bar_, &TreeFindBar::TextUsed);
    QTest::keyClicks(Field(), QStringLiteral("vo"));
    QTRY_COMPARE(used.count(), 1);
    bar_->SetHistory({QStringLiteral("vo")});
    QTest::keyClick(Field(), Qt::Key_End);
    QTest::keyClicks(Field(), QStringLiteral("l"));
    bar_->Open();  // within the pause
    QTRY_COMPARE(used.count(), 2);
    QCOMPARE(used.at(1).at(0).toString(), QStringLiteral("vol"));
    QCOMPARE(used.at(1).at(1).toString(), QStringLiteral("vo"));
}

void TestTreeFindBar::rows_wideEnough_oneRowTheCountInTheField()
{
    // docs/milestones/M31.5-ui-platform-fixes.md (待確認問題 6 的 (4), the
    // owner): from GetOneRowWidth() on, one row as M29.5 made it: the
    // field, the count in it at its right, the buttons beside it.
    bar_->Open();
    const int one_row = bar_->GetOneRowWidth();
    QVERIFY(one_row > 0);
    SizeBar(one_row);
    QTest::keyClicks(Field(), QStringLiteral("ab"));
    bar_->SetCount(2, 8);
    QTRY_VERIFY(ButtonsBesideTheField());
    QVERIFY(bar_->IsOnOneRow());
    QVERIFY(CountInField()->isVisible());
    QCOMPARE(CountInField()->text(), QStringLiteral("2/8"));
    QVERIFY(CountUnder() != nullptr);
    QVERIFY(!CountUnder()->isVisible());
    SizeBar(one_row + 100);  // wider still
    QTRY_VERIFY(ButtonsBesideTheField());
    QVERIFY(CountInField()->isVisible());
}

void TestTreeFindBar::rows_narrower_twoRowsTheCountAndButtonsUnder()
{
    // Narrower: the field on a row of its own, as wide as the bar but its
    // sides; under it the count where the field's text begins, whole, and
    // the buttons at the right; the field's text not kept clear of a count.
    // Back on one row once wide enough again.
    bar_->Open();
    const int one_row = bar_->GetOneRowWidth();
    QVERIFY(one_row > 0);
    SizeBar(one_row - 1);
    QTest::keyClicks(Field(), QStringLiteral("ab"));
    bar_->SetCount(2, 8);
    QTRY_VERIFY(ButtonsUnderTheField());
    QVERIFY(!bar_->IsOnOneRow());
    QLabel* under = CountUnder();
    QVERIFY(under != nullptr);
    QVERIFY(under->isVisible());
    QCOMPARE(under->text(), QStringLiteral("2/8"));
    QCOMPARE(bar_->GetCountText(), QStringLiteral("2/8"));
    QVERIFY(!CountInField()->isVisible());
    QCOMPARE(Field()->textMargins().right(), 0);
    const QRect place = under->geometry();
    QVERIFY(place.top() > Field()->geometry().bottom());
    QVERIFY(place.left() > Field()->geometry().left());
    QVERIFY(under->width() >= under->sizeHint().width());
    QVERIFY(place.right() < Button("treeFindPreviousButton")->geometry().left());
    SizeBar(one_row);
    QTRY_VERIFY(ButtonsBesideTheField());
    QVERIFY(CountInField()->isVisible());
    QVERIFY(!under->isVisible());
    SizeBar(one_row - 1);
    QTRY_VERIFY(ButtonsUnderTheField());
    QVERIFY(under->isVisible());
    // Open again, not counted yet: no count.
    bar_->Close();
    bar_->Open();
    QTest::keyClicks(Field(), QStringLiteral("a"));
    QCOMPARE(bar_->GetCountText(), QString());
    QVERIFY(!under->isVisible());
}

void TestTreeFindBar::getOneRowWidth_sixCjkCharactersBesideTheLongestCountKept()
{
    // The owner chose six: at that width the field's text has room for six
    // CJK characters beside a count as long as "999/999", not more.
    QCOMPARE(TreeFindBar::kOneRowChars, 6);
    bar_->Open();
    SizeBar(bar_->GetOneRowWidth());
    QTest::keyClicks(Field(), QStringLiteral("ab"));
    bar_->SetCount(999, 999);
    QTRY_VERIFY(ButtonsBesideTheField());
    QCOMPARE(TextRoom(Field()),
             Field()->fontMetrics().horizontalAdvance(QString(6, QChar(0x4E00))));
}

void TestTreeFindBar::setCount_anyLength_rowsStayAsTheWidthSays()
{
    // By the width, not the count: typing does not move the parts; a count
    // longer than "999/999" stays in the field on one row.
    bar_->Open();
    const int one_row = bar_->GetOneRowWidth();
    QVERIFY(one_row > 0);
    SizeBar(one_row);
    QTest::keyClicks(Field(), QStringLiteral("ab"));
    bar_->SetCount(1, 1);
    QTRY_VERIFY(ButtonsBesideTheField());
    bar_->SetCount(1234, 56789);
    QCOMPARE(bar_->GetCountText(), QStringLiteral("1234/56789"));
    QVERIFY(bar_->IsOnOneRow());
    QVERIFY(ButtonsBesideTheField());
    QVERIFY(CountInField()->isVisible());
    QVERIFY(CountInField()->geometry().right() < Field()->width());
    bar_->SetCount(0, 0);
    QVERIFY(ButtonsBesideTheField());
    SizeBar(one_row - 1);
    QTRY_VERIFY(ButtonsUnderTheField());
    bar_->SetCount(1, 1);
    QVERIFY(!bar_->IsOnOneRow());
    QVERIFY(ButtonsUnderTheField());
}

void TestTreeFindBar::heightForWidth_twoRowsTallerAllInside()
{
    // A panel's layout makes it as tall as its height for the width: two
    // rows taller than one, the parts inside it with room under them.
    QVERIFY(bar_->hasHeightForWidth());
    const int one_row = bar_->GetOneRowWidth();
    QVERIFY(one_row > 0);
    const int low = bar_->heightForWidth(one_row);
    const int high = bar_->heightForWidth(one_row - 1);
    QVERIFY2(high > low, qPrintable(QStringLiteral("%1, %2").arg(high).arg(low)));
    QCOMPARE(bar_->heightForWidth(one_row + 200), low);
    QCOMPARE(bar_->sizeHint(), QSize(one_row, low));  // as it would like: on one row
    bar_->Open();
    for (const int width : {one_row - 1, one_row}) {
        SizeBar(width);
        QTRY_VERIFY(width < one_row ? ButtonsUnderTheField() : ButtonsBesideTheField());
        int bottom = Field()->geometry().bottom();
        for (const char* name : kButtonNames) {
            bottom = std::max(bottom, Button(name)->geometry().bottom());
        }
        QVERIFY2(bottom < bar_->height() - 1,
                 qPrintable(QStringLiteral("%1 of %2").arg(bottom).arg(bar_->height())));
    }
}

void TestTreeFindBar::minimumSizeHint_twoRowsCountKeptALongerOneTold()
{
    // As narrow as it goes, on two rows; with the count in mind (R3-U42): one
    // as long as "999/999" whole under the field, left of the buttons; a
    // longer one makes it wider, MinimumWidthChanged() telling the panel,
    // a shorter one narrower again.
    bar_->Open();
    const int narrowest = bar_->minimumSizeHint().width();
    QVERIFY2(narrowest < bar_->GetOneRowWidth(),
             qPrintable(QStringLiteral("%1, %2").arg(narrowest).arg(bar_->GetOneRowWidth())));
    QSignalSpy told(bar_, &TreeFindBar::MinimumWidthChanged);
    SizeBar(narrowest);
    QTest::keyClicks(Field(), QStringLiteral("ab"));
    bar_->SetCount(999, 999);
    QTRY_VERIFY(ButtonsUnderTheField());
    QCOMPARE(bar_->minimumSizeHint().width(), narrowest);
    QCOMPARE(told.count(), 0);
    QLabel* under = CountUnder();
    QVERIFY(under->width() >= under->sizeHint().width());
    QVERIFY(under->geometry().right() < Button("treeFindPreviousButton")->geometry().left());
    bar_->SetCount(12345, 67890);
    const int wider = bar_->minimumSizeHint().width();
    QVERIFY(wider > narrowest);
    QCOMPARE(told.count(), 1);
    SizeBar(wider);
    QTRY_VERIFY(ButtonsUnderTheField());
    QVERIFY(under->width() >= under->sizeHint().width());
    QVERIFY(under->geometry().right() < Button("treeFindPreviousButton")->geometry().left());
    bar_->SetCount(1, 2);
    QCOMPARE(bar_->minimumSizeHint().width(), narrowest);
    QCOMPARE(told.count(), 2);
}

void TestTreeFindBar::iconsOrFont_larger_oneRowFromWider()
{
    // By the buttons' icons and the font: larger, on one row from wider, the
    // parts placed again at once at the same width.
    bar_->Open();
    bar_->SetIconSide(16);
    const int before = bar_->GetOneRowWidth();
    SizeBar(before);
    QTRY_VERIFY(ButtonsBesideTheField());
    bar_->SetIconSide(48);
    QVERIFY(bar_->GetOneRowWidth() > before);
    QVERIFY(!bar_->IsOnOneRow());
    SizeBar(before);
    QTRY_VERIFY(ButtonsUnderTheField());
    bar_->SetIconSide(16);
    QVERIFY(bar_->IsOnOneRow());
    SizeBar(before);
    QTRY_VERIFY(ButtonsBesideTheField());
    QFont font = bar_->font();
    font.setPointSizeF(font.pointSizeF() * 2);
    bar_->setFont(font);
    QVERIFY(bar_->GetOneRowWidth() > before);
    QVERIFY(!bar_->IsOnOneRow());
    SizeBar(before);
    QTRY_VERIFY(ButtonsUnderTheField());
}

void TestTreeFindBar::inSidePanel_widthChanged_rowsAndHeightFollow()
{
    // In the left bar's panel, as MainWindow puts it: as tall as its rows for
    // the panel's width, the content right under it.
    SidePanel panel(QStringLiteral("Folders"));
    auto* content = new QWidget;
    panel.SetContent(content);
    auto* bar = new TreeFindBar;
    panel.SetFindBar(bar);
    bar->Open();
    panel.resize(600, 400);
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));
    QTRY_VERIFY(bar->width() > 0);
    const int edge = panel.width() - bar->width();
    const int one_row = bar->GetOneRowWidth();
    QVERIFY(one_row > 0);
    for (const int width : {one_row - 1, one_row, one_row + 50, one_row - 1}) {
        panel.resize(width + edge, 400);
        QTRY_COMPARE(bar->width(), width);
        QTRY_COMPARE(bar->height(), bar->heightForWidth(width));
        QCOMPARE(bar->IsOnOneRow(), width >= one_row);
        QVERIFY(content->geometry().top() > bar->geometry().bottom());
    }
}

void TestTreeFindBar::partResized_placedAgainThePanelTold()
{
    // Code review: a part's size changed apart from the bar (the style sheet
    // restyles the widgets in no order when the font size changes): placed
    // again and the panel told, as a layout would.
    SidePanel panel(QStringLiteral("Folders"));
    panel.SetContent(new QWidget);
    auto* bar = new TreeFindBar;
    panel.SetFindBar(bar);
    bar->Open();
    panel.resize(600, 400);
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));
    QLineEdit* field = bar->GetField();
    QTRY_COMPARE(field->height(), field->sizeHint().height());
    const int height = bar->height();
    QFont font = field->font();
    font.setPointSizeF(font.pointSizeF() * 2);
    field->setFont(font);  // the bar itself not told
    QTRY_COMPARE(field->height(), field->sizeHint().height());
    QTRY_COMPARE(bar->height(), bar->heightForWidth(bar->width()));
    QVERIFY(bar->height() > height);
}

void TestTreeFindBar::closedWhilePartsChanged_openedPlacedAgain()
{
    // Closed while its parts changed (no layout request reaches a hidden
    // bar): placed again when opened, though given the same size.
    bar_->Open();
    bar_->Close();
    QFont font = Field()->font();
    font.setPointSizeF(font.pointSizeF() * 2);
    Field()->setFont(font);
    bar_->Open();
    QTRY_COMPARE(Field()->height(), Field()->sizeHint().height());
}

void TestTreeFindBar::layOut_placed_asksForNoMoreLayouts()
{
    // Placing the parts asks for no layout again once they are placed (the
    // field's text margins set only when they change): no endless layout
    // requests, on one row with the count in the field nor on two.
    struct Counter : QObject {
        int requests = 0;
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if (event->type() == QEvent::LayoutRequest) {
                ++requests;
            }
            return QObject::eventFilter(watched, event);
        }
    } counter;
    const auto settle = [] {
        for (int i = 0; i < 10; ++i) {
            QCoreApplication::sendPostedEvents();
            QCoreApplication::processEvents();
        }
    };
    bar_->installEventFilter(&counter);
    bar_->Open();
    for (const int width : {bar_->GetOneRowWidth(), bar_->GetOneRowWidth() - 1}) {
        SizeBar(width);
        if (Field()->text().isEmpty()) {
            QTest::keyClicks(Field(), QStringLiteral("ab"));
            bar_->SetCount(2, 8);
        }
        QTRY_VERIFY(bar_->IsOnOneRow() ? ButtonsBesideTheField() : ButtonsUnderTheField());
        settle();
        counter.requests = 0;
        settle();
        QCOMPARE(counter.requests, 0);
    }
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestTreeFindBar)
#include "test_TreeFindBar.moc"
