#include <QAbstractButton>
#include <QApplication>
#include <QContextMenuEvent>
#include <QKeySequence>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>

#include <memory>

#include "PlainTextCheck.h"
#include "library/ReadingHistory.h"
#include "ui/ReadingHistoryText.h"
#include "ui/WelcomeView.h"

namespace tsuzuku {

namespace {

ReadingHistory::Entry Entry(const QString& host, int index, int count,
                            const QDateTime& updated = QDateTime::currentDateTimeUtc())
{
    ReadingHistory::Entry entry;
    entry.location = VfsPath{host, QString()};
    entry.page_name = QStringLiteral("p.jpg");
    entry.page_index = index;
    entry.page_count = count;
    entry.updated = updated;
    return entry;
}

}  // namespace

class TestWelcomeView : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void construct_buttonsHintAndLinks_asDesigned();
    void setEntries_moreThanTen_listsTheNewestTen();
    void setEntries_book_hasItsNamePageTimeAndPath();
    void setEntries_pathLikeHtml_tooltipShownAsWritten();
    void setEntries_nameWithAmpersand_takesNoKeyAndShowsAsItIs();
    void setEntries_none_saysSoWithoutTheWholeHistory();
    void setEntries_whileHidden_listedAsItShows();
    void setEntries_focusOnABook_staysAtItsPlace();
    void allHistoryKey_saidBesideItsLink();
    void buttonsAndLinks_clicked_askForTheirActions();
    void book_clickEnterOrSpace_asksToOpenIt();
    void tab_goesThroughButtonsBooksAndLinks();
    void focus_givenToTheView_goesToOpenFolder();
    void contextMenu_none();

private:
    QAbstractButton* Button(const char* name) const
    {
        return view_->findChild<QAbstractButton*>(QLatin1String(name));
    }
    QList<QAbstractButton*> Books() const
    {
        QList<QAbstractButton*> books;
        for (QAbstractButton* book :
             view_->findChildren<QAbstractButton*>(QStringLiteral("welcomeBook"))) {
            if (book->isVisible()) {
                books << book;
            }
        }
        // As they are laid out.
        std::sort(books.begin(), books.end(),
                  [](const QWidget* a, const QWidget* b) { return a->y() < b->y(); });
        return books;
    }
    void Show();

    std::unique_ptr<QWidget> window_;
    WelcomeView* view_ = nullptr;
};

void TestWelcomeView::init()
{
    window_ = std::make_unique<QWidget>();
    window_->resize(900, 700);
    view_ = new WelcomeView(window_.get());
    view_->resize(window_->size());
}

void TestWelcomeView::cleanup()
{
    window_.reset();
    view_ = nullptr;
}

void TestWelcomeView::Show()
{
    window_->show();
    window_->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
}

void TestWelcomeView::construct_buttonsHintAndLinks_asDesigned()
{
    // docs/milestones/M30-startup-history.md, 設計重點 2.2, 圖 1.
    Show();
    QCOMPARE(Button("welcomeOpenFolder")->text(), QStringLiteral("Open Folder…"));
    QCOMPARE(Button("welcomeOpenFile")->text(), QStringLiteral("Open File…"));
    // Open Folder drawn as the primary button.
    QVERIFY(qobject_cast<QPushButton*>(Button("welcomeOpenFolder"))->isDefault());
    QVERIFY(!qobject_cast<QPushButton*>(Button("welcomeOpenFile"))->isDefault());
    QCOMPARE(view_->findChild<QLabel*>(QStringLiteral("welcomeDropHint"))->text(),
             QStringLiteral("You can also drop a folder, an image or an archive here"));
    QCOMPARE(view_->findChild<QLabel*>(QStringLiteral("welcomeRecent"))->text(),
             QStringLiteral("Recently Read"));
    QCOMPARE(Button("welcomeUserGuide")->text(), QStringLiteral("User Guide"));
    QCOMPARE(Button("welcomeShortcuts")->text(), QStringLiteral("Keyboard Shortcuts"));
    QCOMPARE(Button("welcomeSettings")->text(), QStringLiteral("Settings"));
    // The links in a row, in that order.
    QCOMPARE(Button("welcomeUserGuide")->y(), Button("welcomeSettings")->y());
    QVERIFY(Button("welcomeUserGuide")->x() < Button("welcomeShortcuts")->x());
    QVERIFY(Button("welcomeShortcuts")->x() < Button("welcomeSettings")->x());
}

void TestWelcomeView::setEntries_moreThanTen_listsTheNewestTen()
{
    // As the History menu (設計重點 2.2, 待確認問題 4).
    QList<ReadingHistory::Entry> entries;
    for (int i = 1; i <= 12; ++i) {
        entries << Entry(QStringLiteral("D:/漫畫/卷%1").arg(i), 0, 10);
    }
    view_->SetEntries(entries);
    Show();
    QCOMPARE(kRecentHistoryEntries, 10);
    QList<VfsPath> newest;
    for (int i = 1; i <= 10; ++i) {
        newest << VfsPath{QStringLiteral("D:/漫畫/卷%1").arg(i), QString()};
    }
    QCOMPARE(view_->GetListedLocations(), newest);
    QCOMPARE(Books().size(), 10);
    QCOMPARE(Books().first()->text(), QStringLiteral("卷1"));
    QVERIFY(Button("welcomeAllHistory")->isVisible());
}

void TestWelcomeView::setEntries_pathLikeHtml_tooltipShownAsWritten()
{
    // docs/milestones/M31-bug-fixes.md: shown as written.
    const ReadingHistory::Entry entry = Entry(QStringLiteral("D:/漫畫/<b>作品A</b>/第1卷.cbz"), 11,
                                              180, QDateTime::currentDateTimeUtc());
    view_->SetEntries({entry});
    Show();
    QCOMPARE(Books().size(), 1);
    const QString tip = Books().first()->toolTip();
    QVERIFY2(ShowsAsWritten(tip, entry.location.ToDisplayString()), qPrintable(tip));
}

void TestWelcomeView::setEntries_book_hasItsNamePageTimeAndPath()
{
    const QDateTime now = QDateTime::currentDateTime();
    const ReadingHistory::Entry entry =
        Entry(QStringLiteral("D:/漫畫/作品A/第1卷.cbz"), 11, 180, now.toUTC());
    view_->SetEntries({entry});
    Show();
    QCOMPARE(Books().size(), 1);
    QAbstractButton* book = Books().first();
    QCOMPARE(book->text(), QStringLiteral("第1卷.cbz"));
    QCOMPARE(book->accessibleDescription(),
             QStringLiteral("12 / 180, ") + HistoryTimeText(entry.updated, now));
    QCOMPARE(book->toolTip(), entry.location.ToDisplayString());
    QVERIFY(book->accessibleDescription().contains(QLatin1String("Today ")));
}

void TestWelcomeView::setEntries_nameWithAmpersand_takesNoKeyAndShowsAsItIs()
{
    // An ampersand in a name is not a key (Alt+J would open "Tom&Jerry", or
    // take Alt+F from the File menu; code review).
    view_->SetEntries({Entry(QStringLiteral("D:/漫畫/Tom&Jerry"), 0, 10)});
    Show();
    QAbstractButton* book = Books().first();
    QVERIFY2(QKeySequence::mnemonic(book->text()).isEmpty(), qPrintable(book->text()));
    QCOMPARE(book->accessibleName(), QStringLiteral("Tom&Jerry"));
    QSignalSpy open(view_, &WelcomeView::EntryRequested);
    QTest::keyClick(window_.get(), Qt::Key_J, Qt::AltModifier);
    QCOMPARE(open.count(), 0);
}

void TestWelcomeView::setEntries_none_saysSoWithoutTheWholeHistory()
{
    // 設計重點 2.7: nothing read yet (the first time).
    view_->SetEntries({});
    Show();
    QVERIFY(Books().isEmpty());
    auto* none = view_->findChild<QLabel*>(QStringLiteral("welcomeNoHistory"));
    QVERIFY(none->isVisible());
    QCOMPARE(none->text(), QStringLiteral("No reading history yet"));
    QVERIFY(!Button("welcomeAllHistory")->isVisible());

    view_->SetEntries({Entry(QStringLiteral("D:/漫畫/卷1"), 0, 10)});
    QCOMPARE(Books().size(), 1);
    QVERIFY(!none->isVisible());
    QVERIFY(Button("welcomeAllHistory")->isVisible());
}

void TestWelcomeView::setEntries_whileHidden_listedAsItShows()
{
    // The history changes as the pages are turned, the welcome screen
    // hidden: listed once it shows.
    view_->SetEntries({Entry(QStringLiteral("D:/漫畫/卷1"), 0, 10)});
    Show();
    view_->hide();
    view_->SetEntries(
        {Entry(QStringLiteral("D:/漫畫/卷2"), 0, 10), Entry(QStringLiteral("D:/漫畫/卷1"), 0, 10)});
    QCOMPARE(view_->GetListedLocations(),
             QList<VfsPath>{(VfsPath{QStringLiteral("D:/漫畫/卷1"), QString()})});
    view_->show();
    QCOMPARE(view_->GetListedLocations(),
             (QList<VfsPath>{VfsPath{QStringLiteral("D:/漫畫/卷2"), QString()},
                             VfsPath{QStringLiteral("D:/漫畫/卷1"), QString()}}));
}

void TestWelcomeView::setEntries_focusOnABook_staysAtItsPlace()
{
    // The history changed while it shows (deleted in the whole history).
    view_->SetEntries({Entry(QStringLiteral("D:/漫畫/卷1"), 0, 10),
                       Entry(QStringLiteral("D:/漫畫/卷2"), 0, 10),
                       Entry(QStringLiteral("D:/漫畫/卷3"), 0, 10)});
    Show();
    Books().at(1)->setFocus();
    view_->SetEntries(
        {Entry(QStringLiteral("D:/漫畫/卷1"), 0, 10), Entry(QStringLiteral("D:/漫畫/卷3"), 0, 10)});
    QTRY_COMPARE(QApplication::focusWidget(), static_cast<QWidget*>(Books().at(1)));
    view_->SetEntries({});
    QTRY_COMPARE(QApplication::focusWidget(), static_cast<QWidget*>(Button("welcomeOpenFolder")));
}

void TestWelcomeView::allHistoryKey_saidBesideItsLink()
{
    view_->SetEntries({Entry(QStringLiteral("D:/漫畫/卷1"), 0, 10)});
    QCOMPARE(Button("welcomeAllHistory")->text(), QStringLiteral("Reading History Manager…"));
    view_->SetAllHistoryKey(QKeySequence(QStringLiteral("Ctrl+H")));
    QCOMPARE(Button("welcomeAllHistory")->text(),
             QStringLiteral("Reading History Manager… (%1)")
                 .arg(QKeySequence(QStringLiteral("Ctrl+H")).toString(QKeySequence::NativeText)));
    view_->SetAllHistoryKey({});
    QCOMPARE(Button("welcomeAllHistory")->text(), QStringLiteral("Reading History Manager…"));
}

void TestWelcomeView::buttonsAndLinks_clicked_askForTheirActions()
{
    view_->SetEntries({Entry(QStringLiteral("D:/漫畫/卷1"), 0, 10)});
    Show();
    const QList<std::pair<const char*, void (WelcomeView::*)()>> asked{
        {"welcomeOpenFolder", &WelcomeView::OpenFolderRequested},
        {"welcomeOpenFile", &WelcomeView::OpenFileRequested},
        {"welcomeAllHistory", &WelcomeView::AllHistoryRequested},
        {"welcomeUserGuide", &WelcomeView::UserGuideRequested},
        {"welcomeShortcuts", &WelcomeView::ShortcutsRequested},
        {"welcomeSettings", &WelcomeView::SettingsRequested},
    };
    for (const auto& [name, signal] : asked) {
        QSignalSpy spy(view_, signal);
        Button(name)->click();
        QVERIFY2(spy.count() == 1, name);
        // With the keys, too: Enter.
        Button(name)->setFocus();
        QTest::keyClick(Button(name), Qt::Key_Return);
        QVERIFY2(spy.count() == 2, name);
    }
}

void TestWelcomeView::book_clickEnterOrSpace_asksToOpenIt()
{
    view_->SetEntries(
        {Entry(QStringLiteral("D:/漫畫/卷1"), 0, 10), Entry(QStringLiteral("D:/漫畫/卷2"), 3, 10)});
    Show();
    QSignalSpy open(view_, &WelcomeView::EntryRequested);
    const VfsPath second{QStringLiteral("D:/漫畫/卷2"), QString()};
    QAbstractButton* book = Books().at(1);
    QTest::mouseClick(book, Qt::LeftButton, {}, book->rect().center());
    QCOMPARE(open.count(), 1);
    QCOMPARE(open.last().first().value<VfsPath>(), second);
    book->setFocus();
    QTest::keyClick(book, Qt::Key_Return);
    QCOMPARE(open.count(), 2);
    QTest::keyClick(book, Qt::Key_Enter, Qt::KeypadModifier);
    QCOMPARE(open.count(), 3);
    QTest::keyClick(book, Qt::Key_Space);
    QCOMPARE(open.count(), 4);
    QCOMPARE(open.last().first().value<VfsPath>(), second);
}

void TestWelcomeView::tab_goesThroughButtonsBooksAndLinks()
{
    // 設計重點 2.3: the buttons, the books down the list, then the links.
    view_->SetEntries(
        {Entry(QStringLiteral("D:/漫畫/卷1"), 0, 10), Entry(QStringLiteral("D:/漫畫/卷2"), 0, 10)});
    Show();
    // Listed again (the history changed): still in their order.
    view_->SetEntries({Entry(QStringLiteral("D:/漫畫/卷3"), 0, 10),
                       Entry(QStringLiteral("D:/漫畫/卷1"), 0, 10),
                       Entry(QStringLiteral("D:/漫畫/卷2"), 0, 10)});
    Button("welcomeOpenFolder")->setFocus();
    QStringList order;
    for (int step = 0; step < 8; ++step) {
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
        QWidget* focus = QApplication::focusWidget();
        order << (focus->objectName() == QLatin1String("welcomeBook")
                      ? static_cast<QAbstractButton*>(focus)->text()
                      : focus->objectName());
    }
    QCOMPARE(order,
             (QStringList{QStringLiteral("welcomeOpenFile"), QStringLiteral("卷3"),
                          QStringLiteral("卷1"), QStringLiteral("卷2"),
                          QStringLiteral("welcomeAllHistory"), QStringLiteral("welcomeUserGuide"),
                          QStringLiteral("welcomeShortcuts"), QStringLiteral("welcomeSettings")}));
}

void TestWelcomeView::focus_givenToTheView_goesToOpenFolder()
{
    Show();
    view_->setFocus();
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(Button("welcomeOpenFolder")));
    QSignalSpy folder(view_, &WelcomeView::OpenFolderRequested);
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);
    QCOMPARE(folder.count(), 1);
}

void TestWelcomeView::contextMenu_none()
{
    // No location to act on: no menu, as before M30.
    Show();
    const QPoint pos(10, 10);
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, view_->viewport()->mapToGlobal(pos));
    QApplication::sendEvent(view_->viewport(), &event);
    QApplication::processEvents();
    QVERIFY(QApplication::activePopupWidget() == nullptr);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestWelcomeView)
#include "test_WelcomeView.moc"
