#include <QComboBox>
#include <QGuiApplication>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "library/BookmarkStore.h"
#include "ui/Appearance.h"
#include "ui/BookmarkBubble.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

using Id = BookmarkStore::Id;

VfsPath Book(const QString& name)
{
    return VfsPath{QStringLiteral("D:/漫畫/") + name, QString()};
}

}  // namespace

class TestBookmarkBubble : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void construct_added_showsTheBookmarkAndItsFolder();
    void construct_editing_saysEditBookmark();
    void done_editedName_renames();
    void done_emptyName_keepsTheName();
    void done_otherFolder_movesItAndRemembersTheFolder();
    void enter_inTheName_isDone();
    void escape_nameEdited_closesWithoutTheChanges();
    void close_clickedElsewhere_appliesTheChanges();
    void remove_clicked_removesTheBookmark();
    void done_bookmarkRemovedMeanwhile_changesNothing();
    void paint_eachTheme_isFramedAsAMenu();
    void showAt_topLeftCorner_itsLeftEdgeThere();
    void showAt_pastTheRightEdge_keptOnTheScreen();
    void mousePress_inTheNoReplayArea_closesWithoutPassingItOn();

private:
    // A bubble for bookmark_, shown; deleted when it closes.
    BookmarkBubble* Show(bool added = true);
    template <typename T>
    static T* Child(BookmarkBubble* bubble, const char* name)
    {
        return bubble->findChild<T*>(QLatin1String(name));
    }

    std::unique_ptr<QTemporaryDir> dir_;
    std::unique_ptr<BookmarkStore> store_;
    Id serial_ = 0;  // 連載中, with 番外篇 in it
    Id extra_ = 0;
    Id bookmark_ = 0;  // 第01卷, on the bar
};

void TestBookmarkBubble::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    store_ = std::make_unique<BookmarkStore>(dir_->filePath(QStringLiteral("bookmarks.json")));
    store_->Load();
    bookmark_ = store_->AddBookmark(QStringLiteral("第01卷"), Book(QStringLiteral("第01卷.zip")),
                                    std::nullopt, BookmarkStore::kBar);
    serial_ = store_->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    extra_ = store_->AddFolder(QStringLiteral("番外篇"), serial_);
}

void TestBookmarkBubble::cleanup()
{
    store_.reset();
    dir_.reset();
}

BookmarkBubble* TestBookmarkBubble::Show(bool added)
{
    auto* bubble = new BookmarkBubble(*store_, bookmark_, added);
    bubble->ShowAt(QPoint(600, 100));
    return bubble;
}

void TestBookmarkBubble::construct_added_showsTheBookmarkAndItsFolder()
{
    // docs/milestones/M18-bookmarks.md, 圖 1: the name to change, and every
    // folder to put it in, as in the tree.
    QPointer<BookmarkBubble> bubble = Show();
    QCOMPARE(Child<QLabel>(bubble, "bookmarkTitle")->text(), QStringLiteral("Bookmark Added"));
    QCOMPARE(Child<QLineEdit>(bubble, "bookmarkName")->text(), QStringLiteral("第01卷"));
    const QComboBox* folders = Child<QComboBox>(bubble, "bookmarkFolder");
    QCOMPARE(folders->count(), 3);
    QCOMPARE(folders->itemText(0), QStringLiteral("Bookmarks Bar"));
    QCOMPARE(folders->itemText(1).trimmed(), QStringLiteral("連載中"));
    QCOMPARE(folders->itemText(2).trimmed(), QStringLiteral("番外篇"));
    // Indented as deep as it is.
    QVERIFY(folders->itemText(2).indexOf(QStringLiteral("番外篇")) >
            folders->itemText(1).indexOf(QStringLiteral("連載中")));
    QCOMPARE(folders->currentData().value<Id>(), BookmarkStore::kBar);
    QVERIFY(bubble->isVisible());
    delete bubble;
}

void TestBookmarkBubble::construct_editing_saysEditBookmark()
{
    QPointer<BookmarkBubble> bubble = Show(false);
    QCOMPARE(Child<QLabel>(bubble, "bookmarkTitle")->text(), QStringLiteral("Edit Bookmark"));
    delete bubble;
}

void TestBookmarkBubble::done_editedName_renames()
{
    QPointer<BookmarkBubble> bubble = Show();
    Child<QLineEdit>(bubble, "bookmarkName")->setText(QStringLiteral("第一卷"));
    QTest::mouseClick(Child<QPushButton>(bubble, "bookmarkDone"), Qt::LeftButton);
    QTRY_VERIFY(bubble.isNull());  // closed and deleted
    QCOMPARE(store_->Find(bookmark_)->name, QStringLiteral("第一卷"));
}

void TestBookmarkBubble::done_emptyName_keepsTheName()
{
    QPointer<BookmarkBubble> bubble = Show();
    Child<QLineEdit>(bubble, "bookmarkName")->setText(QStringLiteral("   "));
    QTest::mouseClick(Child<QPushButton>(bubble, "bookmarkDone"), Qt::LeftButton);
    QTRY_VERIFY(bubble.isNull());
    QCOMPARE(store_->Find(bookmark_)->name, QStringLiteral("第01卷"));
}

void TestBookmarkBubble::done_otherFolder_movesItAndRemembersTheFolder()
{
    // The folder chosen is where the next bookmark goes (待確認問題 5).
    QPointer<BookmarkBubble> bubble = Show();
    QComboBox* folders = Child<QComboBox>(bubble, "bookmarkFolder");
    folders->setCurrentIndex(folders->findData(QVariant::fromValue(extra_)));
    QTest::mouseClick(Child<QPushButton>(bubble, "bookmarkDone"), Qt::LeftButton);
    QTRY_VERIFY(bubble.isNull());
    QCOMPARE(store_->GetParent(bookmark_), std::optional<Id>(extra_));
    QCOMPARE(store_->GetLastFolder(), extra_);
}

void TestBookmarkBubble::enter_inTheName_isDone()
{
    QPointer<BookmarkBubble> bubble = Show();
    QLineEdit* name = Child<QLineEdit>(bubble, "bookmarkName");
    name->setText(QStringLiteral("第一卷"));
    QTest::keyClick(name, Qt::Key_Return);
    QTRY_VERIFY(bubble.isNull());
    QCOMPARE(store_->Find(bookmark_)->name, QStringLiteral("第一卷"));
}

void TestBookmarkBubble::escape_nameEdited_closesWithoutTheChanges()
{
    // The bookmark stays as it was added: Esc leaves what was typed.
    QPointer<BookmarkBubble> bubble = Show();
    QLineEdit* name = Child<QLineEdit>(bubble, "bookmarkName");
    name->setText(QStringLiteral("第一卷"));
    QComboBox* folders = Child<QComboBox>(bubble, "bookmarkFolder");
    folders->setCurrentIndex(folders->findData(QVariant::fromValue(serial_)));
    QTest::keyClick(name, Qt::Key_Escape);
    QTRY_VERIFY(bubble.isNull());
    QCOMPARE(store_->Find(bookmark_)->name, QStringLiteral("第01卷"));
    QCOMPARE(store_->GetParent(bookmark_), std::optional<Id>(BookmarkStore::kBar));
}

void TestBookmarkBubble::close_clickedElsewhere_appliesTheChanges()
{
    // A click elsewhere closes the popup, as Done does.
    QPointer<BookmarkBubble> bubble = Show();
    Child<QLineEdit>(bubble, "bookmarkName")->setText(QStringLiteral("第一卷"));
    bubble->close();
    QTRY_VERIFY(bubble.isNull());
    QCOMPARE(store_->Find(bookmark_)->name, QStringLiteral("第一卷"));
}

void TestBookmarkBubble::remove_clicked_removesTheBookmark()
{
    QPointer<BookmarkBubble> bubble = Show();
    Child<QLineEdit>(bubble, "bookmarkName")->setText(QStringLiteral("第一卷"));
    QTest::mouseClick(Child<QPushButton>(bubble, "bookmarkRemove"), Qt::LeftButton);
    QTRY_VERIFY(bubble.isNull());
    QVERIFY(store_->Find(bookmark_) == nullptr);
    QVERIFY(store_->GetBar().children.size() == 1);  // the folder stays
}

void TestBookmarkBubble::done_bookmarkRemovedMeanwhile_changesNothing()
{
    QPointer<BookmarkBubble> bubble = Show();
    Child<QLineEdit>(bubble, "bookmarkName")->setText(QStringLiteral("第一卷"));
    QVERIFY(store_->Remove(bookmark_));
    QTest::mouseClick(Child<QPushButton>(bubble, "bookmarkDone"), Qt::LeftButton);
    QTRY_VERIFY(bubble.isNull());
    QVERIFY(store_->Find(bookmark_) == nullptr);
    QCOMPARE(store_->GetBar().children.size(), qsizetype(1));
}

void TestBookmarkBubble::paint_eachTheme_isFramedAsAMenu()
{
    // Over the view as a menu is: its background and border, which in the
    // dark theme stand apart from the thumbnails' background.
    for (const ThemePreference theme : {ThemePreference::Dark, ThemePreference::Light}) {
        ApplyTheme(theme);
        const ThemeColors& colors = theme == ThemePreference::Dark ? DarkTheme() : LightTheme();
        QPointer<BookmarkBubble> bubble = Show();
        const QImage image = bubble->grab().toImage();
        QCOMPARE(image.pixelColor(0, image.height() / 2), colors.menu_border);
        QCOMPARE(image.pixelColor(image.width() - 1, image.height() / 2), colors.menu_border);
        QCOMPARE(image.pixelColor(2, 2), colors.menu_background);
        delete bubble;
    }
    ApplyTheme(ThemePreference::Dark);
}

void TestBookmarkBubble::showAt_topLeftCorner_itsLeftEdgeThere()
{
    // Below a button of the bookmarks bar, at the mouse. Within the frame of
    // 2 pixels that the offscreen platform puts around a window placed
    // before it is shown.
    QPointer<BookmarkBubble> bubble = new BookmarkBubble(*store_, bookmark_, false);
    bubble->ShowAt(QPoint(100, 120), Qt::TopLeftCorner);
    const QPoint off = bubble->pos() - QPoint(100, 120);
    QVERIFY2(off.x() >= 0 && off.x() <= 2 && off.y() >= 0 && off.y() <= 2,
             qPrintable(QStringLiteral("%1,%2").arg(bubble->x()).arg(bubble->y())));
    bubble->close();
    QTRY_VERIFY(bubble.isNull());
}

void TestBookmarkBubble::showAt_pastTheRightEdge_keptOnTheScreen()
{
    // Its left edge near the right of the screen: the screen is that of the
    // point given, not of the right edge past it.
    const QRect area = QGuiApplication::primaryScreen()->availableGeometry();
    QPointer<BookmarkBubble> bubble = new BookmarkBubble(*store_, bookmark_, false);
    bubble->ShowAt(QPoint(area.right() - 10, area.top() + 50), Qt::TopLeftCorner);
    QVERIFY2(
        bubble->geometry().right() <= area.right() + 2,
        qPrintable(QStringLiteral("%1 for %2").arg(bubble->geometry().right()).arg(area.right())));
    QVERIFY(bubble->x() < area.right() - 10);
    bubble->close();
    QTRY_VERIFY(bubble.isNull());
}

void TestBookmarkBubble::mousePress_inTheNoReplayArea_closesWithoutPassingItOn()
{
    // The star that opened it: a click there closes it only (Qt would give
    // the click to the star on Windows, which opened it again).
    QPointer<BookmarkBubble> bubble = Show();
    const QRect star(QPoint(560, 60), QSize(30, 30));  // above it, outside
    QVERIFY(!bubble->geometry().intersects(star));
    bubble->SetNoReplayArea(QRegion(star));
    QTest::mousePress(bubble, Qt::LeftButton, {}, bubble->mapFromGlobal(star.center()));
    QVERIFY(!bubble.isNull());
    QVERIFY(bubble->isHidden());
    QVERIFY(bubble->testAttribute(Qt::WA_NoMouseReplay));
    QTRY_VERIFY(bubble.isNull());
    // Elsewhere: passed on as usual.
    bubble = Show();
    bubble->SetNoReplayArea(QRegion(star));
    QTest::mousePress(bubble, Qt::LeftButton, {}, bubble->mapFromGlobal(QPoint(20, 20)));
    QVERIFY(!bubble.isNull());
    QVERIFY(bubble->isHidden());
    QVERIFY(!bubble->testAttribute(Qt::WA_NoMouseReplay));
    QTRY_VERIFY(bubble.isNull());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestBookmarkBubble)
#include "test_BookmarkBubble.moc"
