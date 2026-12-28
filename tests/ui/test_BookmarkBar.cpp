#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QCursor>
#include <QDialog>
#include <QDir>
#include <QDrag>
#include <QDropEvent>
#include <QGuiApplication>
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
#include <utility>

#include "FakeBookmarkPrompts.h"
#include "PlainTextCheck.h"
#include "library/BookmarkStore.h"
#include "ui/BookmarkBar.h"
#include "ui/BookmarkBubble.h"
#include "ui/BookmarkTreeModel.h"
#include "ui/DropTarget.h"

namespace tsuzuku {

namespace {

using Id = BookmarkStore::Id;

VfsPath Book(const QString& name)
{
    return VfsPath{QStringLiteral("D:/漫畫/") + name, QString()};
}

// Takes the bookmarks dropped on it and remembers the events, as the
// bookmark manager's list would.
class DropSink : public QWidget {
public:
    // A window shown (offscreen, as the tests run): the bar finds the widget
    // under the mouse with QApplication::widgetAt().
    DropSink() { setAcceptDrops(true); }

    QList<QEvent::Type> types;
    QList<Id> dropped;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override
    {
        types << event->type();
        event->setAccepted(!BookmarkTreeModel::IdsOf(event->mimeData()).isEmpty());
    }
    void dragMoveEvent(QDragMoveEvent* event) override
    {
        types << event->type();
        event->acceptProposedAction();
    }
    void dropEvent(QDropEvent* event) override
    {
        types << event->type();
        dropped = BookmarkTreeModel::IdsOf(event->mimeData());
        event->acceptProposedAction();
    }
};

// The mouse's coming and going a widget is told, as an event filter of it.
class EnterLeave : public QObject {
public:
    QList<QEvent::Type> types;

protected:
    bool eventFilter(QObject* /*watched*/, QEvent* event) override
    {
        if (event->type() == QEvent::Enter || event->type() == QEvent::Leave) {
            types << event->type();
        }
        return false;
    }
};

// The widgets the mouse's moves go to, as an event filter of the
// application.
// Takes the drops of data in kSinkFormat, as the thumbnails' folders take
// their items (M18.3): what it was sent, and the data dropped. Not where it
// is, unless takes_there.
constexpr char kSinkFormat[] = "application/x-tsuzuku-test";

class FormatSink : public QWidget {
public:
    FormatSink() { setAcceptDrops(true); }

    bool takes_there = true;
    QList<QEvent::Type> types;
    QByteArray dropped;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override
    {
        types << event->type();
        event->setAccepted(event->mimeData()->hasFormat(QString::fromLatin1(kSinkFormat)));
    }
    void dragMoveEvent(QDragMoveEvent* event) override
    {
        types << event->type();
        if (takes_there) {
            event->acceptProposedAction();
        } else {
            event->ignore();
        }
    }
    void dropEvent(QDropEvent* event) override
    {
        types << event->type();
        dropped = event->mimeData()->data(QString::fromLatin1(kSinkFormat));
        event->acceptProposedAction();
    }
};

// A place registered for the program's drags (IDropTarget, M18.3), as the
// thumbnails' folders: data in kSinkFormat answered with answer anywhere on
// it, other data with nothing there; what it was asked and given.
class FakeTarget : public QWidget, public IDropTarget {
public:
    QWidget* GetDropArea() const override { return const_cast<FakeTarget*>(this); }
    DropAnswer DragOver(const QMimeData& payload, const QPoint& /*global*/) override
    {
        ++over;
        return payload.hasFormat(QString::fromLatin1(kSinkFormat)) ? answer : DropAnswer::None;
    }
    void DragLeft() override { ++left; }
    void Drop(const QMimeData& payload, const QPoint& /*global*/) override
    {
        dropped = payload.data(QString::fromLatin1(kSinkFormat));
        menu_open_at_drop = QApplication::activePopupWidget() != nullptr;
    }
    void DropRefused(const QMimeData& payload, const QPoint& /*global*/) override
    {
        refused = payload.data(QString::fromLatin1(kSinkFormat));
        left_before_refused = left;
    }

    DropAnswer answer = DropAnswer::Take;
    int over = 0;
    int left = 0;
    QByteArray dropped;
    QByteArray refused;
    int left_before_refused = -1;
    bool menu_open_at_drop = false;
};

class MouseMoves : public QObject {
public:
    QList<QObject*> receivers;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::MouseMove && watched->isWidgetType()) {
            receivers << watched;
        }
        return false;
    }
};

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
    void fillMenu_longNames_cutTheTooltipsHaveThemAll();
    void button_nameLikeHtml_tooltipShownAsWritten();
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
    void drag_fromASubmenuOverItsMenu_aFolderThereOpensAndTakesIt();
    void drag_fromAThirdLevelMenu_goesAcrossTheMenusAndOntoTheBar();
    void drag_overAFolderButton_itsMenuOpensToDropIn();
    void drag_overMore_itsMenuOpensToDropIn();
    void drag_escape_cancelsIt();
    void drag_overAnotherWidgetTakingBookmarks_isSentThere();
    void drag_letGoInTheWindow_theMouseGoesOnToWhatIsUnderIt();
    void drag_windowBlockedByADialog_endsAndMovesNothing();
    void drag_fromAThirdLevelMenuAsTheSystemSendsIt_goesOntoTheBar();
    void drag_mouseComesAndGoesOverAMenu_itIsNotTold();
    void addDrag_betweenButtons_addsThemThereInOrder();
    void addDrag_intoAFolderButton_addsThemAtItsEnd();
    void addDrag_overAFolderButton_itsMenuOpensToDropIn();
    void addDrag_bookmarkedAlready_addsAnotherOne();
    void addDrag_noneToAdd_theBarTakesNothing();
    void addDrag_overAnotherWidget_itsDataIsSentThere();
    void addDrag_escape_addsNothing();
    void addDrag_many_writtenOnce();
    void addDrag_overADropTarget_itTakesItThere();
    void addDrag_menuOpenedThenLetGoOnADropTarget_menusClosedFirst();
    void addDrag_windowBlockedByADialog_nothingGivenToTheTarget();
    void addDrag_leavingADropTarget_itIsTold();
    void addDrag_letGoWhereRefused_theTargetIsToldAfterItWasLeft();
    void drag_image_theMouseInItsMiddleALittleLow();
    void addDrag_image_theMouseInItsMiddleALittleLow();
    void drag_overItselfOrNothing_theArrowNotForbidden();
    void drag_overAWidgetNotTakingItsData_theArrow();
    void addDrag_overAWidgetRefusingItThere_forbidden();
    void addDrag_overADropTargetWithNothingThere_theArrow();
    void drag_overTheBarOrItsMenusOrOutOfTheWindow_theImageHidden();
    void addDrag_onWayland_onlyTheBarsWindowIsLookedAt();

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
    // The bar at the top of a window (window_) of width and height, as in
    // the main window: the drag's image is drawn in the bar's window, below
    // the bar (M19-03).
    void ShowBarInWindow(int width, int height);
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
    // A drag of new bookmarks (M18.3), as the thumbnails start one: the left
    // button pressed on source (out of the bar), the data in kSinkFormat.
    void StartAddDrag(QWidget* source, const QList<BookmarkBar::NewBookmark>& adds)
    {
        const QPoint at(5, 5);
        QTest::mousePress(source, Qt::LeftButton, {}, at);
        auto data = std::make_unique<QMimeData>();
        data->setData(QString::fromLatin1(kSinkFormat), QByteArrayLiteral("items"));
        bar_->StartAddDrag(adds, std::move(data), QPixmap(), source->mapToGlobal(at));
    }
    // A widget to press on, below the bar.
    static std::unique_ptr<QWidget> MakeSource()
    {
        auto source = std::make_unique<QWidget>();
        source->setAttribute(Qt::WA_DontShowOnScreen);
        source->setGeometry(0, 300, 50, 50);
        source->show();
        return source;
    }
    // Whether a drag of the bar's goes on: its cursor (where it goes, where
    // it cannot go, or the arrow over nothing for it: M18.3-02).
    static bool Dragging() { return QGuiApplication::overrideCursor() != nullptr; }
    // The drag's cursor; BitmapCursor for none.
    static Qt::CursorShape DragCursor()
    {
        const QCursor* cursor = QGuiApplication::overrideCursor();
        return cursor != nullptr ? cursor->shape() : Qt::BitmapCursor;
    }
    // The image under the mouse while a drag goes on, in the bar's window.
    QLabel* DragImage() const
    {
        return bar_->window()->findChild<QLabel*>(QStringLiteral("bookmarkDragImage"));
    }
    // Whether it is shown.
    bool ImageShown() const
    {
        const QLabel* image = DragImage();
        return image != nullptr && image->isVisible();
    }

    std::unique_ptr<QTemporaryDir> dir_;
    std::unique_ptr<BookmarkStore> store_;
    std::unique_ptr<FakeBookmarkPrompts> prompts_;
    std::unique_ptr<QWidget> window_;  // ShowBarInWindow()'s, the bar in it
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
    window_.reset();  // after the bar in it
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

void TestBookmarkBar::ShowBarInWindow(int width, int height)
{
    window_ = std::make_unique<QWidget>();
    window_->setAttribute(Qt::WA_DontShowOnScreen);
    window_->resize(width, height);
    bar_ = std::make_unique<BookmarkBar>(*store_, *prompts_, window_.get());
    bar_->setGeometry(0, 0, width, bar_->sizeHint().height());
    window_->show();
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

void TestBookmarkBar::button_nameLikeHtml_tooltipShownAsWritten()
{
    // docs/milestones/M31-bug-fixes.md: shown as written.
    const QString name = QStringLiteral("<b>連載</b>");
    store_->AddBookmark(
        name, Book(QStringLiteral("long.zip")),
        BookmarkStore::Page{QStringLiteral("045.jpg"), 44, BookmarkStore::Mode::Preview},
        BookmarkStore::kBar);
    ShowBar(1600);
    const QString tip = Buttons().at(0)->toolTip();
    QVERIFY2(AsShown(tip).startsWith(name + u'\n'), qPrintable(tip));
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

void TestBookmarkBar::fillMenu_longNames_cutTheTooltipsHaveThemAll()
{
    // R2-U153 (M31.5): the menus showed the whole names: a comic's of fifty
    // or sixty characters (its author, title, volume and source) made one
    // over a thousand pixels wide. Cut at about 40 characters' width, twice
    // a button's, as the browsers do; the tooltip has the whole name.
    const QString name = QStringLiteral(
        "作者名 [サークル名] とても長いタイトルの漫画 第01巻 (完全版) 特装版 [スキャン] [DL版]");
    const Id folder = store_->AddFolder(name, BookmarkStore::kBar);
    store_->AddBookmark(name, Book(QStringLiteral("long.zip")), std::nullopt, folder);
    ShowBar(1600);
    QMenu menu;
    bar_->FillMenu(&menu, BookmarkStore::kBar, store_->GetBar().children);
    menu.ensurePolished();
    const QFontMetrics metrics(menu.font());
    const int most = metrics.averageCharWidth() * 40 + metrics.horizontalAdvance(QChar(0x2026));
    const QAction* folder_item = menu.actions().first();
    QVERIFY(folder_item->menu() != nullptr);
    QVERIFY(folder_item->text().endsWith(QChar(0x2026)));  // …
    QVERIFY2(metrics.horizontalAdvance(folder_item->text()) <= most,
             qPrintable(folder_item->text()));
    QCOMPARE(folder_item->toolTip(), name);
    const QAction* bookmark = folder_item->menu()->actions().first();
    QVERIFY(bookmark->text().endsWith(QChar(0x2026)));
    QVERIFY2(metrics.horizontalAdvance(bookmark->text()) <= most, qPrintable(bookmark->text()));
    QVERIFY(bookmark->toolTip().startsWith(name + u'\n'));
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
    // The program's own drag, not the system's (M18-10): the cursor says so;
    // let go where it started, nothing moves and nothing opens.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    QToolButton* button = Buttons().at(0);
    const QPoint from = button->rect().center();
    QTest::mousePress(button, Qt::LeftButton, {}, from);
    QTest::mouseMove(button, from + QPoint(QApplication::startDragDistance() + 2, 0));
    QVERIFY(Dragging());
    QVERIFY(bar_->findChild<QDrag*>() == nullptr);
    QTest::mouseRelease(button, Qt::LeftButton, {}, from);
    QVERIFY(!Dragging());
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
    store_->AddBookmark(QStringLiteral("Q"), Book(QStringLiteral("Q")), std::nullopt, g);
    ShowBar(800);
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    QMenu* menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    const QPoint from = MiddleOf(menu, 1);
    QTest::mousePress(menu, Qt::LeftButton, {}, from);
    QTest::mouseMove(menu, from + QPoint(0, -(QApplication::startDragDistance() + 2)));
    QVERIFY(Dragging());
    QVERIFY(bar_->findChild<QDrag*>() == nullptr);
    QTest::mouseRelease(menu, Qt::LeftButton, {}, from);  // where it was
    QVERIFY(!Dragging());
    QTRY_VERIFY(!menu->isVisible());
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

void TestBookmarkBar::drag_fromASubmenuOverItsMenu_aFolderThereOpensAndTakesIt()
{
    // M18-09, M18-10: from a folder's menu in a menu, over the menu it is in,
    // as Chrome's: a folder there opens (the menu the item came from closes),
    // and takes it. The program's own drag: the system's crashed (M18-09)
    // and stopped (M18-10) with the menus open on Windows.
    const Id g = store_->AddFolder(QStringLiteral("G"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("P"), Book(QStringLiteral("P")), std::nullopt, g);
    const Id s = store_->AddFolder(QStringLiteral("S"), g);
    store_->AddBookmark(QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt, s);
    const Id h = store_->AddFolder(QStringLiteral("H"), g);
    ShowBar(800);
    QMenu* menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    menu->setActiveAction(menu->actions().at(1));  // S opened
    QMenu* submenu = menu->actions().at(1)->menu();
    QTRY_VERIFY(submenu->isVisible());
    const QPoint from = MiddleOf(submenu, 0);
    QTest::mousePress(submenu, Qt::LeftButton, {}, from);
    QTest::mouseMove(submenu, from + QPoint(0, QApplication::startDragDistance() + 2));
    QVERIFY(Dragging());
    QTest::mouseMove(menu, MiddleOf(menu, 2));  // on H
    QMenu* folder = menu->actions().at(2)->menu();
    QTRY_VERIFY(folder->isVisible());
    QVERIFY(!submenu->isVisible());
    QTest::mouseRelease(menu, Qt::LeftButton, {}, MiddleOf(menu, 2));
    QVERIFY(!Dragging());
    QCOMPARE(StoreNames(h), QStringList{QStringLiteral("X")});
    QVERIFY(StoreNames(s).isEmpty());
    QTRY_VERIFY(!menu->isVisible());
    QVERIFY(!folder->isVisible());
}

void TestBookmarkBar::drag_fromAThirdLevelMenu_goesAcrossTheMenusAndOntoTheBar()
{
    // M18-10: from a menu in a menu in a folder's menu, to the menu above it,
    // to the folder's menu, to the bar; and within its own menu.
    const Id g = store_->AddFolder(QStringLiteral("G"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("P"), Book(QStringLiteral("P")), std::nullopt, g);
    const Id s = store_->AddFolder(QStringLiteral("S"), g);
    const Id t = store_->AddFolder(QStringLiteral("T"), s);
    for (const QString& name :
         {QStringLiteral("X1"), QStringLiteral("X2"), QStringLiteral("X3"), QStringLiteral("X4")}) {
        store_->AddBookmark(name, Book(name), std::nullopt, t);
    }
    ShowBar(800);
    // The menus down to T's, open (S and T found by name: the drags move
    // the items around them).
    const auto open_t = [this]() -> QMenu* {
        QMenu* in_g = OpenMenuOf(0);
        QAction* s_item = in_g != nullptr ? ActionOf(in_g, QStringLiteral("S")) : nullptr;
        if (s_item == nullptr || s_item->menu() == nullptr) {
            return nullptr;
        }
        in_g->setActiveAction(s_item);
        QMenu* in_s = s_item->menu();
        if (!QTest::qWaitFor([in_s] { return in_s->isVisible(); })) {
            return nullptr;
        }
        QAction* t_item = ActionOf(in_s, QStringLiteral("T"));
        if (t_item == nullptr || t_item->menu() == nullptr) {
            return nullptr;
        }
        in_s->setActiveAction(t_item);
        QMenu* in_t = t_item->menu();
        return QTest::qWaitFor([in_t] { return in_t->isVisible(); }) ? in_t : nullptr;
    };
    const auto drag = [](QMenu* from_menu, int index, QWidget* to, const QPoint& at) {
        const QPoint from = MiddleOf(from_menu, index);
        QTest::mousePress(from_menu, Qt::LeftButton, {}, from);
        QTest::mouseMove(from_menu, from + QPoint(0, QApplication::startDragDistance() + 2));
        QTest::mouseMove(to, at);
        QTest::mouseRelease(to, Qt::LeftButton, {}, at);
    };
    // Within T's menu: X1 after X3.
    QMenu* menu = open_t();
    QVERIFY(menu != nullptr);
    drag(menu, 0, menu, LowerOf(menu, 2));
    QVERIFY(!Dragging());
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
    QCOMPARE(StoreNames(t), (QStringList{QStringLiteral("X2"), QStringLiteral("X3"),
                                         QStringLiteral("X1"), QStringLiteral("X4")}));
    // To S's menu, before T.
    menu = open_t();
    QVERIFY(menu != nullptr);
    QMenu* in_s = qobject_cast<QMenu*>(menu->parentWidget());
    drag(menu, 0, in_s, UpperOf(in_s, 0));
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
    QCOMPARE(StoreNames(s), (QStringList{QStringLiteral("X2"), QStringLiteral("T")}));
    // To G's menu, after P.
    menu = open_t();
    QVERIFY(menu != nullptr);
    QMenu* in_g = qobject_cast<QMenu*>(menu->parentWidget()->parentWidget());
    drag(menu, 0, in_g, LowerOf(in_g, 0));
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
    QCOMPARE(StoreNames(g),
             (QStringList{QStringLiteral("P"), QStringLiteral("X3"), QStringLiteral("S")}));
    // Onto the bar, before G.
    menu = open_t();
    QVERIFY(menu != nullptr);
    drag(menu, 0, bar_.get(), Buttons().at(0)->geometry().topLeft() + QPoint(2, 4));
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("X1"), QStringLiteral("G")}));
    QCOMPARE(StoreNames(t), QStringList{QStringLiteral("X4")});
    QVERIFY(!Dragging());
}

void TestBookmarkBar::drag_overAFolderButton_itsMenuOpensToDropIn()
{
    // M18-11: as Chrome's, a moment over a folder's button opens its menu,
    // to drop the item there; on another button it closes again.
    const Id a = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                                     BookmarkStore::kBar);
    const Id f = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, f);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    QToolButton* button = Buttons().at(0);
    QToolButton* folder = Buttons().at(1);
    QToolButton* other = Buttons().at(2);
    const QPoint from = button->rect().center();
    QTest::mousePress(button, Qt::LeftButton, {}, from);
    QTest::mouseMove(button, from + QPoint(QApplication::startDragDistance() + 2, 0));
    QTest::mouseMove(folder, folder->rect().center());
    QMenu* menu = folder->menu();
    QTRY_VERIFY(menu->isVisible());
    // Elsewhere on the bar: closed.
    QTest::mouseMove(other, other->rect().center());
    QTRY_VERIFY(!menu->isVisible());
    QTest::mouseMove(folder, folder->rect().center());
    QTRY_VERIFY(menu->isVisible());
    QTest::mouseMove(menu, UpperOf(menu, 0));  // before C
    QTest::mouseRelease(menu, Qt::LeftButton, {}, UpperOf(menu, 0));
    QVERIFY(!Dragging());
    QCOMPARE(StoreNames(f), (QStringList{QStringLiteral("A"), QStringLiteral("C")}));
    QVERIFY(!StoreNames(BookmarkStore::kBar).contains(QStringLiteral("A")));
    QTRY_VERIFY(!menu->isVisible());
    Q_UNUSED(a);
}

void TestBookmarkBar::drag_overMore_itsMenuOpensToDropIn()
{
    // », as a folder's button: what does not fit, to drop among them.
    QStringList names;
    for (int i = 1; i <= 12; ++i) {
        const QString name = QStringLiteral("作品%1").arg(i, 2, 10, QLatin1Char('0'));
        names << name;
        store_->AddBookmark(name, Book(name), std::nullopt, BookmarkStore::kBar);
    }
    ShowBar(300);
    const qsizetype shown = ShownTexts().size();
    QVERIFY(shown >= 1 && shown + 2 <= names.size());
    QToolButton* button = Buttons().at(0);
    const QPoint from = button->rect().center();
    QTest::mousePress(button, Qt::LeftButton, {}, from);
    QTest::mouseMove(button, from + QPoint(QApplication::startDragDistance() + 2, 0));
    QTest::mouseMove(More(), More()->rect().center());
    QMenu* menu = MoreMenu();
    QTRY_VERIFY(menu->isVisible());
    QTest::mouseMove(menu, UpperOf(menu, 1));
    QTest::mouseRelease(menu, Qt::LeftButton, {}, UpperOf(menu, 1));
    QStringList expected = names;
    expected.move(0, int(shown));  // after the first in », before the second
    QCOMPARE(StoreNames(BookmarkStore::kBar), expected);
    QTRY_VERIFY(!menu->isVisible());
}

void TestBookmarkBar::drag_escape_cancelsIt()
{
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    QSignalSpy open(bar_.get(), &BookmarkBar::OpenRequested);
    QToolButton* button = Buttons().at(0);
    QToolButton* other = Buttons().at(1);
    const QPoint from = button->rect().center();
    QTest::mousePress(button, Qt::LeftButton, {}, from);
    QTest::mouseMove(button, from + QPoint(QApplication::startDragDistance() + 2, 0));
    QTest::mouseMove(other, QPoint(other->width() - 2, other->height() / 2));  // after B
    QVERIFY(Dragging());
    QTest::keyClick(bar_.get(), Qt::Key_Escape);
    QVERIFY(!Dragging());
    QTest::mouseRelease(other, Qt::LeftButton, {}, QPoint(other->width() - 2, other->height() / 2));
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("B")}));
    QCOMPARE(open.count(), 0);
}

void TestBookmarkBar::drag_overAnotherWidgetTakingBookmarks_isSentThere()
{
    // As the bookmark manager's list: it gets the drag's events, with the
    // bookmarks' data, and does the moving itself.
    const Id a = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                                     BookmarkStore::kBar);
    ShowBar(800);
    DropSink sink;
    sink.setGeometry(QRect(bar_->mapToGlobal(QPoint(0, bar_->height() + 80)), QSize(200, 120)));
    sink.show();
    QVERIFY(QTest::qWaitForWindowExposed(&sink));
    QToolButton* button = Buttons().at(0);
    const QPoint from = button->rect().center();
    QTest::mousePress(button, Qt::LeftButton, {}, from);
    QTest::mouseMove(button, from + QPoint(QApplication::startDragDistance() + 2, 0));
    const QPoint on = sink.rect().center();
    QCursor::setPos(sink.mapToGlobal(on));  // offscreen: the window under the mouse
    QTest::mouseMove(&sink, on);
    QTest::mouseRelease(&sink, Qt::LeftButton, {}, on);
    QVERIFY(!Dragging());
    QVERIFY2(!sink.types.isEmpty() && sink.types.constFirst() == QEvent::DragEnter &&
                 sink.types.constLast() == QEvent::Drop && sink.types.contains(QEvent::DragMove),
             qPrintable(QString::number(sink.types.size())));
    QCOMPARE(sink.dropped, QList<Id>{a});
    QCOMPARE(StoreNames(BookmarkStore::kBar), QStringList{QStringLiteral("A")});  // its own
}

void TestBookmarkBar::drag_letGoInTheWindow_theMouseGoesOnToWhatIsUnderIt()
{
    // The mouse as the system sends it, to the window: there Qt keeps
    // account of the widget pressed on until let go. The drag taking the
    // release there left A pressed, the mouse going on to it wherever it was.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    // A window shown (offscreen, as the tests run), room below the bar.
    QWidget window;
    auto* bar = new BookmarkBar(*store_, *prompts_, &window);
    bar->setGeometry(0, 0, 800, bar->sizeHint().height());
    window.resize(800, bar->height() + 100);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QList<QToolButton*> buttons = bar->findChildren<QToolButton*>(QStringLiteral("bookmarkButton"));
    std::sort(buttons.begin(), buttons.end(),
              [](const QToolButton* x, const QToolButton* y) { return x->x() < y->x(); });
    QCOMPARE(buttons.size(), 2);
    QToolButton* a = buttons.at(0);
    QToolButton* b = buttons.at(1);
    QWindow* handle = window.windowHandle();
    const QPoint from = a->mapTo(&window, a->rect().center());
    QTest::mousePress(handle, Qt::LeftButton, {}, from);
    QTest::mouseMove(handle, from + QPoint(QApplication::startDragDistance() + 2, 0));
    QVERIFY(Dragging());
    // Let go below the bar: nowhere, nothing moves.
    const QPoint below(from.x(), bar->height() + 50);
    QTest::mouseMove(handle, below);
    QTest::mouseRelease(handle, Qt::LeftButton, {}, below);
    QVERIFY(!Dragging());
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("B")}));
    MouseMoves moves;
    qApp->installEventFilter(&moves);
    QTest::mouseMove(handle, b->mapTo(&window, b->rect().center()));
    qApp->removeEventFilter(&moves);
    QVERIFY(moves.receivers.contains(b));
    QVERIFY(!moves.receivers.contains(a));
}

void TestBookmarkBar::drag_windowBlockedByADialog_endsAndMovesNothing()
{
    // M23 (the full review): a dialog over the window during a drag (the
    // progress of a file operation started before, its failure). Let go
    // there, unseen: the drag went on, and a click after the dialog closed
    // dropped (A after B). The drag ends as the dialog comes; nothing moves.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    QWidget window;
    auto* bar = new BookmarkBar(*store_, *prompts_, &window);
    bar->setGeometry(0, 0, 800, bar->sizeHint().height());
    window.resize(800, bar->height() + 100);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QList<QToolButton*> buttons = bar->findChildren<QToolButton*>(QStringLiteral("bookmarkButton"));
    std::sort(buttons.begin(), buttons.end(),
              [](const QToolButton* x, const QToolButton* y) { return x->x() < y->x(); });
    QCOMPARE(buttons.size(), 2);
    QToolButton* a = buttons.at(0);
    QToolButton* b = buttons.at(1);
    QWindow* handle = window.windowHandle();
    const QPoint from = a->mapTo(&window, a->rect().center());
    QTest::mousePress(handle, Qt::LeftButton, {}, from);
    QTest::mouseMove(handle, from + QPoint(QApplication::startDragDistance() + 2, 0));
    QVERIFY(Dragging());
    {
        QDialog dialog(&window);
        dialog.open();  // window-modal
        QVERIFY(!Dragging());
        QTest::mouseRelease(handle, Qt::LeftButton, {}, from);  // blocked: unseen
        dialog.reject();
    }
    const QPoint after_b = b->mapTo(&window, QPoint(b->width() - 2, b->height() / 2));
    QTest::mouseMove(handle, after_b);
    QTest::mouseClick(handle, Qt::LeftButton, {}, after_b);
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("B")}));
}

void TestBookmarkBar::drag_fromAThirdLevelMenuAsTheSystemSendsIt_goesOntoTheBar()
{
    // M18-10 with the mouse as the system sends it: to the window under it
    // (a menu's, the bar's), which hands it to the menus open (Qt's account
    // of the popups), not to the widget under it.
    const Id g = store_->AddFolder(QStringLiteral("G"), BookmarkStore::kBar);
    const Id s = store_->AddFolder(QStringLiteral("S"), g);
    const Id t = store_->AddFolder(QStringLiteral("T"), s);
    store_->AddBookmark(QStringLiteral("X1"), Book(QStringLiteral("X1")), std::nullopt, t);
    store_->AddBookmark(QStringLiteral("X2"), Book(QStringLiteral("X2")), std::nullopt, t);
    ShowBar(800);
    QMenu* in_g = OpenMenuOf(0);
    QVERIFY(in_g != nullptr);
    in_g->setActiveAction(in_g->actions().at(0));
    QMenu* in_s = in_g->actions().at(0)->menu();
    QTRY_VERIFY(in_s->isVisible());
    in_s->setActiveAction(in_s->actions().at(0));
    QMenu* in_t = in_s->actions().at(0)->menu();
    QTRY_VERIFY(in_t->isVisible());
    // To the window at global: the last menu opened there, else the bar's.
    const QList<QPointer<QMenu>> menus{in_t, in_s, in_g};
    const auto send = [this, &menus](QTest::MouseAction action, const QPoint& global) {
        QWindow* window = bar_->windowHandle();
        for (const QPointer<QMenu>& menu : menus) {
            if (menu != nullptr && menu->isVisible() && menu->geometry().contains(global)) {
                window = menu->windowHandle();
                break;
            }
        }
        QTest::mouseEvent(action, window, Qt::LeftButton, {}, window->mapFromGlobal(global));
    };
    const QPoint from = in_t->mapToGlobal(MiddleOf(in_t, 0));  // X1
    send(QTest::MousePress, from);
    send(QTest::MouseMove, from + QPoint(0, QApplication::startDragDistance() + 2));
    QVERIFY(Dragging());
    send(QTest::MouseMove, in_s->mapToGlobal(UpperOf(in_s, 0)));  // before T: its menu closes
    QTRY_VERIFY(!in_t->isVisible());
    // Before G on the bar, the menus of G and S open: they get the mouse.
    const QPoint on_bar = bar_->mapToGlobal(Buttons().at(0)->geometry().topLeft() + QPoint(2, 4));
    send(QTest::MouseMove, on_bar);
    send(QTest::MouseRelease, on_bar);
    QVERIFY(!Dragging());
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("X1"), QStringLiteral("G")}));
    QCOMPARE(StoreNames(t), QStringList{QStringLiteral("X2")});
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
    Q_UNUSED(s);
}

void TestBookmarkBar::drag_mouseComesAndGoesOverAMenu_itIsNotTold()
{
    // While a drag goes on: a moment later the menu would close the folder's
    // menu the mouse left, or open again one the drag closed (Qt 6.12).
    const Id g = store_->AddFolder(QStringLiteral("G"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt, g);
    ShowBar(800);
    QMenu* menu = OpenMenuOf(0);
    QVERIFY(menu != nullptr);
    EnterLeave told;
    menu->installEventFilter(&told);
    const QPoint from = MiddleOf(menu, 0);
    const QPointF global = menu->mapToGlobal(QPointF(from));
    QTest::mousePress(menu, Qt::LeftButton, {}, from);
    QTest::mouseMove(menu, from + QPoint(0, QApplication::startDragDistance() + 2));
    QVERIFY(Dragging());
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(menu, &leave);
    QEnterEvent enter(QPointF(from), global, global);
    QApplication::sendEvent(menu, &enter);
    QVERIFY(told.types.isEmpty());
    QTest::keyClick(menu, Qt::Key_Escape);  // cancelled
    QVERIFY(!Dragging());
    QTest::mouseRelease(menu, Qt::LeftButton, {}, from);
    // Told again once it is over.
    QApplication::sendEvent(menu, &leave);
    QCOMPARE(told.types, QList<QEvent::Type>{QEvent::Leave});
    menu->removeEventFilter(&told);
}

void TestBookmarkBar::addDrag_betweenButtons_addsThemThereInOrder()
{
    // M18.3: the thumbnails' items, where they are let go, in order; no
    // bubble (as Chrome's).
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    const auto source = MakeSource();
    const BookmarkStore::Page page{QStringLiteral("003.jpg"), 2, BookmarkStore::Mode::Reading};
    StartAddDrag(source.get(), {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt},
                                {QStringLiteral("Y (3/10)"), Book(QStringLiteral("Y")), page}});
    QVERIFY(Dragging());
    const QPoint before_b = Buttons().at(1)->geometry().topLeft() + QPoint(2, 4);
    QTest::mouseMove(bar_.get(), before_b);
    QCOMPARE(QGuiApplication::overrideCursor()->shape(), Qt::DragMoveCursor);
    QTest::mouseRelease(bar_.get(), Qt::LeftButton, {}, before_b);
    QVERIFY(!Dragging());
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("X"), QStringLiteral("Y (3/10)"),
                          QStringLiteral("B")}));
    const BookmarkStore::Item& x = store_->GetBar().children.at(1);
    QCOMPARE(x.location, Book(QStringLiteral("X")));
    QVERIFY(!x.page.has_value());
    const BookmarkStore::Item& y = store_->GetBar().children.at(2);
    QCOMPARE(y.location, Book(QStringLiteral("Y")));
    QCOMPARE(y.page, std::optional<BookmarkStore::Page>(page));
    QVERIFY(bar_->findChild<BookmarkBubble*>() == nullptr);
}

void TestBookmarkBar::addDrag_many_writtenOnce()
{
    // LB-07 (M31.5): many thumbnails let go on the bar: each one added wrote
    // the file and made the bar again; once for them all now.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    const auto source = MakeSource();
    QList<BookmarkBar::NewBookmark> adds;
    for (int i = 0; i < 20; ++i) {
        const QString name = QStringLiteral("X%1").arg(i);
        adds.append({name, Book(name), std::nullopt});
    }
    QSignalSpy changed(store_.get(), &BookmarkStore::Changed);
    StartAddDrag(source.get(), adds);
    QVERIFY(Dragging());
    const QPoint before_b = Buttons().at(1)->geometry().topLeft() + QPoint(2, 4);
    QTest::mouseMove(bar_.get(), before_b);
    QTest::mouseRelease(bar_.get(), Qt::LeftButton, {}, before_b);
    QVERIFY(!Dragging());
    QCOMPARE(store_->GetBar().children.size(), 22);
    QCOMPARE(StoreNames(BookmarkStore::kBar).at(1), QStringLiteral("X0"));
    QCOMPARE(StoreNames(BookmarkStore::kBar).at(20), QStringLiteral("X19"));
    QCOMPARE(changed.count(), 1);
}

void TestBookmarkBar::addDrag_intoAFolderButton_addsThemAtItsEnd()
{
    const Id f = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, f);
    ShowBar(800);
    const auto source = MakeSource();
    StartAddDrag(source.get(), {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}});
    QToolButton* folder = Buttons().at(0);
    QTest::mouseMove(folder, folder->rect().center());
    QVERIFY(folder->isDown());  // shown pressed: into it
    QTest::mouseRelease(folder, Qt::LeftButton, {}, folder->rect().center());
    QCOMPARE(StoreNames(f), (QStringList{QStringLiteral("C"), QStringLiteral("X")}));
    QCOMPARE(StoreNames(BookmarkStore::kBar), QStringList{QStringLiteral("F")});
}

void TestBookmarkBar::addDrag_overAFolderButton_itsMenuOpensToDropIn()
{
    // A moment there opens its menu (M18-11), as for the bar's own drags.
    const Id f = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, f);
    ShowBar(800);
    const auto source = MakeSource();
    StartAddDrag(source.get(), {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}});
    QToolButton* folder = Buttons().at(0);
    QTest::mouseMove(folder, folder->rect().center());
    QMenu* menu = folder->menu();
    QTRY_VERIFY(menu->isVisible());
    QTest::mouseMove(menu, UpperOf(menu, 0));  // before C
    QTest::mouseRelease(menu, Qt::LeftButton, {}, UpperOf(menu, 0));
    QVERIFY(!Dragging());
    QCOMPARE(StoreNames(f), (QStringList{QStringLiteral("X"), QStringLiteral("C")}));
    QTRY_VERIFY(!menu->isVisible());
}

void TestBookmarkBar::addDrag_bookmarkedAlready_addsAnotherOne()
{
    // M18.3, 待確認問題 4: as Chrome's.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    const auto source = MakeSource();
    StartAddDrag(source.get(), {{QStringLiteral("A2"), Book(QStringLiteral("A")), std::nullopt}});
    const QPoint after_a(bar_->width() - 10, bar_->height() / 2);
    QTest::mouseMove(bar_.get(), after_a);
    QTest::mouseRelease(bar_.get(), Qt::LeftButton, {}, after_a);
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("A2")}));
}

void TestBookmarkBar::addDrag_noneToAdd_theBarTakesNothing()
{
    // Nothing to bookmark (other files): not taken on the bar.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    const auto source = MakeSource();
    StartAddDrag(source.get(), {});
    const QPoint after_a(bar_->width() - 10, bar_->height() / 2);
    QTest::mouseMove(bar_.get(), after_a);
    QCOMPARE(QGuiApplication::overrideCursor()->shape(), Qt::ForbiddenCursor);
    QTest::mouseRelease(bar_.get(), Qt::LeftButton, {}, after_a);
    QVERIFY(!Dragging());
    QCOMPARE(StoreNames(BookmarkStore::kBar), QStringList{QStringLiteral("A")});
}

void TestBookmarkBar::addDrag_overAnotherWidget_itsDataIsSentThere()
{
    // The thumbnails' folders take their items so, to move them.
    ShowBar(800);
    FormatSink sink;
    sink.setGeometry(QRect(bar_->mapToGlobal(QPoint(0, bar_->height() + 80)), QSize(200, 120)));
    sink.show();
    QVERIFY(QTest::qWaitForWindowExposed(&sink));
    const auto source = MakeSource();
    StartAddDrag(source.get(), {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}});
    const QPoint on = sink.rect().center();
    QCursor::setPos(sink.mapToGlobal(on));  // offscreen: the window under the mouse
    QTest::mouseMove(&sink, on);
    QCOMPARE(QGuiApplication::overrideCursor()->shape(), Qt::DragMoveCursor);
    QTest::mouseRelease(&sink, Qt::LeftButton, {}, on);
    QVERIFY(!Dragging());
    QVERIFY2(!sink.types.isEmpty() && sink.types.constFirst() == QEvent::DragEnter &&
                 sink.types.constLast() == QEvent::Drop,
             qPrintable(QString::number(sink.types.size())));
    QCOMPARE(sink.dropped, QByteArrayLiteral("items"));
    QVERIFY(store_->GetBar().children.isEmpty());  // nothing added
}

void TestBookmarkBar::addDrag_escape_addsNothing()
{
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    const auto source = MakeSource();
    StartAddDrag(source.get(), {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}});
    const QPoint after_a(bar_->width() - 10, bar_->height() / 2);
    QTest::mouseMove(bar_.get(), after_a);
    QTest::keyClick(bar_.get(), Qt::Key_Escape);
    QVERIFY(!Dragging());
    QTest::mouseRelease(bar_.get(), Qt::LeftButton, {}, after_a);
    QCOMPARE(StoreNames(BookmarkStore::kBar), QStringList{QStringLiteral("A")});
}

void TestBookmarkBar::addDrag_overADropTarget_itTakesItThere()
{
    // M18.3: a place registered for the program's drags (the thumbnails'
    // folders): asked as the drag goes over it, and given it there.
    ShowBar(800);
    FakeTarget target;
    target.setGeometry(QRect(bar_->mapToGlobal(QPoint(0, bar_->height() + 80)), QSize(200, 120)));
    target.show();
    QVERIFY(QTest::qWaitForWindowExposed(&target));
    bar_->AddDropTarget(&target);
    const auto source = MakeSource();
    StartAddDrag(source.get(), {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}});
    const QPoint on = target.rect().center();
    QCursor::setPos(target.mapToGlobal(on));  // offscreen: the window under the mouse
    QTest::mouseMove(&target, on);
    QVERIFY(target.over > 0);
    QCOMPARE(QGuiApplication::overrideCursor()->shape(), Qt::DragMoveCursor);
    QTest::mouseRelease(&target, Qt::LeftButton, {}, on);
    QVERIFY(!Dragging());
    QCOMPARE(target.dropped, QByteArrayLiteral("items"));
    QCOMPARE(target.left, 0);  // given it, not left
    QVERIFY(store_->GetBar().children.isEmpty());
}

void TestBookmarkBar::addDrag_menuOpenedThenLetGoOnADropTarget_menusClosedFirst()
{
    // LB-08 (M31.5): a moment over a folder's button opened its menu; let go
    // then on a place of the window (the folder tree), which may ask first
    // (a name there already), the menu was still open, taking the first
    // click and Enter or Esc. The menus close before the place is given it.
    const Id f = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, f);
    ShowBar(800);
    FakeTarget target;
    target.setGeometry(QRect(bar_->mapToGlobal(QPoint(0, bar_->height() + 80)), QSize(200, 120)));
    target.show();
    QVERIFY(QTest::qWaitForWindowExposed(&target));
    bar_->AddDropTarget(&target);
    const auto source = MakeSource();
    StartAddDrag(source.get(), {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}});
    QToolButton* folder = Buttons().at(0);
    QTest::mouseMove(folder, folder->rect().center());
    QMenu* menu = folder->menu();
    QTRY_VERIFY(menu->isVisible());
    const QPoint on = target.rect().center();
    QCursor::setPos(target.mapToGlobal(on));  // offscreen: the window under the mouse
    QTest::mouseMove(&target, on);
    QVERIFY(target.over > 0);
    QTest::mouseRelease(&target, Qt::LeftButton, {}, on);
    QVERIFY(!Dragging());
    QCOMPARE(target.dropped, QByteArrayLiteral("items"));
    QVERIFY(!target.menu_open_at_drop);
}

void TestBookmarkBar::addDrag_windowBlockedByADialog_nothingGivenToTheTarget()
{
    // M23 (the full review): thumbnails dragged, a dialog over the window
    // meanwhile: the click after it closed gave them to the folder clicked
    // (moved them there). The drag ends as the dialog comes.
    ShowBar(800);
    FakeTarget target;
    target.setGeometry(QRect(bar_->mapToGlobal(QPoint(0, bar_->height() + 80)), QSize(200, 120)));
    target.show();
    QVERIFY(QTest::qWaitForWindowExposed(&target));
    bar_->AddDropTarget(&target);
    const auto source = MakeSource();
    StartAddDrag(source.get(), {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}});
    QVERIFY(Dragging());
    {
        QDialog dialog(bar_->window());
        dialog.setWindowModality(Qt::ApplicationModal);
        dialog.show();
        QVERIFY(!Dragging());
        dialog.reject();
    }
    const QPoint on = target.rect().center();
    QCursor::setPos(target.mapToGlobal(on));
    QTest::mouseMove(&target, on);
    QTest::mouseClick(&target, Qt::LeftButton, {}, on);
    QVERIFY(target.dropped.isEmpty());
    QCOMPARE(target.over, 0);
}

void TestBookmarkBar::addDrag_leavingADropTarget_itIsTold()
{
    // Not taken there: the forbidden cursor; gone on to the bar, it is told
    // (what it showed is hidden), and the bar takes it.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    FakeTarget target;
    target.answer = DropAnswer::Refuse;
    target.setGeometry(QRect(bar_->mapToGlobal(QPoint(0, bar_->height() + 80)), QSize(200, 120)));
    target.show();
    QVERIFY(QTest::qWaitForWindowExposed(&target));
    bar_->AddDropTarget(&target);
    const auto source = MakeSource();
    StartAddDrag(source.get(), {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}});
    const QPoint on = target.rect().center();
    QCursor::setPos(target.mapToGlobal(on));
    QTest::mouseMove(&target, on);
    QCOMPARE(QGuiApplication::overrideCursor()->shape(), Qt::ForbiddenCursor);
    QCOMPARE(target.left, 0);
    const QPoint after_a(bar_->width() - 10, bar_->height() / 2);
    QTest::mouseMove(bar_.get(), after_a);
    QCOMPARE(target.left, 1);
    QTest::mouseRelease(bar_.get(), Qt::LeftButton, {}, after_a);
    QVERIFY(target.dropped.isEmpty());
    QCOMPARE(target.left, 1);
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("X")}));
}

void TestBookmarkBar::addDrag_letGoWhereRefused_theTargetIsToldAfterItWasLeft()
{
    // docs/milestones/M28.5-left-bar.md, M28.5-19: let go where the place
    // refused it, the place is told (the folder tree tells why), once the
    // drag is over and it was left; not given it.
    ShowBar(800);
    FakeTarget target;
    target.answer = DropAnswer::Refuse;
    target.setGeometry(QRect(bar_->mapToGlobal(QPoint(0, bar_->height() + 80)), QSize(200, 120)));
    target.show();
    QVERIFY(QTest::qWaitForWindowExposed(&target));
    bar_->AddDropTarget(&target);
    const auto source = MakeSource();
    StartAddDrag(source.get(), {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}});
    const QPoint on = target.rect().center();
    QCursor::setPos(target.mapToGlobal(on));
    QTest::mouseMove(&target, on);
    QCOMPARE(QGuiApplication::overrideCursor()->shape(), Qt::ForbiddenCursor);
    QTest::mouseRelease(&target, Qt::LeftButton, {}, on);
    QVERIFY(!Dragging());
    QVERIFY(target.dropped.isEmpty());
    QCOMPARE(target.refused, QByteArrayLiteral("items"));
    QCOMPARE(target.left_before_refused, 1);
    QVERIFY(store_->GetBar().children.isEmpty());

    // Taken there: given it, not told of a refusal.
    target.answer = DropAnswer::Take;
    target.refused.clear();
    StartAddDrag(source.get(), {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}});
    QTest::mouseMove(&target, on);
    QTest::mouseRelease(&target, Qt::LeftButton, {}, on);
    QCOMPARE(target.dropped, QByteArrayLiteral("items"));
    QVERIFY(target.refused.isEmpty());
}

void TestBookmarkBar::drag_image_theMouseInItsMiddleALittleLow()
{
    // M18.3-01: as the drags of Windows, the image over the mouse: the mouse
    // in its middle, a little below the center (two thirds down). M19-03:
    // drawn in the bar's window (no window of its own, which Wayland would
    // not let follow the mouse), below the bar.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBarInWindow(800, 400);
    QToolButton* button = Buttons().at(0);
    const QPoint from = button->rect().center();
    QTest::mousePress(button, Qt::LeftButton, {}, from);
    QTest::mouseMove(button, from + QPoint(QApplication::startDragDistance() + 2, 0));
    QVERIFY(Dragging());
    const QPoint below(200, 250);  // in the window, below the bar
    QTest::mouseMove(window_.get(), below);
    QLabel* image = DragImage();
    QVERIFY(image != nullptr && image->isVisible());
    QVERIFY(!image->isWindow());
    QCOMPARE(image->parentWidget(), window_.get());
    QVERIFY(image->width() > 0 && image->height() > 0);
    const QPoint hot_spot(image->width() / 2, image->height() * 2 / 3);
    QCOMPARE(below - image->pos(), hot_spot);
    // So as it moves.
    const QPoint later(300, 300);
    QTest::mouseMove(window_.get(), later);
    QCOMPARE(later - image->pos(), hot_spot);
    QTest::keyClick(window_.get(), Qt::Key_Escape);
    QVERIFY(!Dragging());
    QVERIFY(!image->isVisible());
    QTest::mouseRelease(window_.get(), Qt::LeftButton, {}, later);
}

void TestBookmarkBar::addDrag_image_theMouseInItsMiddleALittleLow()
{
    // M18.3-01: the thumbnails' drags so too, from below the bar in its
    // window (M19-03).
    ShowBarInWindow(800, 400);
    QWidget source(window_.get());
    source.setGeometry(0, 300, 50, 50);
    source.show();
    const QPoint at(5, 5);
    QTest::mousePress(&source, Qt::LeftButton, {}, at);
    QPixmap picture(90, 60);
    picture.fill(Qt::darkGreen);
    bar_->StartAddDrag({{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}},
                       std::make_unique<QMimeData>(), picture, source.mapToGlobal(at));
    QLabel* image = DragImage();
    QVERIFY(image != nullptr && image->isVisible());
    QCOMPARE(image->geometry(),
             QRect(source.mapTo(window_.get(), at) - QPoint(45, 40), QSize(90, 60)));
    // Half seen through, as the drags of Windows: the window under it shows.
    const QColor shown = window_->grab().toImage().pixelColor(image->geometry().center());
    QVERIFY(shown != QColor(Qt::darkGreen));
    QVERIFY(shown != window_->palette().color(QPalette::Window));
    QVERIFY(shown.green() > shown.red());  // the picture's colour in it
    const QPoint later(20, 30);
    QTest::mouseMove(&source, later);
    QCOMPARE(image->pos(), source.mapTo(window_.get(), later) - QPoint(45, 40));
    QTest::keyClick(&source, Qt::Key_Escape);
    QVERIFY(!Dragging());
    QTest::mouseRelease(&source, Qt::LeftButton, {}, later);
}

void TestBookmarkBar::drag_overItselfOrNothing_theArrowNotForbidden()
{
    // M18.3-02: a folder over itself, or over nothing taking drops, is not
    // where it cannot go: the arrow, not the forbidden cursor (which looks
    // as if the drag would not work at all); where it goes, the move cursor.
    store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store_->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    QToolButton* folder = Buttons().at(0);
    QToolButton* other = Buttons().at(1);
    const QPoint from = folder->rect().center();
    QTest::mousePress(folder, Qt::LeftButton, {}, from);
    QTest::mouseMove(folder, from + QPoint(QApplication::startDragDistance() + 2, 0));
    QVERIFY(Dragging());
    QTest::mouseMove(folder, from);  // into itself
    QCOMPARE(DragCursor(), Qt::ArrowCursor);
    QVERIFY(!folder->isDown());
    QTest::mouseMove(other, other->rect().center());  // beside B
    QCOMPARE(DragCursor(), Qt::DragMoveCursor);
    const QPoint nowhere(bar_->width() / 2, bar_->height() + 100);
    QTest::mouseMove(bar_.get(), nowhere);
    QCOMPARE(DragCursor(), Qt::ArrowCursor);
    QTest::mouseRelease(bar_.get(), Qt::LeftButton, {}, nowhere);
    QVERIFY(!Dragging());
    QCOMPARE(StoreNames(BookmarkStore::kBar),
             (QStringList{QStringLiteral("F"), QStringLiteral("B")}));
}

void TestBookmarkBar::drag_overAWidgetNotTakingItsData_theArrow()
{
    // M18.3-02: a widget taking drops, but not bookmarks (as the window,
    // which opens the files dropped from the file explorer), is no place for
    // them rather than one refusing them: the arrow; nothing dropped there.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    FormatSink sink;
    sink.setGeometry(QRect(bar_->mapToGlobal(QPoint(0, bar_->height() + 80)), QSize(200, 120)));
    sink.show();
    QVERIFY(QTest::qWaitForWindowExposed(&sink));
    QToolButton* button = Buttons().at(0);
    const QPoint from = button->rect().center();
    QTest::mousePress(button, Qt::LeftButton, {}, from);
    QTest::mouseMove(button, from + QPoint(QApplication::startDragDistance() + 2, 0));
    const QPoint on = sink.rect().center();
    QCursor::setPos(sink.mapToGlobal(on));  // offscreen: the window under the mouse
    QTest::mouseMove(&sink, on);
    QVERIFY(sink.types.contains(QEvent::DragEnter));
    QCOMPARE(DragCursor(), Qt::ArrowCursor);
    QTest::mouseRelease(&sink, Qt::LeftButton, {}, on);
    QVERIFY(!Dragging());
    QVERIFY(!sink.types.contains(QEvent::Drop));
    QCOMPARE(StoreNames(BookmarkStore::kBar), QStringList{QStringLiteral("A")});
}

void TestBookmarkBar::addDrag_overAWidgetRefusingItThere_forbidden()
{
    // M18.3-02: a widget taking such drops, but not where the mouse is: the
    // forbidden cursor; let go there, nothing is dropped.
    ShowBar(800);
    FormatSink sink;
    sink.takes_there = false;
    sink.setGeometry(QRect(bar_->mapToGlobal(QPoint(0, bar_->height() + 80)), QSize(200, 120)));
    sink.show();
    QVERIFY(QTest::qWaitForWindowExposed(&sink));
    const auto source = MakeSource();
    StartAddDrag(source.get(), {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}});
    const QPoint on = sink.rect().center();
    QCursor::setPos(sink.mapToGlobal(on));  // offscreen: the window under the mouse
    QTest::mouseMove(&sink, on);
    QCOMPARE(DragCursor(), Qt::ForbiddenCursor);
    QTest::mouseRelease(&sink, Qt::LeftButton, {}, on);
    QVERIFY(!Dragging());
    QVERIFY(!sink.types.contains(QEvent::Drop));
    QVERIFY(sink.dropped.isEmpty());
}

void TestBookmarkBar::addDrag_overADropTargetWithNothingThere_theArrow()
{
    // M18.3-02: a place of AddDropTarget() with nothing there for the drag
    // (the thumbnails' empty space, or an item dragged): the arrow; let go
    // there, it is not given it, only told the drag left.
    ShowBar(800);
    FakeTarget target;
    target.answer = DropAnswer::None;
    target.setGeometry(QRect(bar_->mapToGlobal(QPoint(0, bar_->height() + 80)), QSize(200, 120)));
    target.show();
    QVERIFY(QTest::qWaitForWindowExposed(&target));
    bar_->AddDropTarget(&target);
    const auto source = MakeSource();
    StartAddDrag(source.get(), {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}});
    const QPoint on = target.rect().center();
    QCursor::setPos(target.mapToGlobal(on));  // offscreen: the window under the mouse
    QTest::mouseMove(&target, on);
    QVERIFY(target.over > 0);
    QCOMPARE(DragCursor(), Qt::ArrowCursor);
    QTest::mouseRelease(&target, Qt::LeftButton, {}, on);
    QVERIFY(!Dragging());
    QVERIFY(target.dropped.isEmpty());
    QCOMPARE(target.left, 1);
}

void TestBookmarkBar::addDrag_onWayland_onlyTheBarsWindowIsLookedAt()
{
    // M19: Wayland does not tell the program where its windows are (Qt has
    // each at the top left of its screen, so another window of the program,
    // as the bookmark manager, seems over the bar's), and the mouse stays
    // with the window pressed on until it is let go. A drag looks for what
    // is under the mouse in the bar's window only; it does not take the
    // mouse either (only popups can).
    BookmarkBar::SetWaylandForTesting(true);
    const auto restore = qScopeGuard([] { BookmarkBar::SetWaylandForTesting(std::nullopt); });
    ShowBarInWindow(800, 400);
    FakeTarget target;
    target.setParent(window_.get());
    target.setGeometry(0, 100, 400, 200);
    target.show();
    bar_->AddDropTarget(&target);
    FormatSink other;  // where Qt has another window of the program
    other.setGeometry(QRect(target.mapToGlobal(QPoint(0, 0)), target.size()));
    other.show();
    QVERIFY(QTest::qWaitForWindowExposed(&other));
    QWidget source(window_.get());
    source.setGeometry(500, 300, 50, 50);
    source.show();
    StartAddDrag(&source, {{QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt}});
    QVERIFY(Dragging());
    QVERIFY(QWidget::mouseGrabber() == nullptr);
    const QPoint on = source.mapFrom(window_.get(), target.geometry().center());
    QCursor::setPos(source.mapToGlobal(on));  // offscreen: the other window is under it
    QTest::mouseMove(&source, on);
    QVERIFY(target.over > 0);
    QVERIFY(!other.types.contains(QEvent::DragEnter));
    QCOMPARE(DragCursor(), Qt::DragMoveCursor);
    QTest::mouseRelease(&source, Qt::LeftButton, {}, on);
    QVERIFY(!Dragging());
    QCOMPARE(target.dropped, QByteArrayLiteral("items"));
    QVERIFY(other.dropped.isEmpty());
}

void TestBookmarkBar::drag_overTheBarOrItsMenusOrOutOfTheWindow_theImageHidden()
{
    // M19-03 (M18.3-03 had it over the menus): drawn in the bar's window,
    // the image would be under the menus, which open below the bar: hidden
    // over the bar and the menus, the cursor and the lines showing where the
    // drag goes; out of the window too. Back in the window, shown again.
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                        BookmarkStore::kBar);
    const Id f = store_->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    const Id s = store_->AddFolder(QStringLiteral("S"), f);
    store_->AddBookmark(QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt, s);
    ShowBarInWindow(800, 400);
    QToolButton* button = Buttons().at(0);
    QToolButton* folder = Buttons().at(1);
    const QPoint from = button->rect().center();
    QTest::mousePress(button, Qt::LeftButton, {}, from);
    QTest::mouseMove(button, from + QPoint(QApplication::startDragDistance() + 2, 0));
    QVERIFY(Dragging());
    QVERIFY(!ImageShown());          // over the bar
    const QPoint in_window(5, 390);  // left of the menus, below the bar
    QTest::mouseMove(window_.get(), in_window);
    QVERIFY(ImageShown());
    QTest::mouseMove(window_.get(), QPoint(400, 450));  // below the window
    QVERIFY(!ImageShown());
    QTest::mouseMove(window_.get(), in_window);
    QVERIFY(ImageShown());
    QTest::mouseMove(folder, folder->rect().center());
    QVERIFY(!ImageShown());
    QMenu* menu = folder->menu();
    QTRY_VERIFY(menu->isVisible());
    QTest::mouseMove(menu, MiddleOf(menu, 0));  // on S: its menu opens
    QVERIFY(!ImageShown());
    QMenu* submenu = menu->actions().at(0)->menu();
    QTRY_VERIFY(submenu->isVisible());
    QTest::mouseMove(submenu, MiddleOf(submenu, 0));
    QVERIFY(!ImageShown());
    // Below the menus, in the window again.
    QTest::mouseMove(window_.get(), in_window);
    QVERIFY(ImageShown());
    QTest::keyClick(window_.get(), Qt::Key_Escape);  // cancelled
    QVERIFY(!Dragging());
    QVERIFY(!ImageShown());
    QTest::mouseRelease(window_.get(), Qt::LeftButton, {}, in_window);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestBookmarkBar)
#include "test_BookmarkBar.moc"
