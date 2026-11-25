#include <QAction>
#include <QDir>
#include <QLabel>
#include <QMenu>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

#include <algorithm>
#include <memory>

#include "library/BookmarkStore.h"
#include "ui/BookmarkBar.h"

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
    void empty_showsTheHint();
    void storeChanged_buttonsFollow();
    void longName_isCutAndTheTooltipHasItAll();
    void ampersand_isNotAnAccelerator();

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
    // A bar of width, shown off screen.
    void ShowBar(int width);

    std::unique_ptr<QTemporaryDir> dir_;
    std::unique_ptr<BookmarkStore> store_;
    std::unique_ptr<BookmarkBar> bar_;
};

void TestBookmarkBar::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    store_ = std::make_unique<BookmarkStore>(dir_->filePath(QStringLiteral("bookmarks.json")));
    store_->Load();
}

void TestBookmarkBar::cleanup()
{
    bar_.reset();
    store_.reset();
    dir_.reset();
}

void TestBookmarkBar::ShowBar(int width)
{
    bar_ = std::make_unique<BookmarkBar>(*store_);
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
    QMenu* menu = More()->menu();
    emit menu->aboutToShow();
    QStringList hidden;
    for (const QAction* action : menu->actions()) {
        hidden << action->text();
    }
    QCOMPARE(hidden, names.mid(shown.size()));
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

void TestBookmarkBar::empty_showsTheHint()
{
    // How to add a bookmark, where the bookmarks will be.
    ShowBar(800);
    const QLabel* hint = bar_->findChild<QLabel*>(QStringLiteral("bookmarkHint"));
    QVERIFY(hint->isVisible());
    QVERIFY(!hint->text().isEmpty());
    QVERIFY(Buttons().isEmpty());
    QVERIFY(bar_->sizeHint().height() > 0);
}

void TestBookmarkBar::storeChanged_buttonsFollow()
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

void TestBookmarkBar::longName_isCutAndTheTooltipHasItAll()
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

void TestBookmarkBar::ampersand_isNotAnAccelerator()
{
    store_->AddBookmark(QStringLiteral("A&B"), Book(QStringLiteral("A&B")), std::nullopt,
                        BookmarkStore::kBar);
    ShowBar(800);
    QCOMPARE(Buttons().at(0)->text(), QStringLiteral("A&&B"));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestBookmarkBar)
#include "test_BookmarkBar.moc"
