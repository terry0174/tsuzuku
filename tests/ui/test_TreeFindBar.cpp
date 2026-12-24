#include <QAction>
#include <QLabel>
#include <QLineEdit>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

#include <memory>

#include "ui/TreeFindBar.h"

namespace tsuzuku {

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

private:
    QLineEdit* Field() const { return bar_->GetField(); }
    QToolButton* Button(const char* name) const
    {
        return bar_->findChild<QToolButton*>(QLatin1String(name));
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
    // text kept clear of it; not while the field is empty, nor after Close().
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

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestTreeFindBar)
#include "test_TreeFindBar.moc"
