#include <QAction>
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
    // Enter, F3 and Down: the next one (設計重點 2.3); the window's
    // shortcuts with them do nothing meanwhile (the tree opens with Enter,
    // the thumbnails move with Down).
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
    QCOMPARE(next.count(), 4);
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
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(previous.count(), 3);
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

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestTreeFindBar)
#include "test_TreeFindBar.moc"
