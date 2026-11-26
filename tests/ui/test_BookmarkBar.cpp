#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDir>
#include <QDrag>
#include <QDropEvent>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QWindow>

#include <algorithm>
#include <memory>

#include "FakeBookmarkPrompts.h"
#include "library/BookmarkStore.h"
#include "ui/BookmarkBar.h"
#include "ui/BookmarkBubble.h"
#include "ui/BookmarkTreeModel.h"

namespace tsuzuku {

namespace {

using Id = BookmarkStore::Id;

VfsPath Book(const QString& name)
{
    return VfsPath{QStringLiteral("D:/漫畫/") + name, QString()};
}

}  // namespace

class TestBookmarkBar : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void construct_items_aButtonEachInOrder();
    void click_bookmark_asksToOpenIt();
    void folder_menu_listsItsItemsAndFolders();
    void folder_emptyMenu_saysSo();
    void narrow_whatDoesNotFit_isInMore();
    void wide_everythingFits_noMore();
    void more_narrow_oneIconThatOpensItsMenu();
    void more_rightClickInItsMenu_opensNoBookmark();
    void more_clickedWithItsMenuOpen_closesItOnly();
    void more_menuClosed_notShownPressed();
    void construct_noBookmarks_showsTheHint();
    void storeChanged_addedRenamedMovedRemoved_buttonsFollow();
    void button_longName_isCutAndTheTooltipHasItAll();
    void button_nameWithAmpersand_isNotAnAccelerator();
    void contextMenu_onBookmark_openEditDeleteThenTheWindows();
    void contextMenu_open_asksToOpenTheBookmark();
    void contextMenu_edit_showsTheBubbleBelowTheButton();
    void contextMenu_delete_removesTheBookmarkAtOnce();
    void contextMenu_onFolder_openRenameDelete();
    void contextMenu_openFolder_dropsItsMenuDown();
    void contextMenu_renameFolder_asksTheName();
    void contextMenu_deleteFolder_askedWhenNotEmpty();
    void contextMenu_newFolder_inTheFolderAfterTheBookmarkOrAtTheEnd();
    void contextMenu_outsideTheButtons_theBarsMenu();
    void contextMenu_inAFolderMenu_itsItemsMenu();
    void click_folder_dropsItsMenuDown();
    void doubleClick_bookmark_opensItOnce();
    void button_pressMovedALittle_isAClick();
    void button_releasedOffIt_isNoClick();
    void drag_movedFarEnough_startsADragNotAClick();
    void drop_betweenButtons_goesThere();
    void drop_afterTheButtons_goesAfterTheLast();
    void drop_ontoAFolder_goesIntoIt();
    void drop_aFolderOntoItself_isRefused();
    void drop_fromAFolder_comesOntoTheBar();
    void dragEnter_otherData_isRefused();
    void dragMove_overAFolderOrBetween_showsWhereItGoes();
    void folder_menuOpenedAgain_keepsOneSubmenuEach();
    void contextMenu_menuKeyInAFolderMenu_isTheChosenItems();
    void contextMenu_folderInAMenuWithItsSubmenuOpen_isTheFoldersMenu();
    void contextMenu_blankOfASubmenuOverItsMenu_noItemsMenu();
    void dragEnter_anotherProgram_isRefused();
    void contextMenu_editInTheWindowsMenu_atTheMouse();
    void contextMenu_editWithTheBarHidden_aClickWhereItWasPassesOn();
    void menuDrop_betweenItems_goesThere();
    void menuDrop_ontoAFolderItem_goesIntoItAndOpensIt();
    void menuDrop_aFolderIntoItselfOrItsFolders_isRefused();
    void menuDrop_emptyFolder_goesIntoIt();
    void menuDrop_inMore_countsFromTheFirstHidden();
    void menuDrop_windowsBookmarksMenu_countsItsBookmarksOnly();
    void menuDrop_secondColumn_goesAmongItsItems();
    void menuDragMove_betweenItems_showsALine();
    void menuDrag_movedFarEnough_dragsTheItemAndClosesTheMenus();
    void menuDrag_pressMovedALittle_isAClick();
    void menuDrag_fromASubmenu_itAndItsMenuStayOpenUntilItEnds();

private:
    // The visible buttons' texts, left to right.
    QStringList ShownTexts() const;
    QList<QToolButton*> Buttons() const
    {
        QList<QToolButton*> buttons;
        for (QToolButton* button :
             bar_->findChildren<QToolButton*>(QStringLiteral("bookmarkButton"))) {
            if (!button->isHidden()) {
                buttons << button;
            }
        }
        std::sort(buttons.begin(), buttons.end(),
                  [](const QToolButton* a, const QToolButton* b) { return a->x() < b->x(); });
        return buttons;
    }
    QToolButton* More() const
    {
        return bar_->findChild<QToolButton*>(QStringLiteral("bookmarkMoreButton"));
    }
    QMenu* MoreMenu() const { return bar_->findChild<QMenu*>(QStringLiteral("bookmarkMoreMenu")); }
    // A bar of width, shown off screen.
    void ShowBar(int width);
    // The context menu of a right click at pos of widget, open (closed by
    // the caller); null when none opened.
    QMenu* RightClick(QWidget* widget, const QPoint& pos);
    // The action called text of the context menu at pos of widget, as a
    // click does: the menu closed, then the action.
    void Choose(QWidget* widget, const QPoint& pos, const QString& text);
    void Choose(QWidget* widget, const QString& text)
    {
        Choose(widget, widget->rect().center(), text);
    }
    static QStringList TextsOf(const QMenu* menu);
    static QAction* ActionOf(const QMenu* menu, const QString& text);
    // The names of the items in folder, in order.
    QStringList StoreNames(Id folder) const;
    // Items ids dragged into the bar to pos (in it): entered, moved, and
    // dropped; whether the drop was taken there.
    bool DragTo(const QList<Id>& ids, const QPoint& pos);
    // The middle of the bar's button of row, in the bar.
    QPoint MiddleOf(int row) const { return Buttons().at(row)->geometry().center(); }
    // Items ids dragged into menu to pos (in it), as DragTo().
    static bool DragToMenu(QMenu* menu, const QList<Id>& ids, const QPoint& pos);
    // The menu of the folder's button of row, open (closed by the caller).
    QMenu* OpenMenuOf(int row) const;
    // Where in item index of menu: its upper quarter (a drop goes before
    // it), its middle (into a folder), its lower quarter (after it).
    static QPoint UpperOf(const QMenu* menu, int index);
    static QPoint MiddleOf(const QMenu* menu, int index);
    static QPoint LowerOf(const QMenu* menu, int index);

    std::unique_ptr<QTemporaryDir> dir_;
    std::unique_ptr<BookmarkStore> store_;
    std::unique_ptr<FakeBookmarkPrompts> prompts_;
    std::unique_ptr<BookmarkBar> bar_;
};

void TestBookmarkBar::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    store_ = std::make_unique<BookmarkStore>(dir_->filePath(QStringLiteral("bookmarks.json")));
    store_->Load();
    prompts_ = std::make_unique<FakeBookmarkPrompts>();
}

void TestBookmarkBar::cleanup()
{
    bar_.reset();
    prompts_.reset();
    store_.reset();
    dir_.reset();
}

void TestBookmarkBar::ShowBar(int width)
{
    bar_ = std::make_unique<BookmarkBar>(*store_, *prompts_);
    bar_->setAttribute(Qt::WA_DontShowOnScreen);
    bar_->resize(width, bar_->sizeHint().height());
    bar_->show();
}

QStringList TestBookmarkBar::ShownTexts() const
{
    QStringList texts;
    for (const QToolButton* button : Buttons()) {
        texts << button->text();
    }
    return texts;
}

void TestBookmarkBar::construct_items_aButtonEachInOrder()
{
    // docs/milestones/M18-bookmarks.md, 圖 2: the items at the top of the
    // bookmarks, left to right.
    store_->AddBookmark(QStringLiteral("作品A"), Book(QStringLiteral("作品A")), std::nullopt,
                        BookmarkStore::kBar);
    store_->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    store_->AddBookmark(
        QStringLiteral("第01卷"), Book(QStringLiteral("第01卷.zip")),
        BookmarkStore::Page{QStringLiteral("045.jpg"), 44, BookmarkStore::Mode::Preview},
        BookmarkStore::kBar);
    ShowBar(800);
    QCOMPARE(ShownTexts(), (QStringList{QStringLiteral("作品A"), QStringLiteral("連載中"),
                                        QStringLiteral("第01卷")}));
    QVERIFY(!More()->isVisible());
    QVERIFY(!bar_->findChild<QLabel*>(QStringLiteral("bookmarkHint"))->isVisible());
    // Each with an icon: a folder's is not a bookmark's.
    const QList<QToolButton*> buttons = Buttons();
    for (const QToolButton* button : buttons) {
        QVERIFY(!button->icon().isNull());
    }
    QVERIFY(buttons.at(1)->menu() != nullptr);  // the folder drops a menu
    QVERIFY(buttons.at(0)->menu() == nullptr);
}

void TestBookmarkBar::click_bookmark_asksToOpenIt()
{
    const Id id = store_->AddBookmark(QStringLiteral("作品A"), Book(QStringLiteral("作品A")),
                                      std::nullopt, BookmarkStore::kBar);
    ShowBar(800);
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    QTest::mouseClick(Buttons().at(0), Qt::LeftButton);
    QCOMPARE(open.count(), 1);
    QCOMPARE(open.at(0).at(0).value<Id>(), id);
}

void TestBookmarkBar::folder_menu_listsItsItemsAndFolders()
{
    const Id folder = store_->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    const Id inside = store_->AddBookmark(QStringLiteral("第03卷"),
                                          Book(QStringLiteral("第03卷.zip")), std::nullopt, folder);
    const Id sub = store_->AddFolder(QStringLiteral("番外篇"), folder);
    const Id deep = store_->AddBookmark(QStringLiteral("特別篇"),
                                        Book(QStringLiteral("特別篇.zip")), std::nullopt, sub);
    ShowBar(800);
    QMenu* menu = Buttons().at(0)->menu();
    emit menu->aboutToShow();  // filled as it opens
    const QList<QAction*> actions = menu->actions();
    QCOMPARE(actions.size(), 2);
    QCOMPARE(actions.at(0)->text(), QStringLiteral("第03卷"));
    QCOMPARE(actions.at(1)->text(), QStringLiteral("番外篇"));
    QVERIFY(actions.at(1)->menu() != nullptr);
    QCOMPARE(actions.at(1)->menu()->actions().at(0)->text(), QStringLiteral("特別篇"));

    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    actions.at(0)->trigger();
    actions.at(1)->menu()->actions().at(0)->trigger();
    QCOMPARE(open.count(), 2);
    QCOMPARE(open.at(0).at(0).value<Id>(), inside);
    QCOMPARE(open.at(1).at(0).value<Id>(), deep);
}

void TestBookmarkBar::folder_emptyMenu_saysSo()
{
    store_->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    ShowBar(800);
    QMenu* menu = Buttons().at(0)->menu();
    emit menu->aboutToShow();
    QCOMPARE(menu->actions().size(), 1);
    QCOMPARE(menu->actions().at(0)->text(), QStringLiteral("(Empty)"));
    QVERIFY(!menu->actions().at(0)->isEnabled());
}

void TestBookmarkBar::narrow_whatDoesNotFit_isInMore()
{
    // At the right end, » holds the items that do not fit, in their order.
    QStringList names;
    for (int i = 1; i <= 12; ++i) {
        const QString name = QStringLiteral("作品%1").arg(i, 2, 10, QLatin1Char('0'));
        names << name;
        store_->AddBookmark(name, Book(name), std::nullopt, BookmarkStore::kBar);
    }
    ShowBar(300);
    const QStringList shown = ShownTexts();
    QVERIFY(!shown.isEmpty());
    QVERIFY(shown.size() < names.size());
    QCOMPARE(shown, names.mid(0, shown.size()));  // the first ones
    QVERIFY(More()->isVisible());
    // Nothing under ».
    QVERIFY(Buttons().last()->geometry().right() < More()->geometry().left());
    QMenu* menu = MoreMenu();
    emit menu->aboutToShow();
    QStringList hidden;
    for (const QAction* action : menu->actions()) {
        hidden << action->text();
    }
    QCOMPARE(hidden, names.mid(shown.size()));
}

void TestBookmarkBar::more_narrow_oneIconThatOpensItsMenu()
{
    // M18-05: one icon as large as the buttons', no arrow of a menu beside
    // it; opens its menu when clicked, as a button's.
    for (int i = 0; i < 6; ++i) {
        const QString name = QStringLiteral("作品%1").arg(i);
        store_->AddBookmark(name, Book(name), std::nullopt, BookmarkStore::kBar);
    }
    ShowBar(250);
    QVERIFY(More()->isVisible());
    QCOMPARE(More()->menu(), MoreMenu());
    QVERIFY(More()->text().isEmpty() || More()->toolButtonStyle() == Qt::ToolButtonIconOnly);
    QVERIFY(!More()->icon().isNull());
    QCOMPARE(More()->iconSize(), Buttons().at(0)->iconSize());
    // Drawn as the same button without a menu: no arrow.
    QToolButton plain(bar_.get());
    plain.setAutoRaise(true);
    plain.setFocusPolicy(Qt::NoFocus);
    plain.setToolButtonStyle(Qt::ToolButtonIconOnly);
    plain.setIcon(More()->icon());
    plain.setIconSize(More()->iconSize());
    plain.setGeometry(More()->geometry());
    QCOMPARE(More()->sizeHint(), plain.sizeHint());
    QCOMPARE(More()->grab().toImage(), plain.grab().toImage());
    // Closed from a timer: Qt may wait in a loop of its own while it is
    // open, or not.
    QMenu* opened = nullptr;
    QTimer closer;
    closer.setInterval(10);
    connect(&closer, &QTimer::timeout, this, [&opened, &closer] {
        if (auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
            opened = popup;
            closer.stop();
            popup->close();
        }
    });
    closer.start();
    QTest::mouseClick(More(), Qt::LeftButton);
    QTRY_COMPARE(opened, MoreMenu());
    QVERIFY(!TextsOf(opened).isEmpty());
    QVERIFY(!More()->isDown());
}

void TestBookmarkBar::wide_everythingFits_noMore()
{
    for (int i = 1; i <= 12; ++i) {
        const QString name = QStringLiteral("作品%1").arg(i);
        store_->AddBookmark(name, Book(name), std::nullopt, BookmarkStore::kBar);
    }
    ShowBar(300);
    QVERIFY(More()->isVisible());
    bar_->resize(4000, bar_->height());  // the window made wider
    QCOMPARE(ShownTexts().size(), 12);
    QVERIFY(!More()->isVisible());
}

void TestBookmarkBar::construct_noBookmarks_showsTheHint()
{
    // How to add a bookmark, where the bookmarks will be.
    ShowBar(800);
    const QLabel* hint = bar_->findChild<QLabel*>(QStringLiteral("bookmarkHint"));
    QVERIFY(hint->isVisible());
    QVERIFY(!hint->text().isEmpty());
    QVERIFY(Buttons().isEmpty());
    QVERIFY(bar_->sizeHint().height() > 0);
}

void TestBookmarkBar::storeChanged_addedRenamedMovedRemoved_buttonsFollow()
{
    const Id a = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                                     BookmarkStore::kBar);
    ShowBar(800);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    QTRY_COMPARE(ShownTexts(), (QStringList{QStringLiteral("A"), QStringLiteral("B")}));
    store_->Rename(a, QStringLiteral("甲"));
    QTRY_COMPARE(ShownTexts(), (QStringList{QStringLiteral("甲"), QStringLiteral("B")}));
    store_->Move(a, BookmarkStore::kBar, -1);
    QTRY_COMPARE(ShownTexts(), (QStringList{QStringLiteral("B"), QStringLiteral("甲")}));
    store_->Remove(a);
    QTRY_COMPARE(ShownTexts(), QStringList{QStringLiteral("B")});
}

void TestBookmarkBar::button_longName_isCutAndTheTooltipHasItAll()
{
    const QString name = QStringLiteral("とても長いタイトルの漫画 第01巻 (完全版) 特装版");
    store_->AddBookmark(
        name, Book(QStringLiteral("long.zip")),
        BookmarkStore::Page{QStringLiteral("045.jpg"), 44, BookmarkStore::Mode::Preview},
        BookmarkStore::kBar);
    ShowBar(1600);
    const QToolButton* button = Buttons().at(0);
    QVERIFY(button->text() != name);
    QVERIFY(button->text().endsWith(QChar(0x2026)));  // …
    QVERIFY(button->toolTip().startsWith(name + u'\n'));
    // The page, after its book.
    QVERIFY2(button->toolTip().endsWith(QStringLiteral("long.zip") + QDir::separator() +
                                        QStringLiteral("045.jpg")),
             qPrintable(button->toolTip()));
}

void TestBookmarkBar::button_nameWithAmpersand_isNotAnAccelerator()
{
    store_->AddBookmark(QStringLiteral("A&B"), Book(QStringLiteral("A&B")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    QCOMPARE(Buttons().at(0)->text(), QStringLiteral("A&&B"));
}

QMenu* TestBookmarkBar::RightClick(QWidget* widget, const QPoint& pos)
{
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, widget->mapToGlobal(pos));
    QApplication::sendEvent(widget, &event);
    QMenu* menu = nullptr;
    if (!QTest::qWaitFor([&menu] {
            menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            return menu != nullptr && menu->objectName() == QLatin1String("bookmarkBarMenu");
        })) {
        return nullptr;
    }
    return menu;
}

void TestBookmarkBar::Choose(QWidget* widget, const QPoint& pos, const QString& text)
{
    QMenu* menu = RightClick(widget, pos);
    QVERIFY(menu != nullptr);
    QAction* action = ActionOf(menu, text);
    QVERIFY2(action != nullptr, qPrintable(TextsOf(menu).join(u',')));
    // Deleted later, once closed: the action still there.
    menu->close();
    action->trigger();
}

QStringList TestBookmarkBar::TextsOf(const QMenu* menu)
{
    QStringList texts;
    for (const QAction* action : menu->actions()) {
        texts << (action->isSeparator() ? QStringLiteral("-") : action->text());
    }
    return texts;
}

QAction* TestBookmarkBar::ActionOf(const QMenu* menu, const QString& text)
{
    for (QAction* action : menu->actions()) {
        if (action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

QStringList TestBookmarkBar::StoreNames(Id folder) const
{
    QStringList names;
    for (const BookmarkStore::Item& item : store_->Find(folder)->children) {
        names << item.name;
    }
    return names;
}

void TestBookmarkBar::contextMenu_onBookmark_openEditDeleteThenTheWindows()
{
    // docs/milestones/M18-bookmarks.md, 書籤列: as in Chrome; the window's
    // actions at the end (the bookmark manager, showing the bar).
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    bar_->SetMenuActions({new QAction(QStringLiteral("Manager"), bar_.get()),
                          new QAction(QStringLiteral("Show"), bar_.get())});
    QToolButton* button = Buttons().at(0);
    QMenu* menu = RightClick(button, button->rect().center());
    QVERIFY(menu != nullptr);
    QCOMPARE(TextsOf(menu), (QStringList{QStringLiteral("&Open"), QStringLiteral("&Edit…"),
                                         QStringLiteral("&Delete"), QStringLiteral("-"),
                                         QStringLiteral("&New Folder…"), QStringLiteral("-"),
                                         QStringLiteral("Manager"), QStringLiteral("Show")}));
    menu->close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
}

void TestBookmarkBar::contextMenu_open_asksToOpenTheBookmark()
{
    const Id a = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                                     BookmarkStore::kBar);
    ShowBar(800);
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    Choose(Buttons().at(0), QStringLiteral("&Open"));
    QCOMPARE(open.count(), 1);
    QCOMPARE(open[0][0].value<Id>(), a);
}

void TestBookmarkBar::contextMenu_edit_showsTheBubbleBelowTheButton()
{
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    const QToolButton* button = Buttons().at(0);
    const QPoint below = button->mapToGlobal(QPoint(0, button->height()));
    Choose(Buttons().at(0), QStringLiteral("&Edit…"));
    auto* bubble = bar_->findChild<BookmarkBubble*>();
    QVERIFY(bubble != nullptr);
    QTRY_VERIFY(bubble->isVisible());
    QCOMPARE(bubble->findChild<QLabel*>(QStringLiteral("bookmarkTitle"))->text(),
             QStringLiteral("Edit Bookmark"));
    // Its left edge at the button's, below it (not at the mouse, the middle
    // of the button). Within the frame of 2 pixels that the offscreen
    // platform puts around a window placed before it is shown.
    const QPoint off = bubble->pos() - below;
    QVERIFY2(off.x() >= 0 && off.x() <= 2 && off.y() >= 0 && off.y() <= 2,
             qPrintable(QStringLiteral("%1,%2 for %3,%4")
                            .arg(bubble->x())
                            .arg(bubble->y())
                            .arg(below.x())
                            .arg(below.y())));
    bubble->close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
}

void TestBookmarkBar::contextMenu_delete_removesTheBookmarkAtOnce()
{
    const Id a = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                                     BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    Choose(Buttons().at(0), QStringLiteral("&Delete"));
    QVERIFY(store_->Find(a) == nullptr);
    QVERIFY(prompts_->asked_to_delete.isEmpty());
    QCOMPARE(ShownTexts(), QStringList{QStringLiteral("B")});
}

void TestBookmarkBar::contextMenu_onFolder_openRenameDelete()
{
    store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    ShowBar(800);
    QToolButton* button = Buttons().at(0);
    QMenu* menu = RightClick(button, button->rect().center());
    QVERIFY(menu != nullptr);
    QCOMPARE(TextsOf(menu), (QStringList{QStringLiteral("&Open"), QStringLiteral("&Rename…"),
                                         QStringLiteral("&Delete"), QStringLiteral("-"),
                                         QStringLiteral("&New Folder…")}));
    menu->close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
}

void TestBookmarkBar::contextMenu_openFolder_dropsItsMenuDown()
{
    const Id folder = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, folder);
    ShowBar(800);
    QToolButton* button = Buttons().at(0);
    // The menu waits in a loop of its own until it closes: closed from there.
    QMenu* dropped = nullptr;
    QTimer closer;
    closer.setInterval(10);
    connect(&closer, &QTimer::timeout, this, [&dropped, &closer] {
        if (auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
            dropped = popup;
            closer.stop();
            popup->close();
        }
    });
    Choose(button, QStringLiteral("&Open"));
    closer.start();
    QTRY_VERIFY(dropped != nullptr);
    QCOMPARE(dropped, button->menu());
    QCOMPARE(TextsOf(dropped), QStringList{QStringLiteral("C")});
}

void TestBookmarkBar::contextMenu_renameFolder_asksTheName()
{
    const Id folder = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    ShowBar(800);
    prompts_->name = QStringLiteral("新名稱");
    Choose(Buttons().at(0), QStringLiteral("&Rename…"));
    QCOMPARE(prompts_->titles, QStringList{QStringLiteral("Rename Folder")});
    QCOMPARE(prompts_->initials, QStringList{QStringLiteral("F")});
    QCOMPARE(store_->Find(folder)->name, QStringLiteral("新名稱"));
    // Cancelled: as it was.
    prompts_->name.reset();
    Choose(Buttons().at(0), QStringLiteral("&Rename…"));
    QCOMPARE(prompts_->initials.last(), QStringLiteral("新名稱"));
    QCOMPARE(store_->Find(folder)->name, QStringLiteral("新名稱"));
}

void TestBookmarkBar::contextMenu_deleteFolder_askedWhenNotEmpty()
{
    const Id folder = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, folder);
    const Id empty = store_->AddFolder(QStringLiteral("E"), BookmarkStore::kBar);
    ShowBar(800);
    Choose(Buttons().at(0), QStringLiteral("&Delete"));
    QCOMPARE(prompts_->asked_to_delete, QStringList{QStringLiteral("F")});
    QVERIFY(store_->Find(folder) != nullptr);
    prompts_->confirm = true;
    Choose(Buttons().at(0), QStringLiteral("&Delete"));
    QVERIFY(store_->Find(folder) == nullptr);
    // An empty one: not asked.
    QCOMPARE(ShownTexts(), QStringList{QStringLiteral("E")});
    Choose(Buttons().at(0), QStringLiteral("&Delete"));
    QCOMPARE(prompts_->asked_to_delete.size(), 2);
    QVERIFY(store_->Find(empty) == nullptr);
}

void TestBookmarkBar::contextMenu_newFolder_inTheFolderAfterTheBookmarkOrAtTheEnd()
{
    // On a bookmark: after it, beside it. On a folder: in it, at its end
    // (M18-03; as Chrome's). Beside the buttons: at the end of the bar.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    prompts_->name = QStringLiteral("X");
    Choose(Buttons().at(0), QStringLiteral("&New Folder…"));
    QCOMPARE(prompts_->titles, QStringList{QStringLiteral("New Folder")});
    QCOMPARE(prompts_->initials, QStringList{QStringLiteral("New Folder")});
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("X"), QStringLiteral("B")}));
    // Beside the buttons: at the end.
    prompts_->name = QStringLiteral("Y");
    const QPoint beside(bar_->width() - 10, bar_->height() / 2);
    QVERIFY(bar_->childAt(beside) == nullptr);
    Choose(bar_.get(), beside, QStringLiteral("&New Folder…"));
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("X"), QStringLiteral("B"),
                          QStringLiteral("Y")}));
    // On the folder X: in it.
    prompts_->name = QStringLiteral("Z");
    Choose(Buttons().at(1), QStringLiteral("&New Folder…"));
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("X"), QStringLiteral("B"),
                          QStringLiteral("Y")}));
    QCOMPARE(StoreNames(store_->GetBar().children.at(1).id), QStringList{QStringLiteral("Z")});
}

void TestBookmarkBar::contextMenu_outsideTheButtons_theBarsMenu()
{
    // No bookmarks: on the hint.
    ShowBar(800);
    bar_->SetMenuActions({new QAction(QStringLiteral("Manager"), bar_.get())});
    auto* hint = bar_->findChild<QLabel*>(QStringLiteral("bookmarkHint"));
    QVERIFY(hint->isVisible());
    QMenu* menu = RightClick(hint, hint->rect().center());
    QVERIFY(menu != nullptr);
    QCOMPARE(TextsOf(menu), (QStringList{QStringLiteral("&New Folder…"), QStringLiteral("-"),
                                         QStringLiteral("Manager")}));
    menu->close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
}

void TestBookmarkBar::contextMenu_inAFolderMenu_itsItemsMenu()
{
    // As in Chrome: an item in a folder's menu too.
    const Id folder = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    const Id c =
        store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, folder);
    store_->AddFolder(QStringLiteral("G"), folder);
    ShowBar(800);
    QMenu* dropped = Buttons().at(0)->menu();
    emit dropped->aboutToShow();  // filled, as when it drops down
    dropped->adjustSize();
    const QList<QAction*> items = dropped->actions();
    QCOMPARE(items.size(), 2);
    QMenu* menu = RightClick(dropped, dropped->actionGeometry(items.at(0)).center());
    QVERIFY(menu != nullptr);
    QCOMPARE(TextsOf(menu), (QStringList{QStringLiteral("&Open"), QStringLiteral("&Edit…"),
                                         QStringLiteral("&Delete"), QStringLiteral("-"),
                                         QStringLiteral("&New Folder…")}));
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    QAction* open_action = ActionOf(menu, QStringLiteral("&Open"));
    menu->close();
    open_action->trigger();
    QCOMPARE(open.count(), 1);
    QCOMPARE(open[0][0].value<Id>(), c);
    // A folder in it: no Open (it opens as a submenu); a new folder goes
    // in it (M18-03). Last: the bar made again, the menu goes.
    menu = RightClick(dropped, dropped->actionGeometry(items.at(1)).center());
    QVERIFY(menu != nullptr);
    QCOMPARE(TextsOf(menu), (QStringList{QStringLiteral("&Rename…"), QStringLiteral("&Delete"),
                                         QStringLiteral("-"), QStringLiteral("&New Folder…")}));
    prompts_->name = QStringLiteral("X");
    QAction* new_folder = ActionOf(menu, QStringLiteral("&New Folder…"));
    menu->close();
    new_folder->trigger();
    QCOMPARE(StoreNames(folder), (QStringList{QStringLiteral("C"), QStringLiteral("G")}));
    QCOMPARE(StoreNames(store_->Find(folder)->children.at(1).id), QStringList{QStringLiteral("X")});
}

bool TestBookmarkBar::DragTo(const QList<Id>& ids, const QPoint& pos)
{
    const std::unique_ptr<QMimeData> data(BookmarkTreeModel::MimeOf(ids));
    QDragEnterEvent enter(QPointF(pos), Qt::MoveAction, data.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bar_.get(), &enter);
    if (!enter.isAccepted()) {
        return false;
    }
    QDragMoveEvent move(QPointF(pos), Qt::MoveAction, data.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bar_.get(), &move);
    if (!move.isAccepted()) {
        QDragLeaveEvent leave;
        QApplication::sendEvent(bar_.get(), &leave);
        return false;
    }
    QDropEvent drop(QPointF(pos), Qt::MoveAction, data.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bar_.get(), &drop);
    return drop.isAccepted();
}

bool TestBookmarkBar::DragToMenu(QMenu* menu, const QList<Id>& ids, const QPoint& pos)
{
    const std::unique_ptr<QMimeData> data(BookmarkTreeModel::MimeOf(ids));
    QDragEnterEvent enter(QPointF(pos), Qt::MoveAction, data.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(menu, &enter);
    if (!enter.isAccepted()) {
        return false;
    }
    QDragMoveEvent move(QPointF(pos), Qt::MoveAction, data.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(menu, &move);
    if (!move.isAccepted()) {
        QDragLeaveEvent leave;
        QApplication::sendEvent(menu, &leave);
        return false;
    }
    QDropEvent drop(QPointF(pos), Qt::MoveAction, data.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(menu, &drop);
    return drop.isAccepted();
}

QMenu* TestBookmarkBar::OpenMenuOf(int row) const
{
    QToolButton* button = Buttons().at(row);
    QMenu* menu = button->menu();
    menu->popup(button->mapToGlobal(QPoint(0, button->height())));  // filled as it opens
    return QTest::qWaitFor([menu] { return menu->isVisible(); }) ? menu : nullptr;
}

QPoint TestBookmarkBar::UpperOf(const QMenu* menu, int index)
{
    const QRect area = menu->actionGeometry(menu->actions().at(index));
    return {area.center().x(), area.top() + 2};
}

QPoint TestBookmarkBar::MiddleOf(const QMenu* menu, int index)
{
    return menu->actionGeometry(menu->actions().at(index)).center();
}

QPoint TestBookmarkBar::LowerOf(const QMenu* menu, int index)
{
    const QRect area = menu->actionGeometry(menu->actions().at(index));
    return {area.center().x(), area.bottom() - 2};
}

void TestBookmarkBar::click_folder_dropsItsMenuDown()
{
    // When let go (a press may be a drag).
    const Id folder = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, folder);
    ShowBar(800);
    QToolButton* button = Buttons().at(0);
    // The menu waits in a loop of its own until it closes: closed from there.
    QMenu* dropped = nullptr;
    QTimer closer;
    closer.setInterval(10);
    connect(&closer, &QTimer::timeout, this, [&dropped, &closer] {
        if (auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
            dropped = popup;
            closer.stop();
            popup->close();
        }
    });
    closer.start();
    QTest::mouseClick(button, Qt::LeftButton);
    QCOMPARE(dropped, button->menu());
    QCOMPARE(TextsOf(dropped), QStringList{QStringLiteral("C")});
    QVERIFY(!button->isDown());
}

void TestBookmarkBar::doubleClick_bookmark_opensItOnce()
{
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    QToolButton* button = Buttons().at(0);
    // A double click is a click, the double click and a release; QTest
    // sends the double click only.
    QTest::mouseClick(button, Qt::LeftButton);
    QTest::mouseDClick(button, Qt::LeftButton);
    QTest::mouseRelease(button, Qt::LeftButton);
    QCOMPARE(open.count(), 1);
}

void TestBookmarkBar::button_pressMovedALittle_isAClick()
{
    const Id a = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                                     BookmarkStore::kBar);
    ShowBar(800);
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    QToolButton* button = Buttons().at(0);
    const QPoint from = button->rect().center();
    QTest::mousePress(button, Qt::LeftButton, {}, from);
    QVERIFY(button->isDown());  // looks pressed
    QTest::mouseMove(button, from + QPoint(1, 1));
    QTest::mouseRelease(button, Qt::LeftButton, {}, from + QPoint(1, 1));
    QCOMPARE(open.count(), 1);
    QCOMPARE(open[0][0].value<Id>(), a);
    QVERIFY(!button->isDown());
}

void TestBookmarkBar::button_releasedOffIt_isNoClick()
{
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    QToolButton* button = Buttons().at(0);
    QTest::mousePress(button, Qt::LeftButton, {}, button->rect().center());
    QTest::mouseRelease(button, Qt::LeftButton, {}, QPoint(-5, button->height() / 2));
    QCOMPARE(open.count(), 0);
    QVERIFY(!button->isDown());
}

void TestBookmarkBar::drag_movedFarEnough_startsADragNotAClick()
{
    const Id a = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                                     BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    QToolButton* button = Buttons().at(0);
    // A drag may wait in a loop of its own: looked at and cancelled from
    // there; else looked at once it is over (deleted later).
    QList<Id> dragged;
    QTimer watcher;
    watcher.setInterval(10);
    connect(&watcher, &QTimer::timeout, this, [this, &dragged, &watcher] {
        if (const auto* drag = bar_->findChild<QDrag*>()) {
            dragged = BookmarkTreeModel::IdsOf(drag->mimeData());
            watcher.stop();
            QDrag::cancel();
        }
    });
    watcher.start();
    const QPoint from = button->rect().center();
    QTest::mousePress(button, Qt::LeftButton, {}, from);
    QTest::mouseMove(button, from + QPoint(QApplication::startDragDistance() + 2, 0));
    watcher.stop();
    if (const auto* drag = bar_->findChild<QDrag*>(); drag != nullptr && dragged.isEmpty()) {
        dragged = BookmarkTreeModel::IdsOf(drag->mimeData());
    }
    QCOMPARE(dragged, QList<Id>{a});
    QTest::mouseRelease(button, Qt::LeftButton, {}, from);
    QCOMPARE(open.count(), 0);
    QVERIFY(!button->isDown());
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("B")}));
}

void TestBookmarkBar::drop_betweenButtons_goesThere()
{
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    const Id c = store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt,
                                     BookmarkStore::kBar);
    ShowBar(800);
    // On the left half of B: before it.
    const QRect b = Buttons().at(1)->geometry();
    QVERIFY(DragTo({c}, QPoint(b.left() + 2, b.center().y())));
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("B")}));
    // On the right half of C: after it, A from before it.
    const Id a = store_->GetBar().children.at(0).id;
    const QRect after_c = Buttons().at(1)->geometry();
    QVERIFY(DragTo({a}, QPoint(after_c.right() - 2, after_c.center().y())));
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("C"), QStringLiteral("A"), QStringLiteral("B")}));
}

void TestBookmarkBar::drop_afterTheButtons_goesAfterTheLast()
{
    const Id a = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                                     BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    const QRect b = Buttons().at(1)->geometry();
    QVERIFY(DragTo({a}, QPoint(b.right() + 30, b.center().y())));
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("B"), QStringLiteral("A")}));
}

void TestBookmarkBar::drop_ontoAFolder_goesIntoIt()
{
    // On the middle half of its button: at its end.
    const Id a = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                                     BookmarkStore::kBar);
    const Id folder = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, folder);
    ShowBar(800);
    QVERIFY(DragTo({a}, MiddleOf(1)));
    QCOMPARE(StoreNames(BookmarkStore::kBar), QStringList{QStringLiteral("F")});
    QCOMPARE(StoreNames(folder), (QStringList{QStringLiteral("C"), QStringLiteral("A")}));
}

void TestBookmarkBar::drop_aFolderOntoItself_isRefused()
{
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    const Id folder = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    ShowBar(800);
    QVERIFY(!DragTo({folder}, MiddleOf(1)));
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("F")}));
    // Beside a button it goes.
    const QRect a = Buttons().at(0)->geometry();
    QVERIFY(DragTo({folder}, QPoint(a.left() + 1, a.center().y())));
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("F"), QStringLiteral("A")}));
}

void TestBookmarkBar::drop_fromAFolder_comesOntoTheBar()
{
    // As from the bookmark manager, or a folder's item.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    const Id folder = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    const Id c =
        store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, folder);
    ShowBar(800);
    const QRect a = Buttons().at(0)->geometry();
    QVERIFY(DragTo({c}, QPoint(a.left() + 1, a.center().y())));
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("C"), QStringLiteral("A"), QStringLiteral("F")}));
    QVERIFY(StoreNames(folder).isEmpty());
}

void TestBookmarkBar::dragEnter_otherData_isRefused()
{
    // Files, text: not bookmarks.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    QMimeData data;
    data.setText(QStringLiteral("A"));
    data.setUrls({QUrl::fromLocalFile(QDir::tempPath())});
    QDragEnterEvent enter(QPointF(MiddleOf(0)), Qt::CopyAction | Qt::MoveAction, &data,
                          Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bar_.get(), &enter);
    QVERIFY(!enter.isAccepted());
}

void TestBookmarkBar::dragMove_overAFolderOrBetween_showsWhereItGoes()
{
    // A folder pressed to go into it; a line in the gap before a button.
    const Id a = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                                     BookmarkStore::kBar);
    store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    ShowBar(800);
    QToolButton* folder = Buttons().at(1);
    const QRect area = folder->geometry();
    const QColor line = bar_->palette().color(QPalette::Highlight);
    const auto line_shown = [this, &area, &line] {
        // The gap before F, between A and it.
        return bar_->grab().toImage().pixelColor(area.left() - 1, area.center().y()) == line;
    };
    QVERIFY(!line_shown());
    const std::unique_ptr<QMimeData> data(BookmarkTreeModel::MimeOf({a}));
    QDragEnterEvent enter(QPointF(area.center()), Qt::MoveAction, data.get(), Qt::LeftButton,
                          Qt::NoModifier);
    QApplication::sendEvent(bar_.get(), &enter);
    QVERIFY(enter.isAccepted());
    QVERIFY(folder->isDown());
    QDragMoveEvent move(QPointF(area.left() + 1, area.center().y()), Qt::MoveAction, data.get(),
                        Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(bar_.get(), &move);
    QVERIFY(move.isAccepted());
    QVERIFY(!folder->isDown());
    QVERIFY(line_shown());
    QDragLeaveEvent leave;
    QApplication::sendEvent(bar_.get(), &leave);
    QVERIFY(!line_shown());
    QVERIFY(!folder->isDown());
}

void TestBookmarkBar::folder_menuOpenedAgain_keepsOneSubmenuEach()
{
    // The submenus of the times before go (QMenu::clear() leaves them).
    const Id folder = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store_->AddFolder(QStringLiteral("G"), folder);
    store_->AddFolder(QStringLiteral("H"), folder);
    ShowBar(800);
    QMenu* menu = Buttons().at(0)->menu();
    for (int i = 0; i < 3; ++i) {
        emit menu->aboutToShow();
    }
    QCOMPARE(menu->findChildren<QMenu*>(Qt::FindDirectChildrenOnly).size(), qsizetype(2));
    QCOMPARE(TextsOf(menu), (QStringList{QStringLiteral("G"), QStringLiteral("H")}));
}

void TestBookmarkBar::contextMenu_menuKeyInAFolderMenu_isTheChosenItems()
{
    // The menu key in a folder's menu: the item chosen with the keys, not the
    // one in the middle of the menu.
    const Id folder = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    const Id c =
        store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, folder);
    store_->AddBookmark(QStringLiteral("D"), Book(QStringLiteral("D")), std::nullopt, folder);
    store_->AddBookmark(QStringLiteral("E"), Book(QStringLiteral("E")), std::nullopt, folder);
    ShowBar(800);
    QMenu* dropped = Buttons().at(0)->menu();
    emit dropped->aboutToShow();
    dropped->adjustSize();
    dropped->setActiveAction(dropped->actions().at(0));  // C
    const QPoint middle = dropped->rect().center();      // where Qt says a key's event is
    QContextMenuEvent event(QContextMenuEvent::Keyboard, middle, dropped->mapToGlobal(middle));
    QApplication::sendEvent(dropped, &event);
    QMenu* menu = nullptr;
    QTRY_VERIFY((menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) != nullptr);
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    QAction* open_action = ActionOf(menu, QStringLiteral("&Open"));
    menu->close();
    open_action->trigger();
    QCOMPARE(open.count(), 1);
    QCOMPARE(open[0][0].value<Id>(), c);
}

void TestBookmarkBar::dragEnter_anotherProgram_isRefused()
{
    // Another Tsuzuku's bookmark: its id is not one of these.
    const Id a = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                                     BookmarkStore::kBar);
    ShowBar(800);
    QMimeData other;
    other.setData(
        QString::fromLatin1(BookmarkTreeModel::kMimeType),
        QByteArray::number(QCoreApplication::applicationPid() + 1) + ':' + QByteArray::number(a));
    QDragEnterEvent enter(QPointF(MiddleOf(0)), Qt::MoveAction, &other, Qt::LeftButton,
                          Qt::NoModifier);
    QApplication::sendEvent(bar_.get(), &enter);
    QVERIFY(!enter.isAccepted());
}

void TestBookmarkBar::contextMenu_editInTheWindowsMenu_atTheMouse()
{
    // The window's Bookmarks menu lists the bar's items, which have buttons:
    // from a menu the bubble is at the mouse all the same, not below them.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    QMenu bookmarks;
    bar_->FillMenu(&bookmarks, BookmarkStore::kBar, store_->GetBar().children);
    bookmarks.adjustSize();
    const QPoint item = bookmarks.actionGeometry(bookmarks.actions().at(0)).center();
    const QPoint mouse = bookmarks.mapToGlobal(item);
    Choose(&bookmarks, item, QStringLiteral("&Edit…"));
    auto* bubble = bar_->findChild<BookmarkBubble*>();
    QVERIFY(bubble != nullptr);
    QTRY_VERIFY(bubble->isVisible());
    // Its top left at the mouse (within the offscreen frame of 2 pixels).
    const QPoint off = bubble->pos() - mouse;
    QVERIFY2(off.x() >= 0 && off.x() <= 2 && off.y() >= 0 && off.y() <= 2,
             qPrintable(QStringLiteral("%1,%2 for %3,%4")
                            .arg(bubble->x())
                            .arg(bubble->y())
                            .arg(mouse.x())
                            .arg(mouse.y())));
    bubble->close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
}

void TestBookmarkBar::contextMenu_folderInAMenuWithItsSubmenuOpen_isTheFoldersMenu()
{
    // M18-02: a right press on a folder in a menu opens its submenu first;
    // Windows then sends the event (on the release) to the submenu, while
    // the mouse is over the folder in the menu before it.
    const Id folder = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, folder);
    const Id g = store_->AddFolder(QStringLiteral("G"), folder);
    store_->AddBookmark(QStringLiteral("H"), Book(QStringLiteral("H")), std::nullopt, g);
    ShowBar(800);
    QMenu* dropped = Buttons().at(0)->menu();
    emit dropped->aboutToShow();
    dropped->popup(bar_->mapToGlobal(QPoint(0, bar_->height())));
    QTRY_VERIFY(dropped->isVisible());
    QAction* g_action = dropped->actions().at(1);
    QMenu* submenu = g_action->menu();
    QVERIFY(submenu != nullptr);
    submenu->popup(dropped->mapToGlobal(dropped->actionGeometry(g_action).topRight()));
    QTRY_VERIFY(submenu->isVisible());
    const QPoint on_g = dropped->mapToGlobal(dropped->actionGeometry(g_action).center());
    QVERIFY(!submenu->geometry().contains(on_g));
    QContextMenuEvent event(QContextMenuEvent::Mouse, submenu->mapFromGlobal(on_g), on_g);
    QApplication::sendEvent(submenu, &event);
    QMenu* menu = nullptr;
    QTRY_VERIFY((menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) != nullptr &&
                menu->objectName() == QLatin1String("bookmarkBarMenu"));
    QCOMPARE(TextsOf(menu), (QStringList{QStringLiteral("&Rename…"), QStringLiteral("&Delete"),
                                         QStringLiteral("-"), QStringLiteral("&New Folder…")}));
    // Deleting it from there.
    prompts_->confirm = true;
    QAction* remove = ActionOf(menu, QStringLiteral("&Delete"));
    menu->close();
    remove->trigger();
    QCOMPARE(prompts_->asked_to_delete, QStringList{QStringLiteral("G")});
    QVERIFY(store_->Find(g) == nullptr);
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);  // the menus closed
}

void TestBookmarkBar::menuDrop_betweenItems_goesThere()
{
    // M18-02: in a folder's menu as on the bar; before an item dropped on
    // its upper half, after it on its lower half.
    const Id g = store_->AddFolder(QStringLiteral("G"), BookmarkStore::kBar);
    const Id p =
        store_->AddBookmark(QStringLiteral("P"), Book(QStringLiteral("P")), std::nullopt, g);
    store_->AddBookmark(QStringLiteral("Q"), Book(QStringLiteral("Q")), std::nullopt, g);
    const Id r =
        store_->AddBookmark(QStringLiteral("R"), Book(QStringLiteral("R")), std::nullopt, g);
    ShowBar(800);
    QMenu* menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    QVERIFY(DragToMenu(menu, {r}, UpperOf(menu, 0)));  // before P
    QCOMPARE(StoreNames(g),
             (QStringList{QStringLiteral("R"), QStringLiteral("P"), QStringLiteral("Q")}));
    // Opened again (the menus close as a drag ends): R, P, Q.
    menu->close();
    QTRY_VERIFY(!menu->isVisible());
    menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    QVERIFY(DragToMenu(menu, {p}, LowerOf(menu, 2)));  // after Q
    QCOMPARE(StoreNames(g),
             (QStringList{QStringLiteral("R"), QStringLiteral("Q"), QStringLiteral("P")}));
    menu->close();
}

void TestBookmarkBar::menuDrop_ontoAFolderItem_goesIntoItAndOpensIt()
{
    // The middle of a folder's item: into it, at its end; the folder is
    // chosen while over it, its menu open, so that it can go further in.
    const Id g = store_->AddFolder(QStringLiteral("G"), BookmarkStore::kBar);
    const Id p =
        store_->AddBookmark(QStringLiteral("P"), Book(QStringLiteral("P")), std::nullopt, g);
    const Id s = store_->AddFolder(QStringLiteral("S"), g);
    store_->AddBookmark(QStringLiteral("T"), Book(QStringLiteral("T")), std::nullopt, s);
    ShowBar(800);
    QMenu* menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    QAction* folder = menu->actions().at(1);
    const std::unique_ptr<QMimeData> data(BookmarkTreeModel::MimeOf({p}));
    QDragEnterEvent enter(QPointF(MiddleOf(menu, 1)), Qt::MoveAction, data.get(), Qt::LeftButton,
                          Qt::NoModifier);
    QApplication::sendEvent(menu, &enter);
    QVERIFY(enter.isAccepted());
    QCOMPARE(menu->activeAction(), folder);
    QTRY_VERIFY(folder->menu()->isVisible());
    QDropEvent drop(QPointF(MiddleOf(menu, 1)), Qt::MoveAction, data.get(), Qt::LeftButton,
                    Qt::NoModifier);
    QApplication::sendEvent(menu, &drop);
    QVERIFY(drop.isAccepted());
    QCOMPARE(StoreNames(g), QStringList{QStringLiteral("S")});
    QCOMPARE(StoreNames(s), (QStringList{QStringLiteral("T"), QStringLiteral("P")}));
    menu->close();
}

void TestBookmarkBar::menuDrop_aFolderIntoItselfOrItsFolders_isRefused()
{
    // G dragged: not into its own menu, nor into S in it.
    const Id g = store_->AddFolder(QStringLiteral("G"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("P"), Book(QStringLiteral("P")), std::nullopt, g);
    const Id s = store_->AddFolder(QStringLiteral("S"), g);
    store_->AddBookmark(QStringLiteral("T"), Book(QStringLiteral("T")), std::nullopt, s);
    ShowBar(800);
    QMenu* menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    QVERIFY(!DragToMenu(menu, {g}, UpperOf(menu, 0)));
    QVERIFY(!DragToMenu(menu, {g}, MiddleOf(menu, 1)));
    QMenu* submenu = menu->actions().at(1)->menu();
    submenu->adjustSize();
    QVERIFY(!DragToMenu(submenu, {g}, UpperOf(submenu, 0)));
    QVERIFY(!DragToMenu(submenu, {s}, UpperOf(submenu, 0)));
    QCOMPARE(StoreNames(BookmarkStore::kBar), QStringList{QStringLiteral("G")});
    QCOMPARE(StoreNames(g), (QStringList{QStringLiteral("P"), QStringLiteral("S")}));
    // Other data: not taken.
    QMimeData other;
    other.setText(QStringLiteral("P"));
    QDragEnterEvent enter(QPointF(UpperOf(menu, 0)), Qt::MoveAction, &other, Qt::LeftButton,
                          Qt::NoModifier);
    QApplication::sendEvent(menu, &enter);
    QVERIFY(!enter.isAccepted());
    menu->close();
}

void TestBookmarkBar::menuDrop_emptyFolder_goesIntoIt()
{
    // "(Empty)": the folder still takes items.
    const Id a = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                                     BookmarkStore::kBar);
    const Id h = store_->AddFolder(QStringLiteral("H"), BookmarkStore::kBar);
    ShowBar(800);
    QMenu* menu = OpenMenuOf(1);
    QVERIFY(menu != nullptr);
    QCOMPARE(TextsOf(menu), QStringList{QStringLiteral("(Empty)")});
    QVERIFY(DragToMenu(menu, {a}, MiddleOf(menu, 0)));
    QCOMPARE(StoreNames(BookmarkStore::kBar), QStringList{QStringLiteral("H")});
    QCOMPARE(StoreNames(h), QStringList{QStringLiteral("A")});
    menu->close();
}

void TestBookmarkBar::menuDrop_inMore_countsFromTheFirstHidden()
{
    // », the items of the bar that do not fit: a drop there goes among them.
    QStringList names;
    QList<Id> ids;
    for (int i = 1; i <= 12; ++i) {
        const QString name = QStringLiteral("作品%1").arg(i, 2, 10, QLatin1Char('0'));
        names << name;
        ids << store_->AddBookmark(name, Book(name), std::nullopt, BookmarkStore::kBar);
    }
    ShowBar(300);
    const qsizetype shown = ShownTexts().size();
    QVERIFY(shown >= 1 && shown + 2 <= names.size());
    QMenu* menu = MoreMenu();
    emit menu->aboutToShow();
    menu->adjustSize();
    QCOMPARE(menu->actions().at(0)->text(), names.at(shown));
    // The first of the bar before the second in ».
    QVERIFY(DragToMenu(menu, {ids.at(0)}, UpperOf(menu, 1)));
    QStringList expected = names;
    expected.move(0, int(shown));  // after the first in », before the second
    QCOMPARE(StoreNames(BookmarkStore::kBar), expected);
}

void TestBookmarkBar::menuDrop_windowsBookmarksMenu_countsItsBookmarksOnly()
{
    // The window's Bookmarks menu has its own actions first.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    const Id c = store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt,
                                     BookmarkStore::kBar);
    ShowBar(800);
    QMenu bookmarks;
    bookmarks.addAction(QStringLiteral("Bookmark This Location"));
    bookmarks.addAction(QStringLiteral("Bookmark Manager"));
    bookmarks.addSeparator();
    bar_->FillMenu(&bookmarks, BookmarkStore::kBar, store_->GetBar().children);
    bookmarks.adjustSize();
    QVERIFY(DragToMenu(&bookmarks, {c}, UpperOf(&bookmarks, 4)));  // before B
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("B")}));
    // On its own actions: before the first bookmark.
    QVERIFY(DragToMenu(&bookmarks, {c}, MiddleOf(&bookmarks, 0)));
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("C"), QStringLiteral("A"), QStringLiteral("B")}));
}

void TestBookmarkBar::menuDragMove_betweenItems_showsALine()
{
    // As on the bar: a line where it goes, across the item; gone when the
    // drag leaves.
    const Id g = store_->AddFolder(QStringLiteral("G"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("P"), Book(QStringLiteral("P")), std::nullopt, g);
    const Id q =
        store_->AddBookmark(QStringLiteral("Q"), Book(QStringLiteral("Q")), std::nullopt, g);
    ShowBar(800);
    QMenu* menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    const std::unique_ptr<QMimeData> data(BookmarkTreeModel::MimeOf({q}));
    QDragEnterEvent enter(QPointF(LowerOf(menu, 0)), Qt::MoveAction, data.get(), Qt::LeftButton,
                          Qt::NoModifier);
    QApplication::sendEvent(menu, &enter);
    QVERIFY(enter.isAccepted());
    const auto* line = menu->findChild<QWidget*>(QStringLiteral("bookmarkDropLine"));
    QVERIFY(line != nullptr);
    QVERIFY(line->isVisible());
    const QRect p = menu->actionGeometry(menu->actions().at(0));
    const QRect between = line->geometry();
    QVERIFY2(between.top() <= p.bottom() + 1 && between.bottom() >= p.bottom(),
             qPrintable(QStringLiteral("%1-%2 for %3")
                            .arg(between.top())
                            .arg(between.bottom())
                            .arg(p.bottom())));
    QCOMPARE(between.left(), p.left());
    QCOMPARE(between.width(), p.width());
    QVERIFY(menu->activeAction() == nullptr);
    QDragLeaveEvent leave;
    QApplication::sendEvent(menu, &leave);
    QVERIFY(!line->isVisible());
    menu->close();
}

void TestBookmarkBar::menuDrag_movedFarEnough_dragsTheItemAndClosesTheMenus()
{
    // An item in a menu dragged as a button is; the menus close once it is
    // over (what they list may have changed).
    const Id g = store_->AddFolder(QStringLiteral("G"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("P"), Book(QStringLiteral("P")), std::nullopt, g);
    const Id q =
        store_->AddBookmark(QStringLiteral("Q"), Book(QStringLiteral("Q")), std::nullopt, g);
    ShowBar(800);
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    QMenu* menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    QList<Id> dragged;
    QTimer watcher;
    watcher.setInterval(10);
    connect(&watcher, &QTimer::timeout, this, [this, &dragged, &watcher] {
        if (const auto* drag = bar_->findChild<QDrag*>()) {
            dragged = BookmarkTreeModel::IdsOf(drag->mimeData());
            watcher.stop();
            QDrag::cancel();
        }
    });
    watcher.start();
    const QPoint from = MiddleOf(menu, 1);
    QTest::mousePress(menu, Qt::LeftButton, {}, from);
    QTest::mouseMove(menu, from + QPoint(0, -(QApplication::startDragDistance() + 2)));
    watcher.stop();
    if (const auto* drag = bar_->findChild<QDrag*>(); drag != nullptr && dragged.isEmpty()) {
        dragged = BookmarkTreeModel::IdsOf(drag->mimeData());
    }
    QCOMPARE(dragged, QList<Id>{q});
    QTRY_VERIFY(!menu->isVisible());
    QTest::mouseRelease(menu, Qt::LeftButton, {}, from);
    QCOMPARE(open.count(), 0);
    QCOMPARE(StoreNames(g), (QStringList{QStringLiteral("P"), QStringLiteral("Q")}));
}

void TestBookmarkBar::menuDrag_pressMovedALittle_isAClick()
{
    const Id g = store_->AddFolder(QStringLiteral("G"), BookmarkStore::kBar);
    const Id p =
        store_->AddBookmark(QStringLiteral("P"), Book(QStringLiteral("P")), std::nullopt, g);
    ShowBar(800);
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    QMenu* menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    const QPoint from = MiddleOf(menu, 0);
    QTest::mousePress(menu, Qt::LeftButton, {}, from);
    QTest::mouseMove(menu, from + QPoint(1, 0));
    QTest::mouseRelease(menu, Qt::LeftButton, {}, from + QPoint(1, 0));
    QVERIFY(bar_->findChild<QDrag*>() == nullptr);
    QCOMPARE(open.count(), 1);
    QCOMPARE(open.at(0).at(0).value<Id>(), p);
    QTRY_VERIFY(!menu->isVisible());
}

void TestBookmarkBar::more_rightClickInItsMenu_opensNoBookmark()
{
    // On Windows a menu opened by no widget takes a right click as a click
    // (QMenu); » opens its menu as its button's (review of M18-05).
    for (int i = 0; i < 6; ++i) {
        const QString name = QStringLiteral("作品%1").arg(i);
        store_->AddBookmark(name, Book(name), std::nullopt, BookmarkStore::kBar);
    }
    ShowBar(250);
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    bool clicked = false;
    QTimer clicker;
    clicker.setInterval(10);
    connect(&clicker, &QTimer::timeout, this, [this, &clicked, &clicker] {
        QMenu* menu = MoreMenu();
        if (QApplication::activePopupWidget() != menu) {
            return;
        }
        clicker.stop();
        const QPoint item = menu->actionGeometry(menu->actions().at(0)).center();
        QTest::mousePress(menu, Qt::RightButton, {}, item);
        QTest::mouseRelease(menu, Qt::RightButton, {}, item);
        clicked = true;
        menu->close();
    });
    clicker.start();
    QTest::mouseClick(More(), Qt::LeftButton);
    QTRY_VERIFY(clicked);
    QCOMPARE(open.count(), 0);
}

void TestBookmarkBar::more_clickedWithItsMenuOpen_closesItOnly()
{
    // The press on » that closes its menu is not passed on to »: on Windows
    // it would open the menu again (review of M18-05).
    for (int i = 0; i < 6; ++i) {
        const QString name = QStringLiteral("作品%1").arg(i);
        store_->AddBookmark(name, Book(name), std::nullopt, BookmarkStore::kBar);
    }
    ShowBar(250);
    bool pressed = false;
    bool no_replay = false;
    QTimer presser;
    presser.setInterval(10);
    connect(&presser, &QTimer::timeout, this, [this, &pressed, &no_replay, &presser] {
        QMenu* menu = MoreMenu();
        if (QApplication::activePopupWidget() != menu) {
            return;
        }
        presser.stop();
        const QPoint on_more = menu->mapFromGlobal(More()->mapToGlobal(More()->rect().center()));
        QVERIFY(!menu->rect().contains(on_more));
        QTest::mousePress(menu, Qt::LeftButton, {}, on_more);
        no_replay = menu->testAttribute(Qt::WA_NoMouseReplay);
        QTest::mouseRelease(menu, Qt::LeftButton, {}, on_more);
        pressed = true;
        menu->close();
    });
    presser.start();
    QTest::mouseClick(More(), Qt::LeftButton);
    QTRY_VERIFY(pressed);
    QVERIFY(no_replay);
}

void TestBookmarkBar::more_menuClosed_notShownPressed()
{
    // Not pressed once its menu closes: a prompt from the menu's context
    // menu (a new folder's name) waits while it is still being shown.
    for (int i = 0; i < 6; ++i) {
        const QString name = QStringLiteral("作品%1").arg(i);
        store_->AddBookmark(name, Book(name), std::nullopt, BookmarkStore::kBar);
    }
    ShowBar(250);
    bool closed = false;
    bool down_once_closed = true;
    QTimer closer;
    closer.setInterval(10);
    connect(&closer, &QTimer::timeout, this, [this, &closed, &down_once_closed, &closer] {
        QMenu* menu = MoreMenu();
        if (QApplication::activePopupWidget() != menu) {
            return;
        }
        closer.stop();
        menu->close();
        down_once_closed = More()->isDown();
        closed = true;
    });
    closer.start();
    QTest::mouseClick(More(), Qt::LeftButton);
    QTRY_VERIFY(closed);
    QVERIFY(!down_once_closed);
    QVERIFY(!More()->isDown());
}

void TestBookmarkBar::contextMenu_blankOfASubmenuOverItsMenu_noItemsMenu()
{
    // A right click on a submenu's border or padding, which may lie over an
    // item of the menu it came from (Fusion overlaps them by a pixel; a wide
    // one may cover it): not that item's context menu, whose Delete would
    // remove the other bookmark at once (review of M18-02).
    const Id f = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    const Id sub = store_->AddFolder(QStringLiteral("Sub"), f);
    store_->AddBookmark(QStringLiteral("S1"), Book(QStringLiteral("S1")), std::nullopt, sub);
    store_->AddBookmark(QStringLiteral("B1"), Book(QStringLiteral("B1")), std::nullopt, f);
    store_->AddBookmark(QStringLiteral("B2"), Book(QStringLiteral("B2")), std::nullopt, f);
    ShowBar(800);
    QMenu* menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    QAction* folder = menu->actions().at(0);
    menu->setActiveAction(folder);  // its submenu opened
    QMenu* submenu = folder->menu();
    QTRY_VERIFY(submenu->isVisible());
    // Room below its items (as its border and padding with the style
    // sheet), over the middle of B1.
    submenu->resize(submenu->width(), submenu->height() + 20);
    const QRect b1 = menu->actionGeometry(menu->actions().at(1));
    const QPoint blank(5, submenu->height() - 5);
    submenu->move(menu->mapToGlobal(b1.center()) - blank);
    QTRY_COMPARE(submenu->mapToGlobal(blank), menu->mapToGlobal(b1.center()));
    QVERIFY(submenu->actionAt(blank) == nullptr);
    QCOMPARE(menu->actionAt(menu->mapFromGlobal(submenu->mapToGlobal(blank))),
             menu->actions().at(1));
    QContextMenuEvent event(QContextMenuEvent::Mouse, blank, submenu->mapToGlobal(blank));
    QApplication::sendEvent(submenu, &event);
    QCoreApplication::processEvents();
    const auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    const bool items_menu =
        popup != nullptr && popup->objectName() == QLatin1String("bookmarkBarMenu");
    while (QWidget* open = QApplication::activePopupWidget()) {
        open->close();
    }
    QVERIFY(!items_menu);
}

void TestBookmarkBar::menuDrop_secondColumn_goesAmongItsItems()
{
    // A menu too tall for the screen has columns: a drop in the second goes
    // among its items, not by those at the same height in the first (review
    // of M18-02).
    const Id g = store_->AddFolder(QStringLiteral("G"), BookmarkStore::kBar);
    QStringList names;
    QList<Id> ids;
    for (int i = 0; i < 80; ++i) {
        const QString name = QStringLiteral("b%1").arg(i);
        names << name;
        ids << store_->AddBookmark(name, Book(name), std::nullopt, g);
    }
    ShowBar(800);
    QMenu* menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    const QRect first = menu->actionGeometry(menu->actions().at(0));
    int second = -1;  // the first item of the second column
    for (int i = 1; i < menu->actions().size(); ++i) {
        if (menu->actionGeometry(menu->actions().at(i)).left() > first.right()) {
            second = i;
            break;
        }
    }
    QVERIFY2(second > 1, "one column");
    // Before the second item of the second column.
    QVERIFY(DragToMenu(menu, {ids.at(0)}, UpperOf(menu, second + 1)));
    QStringList expected = names;
    expected.move(0, second);
    QCOMPARE(StoreNames(g), expected);
    // Below the last item of the second column (no more items): after it.
    menu->close();
    QTRY_VERIFY(!menu->isVisible());
    menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    int last = second;
    while (last + 1 < menu->actions().size() &&
           menu->actionGeometry(menu->actions().at(last + 1)).left() ==
               menu->actionGeometry(menu->actions().at(second)).left()) {
        ++last;
    }
    const QRect bottom = menu->actionGeometry(menu->actions().at(last));
    if (bottom.bottom() + 3 < menu->height()) {
        const QPoint below(bottom.center().x(), bottom.bottom() + 2);
        const Id moved = store_->Find(g)->children.at(0).id;  // b1
        QVERIFY(DragToMenu(menu, {moved}, below));
        QCOMPARE(StoreNames(g).at(last), QStringLiteral("b1"));
    }
    menu->close();
}

void TestBookmarkBar::contextMenu_editWithTheBarHidden_aClickWhereItWasPassesOn()
{
    // The bar hidden (the default, M18-08): a click where it was closes the
    // bubble and goes on to what is there now, as elsewhere (review).
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    const QPoint where_it_was = bar_->mapToGlobal(QPoint(bar_->width() - 5, bar_->height() / 2));
    bar_->hide();
    QMenu bookmarks;
    bar_->FillMenu(&bookmarks, BookmarkStore::kBar, store_->GetBar().children);
    bookmarks.adjustSize();
    Choose(&bookmarks, bookmarks.actionGeometry(bookmarks.actions().at(0)).center(),
           QStringLiteral("&Edit…"));
    QPointer<BookmarkBubble> bubble = bar_->findChild<BookmarkBubble*>();
    QVERIFY(!bubble.isNull());
    QTRY_VERIFY(bubble->isVisible());
    QVERIFY(!bubble->geometry().contains(where_it_was));
    const QPoint pos = bubble->mapFromGlobal(where_it_was);
    QTest::mousePress(bubble, Qt::LeftButton, {}, pos);
    const bool passed_on = !bubble->testAttribute(Qt::WA_NoMouseReplay);
    QTest::mouseRelease(bubble, Qt::LeftButton, {}, pos);
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
    QVERIFY(passed_on);
}

void TestBookmarkBar::menuDrag_fromASubmenu_itAndItsMenuStayOpenUntilItEnds()
{
    // M18-09: Qt on Windows ends a drag with a mouse release sent to the
    // window the mouse was over as it started, the menu the item came from;
    // a menu closed has no window (QWindow::handle()), and the program
    // crashed. Over the menu it is in, the drag closes nothing: a folder
    // there that would open in its place is framed.
    const Id g = store_->AddFolder(QStringLiteral("G"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("P"), Book(QStringLiteral("P")), std::nullopt, g);
    const Id s = store_->AddFolder(QStringLiteral("S"), g);
    const Id x =
        store_->AddBookmark(QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt, s);
    store_->AddFolder(QStringLiteral("H"), g);
    ShowBar(800);
    QMenu* menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    menu->setActiveAction(menu->actions().at(1));  // S opened
    QMenu* submenu = menu->actions().at(1)->menu();
    QTRY_VERIFY(submenu->isVisible());
    const auto open = [submenu] {
        return submenu->isVisible() && submenu->windowHandle() != nullptr &&
               submenu->windowHandle()->handle() != nullptr;
    };
    const auto drag_over = [x](QMenu* over, const QPoint& pos) {
        const std::unique_ptr<QMimeData> data(BookmarkTreeModel::MimeOf({x}));
        QDragEnterEvent enter(QPointF(pos), Qt::MoveAction, data.get(), Qt::LeftButton,
                              Qt::NoModifier);
        QApplication::sendEvent(over, &enter);
        QDragMoveEvent move(QPointF(pos), Qt::MoveAction, data.get(), Qt::LeftButton,
                            Qt::NoModifier);
        QApplication::sendEvent(over, &move);
    };
    bool dragged = false;
    bool open_between = false;
    bool chosen_between = false;  // the folder of the submenu still chosen
    bool open_on_folder = false;
    bool open_once_closed = false;
    QRect frame;
    // As the drag goes on (the offscreen platform's ends at once).
    bar_->SetDragRunner([&](QDrag* drag) {
        dragged = BookmarkTreeModel::IdsOf(drag->mimeData()) == QList<Id>{x};
        drag_over(menu, UpperOf(menu, 0));  // before P
        open_between = open();
        // Else QMenu closes the submenu a moment later.
        chosen_between = menu->activeAction() == menu->actions().at(1);
        drag_over(menu, MiddleOf(menu, 2));  // into H
        open_on_folder = open();
        const auto* line = menu->findChild<QWidget*>(QStringLiteral("bookmarkDropLine"));
        frame = line != nullptr && line->isVisible() ? line->geometry() : QRect();
        QDragLeaveEvent leave;
        QApplication::sendEvent(menu, &leave);
        submenu->close();  // as Qt may do meanwhile
        open_once_closed = open();
        return Qt::IgnoreAction;
    });
    const QPoint from = MiddleOf(submenu, 0);
    QTest::mousePress(submenu, Qt::LeftButton, {}, from);
    QTest::mouseMove(submenu, from + QPoint(0, QApplication::startDragDistance() + 2));
    QTest::mouseRelease(submenu, Qt::LeftButton, {}, from);
    QVERIFY(dragged);
    QVERIFY(open_between);
    QVERIFY(chosen_between);
    QVERIFY(open_on_folder);
    QCOMPARE(frame, menu->actionGeometry(menu->actions().at(2)));
    QVERIFY(open_once_closed);
    // Closed once it is over.
    QTRY_VERIFY(!submenu->isVisible());
    QTRY_VERIFY(!menu->isVisible());
    QCOMPARE(StoreNames(s), QStringList{QStringLiteral("X")});
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestBookmarkBar)
#include "test_BookmarkBar.moc"
