#include <QAction>
#include <QLineEdit>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

#include <memory>

#include "ui/Icons.h"
#include "ui/SearchBar.h"

namespace tsuzuku {

// The search bar of the thumbnail view (docs/milestones/M16.6-thumbnail-search.md,
// 搜尋列).
class TestSearchBar : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void construct_hiddenWithAPromptAndACloseButton();
    void open_showsItWithTheTextSelected();
    void typing_textChangedWithTheText();
    void returnOrDown_accepted_notTheWindowsShortcuts();
    void escape_closeRequested_notTheWindowsShortcut();
    void closeButton_closeRequested();
    void closeButton_largerFont_iconAsLargeAsTheToolBars();
    void close_hidesAndClearsWithoutTextChanged();

private:
    QLineEdit* Field() const { return bar_->GetField(); }
    QToolButton* CloseButton() const
    {
        return bar_->findChild<QToolButton*>(QStringLiteral("searchCloseButton"));
    }
    // An action of the window with keys, as the thumbnail view's.
    QAction* AddAction(const QList<QKeySequence>& keys, Qt::ShortcutContext context)
    {
        auto* action = new QAction(window_.get());
        action->setShortcuts(keys);
        action->setShortcutContext(context);
        window_->addAction(action);
        return action;
    }

    std::unique_ptr<QWidget> window_;
    SearchBar* bar_ = nullptr;
};

void TestSearchBar::init()
{
    window_ = std::make_unique<QWidget>();
    window_->resize(400, 300);
    bar_ = new SearchBar(window_.get());
    window_->show();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
}

void TestSearchBar::cleanup()
{
    window_.reset();
}

void TestSearchBar::construct_hiddenWithAPromptAndACloseButton()
{
    // docs/milestones/M16.6-thumbnail-search.md, 圖 1: hidden until Ctrl+F.
    QVERIFY(!bar_->isVisible());
    QCOMPARE(Field()->placeholderText(), QStringLiteral("Search this folder"));
    QVERIFY(Field()->text().isEmpty());
    QVERIFY(CloseButton() != nullptr);
    QVERIFY(!CloseButton()->icon().isNull());
    QCOMPARE(CloseButton()->toolTip(), QStringLiteral("Close (Esc)"));
    QCOMPARE(CloseButton()->focusPolicy(), Qt::NoFocus);  // the keys stay in the field
}

void TestSearchBar::open_showsItWithTheTextSelected()
{
    Field()->setText(QStringLiteral("vol"));
    bar_->Open();
    QVERIFY(bar_->isVisible());
    QTRY_VERIFY(Field()->hasFocus());
    QCOMPARE(Field()->selectedText(), QStringLiteral("vol"));  // typed over
}

void TestSearchBar::typing_textChangedWithTheText()
{
    bar_->Open();
    QSignalSpy changed(bar_, &SearchBar::TextChanged);
    QTest::keyClicks(Field(), QStringLiteral("vol"));
    QCOMPARE(changed.count(), 3);
    QCOMPARE(changed.last().at(0).toString(), QStringLiteral("vol"));
    QCOMPARE(bar_->GetText(), QStringLiteral("vol"));
    // As an input method commits a word.
    Field()->insert(QStringLiteral(" 巻"));
    QCOMPARE(changed.last().at(0).toString(), QStringLiteral("vol 巻"));
}

void TestSearchBar::returnOrDown_accepted_notTheWindowsShortcuts()
{
    // The thumbnail view opens with Return and moves with the arrows: not
    // while the field has the keys (docs/milestones/M16.6-thumbnail-search.md,
    // 搜尋列中的按鍵).
    QAction* view = AddAction(
        {QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Down), QKeySequence(Qt::Key_Up)},
        Qt::WidgetWithChildrenShortcut);
    QSignalSpy triggered(view, &QAction::triggered);
    bar_->Open();
    QTRY_VERIFY(Field()->hasFocus());
    QSignalSpy accepted(bar_, &SearchBar::Accepted);
    QTest::keyClick(Field(), Qt::Key_Return);
    QTest::keyClick(Field(), Qt::Key_Enter, Qt::KeypadModifier);
    QTest::keyClick(Field(), Qt::Key_Down);
    QTest::keyClick(Field(), Qt::Key_Up);  // nothing in one line
    QCOMPARE(accepted.count(), 3);
    QCOMPARE(triggered.count(), 0);
}

void TestSearchBar::escape_closeRequested_notTheWindowsShortcut()
{
    QAction* window_escape = AddAction({QKeySequence(Qt::Key_Escape)}, Qt::WindowShortcut);
    QSignalSpy triggered(window_escape, &QAction::triggered);
    bar_->Open();
    QTRY_VERIFY(Field()->hasFocus());
    QSignalSpy close_requested(bar_, &SearchBar::CloseRequested);
    QTest::keyClick(Field(), Qt::Key_Escape);
    QCOMPARE(close_requested.count(), 1);
    QCOMPARE(triggered.count(), 0);
}

void TestSearchBar::closeButton_closeRequested()
{
    bar_->Open();
    QSignalSpy close_requested(bar_, &SearchBar::CloseRequested);
    QTest::mouseClick(CloseButton(), Qt::LeftButton);
    QCOMPARE(close_requested.count(), 1);
}

void TestSearchBar::closeButton_largerFont_iconAsLargeAsTheToolBars()
{
    // At 32 points the × was the toolbar's 16 pixels (screenshots of M16.6).
    const int usual = ToolBarIconSide(bar_->font());
    QCOMPARE(CloseButton()->iconSize(), QSize(usual, usual));
    QFont large = bar_->font();
    large.setPixelSize(48);
    bar_->setFont(large);
    const int side = ToolBarIconSide(bar_->font());
    QVERIFY(side > 16);
    QCOMPARE(CloseButton()->iconSize(), QSize(side, side));
}

void TestSearchBar::close_hidesAndClearsWithoutTextChanged()
{
    // The search is dropped by whoever closes it.
    bar_->Open();
    QTest::keyClicks(Field(), QStringLiteral("vol"));
    QSignalSpy changed(bar_, &SearchBar::TextChanged);
    bar_->Close();
    QVERIFY(!bar_->isVisible());
    QVERIFY(Field()->text().isEmpty());
    QCOMPARE(changed.count(), 0);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestSearchBar)
#include "test_SearchBar.moc"
