#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>

#include <memory>

#include "PlainTextCheck.h"
#include "library/ReadingHistory.h"
#include "ui/Appearance.h"
#include "ui/InterfaceStyle.h"
#include "ui/ReadingHistoryDialog.h"
#include "ui/ReadingHistoryText.h"
#include "ui/Theme.h"

namespace tsuzuku {

class TestReadingHistoryDialog : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void construct_entries_listedNewestFirstUnderTheirDay();
    void construct_entriesOfEachDay_underItsHeading();
    void construct_window_isNotModal();
    void headings_notChosen_arrowsAndClicksGoPastThem();
    void search_dayWithoutMatches_itsHeadingHidden();
    void show_theNewestChosenAndTheFieldFocused();
    void show_again_theFieldEmptyAndTheNewestChosen();
    void search_typed_leavesThePathsWithEveryWord();
    void search_currentRowLeftOut_theFirstShownChosen();
    void search_arrowsInTheField_moveThroughTheList();
    void search_ctrlF_inTheList_goesToTheField();
    void open_enterInTheField_opensTheChosenAndCloses();
    void open_enterDoubleClickOrButton_opensTheRow();
    void open_severalChosen_notPossible();
    void delete_chosen_removedAndTheNextChosen();
    void delete_inTheField_editsTheText();
    void clearAll_asked_clearsOnlyWhenConfirmed();
    void historyChanged_whileShown_rowsFollowAndTheChoiceStays();
    void historyChanged_whileShown_keepsWhereTheListIsScrolled();
    void historyChanged_whileShown_newLocationsChecked();
    void gone_networkLocation_notChecked();
    void gone_locationMissing_drawnFaint();
    void toolTip_pathLikeHtml_shownAsWritten();
    void gone_locationBack_notFaintOnceCheckedAgain();
    void contextMenu_onRow_openAndDelete();
    void confirmClear_box_cancelIsTheDefault();
    void paint_rowWithTheKeys_oneFrameAsLargeAsTheSelection();
    void paint_firstEntryOfADay_roomUnderItsHeadingsLine();

private:
    QString Data(const QString& relative) const { return dir_->path() + u'/' + relative; }
    QTreeWidget* List() const
    {
        return dialog_->findChild<QTreeWidget*>(QStringLiteral("historyList"));
    }
    QLineEdit* Field() const
    {
        return dialog_->findChild<QLineEdit*>(QStringLiteral("historySearchField"));
    }
    QPushButton* Button(const char* name) const
    {
        return dialog_->findChild<QPushButton*>(QLatin1String(name));
    }
    // The row of location's entry.
    QTreeWidgetItem* Row(const VfsPath& location) const { return dialog_->GetRow(location); }
    QList<QTreeWidgetItem*> Rows(const QList<VfsPath>& locations) const
    {
        QList<QTreeWidgetItem*> rows;
        for (const VfsPath& location : locations) {
            rows << Row(location);
        }
        return rows;
    }
    // A history read on several days (the file written, then loaded), newest
    // first: today, yesterday, three days ago, a year ago, and one written
    // before the time was kept. Its dialog in place of the fixture's.
    QList<VfsPath> UseHistoryOfSeveralDays();
    // Shows the dialog, active.
    void Show();
    QMenu* OpenContextMenu(const QPoint& pos);
    static QStringList TextsOf(const QMenu* menu);

    std::unique_ptr<QTemporaryDir> dir_;
    std::unique_ptr<ReadingHistory> history_;
    std::unique_ptr<ReadingHistoryDialog> dialog_;
    // Newest first: 特典.cbz, 第2卷 (read in the reading mode), 第1卷, and
    // one that is gone.
    VfsPath special_;
    VfsPath second_;
    VfsPath first_;
    VfsPath gone_;
    QList<int> asked_;  // the counts the question to clear was asked with
    bool answer_ = false;
};

void TestReadingHistoryDialog::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    QVERIFY(QDir().mkpath(Data(QStringLiteral("作品A/第1卷"))));
    QVERIFY(QDir().mkpath(Data(QStringLiteral("作品A/第2卷"))));
    QVERIFY(QDir().mkpath(Data(QStringLiteral("作品B"))));
    QFile archive(Data(QStringLiteral("作品B/特典.cbz")));
    QVERIFY(archive.open(QIODevice::WriteOnly));
    archive.close();
    special_ = VfsPath{Data(QStringLiteral("作品B/特典.cbz")), QString()};
    second_ = VfsPath{Data(QStringLiteral("作品A/第2卷")), QString()};
    first_ = VfsPath{Data(QStringLiteral("作品A/第1卷")), QString()};
    gone_ = VfsPath{Data(QStringLiteral("作品C/不見了")), QString()};

    history_ = std::make_unique<ReadingHistory>(Data(QStringLiteral("history.json")));
    history_->Load();
    history_->SetSaveEnabled(false);
    history_->Update(gone_, QStringLiteral("001.jpg"), 0, 8);
    history_->Update(first_, QStringLiteral("001.jpg"), 0, 20);
    history_->Update(second_, QStringLiteral("010.jpg"), 9, 30, ReadingHistory::Mode::Reading);
    history_->Update(special_, QStringLiteral("003.jpg"), 2, 24);

    asked_.clear();
    answer_ = false;
    dialog_ = std::make_unique<ReadingHistoryDialog>(*history_);
    dialog_->SetConfirmClear([this](QWidget* parent, int count) {
        asked_ << (parent == dialog_.get() ? count : -1);
        return answer_;
    });
}

void TestReadingHistoryDialog::cleanup()
{
    dialog_.reset();
    history_.reset();
    dir_.reset();
}

void TestReadingHistoryDialog::Show()
{
    dialog_->show();
    dialog_->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(dialog_.get()));
}

QMenu* TestReadingHistoryDialog::OpenContextMenu(const QPoint& pos)
{
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, List()->viewport()->mapToGlobal(pos));
    QApplication::sendEvent(List()->viewport(), &event);
    QMenu* menu = nullptr;
    if (!QTest::qWaitFor([&menu] {
            menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            return menu != nullptr;
        })) {
        return nullptr;
    }
    return menu;
}

QStringList TestReadingHistoryDialog::TextsOf(const QMenu* menu)
{
    QStringList texts;
    for (const QAction* action : menu->actions()) {
        texts << (action->isSeparator() ? QStringLiteral("-") : action->text());
    }
    return texts;
}

QList<VfsPath> TestReadingHistoryDialog::UseHistoryOfSeveralDays()
{
    const QDateTime now = QDateTime::currentDateTime();
    const QList<std::pair<QString, QDateTime>> read{
        {QStringLiteral("今天的"), now},
        {QStringLiteral("昨天的"), now.addDays(-1)},
        {QStringLiteral("前幾天的"), now.addDays(-3)},
        {QStringLiteral("去年的"), now.addYears(-1)},
        {QStringLiteral("不知道哪天的"), QDateTime()},
    };
    QJsonArray entries;
    QList<VfsPath> locations;
    for (const auto& [name, when] : read) {
        const VfsPath location{Data(QStringLiteral("作品F/") + name), QString()};
        locations << location;
        QJsonObject entry{
            {QStringLiteral("location"), QJsonObject{{QStringLiteral("host"), location.host},
                                                     {QStringLiteral("inner"), QString()}}},
            {QStringLiteral("page_name"), QStringLiteral("001.jpg")},
            {QStringLiteral("page_index"), 0},
            {QStringLiteral("total_pages"), 5},
            {QStringLiteral("mode"), QStringLiteral("preview")}};
        if (when.isValid()) {
            entry.insert(QStringLiteral("updated"), when.toUTC().toString(Qt::ISODate));
        }
        entries.append(entry);
    }
    const QString path = Data(QStringLiteral("days.json"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return {};
    }
    file.write(QJsonDocument(QJsonObject{{QStringLiteral("entries"), entries}}).toJson());
    file.close();
    dialog_.reset();
    history_ = std::make_unique<ReadingHistory>(path);
    history_->Load();
    history_->SetSaveEnabled(false);
    dialog_ = std::make_unique<ReadingHistoryDialog>(*history_);
    return locations;
}

void TestReadingHistoryDialog::construct_entries_listedNewestFirstUnderTheirDay()
{
    // docs/milestones/M30-startup-history.md, 設計重點 3.3, 圖 2; M30-01～M30-03:
    // under the heading of the day, each with the time, its name, the folder
    // and the page, not the mode; no column headers, no frame (look D).
    QTreeWidget* list = List();
    QVERIFY(list != nullptr);
    QVERIFY(list->isHeaderHidden());
    QCOMPARE(list->columnCount(), 1);
    QCOMPARE(list->frameShape(), QFrame::NoFrame);
    QCOMPARE(dialog_->GetShownLocations(), (QList<VfsPath>{special_, second_, first_, gone_}));
    const QDate today = QDate::currentDate();
    QCOMPARE(dialog_->GetShownHeadings(), QStringList{HistoryDayText(today, today)});
    QVERIFY(dialog_->GetShownHeadings().first().startsWith(QLatin1String("Today - ")));
    const QTreeWidgetItem* heading = list->topLevelItem(0);
    QCOMPARE(heading->data(0, ReadingHistoryDialog::EntryRole).toInt(), -1);
    QCOMPARE(heading->flags(), Qt::NoItemFlags);

    const QTreeWidgetItem* special = Row(special_);
    QCOMPARE(special->text(0), QStringLiteral("特典.cbz"));
    QCOMPARE(special->data(0, ReadingHistoryDialog::FolderRole).toString(),
             (VfsPath{Data(QStringLiteral("作品B")), QString()}.ToDisplayString()));
    QCOMPARE(special->data(0, ReadingHistoryDialog::PageRole).toString(), QStringLiteral("3 / 24"));
    QCOMPARE(special->data(0, ReadingHistoryDialog::TimeRole).toString(),
             HistoryClockText(history_->GetEntries().first().updated));
    QCOMPARE(special->data(0, ReadingHistoryDialog::TimeRole).toString().size(), 5);  // 21:05
    QVERIFY(special->data(0, ReadingHistoryDialog::ArchiveRole).toBool());
    QCOMPARE(special->toolTip(0), special_.ToDisplayString());

    const QTreeWidgetItem* second = Row(second_);
    QCOMPARE(second->text(0), QStringLiteral("第2卷"));
    QCOMPARE(second->data(0, ReadingHistoryDialog::PageRole).toString(), QStringLiteral("10 / 30"));
    QVERIFY(!second->data(0, ReadingHistoryDialog::ArchiveRole).toBool());
}

void TestReadingHistoryDialog::construct_entriesOfEachDay_underItsHeading()
{
    // M30-02: a heading for each day, in the order read; the entries whose
    // time is not known (written before it was kept) last, under "Earlier".
    const QList<VfsPath> locations = UseHistoryOfSeveralDays();
    QCOMPARE(locations.size(), 5);
    QCOMPARE(dialog_->GetShownLocations(), locations);
    const QDate today = QDate::currentDate();
    const QDateTime now = QDateTime::currentDateTime();
    QCOMPARE(
        dialog_->GetShownHeadings(),
        (QStringList{HistoryDayText(today, today), HistoryDayText(today.addDays(-1), today),
                     HistoryDayText(now.addDays(-3).date(), today),
                     HistoryDayText(now.addYears(-1).date(), today), QStringLiteral("Earlier")}));
    QVERIFY(Row(locations.last())->data(0, ReadingHistoryDialog::TimeRole).toString().isEmpty());
}

void TestReadingHistoryDialog::construct_window_isNotModal()
{
    // Named as the bookmark manager is since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, M32.5-05).
    QCOMPARE(dialog_->windowTitle(), QStringLiteral("Reading History Manager"));
    QVERIFY(!dialog_->isModal());
    QCOMPARE(Button("openButton")->text(), QStringLiteral("&Open"));
    QCOMPARE(Button("deleteButton")->text(), QStringLiteral("&Delete"));
    QCOMPARE(Button("clearAllButton")->text(), QStringLiteral("C&lear All…"));
    QVERIFY(Button("closeButton") != nullptr);
    QVERIFY(Button("openButton")->isDefault());
}

void TestReadingHistoryDialog::headings_notChosen_arrowsAndClicksGoPastThem()
{
    // M30-02: ↓ from the last entry of a day goes to the first of the next;
    // a click on a heading chooses nothing.
    const QList<VfsPath> locations = UseHistoryOfSeveralDays();
    Show();
    QCOMPARE(List()->currentItem(), Row(locations.at(0)));
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(List()->currentItem(), Row(locations.at(1)));
    QCOMPARE(List()->selectedItems(), Rows({locations.at(1)}));
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(List()->currentItem(), Row(locations.at(0)));
    const QTreeWidgetItem* heading = List()->itemAbove(Row(locations.at(1)));
    QVERIFY(heading != nullptr);
    QCOMPARE(heading->data(0, ReadingHistoryDialog::EntryRole).toInt(), -1);
    const QPoint on_heading = List()->visualItemRect(heading).center();
    QTest::mouseClick(List()->viewport(), Qt::LeftButton, {}, on_heading);
    QCOMPARE(List()->selectedItems(), Rows({locations.at(0)}));
    QVERIFY(Button("openButton")->isEnabled());
}

void TestReadingHistoryDialog::search_dayWithoutMatches_itsHeadingHidden()
{
    const QList<VfsPath> locations = UseHistoryOfSeveralDays();
    Show();
    Field()->setText(QStringLiteral("昨天"));
    QCOMPARE(dialog_->GetShownLocations(), QList<VfsPath>{locations.at(1)});
    const QDate today = QDate::currentDate();
    QCOMPARE(dialog_->GetShownHeadings(), QStringList{HistoryDayText(today.addDays(-1), today)});
    QCOMPARE(List()->currentItem(), Row(locations.at(1)));
    Field()->setText(QStringLiteral("沒有這個"));
    QVERIFY(dialog_->GetShownHeadings().isEmpty());
    Field()->clear();
    QCOMPARE(dialog_->GetShownHeadings().size(), 5);
}

void TestReadingHistoryDialog::show_theNewestChosenAndTheFieldFocused()
{
    Show();
    QCOMPARE(List()->currentItem(), Row(special_));
    QCOMPARE(List()->selectedItems(), Rows({special_}));
    QCOMPARE(dialog_->focusWidget(), static_cast<QWidget*>(Field()));
    QVERIFY(Button("openButton")->isEnabled());
    QVERIFY(Button("deleteButton")->isEnabled());
    QVERIFY(Button("clearAllButton")->isEnabled());
}

void TestReadingHistoryDialog::show_again_theFieldEmptyAndTheNewestChosen()
{
    Show();
    Field()->setText(QStringLiteral("第1"));
    QCOMPARE(dialog_->GetShownLocations(), QList<VfsPath>{first_});
    dialog_->close();

    Show();
    QVERIFY(Field()->text().isEmpty());
    QCOMPARE(dialog_->GetShownLocations().size(), 4);
    QCOMPARE(List()->selectedItems(), Rows({special_}));
}

void TestReadingHistoryDialog::search_typed_leavesThePathsWithEveryWord()
{
    // Compared as the thumbnails' search compares (NameFilter): every word,
    // in the name or the folders above it; case and full-width forms alike.
    Show();
    Field()->setText(QStringLiteral("第2"));
    QCOMPARE(dialog_->GetShownLocations(), QList<VfsPath>{second_});
    Field()->setText(QStringLiteral("作品ａ"));  // the folder above
    QCOMPARE(dialog_->GetShownLocations(), (QList<VfsPath>{second_, first_}));
    Field()->setText(QStringLiteral("作品 特典"));
    QCOMPARE(dialog_->GetShownLocations(), QList<VfsPath>{special_});
    Field()->setText(QStringLiteral("第１卷"));
    QCOMPARE(dialog_->GetShownLocations(), QList<VfsPath>{first_});
    Field()->setText(QStringLiteral("沒有這個"));
    QVERIFY(dialog_->GetShownLocations().isEmpty());
    Field()->clear();
    QCOMPARE(dialog_->GetShownLocations().size(), 4);
}

void TestReadingHistoryDialog::search_currentRowLeftOut_theFirstShownChosen()
{
    Show();
    Field()->setText(QStringLiteral("作品A"));
    // The newest left out: the first shown chosen, which Enter opens.
    QCOMPARE(List()->currentItem(), Row(second_));
    QCOMPARE(List()->selectedItems(), Rows({second_}));
    QVERIFY(Button("openButton")->isEnabled());
    // The current one shown: it stays.
    List()->setCurrentItem(Row(first_));
    Field()->setText(QStringLiteral("作品A 卷"));
    QCOMPARE(List()->currentItem(), Row(first_));
    // None shown: none chosen.
    Field()->setText(QStringLiteral("沒有這個"));
    QVERIFY(List()->selectedItems().isEmpty());
    QVERIFY(!Button("openButton")->isEnabled());
    QVERIFY(!Button("deleteButton")->isEnabled());
    QVERIFY(Button("clearAllButton")->isEnabled());  // the history is there
}

void TestReadingHistoryDialog::search_arrowsInTheField_moveThroughTheList()
{
    Show();
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(List()->currentItem(), Row(second_));
    QCOMPARE(List()->selectedItems(), Rows({second_}));
    QCOMPARE(dialog_->focusWidget(), static_cast<QWidget*>(Field()));
    QTest::keyClick(Field(), Qt::Key_Down);
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(List()->currentItem(), Row(second_));
    // Among those shown only.
    Field()->setText(QStringLiteral("作品A"));
    QCOMPARE(List()->currentItem(), Row(second_));
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(List()->currentItem(), Row(first_));
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(List()->currentItem(), Row(first_));  // the last shown
}

void TestReadingHistoryDialog::search_ctrlF_inTheList_goesToTheField()
{
    Show();
    Field()->setText(QStringLiteral("作品"));
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_F, Qt::ControlModifier);
    QCOMPARE(dialog_->focusWidget(), static_cast<QWidget*>(Field()));
    QCOMPARE(Field()->selectedText(), QStringLiteral("作品"));
}

void TestReadingHistoryDialog::open_enterInTheField_opensTheChosenAndCloses()
{
    QSignalSpy open(dialog_.get(), &ReadingHistoryDialog::OpenRequested);
    Show();
    Field()->setText(QStringLiteral("第1"));
    QTest::keyClick(Field(), Qt::Key_Return);
    QCOMPARE(open.count(), 1);
    QCOMPARE(open.first().first().value<VfsPath>(), first_);
    QVERIFY(!dialog_->isVisible());
    // Nothing shown: nothing opened.
    Show();
    Field()->setText(QStringLiteral("沒有這個"));
    QTest::keyClick(Field(), Qt::Key_Return);
    QCOMPARE(open.count(), 1);
    QVERIFY(dialog_->isVisible());
}

void TestReadingHistoryDialog::open_enterDoubleClickOrButton_opensTheRow()
{
    QSignalSpy open(dialog_.get(), &ReadingHistoryDialog::OpenRequested);
    Show();
    List()->setCurrentItem(Row(first_));
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_Return);
    QCOMPARE(open.count(), 1);  // once: Enter went no further, to the button
    QCOMPARE(open.last().first().value<VfsPath>(), first_);
    QVERIFY(!dialog_->isVisible());

    Show();
    List()->setCurrentItem(Row(second_));
    Button("openButton")->click();
    QCOMPARE(open.count(), 2);
    QCOMPARE(open.last().first().value<VfsPath>(), second_);

    Show();
    // A double click is a click, the double click and a release; QTest
    // sends the double click only.
    const QPoint center = List()->visualItemRect(Row(gone_)).center();
    QTest::mouseClick(List()->viewport(), Qt::LeftButton, {}, center);
    QTest::mouseDClick(List()->viewport(), Qt::LeftButton, {}, center);
    QTest::mouseRelease(List()->viewport(), Qt::LeftButton, {}, center);
    QCOMPARE(open.count(), 3);
    QCOMPARE(open.last().first().value<VfsPath>(), gone_);  // its error shown by the window
    QVERIFY(!dialog_->isVisible());
}

void TestReadingHistoryDialog::open_severalChosen_notPossible()
{
    QSignalSpy open(dialog_.get(), &ReadingHistoryDialog::OpenRequested);
    Show();
    Row(second_)->setSelected(true);
    QCOMPARE(List()->selectedItems().size(), 2);
    QVERIFY(!Button("openButton")->isEnabled());
    QVERIFY(Button("deleteButton")->isEnabled());
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_Return);
    QCOMPARE(open.count(), 0);
    QVERIFY(dialog_->isVisible());
}

void TestReadingHistoryDialog::delete_chosen_removedAndTheNextChosen()
{
    Show();
    List()->setCurrentItem(Row(second_));
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_Delete);
    QCOMPARE(history_->GetEntries().size(), 3);
    QCOMPARE(dialog_->GetShownLocations(), (QList<VfsPath>{special_, first_, gone_}));
    // The row after it chosen, for the next Delete.
    QCOMPARE(List()->currentItem(), Row(first_));
    QCOMPARE(List()->selectedItems(), Rows({first_}));

    // Several, with the button: the last row's, the one before them next.
    Row(gone_)->setSelected(true);
    Button("deleteButton")->click();
    QCOMPARE(dialog_->GetShownLocations(), QList<VfsPath>{special_});
    QCOMPARE(List()->currentItem(), Row(special_));
    QVERIFY(dialog_->isVisible());
}

void TestReadingHistoryDialog::delete_inTheField_editsTheText()
{
    Show();
    Field()->setText(QStringLiteral("作品"));
    Field()->setCursorPosition(0);
    QTest::keyClick(Field(), Qt::Key_Delete);
    QCOMPARE(Field()->text(), QStringLiteral("品"));
    QCOMPARE(history_->GetEntries().size(), 4);
}

void TestReadingHistoryDialog::clearAll_asked_clearsOnlyWhenConfirmed()
{
    Show();
    Button("clearAllButton")->click();
    QCOMPARE(asked_, QList<int>{4});
    QCOMPARE(history_->GetEntries().size(), 4);

    answer_ = true;
    Button("clearAllButton")->click();
    QCOMPARE(asked_, (QList<int>{4, 4}));
    QVERIFY(history_->GetEntries().isEmpty());
    QCOMPARE(List()->topLevelItemCount(), 0);
    QVERIFY(!Button("clearAllButton")->isEnabled());
    QVERIFY(!Button("openButton")->isEnabled());
}

void TestReadingHistoryDialog::historyChanged_whileShown_rowsFollowAndTheChoiceStays()
{
    // Not modal: a book read meanwhile comes first, the row chosen stays.
    Show();
    List()->setCurrentItem(Row(first_));
    const VfsPath third{Data(QStringLiteral("作品A/第3卷")), QString()};
    history_->Update(third, QStringLiteral("001.jpg"), 0, 10);
    QCOMPARE(dialog_->GetShownLocations(),
             (QList<VfsPath>{third, special_, second_, first_, gone_}));
    QCOMPARE(List()->currentItem(), Row(first_));
    QCOMPARE(List()->selectedItems(), Rows({first_}));
    // What is typed applies to them.
    Field()->setText(QStringLiteral("作品A"));
    history_->Update(special_, QStringLiteral("004.jpg"), 3, 24);
    QCOMPARE(dialog_->GetShownLocations(), (QList<VfsPath>{third, second_, first_}));
    QCOMPARE(Row(special_)->data(0, ReadingHistoryDialog::PageRole).toString(),
             QStringLiteral("4 / 24"));
}

void TestReadingHistoryDialog::historyChanged_whileShown_keepsWhereTheListIsScrolled()
{
    // Not modal: the pages turned in the window meanwhile change the first
    // entry; the list stays where it was scrolled to (code review).
    for (int i = 1; i <= 300; ++i) {
        history_->Update(VfsPath{Data(QStringLiteral("作品D/卷%1").arg(i)), QString()},
                         QStringLiteral("001.jpg"), 0, 20);
    }
    Show();
    QScrollBar* bar = List()->verticalScrollBar();
    QVERIFY(bar->maximum() > 0);
    const int middle = bar->maximum() / 2;
    bar->setValue(middle);
    history_->Update(VfsPath{Data(QStringLiteral("作品D/卷300")), QString()},
                     QStringLiteral("002.jpg"), 1, 20);
    QCOMPARE(bar->value(), middle);
}

void TestReadingHistoryDialog::historyChanged_whileShown_newLocationsChecked()
{
    Show();
    dialog_->WaitForCheck();
    const VfsPath missing{Data(QStringLiteral("作品E/沒有")), QString()};
    history_->Update(missing, QStringLiteral("001.jpg"), 0, 5);
    dialog_->WaitForCheck();
    QVERIFY(dialog_->IsGone(missing));
    QVERIFY(dialog_->IsGone(gone_));  // still
    QVERIFY(!dialog_->IsGone(first_));
}

void TestReadingHistoryDialog::gone_networkLocation_notChecked()
{
    // A network drive that does not answer would stop the check, and the
    // program as it closes and waits for it (code review): not looked at,
    // never drawn faint. The name is not looked up either (no network in
    // the tests).
    const VfsPath share{QStringLiteral("//tsuzuku-test-server.invalid/share/卷1"), QString()};
    history_->Update(share, QStringLiteral("001.jpg"), 0, 5);
    Show();
    dialog_->WaitForCheck();
    QVERIFY(!dialog_->IsGone(share));
    QVERIFY(dialog_->IsGone(gone_));
}

void TestReadingHistoryDialog::toolTip_pathLikeHtml_shownAsWritten()
{
    // docs/milestones/M31-bug-fixes.md: shown as written.
    const VfsPath html{Data(QStringLiteral("作品C/<b>連載</b>")), QString()};
    history_->Update(html, QStringLiteral("001.jpg"), 0, 8);
    Show();
    dialog_->WaitForCheck();
    const QTreeWidgetItem* row = Row(html);
    QVERIFY(row != nullptr);
    const QString text =
        html.ToDisplayString() + QStringLiteral("\nThis location cannot be found.");
    QVERIFY2(ShowsAsWritten(row->toolTip(0), text), qPrintable(row->toolTip(0)));
}

void TestReadingHistoryDialog::gone_locationMissing_drawnFaint()
{
    Show();
    dialog_->WaitForCheck();
    QVERIFY(dialog_->IsGone(gone_));
    QVERIFY(!dialog_->IsGone(first_));
    QVERIFY(!dialog_->IsGone(special_));  // an archive: the file
    const QTreeWidgetItem* gone = Row(gone_);
    QCOMPARE(gone->toolTip(0),
             gone_.ToDisplayString() + QStringLiteral("\nThis location cannot be found."));
    // Listed as the others: opened, it says why.
    QCOMPARE(dialog_->GetShownLocations().size(), 4);
}

void TestReadingHistoryDialog::gone_locationBack_notFaintOnceCheckedAgain()
{
    Show();
    dialog_->WaitForCheck();
    QVERIFY(dialog_->IsGone(gone_));
    QVERIFY(QDir().mkpath(gone_.host));
    QVERIFY(QDir().rmdir(first_.host));
    dialog_->close();

    Show();
    dialog_->WaitForCheck();
    QVERIFY(!dialog_->IsGone(gone_));
    QVERIFY(dialog_->IsGone(first_));
}

void TestReadingHistoryDialog::contextMenu_onRow_openAndDelete()
{
    Show();
    QMenu* menu = OpenContextMenu(List()->visualItemRect(Row(first_)).center());
    QVERIFY(menu != nullptr);
    // On a row not chosen: that one.
    QCOMPARE(List()->selectedItems(), Rows({first_}));
    QCOMPARE(TextsOf(menu), (QStringList{QStringLiteral("&Open"), QStringLiteral("-"),
                                         QStringLiteral("&Delete")}));
    menu->actions().constLast()->trigger();
    menu->close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
    QCOMPARE(dialog_->GetShownLocations(), (QList<VfsPath>{special_, second_, gone_}));

    // Several chosen: no Open.
    Row(special_)->setSelected(true);
    Row(second_)->setSelected(true);
    menu = OpenContextMenu(List()->visualItemRect(Row(second_)).center());
    QVERIFY(menu != nullptr);
    QCOMPARE(TextsOf(menu), QStringList{QStringLiteral("&Delete")});
    menu->close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
}

void TestReadingHistoryDialog::confirmClear_box_cancelIsTheDefault()
{
    // Asked before (設計重點 3.3); it cannot be undone, so Enter cancels.
    QString text;
    bool cancel_default = false;
    bool clear = false;
    auto* timer = new QTimer(this);
    timer->setInterval(10);
    connect(timer, &QTimer::timeout, this, [&] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (box == nullptr) {
            return;
        }
        timer->stop();
        text = box->text();
        cancel_default = box->defaultButton() == box->button(QMessageBox::Cancel);
        for (QAbstractButton* button : box->buttons()) {
            const bool accepting = box->buttonRole(button) == QMessageBox::AcceptRole;
            if (accepting == clear) {
                button->click();
                return;
            }
        }
    });
    timer->start();
    QVERIFY(!ConfirmClearReadingHistory(nullptr, 4));
    QCOMPARE(text, QStringLiteral("Clear all 4 entries of the reading history?"));
    QVERIFY(cancel_default);

    clear = true;
    timer->start();
    QVERIFY(ConfirmClearReadingHistory(nullptr, 4));
    timer->deleteLater();
}

void TestReadingHistoryDialog::paint_rowWithTheKeys_oneFrameAsLargeAsTheSelection()
{
    // docs/milestones/M30-startup-history.md, M30-10: the row where the keys
    // are, chosen or not: only the rounded selection and its frame, as large
    // (in the light theme the accent's; in the dark one the style's, faint),
    // no frame across the whole row beside them (Qt's, of a tree whose
    // columns all show the focus).
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    Show();
    QTreeWidget* list = List();
    for (const ThemePreference theme : {ThemePreference::Light, ThemePreference::Dark}) {
        ApplyTheme(theme);
        list->setFocus();
        QTRY_VERIFY(list->hasFocus());
        for (const bool chosen : {true, false}) {
            list->setCurrentItem(Row(second_), 0,
                                 chosen
                                     ? QItemSelectionModel::ClearAndSelect
                                     : QItemSelectionModel::Clear | QItemSelectionModel::Current);
            QCOMPARE(Row(second_)->isSelected(), chosen);
            const QImage image = list->viewport()->grab().toImage();
            const int current = list->visualItemRect(Row(second_)).center().y();
            const int other = list->visualItemRect(Row(first_)).center().y();  // neither
            for (const int x :
                 {0, 1, list->viewport()->width() - 2, list->viewport()->width() - 1}) {
                QCOMPARE(QColor(image.pixel(x, current)), QColor(image.pixel(x, other)));
            }
            if (theme == ThemePreference::Light) {
                const int side = qRound(8 * InterfaceStyle::Scale(list));  // the selection's left
                QCOMPARE(QColor(image.pixel(side, current)), LightTheme().accent);
            }
        }
    }
}

void TestReadingHistoryDialog::paint_firstEntryOfADay_roomUnderItsHeadingsLine()
{
    // M30-10: the first entry of a day, chosen: some room between its
    // heading's line and its selection, about 4 pixels of the system's font.
    ApplyTheme(ThemePreference::Light);
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    Show();
    QTreeWidget* list = List();
    list->setCurrentItem(Row(special_));  // the newest, first under today's heading
    const QImage image = list->viewport()->grab().toImage();
    const QRect row = list->visualItemRect(Row(special_));
    const int x = row.center().x();
    int line = -1;
    for (int y = row.top() - 1; y >= 0 && line < 0; --y) {
        if (QColor(image.pixel(x, y)) == LightTheme().border) {
            line = y;
        }
    }
    QVERIFY(line >= 0);
    const QRgb background = image.pixel(x, line + 1);
    int room = 0;
    while (line + 1 + room < row.bottom() && image.pixel(x, line + 1 + room) == background) {
        ++room;
    }
    QVERIFY2(room >= qRound(4 * InterfaceStyle::Scale(list)), qPrintable(QString::number(room)));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestReadingHistoryDialog)
#include "test_ReadingHistoryDialog.moc"
