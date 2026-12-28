#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QFocusEvent>
#include <QLabel>
#include <QLineEdit>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>
#include <QWheelEvent>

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
    void historyStepped_upAndDown_toldOnlyWhenStepped();
    void history_entryAsTheTextShown_skipped();
    void history_closedAndOpenedAgain_startsFromTheNewest();
    void escape_closeRequested_notTheWindowsShortcut();
    void closeButton_closeRequested();
    void closeButton_largerFont_iconAsLargeAsTheToolBars();
    void close_hidesAndClearsWithoutTextChanged();
    void conditionsButton_besideTheField_showsAndHidesTheConditions();
    void conditions_inOrderUnderTheFieldWithoutTheKeys();
    void subfolders_checked_optionsChangedAndThePromptSaysSo();
    void kind_chosen_optionsChanged();
    void kind_wheel_choosesNothing();
    void exclude_checked_optionsChanged_notForTheImagesOnly();
    void setOptions_showsThemWithoutOptionsChanged();
    void conditionsButton_hiddenAndChanged_litSayingWhich();
    void setConditionsShown_withoutConditionsShownChanged();
    void preferredWidth_hasRoomForTheButtons();
    void fitWidth_conditionsOnOneLineOrOneUnderAnother();
    void focusLeft_toAnotherWidget_toldNotForAPopup();

private:
    QLineEdit* Field() const { return bar_->GetField(); }
    QToolButton* CloseButton() const
    {
        return bar_->findChild<QToolButton*>(QStringLiteral("searchCloseButton"));
    }
    QToolButton* ConditionsButton() const
    {
        return bar_->findChild<QToolButton*>(QStringLiteral("searchConditionsButton"));
    }
    QWidget* Conditions() const
    {
        return bar_->findChild<QWidget*>(QStringLiteral("searchConditions"));
    }
    QComboBox* Kind() const
    {
        return bar_->findChild<QComboBox*>(QStringLiteral("searchKindCombo"));
    }
    QCheckBox* Check(const char* name) const
    {
        return bar_->findChild<QCheckBox*>(QLatin1String(name));
    }
    QCheckBox* Subfolders() const { return Check("searchSubfoldersCheck"); }
    QCheckBox* Exclude() const { return Check("searchExcludeCheck"); }
    // The geometry of a condition in the bar.
    QRect InBar(const QWidget* widget) const
    {
        return QRect(widget->mapTo(bar_, QPoint(0, 0)), widget->size());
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

void TestSearchBar::history_closedAndOpenedAgain_startsFromTheNewest()
{
    // Closed and opened again (an item opened from the results): ↑ went on
    // from the entry shown last, past the newest; with one entry, did nothing
    // (R2-B12). From the newest again, as the folder tree's find bar.
    bar_->SetHistory({QStringLiteral("特典"), QStringLiteral("001")});
    bar_->Open();
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("特典"));
    bar_->Close();
    bar_->Open();
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("特典"));
    bar_->SetHistory({QStringLiteral("001")});
    bar_->Close();
    bar_->Open();
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("001"));
    bar_->Close();
    bar_->Open();
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("001"));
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

void TestSearchBar::historyStepped_upAndDown_toldOnlyWhenStepped()
{
    // Code review: the panel keeps a text typed as typing pauses; not one of
    // the history shown with Up or Down.
    bar_->SetHistory({QStringLiteral("特典")});
    bar_->Open();
    QTest::keyClicks(Field(), QStringLiteral("ex"));
    QSignalSpy stepped(bar_, &SearchBar::HistoryStepped);
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(stepped.count(), 1);
    QTest::keyClick(Field(), Qt::Key_Up);  // the oldest: stays
    QCOMPARE(stepped.count(), 1);
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(Field()->text(), QStringLiteral("ex"));
    QCOMPARE(stepped.count(), 2);
    QTest::keyClick(Field(), Qt::Key_Down);  // the text typed: stays
    QTest::keyClicks(Field(), QStringLiteral("t"));
    QCOMPARE(stepped.count(), 2);
}

void TestSearchBar::history_entryAsTheTextShown_skipped()
{
    // M29-19, as VS Code's find: an entry the field shows already (the text
    // typed, kept as typing paused) is passed by, Up showing the one before
    // it at once.
    bar_->SetHistory({QStringLiteral("ab"), QStringLiteral("cd"), QStringLiteral("ef")});
    bar_->Open();
    QTest::keyClicks(Field(), QStringLiteral("ab"));
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("cd"));
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("ef"));
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(Field()->text(), QStringLiteral("cd"));
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(Field()->text(), QStringLiteral("ab"));
    QTest::keyClick(Field(), Qt::Key_Down);  // the text typed, the same: stays
    QCOMPARE(Field()->text(), QStringLiteral("ab"));
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("cd"));
    // The spaces around it not compared: kept without them.
    bar_->SetHistory({QStringLiteral("gh"), QStringLiteral("ab")});
    Field()->clear();
    QTest::keyClicks(Field(), QStringLiteral("gh "));
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(Field()->text(), QStringLiteral("ab"));
    QTest::keyClick(Field(), Qt::Key_Down);
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(Field()->text(), QStringLiteral("gh"));  // the newest; the text typed is the same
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

// docs/milestones/M29-search-covers-sort.md, M29-01: between the field and
// the close button, the conditions button (⋯), which shows the conditions
// under them; the keys stay in the field.
void TestSearchBar::conditionsButton_besideTheField_showsAndHidesTheConditions()
{
    bar_->Open();
    QToolButton* button = ConditionsButton();
    QVERIFY(button != nullptr);
    QVERIFY(!button->icon().isNull());
    QCOMPARE(button->toolTip(), QStringLiteral("Search Conditions"));
    QCOMPARE(button->focusPolicy(), Qt::NoFocus);
    QCOMPARE(button->iconSize(), CloseButton()->iconSize());
    QVERIFY(button->geometry().left() > Field()->geometry().right());
    QVERIFY(CloseButton()->geometry().left() > button->geometry().right());
    QVERIFY(!Conditions()->isVisible());  // hidden at first
    QVERIFY(!bar_->IsConditionsShown());
    QSignalSpy shown(bar_, &SearchBar::ConditionsShownChanged);
    QTest::mouseClick(button, Qt::LeftButton);
    QVERIFY(Conditions()->isVisible());
    QVERIFY(bar_->IsConditionsShown());
    QVERIFY(!button->isChecked());  // shown: nothing hidden to light it for
    QCOMPARE(shown.count(), 1);
    QCOMPARE(shown.last().first().toBool(), true);
    QVERIFY(Field()->hasFocus());
    QTest::mouseClick(button, Qt::LeftButton);
    QVERIFY(!Conditions()->isVisible());
    QCOMPARE(shown.count(), 2);
    QCOMPARE(shown.last().first().toBool(), false);
}

void TestSearchBar::conditions_inOrderUnderTheFieldWithoutTheKeys()
{
    // 圖 1 of M29-01: the kind (a list), the subfolders, the folders without
    // images, from the left, under the field.
    bar_->SetConditionsShown(true);
    bar_->Open();
    bar_->FitWidth(bar_->GetPreferredWidth());
    bar_->setFixedSize(bar_->GetPreferredWidth(), bar_->sizeHint().height());
    QTRY_VERIFY(Kind()->isVisible());
    auto* label = bar_->findChild<QLabel*>();
    QVERIFY(label != nullptr);
    QCOMPARE(label->text(), QStringLiteral("Kind:"));
    QCOMPARE(Kind()->count(), 3);
    QCOMPARE(Kind()->itemText(0), QStringLiteral("All"));
    QCOMPARE(Kind()->itemText(1), QStringLiteral("Images"));
    QCOMPARE(Kind()->itemText(2), QStringLiteral("Folders and Archives"));
    QCOMPARE(Kind()->currentIndex(), 0);
    QCOMPARE(Subfolders()->text(), QStringLiteral("Include Subfolders"));
    QCOMPARE(Exclude()->text(), QStringLiteral("Exclude Folders Without Images"));
    QVERIFY(!Subfolders()->isChecked());
    QVERIFY(!Exclude()->isChecked());
    for (QWidget* condition : {static_cast<QWidget*>(Kind()), static_cast<QWidget*>(Subfolders()),
                               static_cast<QWidget*>(Exclude())}) {
        QCOMPARE(condition->focusPolicy(), Qt::NoFocus);
        QVERIFY(InBar(condition).top() > Field()->geometry().bottom());
    }
    QVERIFY(InBar(label).right() < InBar(Kind()).left());
    QVERIFY(InBar(Kind()).right() < InBar(Subfolders()).left());
    QVERIFY(InBar(Subfolders()).right() < InBar(Exclude()).left());
    QVERIFY(InBar(Exclude()).right() < bar_->width());
}

void TestSearchBar::subfolders_checked_optionsChangedAndThePromptSaysSo()
{
    QSignalSpy changed(bar_, &SearchBar::OptionsChanged);
    Subfolders()->click();
    QCOMPARE(changed.count(), 1);
    QCOMPARE(bar_->GetOptions(), (SearchOptions{true, SearchKind::All, false}));
    QCOMPARE(Field()->placeholderText(), QStringLiteral("Search this folder and its subfolders"));
    Subfolders()->click();
    QCOMPARE(changed.count(), 2);
    QCOMPARE(bar_->GetOptions(), SearchOptions{});
    QCOMPARE(Field()->placeholderText(), QStringLiteral("Search this folder"));
}

void TestSearchBar::kind_chosen_optionsChanged()
{
    QSignalSpy changed(bar_, &SearchBar::OptionsChanged);
    Kind()->setCurrentIndex(1);
    QCOMPARE(bar_->GetOptions().kind, SearchKind::Images);
    Kind()->setCurrentIndex(2);
    QCOMPARE(bar_->GetOptions().kind, SearchKind::FoldersAndArchives);
    Kind()->setCurrentIndex(0);
    QCOMPARE(bar_->GetOptions().kind, SearchKind::All);
    QCOMPARE(changed.count(), 3);
}

void TestSearchBar::kind_wheel_choosesNothing()
{
    // The bar floats over the thumbnails: a turn of the wheel there is no
    // choice (as the bookmark bubble's folder).
    bar_->SetConditionsShown(true);
    bar_->Open();
    QTRY_VERIFY(Kind()->isVisible());
    QSignalSpy changed(bar_, &SearchBar::OptionsChanged);
    const QPointF center = QRectF(Kind()->rect()).center();
    QWheelEvent wheel(center, Kind()->mapToGlobal(center), QPoint(), QPoint(0, -120), Qt::NoButton,
                      Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(Kind(), &wheel);
    QCOMPARE(Kind()->currentIndex(), 0);
    QCOMPARE(changed.count(), 0);
}

void TestSearchBar::exclude_checked_optionsChanged_notForTheImagesOnly()
{
    // The images only find no folders: the condition kept, not for them.
    QSignalSpy changed(bar_, &SearchBar::OptionsChanged);
    QVERIFY(Exclude()->isEnabled());
    Exclude()->click();
    QCOMPARE(changed.count(), 1);
    QCOMPARE(bar_->GetOptions(), (SearchOptions{false, SearchKind::All, true}));
    Kind()->setCurrentIndex(1);
    QVERIFY(!Exclude()->isEnabled());
    QVERIFY(Exclude()->isChecked());
    Kind()->setCurrentIndex(2);
    QVERIFY(Exclude()->isEnabled());
    QCOMPARE(bar_->GetOptions(), (SearchOptions{false, SearchKind::FoldersAndArchives, true}));
}

void TestSearchBar::setOptions_showsThemWithoutOptionsChanged()
{
    QSignalSpy changed(bar_, &SearchBar::OptionsChanged);
    bar_->SetOptions(SearchOptions{true, SearchKind::Images, true});
    QVERIFY(Subfolders()->isChecked());
    QCOMPARE(Kind()->currentIndex(), 1);
    QVERIFY(Exclude()->isChecked());
    QVERIFY(!Exclude()->isEnabled());
    QCOMPARE(Field()->placeholderText(), QStringLiteral("Search this folder and its subfolders"));
    QCOMPARE(bar_->GetOptions(), (SearchOptions{true, SearchKind::Images, true}));
    QCOMPARE(changed.count(), 0);
}

void TestSearchBar::conditionsButton_hiddenAndChanged_litSayingWhich()
{
    // M29-01: hidden, a condition not as it starts lights the button, which
    // says which.
    bar_->Open();
    QToolButton* button = ConditionsButton();
    QVERIFY(!button->isChecked());
    bar_->SetOptions(SearchOptions{true, SearchKind::FoldersAndArchives, true});
    QVERIFY(button->isChecked());
    QCOMPARE(button->toolTip(),
             QStringLiteral("Search Conditions\nKind: Folders and Archives\n"
                            "Include Subfolders\nExclude Folders Without Images"));
    // A click shows them: not lit while they are seen.
    QTest::mouseClick(button, Qt::LeftButton);
    QVERIFY(!button->isChecked());
    QCOMPARE(button->toolTip(), QStringLiteral("Search Conditions"));
    Kind()->setCurrentIndex(1);  // the images only: the folders' condition not for them
    QTest::mouseClick(button, Qt::LeftButton);
    QVERIFY(button->isChecked());
    QCOMPARE(button->toolTip(),
             QStringLiteral("Search Conditions\nKind: Images\nInclude Subfolders"));
    bar_->SetOptions(SearchOptions{});
    QVERIFY(!button->isChecked());
    QCOMPARE(button->toolTip(), QStringLiteral("Search Conditions"));
}

void TestSearchBar::setConditionsShown_withoutConditionsShownChanged()
{
    QSignalSpy shown(bar_, &SearchBar::ConditionsShownChanged);
    bar_->SetConditionsShown(true);
    QVERIFY(bar_->IsConditionsShown());
    bar_->Open();
    QVERIFY(Conditions()->isVisible());
    bar_->SetConditionsShown(false);
    QVERIFY(!Conditions()->isVisible());
    QCOMPARE(shown.count(), 0);
}

void TestSearchBar::preferredWidth_hasRoomForTheButtons()
{
    // The field as wide as before (about 20 characters), the buttons beside it.
    bar_->Open();
    bar_->setFixedWidth(bar_->GetPreferredWidth());
    QTRY_VERIFY(Field()->width() >= QFontMetrics(Field()->font()).averageCharWidth() * 20);
    QVERIFY(CloseButton()->geometry().right() < bar_->width());
}

void TestSearchBar::fitWidth_conditionsOnOneLineOrOneUnderAnother()
{
    // M29-01: shown, the bar as wide as the conditions on one line; where it
    // cannot be (English, a large font), one under another, the kind's name
    // beside its list.
    const int hidden_width = bar_->GetPreferredWidth();
    bar_->SetConditionsShown(true);
    bar_->Open();
    const int width = bar_->GetPreferredWidth();
    QVERIFY(width > hidden_width);
    bar_->FitWidth(width);
    bar_->setFixedSize(width, bar_->sizeHint().height());
    QTRY_VERIFY(Exclude()->isVisible());
    QTRY_COMPARE(InBar(Subfolders()).top(), InBar(Exclude()).top());
    QVERIFY(InBar(Exclude()).right() < bar_->width());
    const int one_line = bar_->height();

    bar_->FitWidth(hidden_width);
    bar_->setFixedSize(hidden_width, bar_->sizeHint().height());
    QTRY_VERIFY(InBar(Exclude()).top() > InBar(Subfolders()).bottom());
    QVERIFY(InBar(Subfolders()).top() > InBar(Kind()).bottom());
    QVERIFY(bar_->height() > one_line);
    auto* label = bar_->findChild<QLabel*>();
    QCOMPARE(InBar(label).left(), InBar(Subfolders()).left());
    QVERIFY(InBar(Kind()).left() > InBar(label).right());
    QVERIFY(InBar(Kind()).top() < InBar(label).bottom());  // beside it
}

void TestSearchBar::focusLeft_toAnotherWidget_toldNotForAPopup()
{
    // M29-06: the text is kept in the history as the field is left; not for
    // the kind's list or a menu (a popup), nor for another window.
    auto* other = new QLineEdit(window_.get());
    other->move(0, 200);
    other->show();
    bar_->Open();
    QTRY_VERIFY(Field()->hasFocus());
    QSignalSpy left(bar_, &SearchBar::FocusLeft);
    QFocusEvent popup(QEvent::FocusOut, Qt::PopupFocusReason);
    QCoreApplication::sendEvent(Field(), &popup);
    QFocusEvent window(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
    QCoreApplication::sendEvent(Field(), &window);
    QCOMPARE(left.count(), 0);
    other->setFocus(Qt::MouseFocusReason);
    QTRY_COMPARE(left.count(), 1);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestSearchBar)
#include "test_SearchBar.moc"
