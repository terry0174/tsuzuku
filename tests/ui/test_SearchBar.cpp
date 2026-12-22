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
    void return_accepted_upAndDownNotTheWindowsShortcuts();
    void history_upAndDown_goThroughItBackToTheTextTyped();
    void history_typing_startsFromTheNewestAgain();
    void history_none_upAndDownDoNothing();
    void escape_closeRequested_notTheWindowsShortcut();
    void closeButton_closeRequested();
    void closeButton_largerFont_iconAsLargeAsTheToolBars();
    void close_hidesAndClearsWithoutTextChanged();
    void toggles_threeIconsBesideTheFieldWithoutTheKeys();
    void subfolders_toggled_optionsChangedAndThePromptSaysSo();
    void kinds_toggled_atMostOneOfTheTwo();
    void setOptions_showsThemWithoutOptionsChanged();
    void preferredWidth_hasRoomForTheToggles();

private:
    QLineEdit* Field() const { return bar_->GetField(); }
    QToolButton* CloseButton() const
    {
        return bar_->findChild<QToolButton*>(QStringLiteral("searchCloseButton"));
    }
    QToolButton* Button(const char* name) const
    {
        return bar_->findChild<QToolButton*>(QLatin1String(name));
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

void TestSearchBar::return_accepted_upAndDownNotTheWindowsShortcuts()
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
    // The history's (docs/milestones/M29-search-covers-sort.md, 設計重點
    // 2.6): Down no longer goes back to the items.
    QTest::keyClick(Field(), Qt::Key_Down);
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(accepted.count(), 2);
    QCOMPARE(triggered.count(), 0);
}

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.6: as VS Code's find.
void TestSearchBar::history_upAndDown_goThroughItBackToTheTextTyped()
{
    bar_->SetHistory({QStringLiteral("特典"), QStringLiteral("001"), QStringLiteral("vol")});
    bar_->Open();
    QTest::keyClicks(Field(), QStringLiteral("ex"));
    QSignalSpy changed(bar_, &SearchBar::TextChanged);
    QSignalSpy accepted(bar_, &SearchBar::Accepted);
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("特典"));
    QCOMPARE(changed.last().at(0).toString(), QStringLiteral("特典"));  // searched for
    QTest::keyClick(Field(), Qt::Key_Up);
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("vol"));
    QTest::keyClick(Field(), Qt::Key_Up);  // the oldest: stays
    QCOMPARE(Field()->text(), QStringLiteral("vol"));
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(Field()->text(), QStringLiteral("001"));
    QTest::keyClick(Field(), Qt::Key_Down);
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(Field()->text(), QStringLiteral("ex"));  // as typed
    QCOMPARE(changed.last().at(0).toString(), QStringLiteral("ex"));
    QTest::keyClick(Field(), Qt::Key_Down);  // the text typed: stays
    QCOMPARE(Field()->text(), QStringLiteral("ex"));
    QCOMPARE(accepted.count(), 0);
}

void TestSearchBar::history_typing_startsFromTheNewestAgain()
{
    bar_->SetHistory({QStringLiteral("特典"), QStringLiteral("001")});
    bar_->Open();
    QTest::keyClick(Field(), Qt::Key_Up);
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("001"));
    QTest::keyClicks(Field(), QStringLiteral("2"));
    QCOMPARE(Field()->text(), QStringLiteral("0012"));
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("特典"));
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(Field()->text(), QStringLiteral("0012"));
    // A new history: from the newest too.
    QTest::keyClick(Field(), Qt::Key_Up);
    bar_->SetHistory({QStringLiteral("0012"), QStringLiteral("特典")});
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("0012"));
}

void TestSearchBar::history_none_upAndDownDoNothing()
{
    bar_->Open();
    QTest::keyClicks(Field(), QStringLiteral("ex"));
    QSignalSpy changed(bar_, &SearchBar::TextChanged);
    QTest::keyClick(Field(), Qt::Key_Up);
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(Field()->text(), QStringLiteral("ex"));
    QCOMPARE(changed.count(), 0);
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

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.1, 圖 1: between the
// field and the close button, icons that are lit when on, as VS Code's find
// widget has them; the keys stay in the field.
void TestSearchBar::toggles_threeIconsBesideTheFieldWithoutTheKeys()
{
    const QList<QToolButton*> toggles{Button("searchSubfoldersButton"),
                                      Button("searchImagesButton"), Button("searchFoldersButton")};
    const QStringList tips{QStringLiteral("Include Subfolders"), QStringLiteral("Images Only"),
                           QStringLiteral("Folders and Archives Only")};
    bar_->Open();
    int left = Field()->geometry().right();
    for (int i = 0; i < toggles.size(); ++i) {
        QToolButton* toggle = toggles.at(i);
        QVERIFY(toggle != nullptr);
        QVERIFY(toggle->isCheckable());
        QVERIFY(!toggle->isChecked());
        QVERIFY(!toggle->icon().isNull());
        QCOMPARE(toggle->toolTip(), tips.at(i));
        QCOMPARE(toggle->focusPolicy(), Qt::NoFocus);
        QCOMPARE(toggle->iconSize(), CloseButton()->iconSize());
        QVERIFY(toggle->geometry().left() > left);  // in this order
        left = toggle->geometry().right();
    }
    QVERIFY(CloseButton()->geometry().left() > left);
}

void TestSearchBar::subfolders_toggled_optionsChangedAndThePromptSaysSo()
{
    QSignalSpy changed(bar_, &SearchBar::OptionsChanged);
    QTest::mouseClick(Button("searchSubfoldersButton"), Qt::LeftButton);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(bar_->GetOptions(), (SearchOptions{true, SearchKind::All}));
    QCOMPARE(Field()->placeholderText(), QStringLiteral("Search this folder and its subfolders"));
    QTest::mouseClick(Button("searchSubfoldersButton"), Qt::LeftButton);
    QCOMPARE(changed.count(), 2);
    QCOMPARE(bar_->GetOptions(), SearchOptions{});
    QCOMPARE(Field()->placeholderText(), QStringLiteral("Search this folder"));
}

void TestSearchBar::kinds_toggled_atMostOneOfTheTwo()
{
    // Neither: every kind. One lit turns the other off.
    QSignalSpy changed(bar_, &SearchBar::OptionsChanged);
    QTest::mouseClick(Button("searchImagesButton"), Qt::LeftButton);
    QCOMPARE(bar_->GetOptions().kind, SearchKind::Images);
    QTest::mouseClick(Button("searchFoldersButton"), Qt::LeftButton);
    QCOMPARE(bar_->GetOptions().kind, SearchKind::FoldersAndArchives);
    QVERIFY(!Button("searchImagesButton")->isChecked());
    QTest::mouseClick(Button("searchFoldersButton"), Qt::LeftButton);
    QCOMPARE(bar_->GetOptions().kind, SearchKind::All);
    QVERIFY(!Button("searchImagesButton")->isChecked());
    QCOMPARE(changed.count(), 3);
}

void TestSearchBar::setOptions_showsThemWithoutOptionsChanged()
{
    QSignalSpy changed(bar_, &SearchBar::OptionsChanged);
    bar_->SetOptions(SearchOptions{true, SearchKind::Images});
    QVERIFY(Button("searchSubfoldersButton")->isChecked());
    QVERIFY(Button("searchImagesButton")->isChecked());
    QVERIFY(!Button("searchFoldersButton")->isChecked());
    QCOMPARE(Field()->placeholderText(), QStringLiteral("Search this folder and its subfolders"));
    QCOMPARE(bar_->GetOptions(), (SearchOptions{true, SearchKind::Images}));
    QCOMPARE(changed.count(), 0);
}

void TestSearchBar::preferredWidth_hasRoomForTheToggles()
{
    // The field as wide as before (about 20 characters), the toggles beside it.
    bar_->Open();
    bar_->setFixedWidth(bar_->GetPreferredWidth());
    QTRY_VERIFY(Field()->width() >= QFontMetrics(Field()->font()).averageCharWidth() * 20);
    QVERIFY(CloseButton()->geometry().right() < bar_->width());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestSearchBar)
#include "test_SearchBar.moc"
