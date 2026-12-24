#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDir>
#include <QFile>
#include <QHeaderView>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTreeWidget>

#include <memory>

#include "library/ReadingHistory.h"
#include "ui/ReadingHistoryDialog.h"
#include "ui/ReadingHistoryText.h"

namespace tsuzuku {

class TestReadingHistoryDialog : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void construct_entries_listedNewestFirstWithTheirColumns();
    void construct_window_isNotModal();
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
    void gone_locationBack_notFaintOnceCheckedAgain();
    void contextMenu_onRow_openAndDelete();
    void confirmClear_box_cancelIsTheDefault();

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

void TestReadingHistoryDialog::construct_entries_listedNewestFirstWithTheirColumns()
{
    // docs/milestones/M30-startup-history.md, 設計重點 3.3, 圖 2.
    QTreeWidget* list = List();
    QVERIFY(list != nullptr);
    QStringList headers;
    for (int column = 0; column < list->columnCount(); ++column) {
        headers << list->headerItem()->text(column);
    }
    QCOMPARE(headers,
             (QStringList{QStringLiteral("Name"), QStringLiteral("Folder"), QStringLiteral("Page"),
                          QStringLiteral("Mode"), QStringLiteral("Time")}));
    QCOMPARE(dialog_->GetShownLocations(), (QList<VfsPath>{special_, second_, first_, gone_}));

    const QTreeWidgetItem* special = list->topLevelItem(0);
    QCOMPARE(special->text(ReadingHistoryDialog::NameColumn), QStringLiteral("特典.cbz"));
    QCOMPARE(special->text(ReadingHistoryDialog::FolderColumn),
             (VfsPath{Data(QStringLiteral("作品B")), QString()}.ToDisplayString()));
    QCOMPARE(special->text(ReadingHistoryDialog::PageColumn), QStringLiteral("3 / 24"));
    QCOMPARE(special->text(ReadingHistoryDialog::ModeColumn), QStringLiteral("Preview"));
    QCOMPARE(special->text(ReadingHistoryDialog::TimeColumn),
             HistoryTimeText(history_->GetEntries().first().updated, QDateTime::currentDateTime()));
    QVERIFY(special->text(ReadingHistoryDialog::TimeColumn).startsWith(QLatin1String("Today ")));
    QCOMPARE(special->toolTip(ReadingHistoryDialog::NameColumn), special_.ToDisplayString());
    QVERIFY(!special->icon(ReadingHistoryDialog::NameColumn).isNull());
    QCOMPARE(
        int(special->textAlignment(ReadingHistoryDialog::PageColumn) & Qt::AlignHorizontal_Mask),
        int(Qt::AlignRight));

    const QTreeWidgetItem* second = list->topLevelItem(1);
    QCOMPARE(second->text(ReadingHistoryDialog::NameColumn), QStringLiteral("第2卷"));
    QCOMPARE(second->text(ReadingHistoryDialog::PageColumn), QStringLiteral("10 / 30"));
    QCOMPARE(second->text(ReadingHistoryDialog::ModeColumn), QStringLiteral("Reading"));
}

void TestReadingHistoryDialog::construct_window_isNotModal()
{
    QCOMPARE(dialog_->windowTitle(), QStringLiteral("All Reading History"));
    QVERIFY(!dialog_->isModal());
    QCOMPARE(Button("openButton")->text(), QStringLiteral("&Open"));
    QCOMPARE(Button("deleteButton")->text(), QStringLiteral("&Delete"));
    QCOMPARE(Button("clearAllButton")->text(), QStringLiteral("C&lear All…"));
    QVERIFY(Button("closeButton") != nullptr);
    QVERIFY(Button("openButton")->isDefault());
}

void TestReadingHistoryDialog::show_theNewestChosenAndTheFieldFocused()
{
    Show();
    QCOMPARE(List()->currentItem(), List()->topLevelItem(0));
    QCOMPARE(List()->selectedItems(), (QList<QTreeWidgetItem*>{List()->topLevelItem(0)}));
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
    QCOMPARE(List()->selectedItems(), (QList<QTreeWidgetItem*>{List()->topLevelItem(0)}));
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
    QCOMPARE(List()->currentItem(), List()->topLevelItem(1));
    QCOMPARE(List()->selectedItems(), (QList<QTreeWidgetItem*>{List()->topLevelItem(1)}));
    QVERIFY(Button("openButton")->isEnabled());
    // The current one shown: it stays.
    List()->setCurrentItem(List()->topLevelItem(2));
    Field()->setText(QStringLiteral("作品A 卷"));
    QCOMPARE(List()->currentItem(), List()->topLevelItem(2));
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
    QCOMPARE(List()->currentItem(), List()->topLevelItem(1));
    QCOMPARE(List()->selectedItems(), (QList<QTreeWidgetItem*>{List()->topLevelItem(1)}));
    QCOMPARE(dialog_->focusWidget(), static_cast<QWidget*>(Field()));
    QTest::keyClick(Field(), Qt::Key_Down);
    QTest::keyClick(Field(), Qt::Key_Up);
    QCOMPARE(List()->currentItem(), List()->topLevelItem(1));
    // Among those shown only.
    Field()->setText(QStringLiteral("作品A"));
    QCOMPARE(List()->currentItem(), List()->topLevelItem(1));
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(List()->currentItem(), List()->topLevelItem(2));
    QTest::keyClick(Field(), Qt::Key_Down);
    QCOMPARE(List()->currentItem(), List()->topLevelItem(2));  // the last shown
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
    List()->setCurrentItem(List()->topLevelItem(2));
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_Return);
    QCOMPARE(open.count(), 1);  // once: Enter went no further, to the button
    QCOMPARE(open.last().first().value<VfsPath>(), first_);
    QVERIFY(!dialog_->isVisible());

    Show();
    List()->setCurrentItem(List()->topLevelItem(1));
    Button("openButton")->click();
    QCOMPARE(open.count(), 2);
    QCOMPARE(open.last().first().value<VfsPath>(), second_);

    Show();
    // A double click is a click, the double click and a release; QTest
    // sends the double click only.
    const QPoint center = List()->visualItemRect(List()->topLevelItem(3)).center();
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
    List()->topLevelItem(1)->setSelected(true);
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
    List()->setCurrentItem(List()->topLevelItem(1));  // 第2卷
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_Delete);
    QCOMPARE(history_->GetEntries().size(), 3);
    QCOMPARE(dialog_->GetShownLocations(), (QList<VfsPath>{special_, first_, gone_}));
    // The row after it chosen, for the next Delete.
    QCOMPARE(List()->currentItem(), List()->topLevelItem(1));
    QCOMPARE(List()->selectedItems(), (QList<QTreeWidgetItem*>{List()->topLevelItem(1)}));

    // Several, with the button: the last row's, the one before them next.
    List()->topLevelItem(2)->setSelected(true);
    Button("deleteButton")->click();
    QCOMPARE(dialog_->GetShownLocations(), QList<VfsPath>{special_});
    QCOMPARE(List()->currentItem(), List()->topLevelItem(0));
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
    List()->setCurrentItem(List()->topLevelItem(2));  // 第1卷
    const VfsPath third{Data(QStringLiteral("作品A/第3卷")), QString()};
    history_->Update(third, QStringLiteral("001.jpg"), 0, 10);
    QCOMPARE(dialog_->GetShownLocations(),
             (QList<VfsPath>{third, special_, second_, first_, gone_}));
    QCOMPARE(List()->currentItem(), List()->topLevelItem(3));
    QCOMPARE(List()->selectedItems(), (QList<QTreeWidgetItem*>{List()->topLevelItem(3)}));
    // What is typed applies to them.
    Field()->setText(QStringLiteral("作品A"));
    history_->Update(special_, QStringLiteral("004.jpg"), 3, 24);
    QCOMPARE(dialog_->GetShownLocations(), (QList<VfsPath>{third, second_, first_}));
    QCOMPARE(List()->topLevelItem(0)->text(ReadingHistoryDialog::PageColumn),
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

void TestReadingHistoryDialog::gone_locationMissing_drawnFaint()
{
    Show();
    dialog_->WaitForCheck();
    QVERIFY(dialog_->IsGone(gone_));
    QVERIFY(!dialog_->IsGone(first_));
    QVERIFY(!dialog_->IsGone(special_));  // an archive: the file
    const QTreeWidgetItem* gone = List()->topLevelItem(3);
    QCOMPARE(gone->toolTip(ReadingHistoryDialog::NameColumn),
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
    QMenu* menu = OpenContextMenu(List()->visualItemRect(List()->topLevelItem(2)).center());
    QVERIFY(menu != nullptr);
    // On a row not chosen: that one.
    QCOMPARE(List()->selectedItems(), (QList<QTreeWidgetItem*>{List()->topLevelItem(2)}));
    QCOMPARE(TextsOf(menu), (QStringList{QStringLiteral("&Open"), QStringLiteral("-"),
                                         QStringLiteral("&Delete")}));
    menu->actions().constLast()->trigger();
    menu->close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
    QCOMPARE(dialog_->GetShownLocations(), (QList<VfsPath>{special_, second_, gone_}));

    // Several chosen: no Open.
    List()->topLevelItem(0)->setSelected(true);
    List()->topLevelItem(1)->setSelected(true);
    menu = OpenContextMenu(List()->visualItemRect(List()->topLevelItem(1)).center());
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

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestReadingHistoryDialog)
#include "test_ReadingHistoryDialog.moc"
