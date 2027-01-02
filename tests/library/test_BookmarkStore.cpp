#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>

#include "library/BookmarkStore.h"

namespace tsuzuku {

namespace {

using Id = BookmarkStore::Id;
using Page = BookmarkStore::Page;

VfsPath Book(const QString& name)
{
    return VfsPath{QStringLiteral("D:/漫畫/") + name, QString()};
}

QByteArray ReadFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

void WriteFile(const QString& path, const QByteArray& data)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    file.write(data);
}

// A bookmark as a file has it: of Book(book), of its page page when that
// is not empty.
QJsonObject BookmarkJson(const QString& name, const QString& book, const QString& page = QString())
{
    QJsonObject object{
        {QStringLiteral("type"), QStringLiteral("bookmark")},
        {QStringLiteral("name"), name},
        {QStringLiteral("location"), QJsonObject{{QStringLiteral("host"), Book(book).host},
                                                 {QStringLiteral("inner"), QString()}}}};
    if (!page.isEmpty()) {
        object.insert(QStringLiteral("page_name"), page);
        object.insert(QStringLiteral("page_index"), 0);
    }
    return object;
}

// A folder as a file has it.
QJsonObject FolderJson(const QString& name, const QJsonArray& children)
{
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("folder")},
                       {QStringLiteral("name"), name},
                       {QStringLiteral("children"), children}};
}

// levels folders, each in the one before, as a file has them.
QJsonObject Nested(int levels)
{
    QJsonObject folder{{QStringLiteral("type"), QStringLiteral("folder")},
                       {QStringLiteral("name"), QStringLiteral("L%1").arg(levels)},
                       {QStringLiteral("children"), QJsonArray()}};
    for (int level = levels - 1; level >= 1; --level) {
        folder = QJsonObject{{QStringLiteral("type"), QStringLiteral("folder")},
                             {QStringLiteral("name"), QStringLiteral("L%1").arg(level)},
                             {QStringLiteral("children"), QJsonArray{folder}}};
    }
    return folder;
}

// How many folders deep the items of folder go.
int DepthOf(const BookmarkStore::Item& folder)
{
    int depth = 0;
    for (const BookmarkStore::Item& item : folder.children) {
        if (item.folder) {
            depth = std::max(depth, 1 + DepthOf(item));
        }
    }
    return depth;
}

// The names of a folder's items, in order.
QStringList NamesIn(const BookmarkStore::Item& folder)
{
    QStringList names;
    for (const BookmarkStore::Item& item : folder.children) {
        names << item.name;
    }
    return names;
}

}  // namespace

class TestBookmarkStore : public QObject {
    Q_OBJECT

private slots:
    void load_laterMajorVersion_readButNotWrittenBack();
    void save_firstOfTheSession_keepsTheFileBeforeAsBak();
    void save_fileUnreadableAtTheStart_theBakOfTheRunBeforeKept_data();
    void save_fileUnreadableAtTheStart_theBakOfTheRunBeforeKept();
    void save_cannotWrite_toldOnceUntilWritten();
    void renamePaths_folderRenamed_bookmarksInItFollowNamesKept();
    void renamePaths_pageMovedToAnotherFolder_leftAsItWas();
    void init();

    void load_missingFile_isEmpty();
    void addBookmark_onTheBar_isLastAndWrittenAtOnce();
    void addBookmark_atPosition_isPutThere();
    void addBookmark_page_keepsItsNameIndexAndMode();
    void addFolder_nested_isReadBackAsATree();
    void find_id_givesTheItemAndItsFolder();
    void findBookmark_locationAndPage_findsOnlyThatOne();
    void findBookmark_hostInAnotherCase_isTheSameOnWindowsOnly();
    void rename_item_changesItsName();
    void move_withinAFolder_changesTheOrder();
    void move_intoAnotherFolder_leavesTheFirst();
    void move_folderIntoItself_isRefused();
    void moveBefore_row_landsWhereDropped();
    void moveBefore_several_keepTheirOrderAndSkipTheRefused();
    void moveBefore_whereItIs_changesNothing();
    void remove_folder_removesWhatIsInIt();
    void removeBookmarks_ofALocation_removesItsBookmarksWhereverTheyAre();
    void removeBookmarks_noneThere_changesNothing();
    void changes_unknownId_changeNothing();
    void lastFolder_notSet_isTheBar();
    void lastFolder_set_isWrittenAndReadBack();
    void lastFolder_removed_isTheBarAgain();
    void lastFolder_itemsSkippedBeforeIt_isTheSameFolder();
    void recentFolders_chosen_mostRecentFirstAtMostFive();
    void recentFolders_save_writtenAndReadBack();
    void recentFolders_goneOrNotAFolder_leftOut();
    void recentFolders_lastFolderOfTheFirstDelivery_isRead();
    void recentFolders_largestPosition_leftOut();
    void changed_eachChange_isSignalled();
    void load_notJson_isRenamedAndStartsEmpty();
    void load_invalidItems_areSkippedWithWarnings();
    void load_folderInsteadOfAFile_isNotReplaced();
    void setSaveEnabled_off_keepsTheFileAsItIs();
    void export_all_theSameFormatWithoutTheRecentFolders();
    void export_cannotWrite_givesTheError();
    void readBookmarksFile_exported_givesItsBar();
    void readBookmarksFile_byteOrderMark_isSkipped();
    void readBookmarksFile_notBookmarks_isRefusedWithTheReason();
    void readBookmarksFile_tooLarge_isRefusedUnread();
    void import_items_addedAtTheEndOfTheFolderWithNewIds();
    void import_invalidItems_areSkippedWithWarnings();
    void import_moreThanTheMost_nothingImported();
    void import_theMost_allImported();
    void import_manyInvalid_aFewWarningsKeptAllCounted();
    void load_locationWrittenOtherwise_isCleaned();
    void import_notAFolder_addedOnTheBar();
    void import_nothing_changesNothing();
    void preview_items_countedNothingAdded();
    void load_deeperThanTheLimit_theDeepFoldersSkipped();
    void import_deeperThanTheLimit_theDeepFoldersSkipped();
    void import_notSkipping_addsThoseBookmarkedAlreadyToo();
    void import_skipExisting_leavesOutThoseBookmarkedAlready();
    void import_skipExisting_onlyTheFirstOfThoseTwiceInTheFile();
    void import_skipExisting_foldersWithNoBookmarkLeftAreNotMade();
    void import_skipExistingAllThere_addsNothing();
    void import_skipExistingHostInAnotherCase_isTheSameOnWindowsOnly();

private:
    QString FilePath() const { return dir_->filePath(QStringLiteral("bookmarks.json")); }
    std::unique_ptr<BookmarkStore> MakeStore() const
    {
        return std::make_unique<BookmarkStore>(FilePath());
    }

    std::unique_ptr<QTemporaryDir> dir_;
};

void TestBookmarkStore::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
}

void TestBookmarkStore::load_missingFile_isEmpty()
{
    const auto store = MakeStore();
    const BookmarkStore::LoadResult result = store->Load();
    QVERIFY(result.warnings.isEmpty());
    QVERIFY(result.backup_file.isEmpty());
    QVERIFY(store->GetBar().folder);
    QCOMPARE(store->GetBar().id, BookmarkStore::kBar);
    QVERIFY(store->GetBar().children.isEmpty());
    QVERIFY(!QFileInfo::exists(FilePath()));  // nothing to write
}

void TestBookmarkStore::addBookmark_onTheBar_isLastAndWrittenAtOnce()
{
    // Bookmarks change seldom: written as they change (docs/project_plan.md,
    // 書籤), not later.
    const auto store = MakeStore();
    store->Load();
    const Id first = store->AddBookmark(QStringLiteral("作品A"), Book(QStringLiteral("作品A")),
                                        std::nullopt, BookmarkStore::kBar);
    const Id second = store->AddBookmark(QStringLiteral("作品B"), Book(QStringLiteral("作品B")),
                                         std::nullopt, BookmarkStore::kBar);
    QVERIFY(first != second);
    QCOMPARE(NamesIn(store->GetBar()),
             (QStringList{QStringLiteral("作品A"), QStringLiteral("作品B")}));
    QVERIFY(QFileInfo::exists(FilePath()));

    const auto again = MakeStore();
    again->Load();
    QCOMPARE(NamesIn(again->GetBar()),
             (QStringList{QStringLiteral("作品A"), QStringLiteral("作品B")}));
    const BookmarkStore::Item& item = again->GetBar().children.at(1);
    QVERIFY(!item.folder);
    QCOMPARE(item.location, Book(QStringLiteral("作品B")));
    QVERIFY(!item.page.has_value());
    QVERIFY(item.added.isValid());
    QVERIFY(item.added.secsTo(QDateTime::currentDateTimeUtc()) < 60);
}

void TestBookmarkStore::addBookmark_atPosition_isPutThere()
{
    const auto store = MakeStore();
    store->Load();
    for (const QString& name : {QStringLiteral("A"), QStringLiteral("C")}) {
        store->AddBookmark(name, Book(name), std::nullopt, BookmarkStore::kBar);
    }
    store->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                       BookmarkStore::kBar, 1);
    store->AddBookmark(QStringLiteral("D"), Book(QStringLiteral("D")), std::nullopt,
                       BookmarkStore::kBar, 99);  // past the end: last
    QCOMPARE(NamesIn(store->GetBar()), (QStringList{QStringLiteral("A"), QStringLiteral("B"),
                                                    QStringLiteral("C"), QStringLiteral("D")}));
}

void TestBookmarkStore::addBookmark_page_keepsItsNameIndexAndMode()
{
    // A bookmark made in the preview or reading mode: the page, as the
    // reading history keeps it (its name, its index when the name is gone),
    // and the mode to open it in.
    const auto store = MakeStore();
    store->Load();
    store->AddBookmark(QStringLiteral("第01卷.zip　45 / 180"), Book(QStringLiteral("第01卷.zip")),
                       Page{QStringLiteral("045.jpg"), 44, BookmarkStore::Mode::Reading},
                       BookmarkStore::kBar);
    const auto again = MakeStore();
    again->Load();
    const BookmarkStore::Item& item = again->GetBar().children.at(0);
    QCOMPARE(item.name, QStringLiteral("第01卷.zip　45 / 180"));
    QVERIFY(item.page.has_value());
    QCOMPARE(item.page->name, QStringLiteral("045.jpg"));
    QCOMPARE(item.page->index, 44);
    QCOMPARE(item.page->mode, BookmarkStore::Mode::Reading);
}

void TestBookmarkStore::addFolder_nested_isReadBackAsATree()
{
    const auto store = MakeStore();
    store->Load();
    const Id serial = store->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    const Id extra = store->AddFolder(QStringLiteral("番外篇"), serial);
    store->AddBookmark(QStringLiteral("第03卷"), Book(QStringLiteral("第03卷.zip")), std::nullopt,
                       serial);
    store->AddBookmark(QStringLiteral("特別篇"), Book(QStringLiteral("特別篇.zip")), std::nullopt,
                       extra);
    store->AddBookmark(QStringLiteral("作品A"), Book(QStringLiteral("作品A")), std::nullopt,
                       BookmarkStore::kBar);

    const auto again = MakeStore();
    again->Load();
    const BookmarkStore::Item& bar = again->GetBar();
    QCOMPARE(NamesIn(bar), (QStringList{QStringLiteral("連載中"), QStringLiteral("作品A")}));
    const BookmarkStore::Item& folder = bar.children.at(0);
    QVERIFY(folder.folder);
    QCOMPARE(NamesIn(folder), (QStringList{QStringLiteral("番外篇"), QStringLiteral("第03卷")}));
    QVERIFY(folder.children.at(0).folder);
    QCOMPARE(NamesIn(folder.children.at(0)), QStringList{QStringLiteral("特別篇")});
}

void TestBookmarkStore::find_id_givesTheItemAndItsFolder()
{
    const auto store = MakeStore();
    store->Load();
    const Id folder = store->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    const Id bookmark = store->AddBookmark(
        QStringLiteral("第03卷"), Book(QStringLiteral("第03卷.zip")), std::nullopt, folder);
    QCOMPARE(store->Find(bookmark)->name, QStringLiteral("第03卷"));
    QCOMPARE(store->GetParent(bookmark), std::optional<Id>(folder));
    QCOMPARE(store->GetParent(folder), std::optional<Id>(BookmarkStore::kBar));
    QCOMPARE(store->Find(BookmarkStore::kBar), &store->GetBar());
    QVERIFY(!store->GetParent(BookmarkStore::kBar).has_value());
    QVERIFY(store->Find(bookmark + 100) == nullptr);
    QVERIFY(!store->GetParent(bookmark + 100).has_value());
}

void TestBookmarkStore::findBookmark_locationAndPage_findsOnlyThatOne()
{
    // What the star shows (docs/milestones/M18-bookmarks.md, 星號): the
    // bookmark of the location bar's location; a book and a page of it are
    // different bookmarks.
    const auto store = MakeStore();
    store->Load();
    const Id folder = store->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    const Id book = store->AddBookmark(QStringLiteral("第01卷"), Book(QStringLiteral("第01卷.zip")),
                                       std::nullopt, BookmarkStore::kBar);
    const Id page = store->AddBookmark(
        QStringLiteral("第01卷 45"), Book(QStringLiteral("第01卷.zip")),
        Page{QStringLiteral("045.jpg"), 44, BookmarkStore::Mode::Preview}, folder);

    const BookmarkStore::Item* found =
        store->FindBookmark(Book(QStringLiteral("第01卷.zip")), std::nullopt);
    QVERIFY(found != nullptr);
    QCOMPARE(found->id, book);
    found = store->FindBookmark(Book(QStringLiteral("第01卷.zip")), QStringLiteral("045.jpg"));
    QVERIFY(found != nullptr);
    QCOMPARE(found->id, page);
    QVERIFY(store->FindBookmark(Book(QStringLiteral("第01卷.zip")), QStringLiteral("046.jpg")) ==
            nullptr);
    QVERIFY(store->FindBookmark(Book(QStringLiteral("第02卷.zip")), std::nullopt) == nullptr);
}

void TestBookmarkStore::findBookmark_hostInAnotherCase_isTheSameOnWindowsOnly()
{
    // As the reading history: file names ignore case on Windows.
    const auto store = MakeStore();
    store->Load();
    store->AddBookmark(QStringLiteral("Book"), VfsPath{QStringLiteral("D:/Comics/Book"), QString()},
                       std::nullopt, BookmarkStore::kBar);
    const bool found = store->FindBookmark(VfsPath{QStringLiteral("d:/comics/BOOK"), QString()},
                                           std::nullopt) != nullptr;
#ifdef Q_OS_WIN
    QVERIFY(found);
#else
    QVERIFY(!found);
#endif
}

void TestBookmarkStore::rename_item_changesItsName()
{
    const auto store = MakeStore();
    store->Load();
    const Id folder = store->AddFolder(QStringLiteral("新增資料夾"), BookmarkStore::kBar);
    const Id bookmark = store->AddBookmark(
        QStringLiteral("第01卷.zip"), Book(QStringLiteral("第01卷.zip")), std::nullopt, folder);
    QVERIFY(store->Rename(folder, QStringLiteral("連載中")));
    QVERIFY(store->Rename(bookmark, QStringLiteral("第一卷")));
    const auto again = MakeStore();
    again->Load();
    QCOMPARE(again->GetBar().children.at(0).name, QStringLiteral("連載中"));
    QCOMPARE(again->GetBar().children.at(0).children.at(0).name, QStringLiteral("第一卷"));
    QVERIFY(!store->Rename(BookmarkStore::kBar, QStringLiteral("書籤列")));  // not the bar
}

void TestBookmarkStore::move_withinAFolder_changesTheOrder()
{
    // The position is among the folder's items without the one moved:
    // dragged on the bar, it goes where it is dropped.
    const auto store = MakeStore();
    store->Load();
    QList<Id> ids;
    for (const QString& name : {QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")}) {
        ids << store->AddBookmark(name, Book(name), std::nullopt, BookmarkStore::kBar);
    }
    QVERIFY(store->Move(ids.at(0), BookmarkStore::kBar, 2));
    QCOMPARE(NamesIn(store->GetBar()),
             (QStringList{QStringLiteral("B"), QStringLiteral("C"), QStringLiteral("A")}));
    QVERIFY(store->Move(ids.at(0), BookmarkStore::kBar, 0));
    QCOMPARE(NamesIn(store->GetBar()),
             (QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")}));
    QVERIFY(store->Move(ids.at(1), BookmarkStore::kBar, -1));  // the end
    QCOMPARE(NamesIn(store->GetBar()),
             (QStringList{QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("B")}));
}

void TestBookmarkStore::move_intoAnotherFolder_leavesTheFirst()
{
    const auto store = MakeStore();
    store->Load();
    const Id folder = store->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    const Id bookmark = store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")),
                                           std::nullopt, BookmarkStore::kBar);
    QVERIFY(store->Move(bookmark, folder, -1));
    QCOMPARE(NamesIn(store->GetBar()), QStringList{QStringLiteral("連載中")});
    QCOMPARE(NamesIn(*store->Find(folder)), QStringList{QStringLiteral("A")});
    QCOMPARE(store->GetParent(bookmark), std::optional<Id>(folder));
    const auto again = MakeStore();
    again->Load();
    QCOMPARE(NamesIn(again->GetBar().children.at(0)), QStringList{QStringLiteral("A")});
}

void TestBookmarkStore::move_folderIntoItself_isRefused()
{
    const auto store = MakeStore();
    store->Load();
    const Id outer = store->AddFolder(QStringLiteral("外"), BookmarkStore::kBar);
    const Id inner = store->AddFolder(QStringLiteral("內"), outer);
    QSignalSpy changed(store.get(), &BookmarkStore::Changed);
    QVERIFY(!store->Move(outer, outer, 0));
    QVERIFY(!store->Move(outer, inner, 0));  // into what is in it
    QVERIFY(!store->Move(BookmarkStore::kBar, outer, 0));
    QVERIFY(!store->Move(inner, inner + 100, 0));  // no such folder
    const Id bookmark = store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")),
                                           std::nullopt, BookmarkStore::kBar);
    QVERIFY(!store->Move(inner, bookmark, 0));  // not a folder
    QCOMPARE(changed.count(), 1);               // the bookmark added
    QCOMPARE(store->GetParent(inner), std::optional<Id>(outer));
}

void TestBookmarkStore::moveBefore_row_landsWhereDropped()
{
    // The row as a view counts it while dragging: the items as they are, the
    // one dragged too (the bookmark manager, the bookmarks bar).
    const auto store = MakeStore();
    store->Load();
    QList<Id> ids;
    for (const QString& name : {QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")}) {
        ids << store->AddBookmark(name, Book(name), std::nullopt, BookmarkStore::kBar);
    }
    // Down: before C, after B.
    QVERIFY(store->MoveBefore({ids.at(0)}, BookmarkStore::kBar, 2));
    QCOMPARE(NamesIn(store->GetBar()),
             (QStringList{QStringLiteral("B"), QStringLiteral("A"), QStringLiteral("C")}));
    // Up: before the first.
    QVERIFY(store->MoveBefore({ids.at(2)}, BookmarkStore::kBar, 0));
    QCOMPARE(NamesIn(store->GetBar()),
             (QStringList{QStringLiteral("C"), QStringLiteral("B"), QStringLiteral("A")}));
    // Past the end, or negative: at the end.
    QVERIFY(store->MoveBefore({ids.at(2)}, BookmarkStore::kBar, 3));
    QCOMPARE(NamesIn(store->GetBar()),
             (QStringList{QStringLiteral("B"), QStringLiteral("A"), QStringLiteral("C")}));
    QVERIFY(store->MoveBefore({ids.at(1)}, BookmarkStore::kBar, -1));
    QCOMPARE(NamesIn(store->GetBar()),
             (QStringList{QStringLiteral("A"), QStringLiteral("C"), QStringLiteral("B")}));
    // From another folder: before the row of this one.
    const Id folder = store->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    const Id inside =
        store->AddBookmark(QStringLiteral("D"), Book(QStringLiteral("D")), std::nullopt, folder);
    QVERIFY(store->MoveBefore({inside}, BookmarkStore::kBar, 1));
    QCOMPARE(NamesIn(store->GetBar()),
             (QStringList{QStringLiteral("A"), QStringLiteral("D"), QStringLiteral("C"),
                          QStringLiteral("B"), QStringLiteral("F")}));
}

void TestBookmarkStore::moveBefore_several_keepTheirOrderAndSkipTheRefused()
{
    const auto store = MakeStore();
    store->Load();
    QList<Id> ids;
    for (const QString& name :
         {QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C"), QStringLiteral("D")}) {
        ids << store->AddBookmark(name, Book(name), std::nullopt, BookmarkStore::kBar);
    }
    // D and A before B.
    QVERIFY(store->MoveBefore({ids.at(3), ids.at(0)}, BookmarkStore::kBar, 1));
    QCOMPARE(NamesIn(store->GetBar()), (QStringList{QStringLiteral("D"), QStringLiteral("A"),
                                                    QStringLiteral("B"), QStringLiteral("C")}));
    // A folder into itself is left, the others go.
    const Id folder = store->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    QVERIFY(store->MoveBefore({folder, ids.at(2)}, folder, -1));
    QCOMPARE(NamesIn(store->GetBar()), (QStringList{QStringLiteral("D"), QStringLiteral("A"),
                                                    QStringLiteral("B"), QStringLiteral("F")}));
    QCOMPARE(NamesIn(*store->Find(folder)), QStringList{QStringLiteral("C")});
    QVERIFY(!store->MoveBefore({folder}, folder, 0));
    QVERIFY(!store->MoveBefore({}, BookmarkStore::kBar, 0));
}

void TestBookmarkStore::moveBefore_whereItIs_changesNothing()
{
    // M23 (the full review): dropped back where it was (before itself, or
    // after it), it was taken out and put back, saved and told: the bar made
    // its buttons again, the manager scrolled.
    const auto store = MakeStore();
    store->Load();
    QList<Id> ids;
    for (const QString& name : {QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")}) {
        ids << store->AddBookmark(name, Book(name), std::nullopt, BookmarkStore::kBar);
    }
    QSignalSpy changed(store.get(), &BookmarkStore::Changed);
    QVERIFY(store->MoveBefore({ids.at(1)}, BookmarkStore::kBar, 1));  // before itself
    QVERIFY(store->MoveBefore({ids.at(1)}, BookmarkStore::kBar, 2));  // after itself
    QVERIFY(store->MoveBefore({ids.at(0), ids.at(1)}, BookmarkStore::kBar, 0));
    QVERIFY(store->Move(ids.at(2), BookmarkStore::kBar, -1));  // at the end already
    QCOMPARE(NamesIn(store->GetBar()),
             (QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")}));
    QCOMPARE(changed.count(), 0);
}

void TestBookmarkStore::remove_folder_removesWhatIsInIt()
{
    const auto store = MakeStore();
    store->Load();
    const Id folder = store->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    const Id inside =
        store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt, folder);
    const Id kept = store->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                                       BookmarkStore::kBar);
    QVERIFY(store->Remove(folder));
    QVERIFY(store->Find(folder) == nullptr);
    QVERIFY(store->Find(inside) == nullptr);
    QVERIFY(store->Find(kept) != nullptr);
    QVERIFY(!store->Remove(BookmarkStore::kBar));
    const auto again = MakeStore();
    again->Load();
    QCOMPARE(NamesIn(again->GetBar()), QStringList{QStringLiteral("B")});
}

void TestBookmarkStore::changes_unknownId_changeNothing()
{
    const auto store = MakeStore();
    store->Load();
    const Id bookmark = store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")),
                                           std::nullopt, BookmarkStore::kBar);
    QSignalSpy changed(store.get(), &BookmarkStore::Changed);
    const Id unknown = bookmark + 100;
    QVERIFY(!store->Rename(unknown, QStringLiteral("X")));
    QVERIFY(!store->Remove(unknown));
    QVERIFY(!store->Move(unknown, BookmarkStore::kBar, 0));
    QCOMPARE(changed.count(), 0);
    // Added into an unknown folder: on the bar.
    store->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt, unknown);
    QCOMPARE(NamesIn(store->GetBar()), (QStringList{QStringLiteral("A"), QStringLiteral("B")}));
}

void TestBookmarkStore::lastFolder_notSet_isTheBar()
{
    const auto store = MakeStore();
    store->Load();
    QCOMPARE(store->GetLastFolder(), BookmarkStore::kBar);
}

void TestBookmarkStore::lastFolder_set_isWrittenAndReadBack()
{
    // Where the next bookmark goes (docs/milestones/M18-bookmarks.md, 待確認
    // 問題 5): the folder chosen last, also after the program starts again.
    const auto store = MakeStore();
    store->Load();
    store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                       BookmarkStore::kBar);
    const Id folder = store->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    const Id inner = store->AddFolder(QStringLiteral("番外篇"), folder);
    store->SetLastFolder(inner);
    QCOMPARE(store->GetLastFolder(), inner);

    const auto again = MakeStore();
    again->Load();
    const BookmarkStore::Item* last = again->Find(again->GetLastFolder());
    QVERIFY(last != nullptr);
    QCOMPARE(last->name, QStringLiteral("番外篇"));
    // Not a folder: unchanged.
    const Id bookmark = again->GetBar().children.at(0).id;
    again->SetLastFolder(bookmark);
    QCOMPARE(again->Find(again->GetLastFolder())->name, QStringLiteral("番外篇"));
}

void TestBookmarkStore::lastFolder_removed_isTheBarAgain()
{
    const auto store = MakeStore();
    store->Load();
    const Id folder = store->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    store->SetLastFolder(folder);
    QVERIFY(store->Remove(folder));
    QCOMPARE(store->GetLastFolder(), BookmarkStore::kBar);
}

void TestBookmarkStore::lastFolder_itemsSkippedBeforeIt_isTheSameFolder()
{
    // last_folder counts the items as written: those skipped before it (not
    // valid, or of a newer version) do not make it another folder.
    WriteFile(FilePath(), R"({"version": "1.0", "bar": [
        {"type": "separator"},
        {"type": "folder", "name": "A", "children": [
            {"type": "bookmark"},
            {"type": "folder", "name": "A2", "children": []},
            {"type": "folder", "name": "A3", "children": []}]},
        {"type": "folder", "name": "B", "children": []}],
        "last_folder": [1, 1]})");
    const auto store = MakeStore();
    store->Load();
    QCOMPARE(NamesIn(store->GetBar()), (QStringList{QStringLiteral("A"), QStringLiteral("B")}));
    const BookmarkStore::Item& a = store->GetBar().children.at(0);
    QCOMPARE(NamesIn(a), (QStringList{QStringLiteral("A2"), QStringLiteral("A3")}));
    QCOMPARE(store->GetLastFolder(), a.children.at(0).id);  // A2
    // One skipped itself: the bar.
    WriteFile(FilePath(), R"({"version": "1.0", "bar": [
        {"type": "separator"},
        {"type": "folder", "name": "B", "children": []}],
        "last_folder": [0]})");
    store->Load();
    QCOMPARE(store->GetLastFolder(), BookmarkStore::kBar);
}

void TestBookmarkStore::recentFolders_chosen_mostRecentFirstAtMostFive()
{
    // M18-04: the folders the bubble lists, as Chrome's; the first is where
    // the next bookmark goes.
    const auto store = MakeStore();
    store->Load();
    QVERIFY(store->GetRecentFolders().isEmpty());
    QList<Id> folders;
    for (int i = 1; i <= 7; ++i) {
        folders << store->AddFolder(QStringLiteral("F%1").arg(i), BookmarkStore::kBar);
    }
    for (const Id folder : folders) {
        store->SetLastFolder(folder);
    }
    QCOMPARE(store->GetRecentFolders(), (QList<Id>{folders.at(6), folders.at(5), folders.at(4),
                                                   folders.at(3), folders.at(2)}));
    // Chosen again: first, not twice.
    QSignalSpy changed(store.get(), &BookmarkStore::Changed);
    store->SetLastFolder(folders.at(3));
    QCOMPARE(store->GetRecentFolders(), (QList<Id>{folders.at(3), folders.at(6), folders.at(5),
                                                   folders.at(4), folders.at(2)}));
    QCOMPARE(store->GetLastFolder(), folders.at(3));
    QCOMPARE(changed.count(), 1);
    store->SetLastFolder(folders.at(3));  // first already: no change
    QCOMPARE(changed.count(), 1);
    // The bar is one of them too.
    store->SetLastFolder(BookmarkStore::kBar);
    QCOMPARE(store->GetRecentFolders().constFirst(), BookmarkStore::kBar);
    QCOMPARE(store->GetLastFolder(), BookmarkStore::kBar);
}

void TestBookmarkStore::recentFolders_save_writtenAndReadBack()
{
    // By their positions from the bar ([] the bar), as last_folder was.
    const auto store = MakeStore();
    store->Load();
    const Id serial = store->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    const Id extra = store->AddFolder(QStringLiteral("番外篇"), serial);
    store->SetLastFolder(serial);
    store->SetLastFolder(BookmarkStore::kBar);
    store->SetLastFolder(extra);
    const QJsonObject root = QJsonDocument::fromJson(ReadFile(FilePath())).object();
    QCOMPARE(root.value(QStringLiteral("recent_folders")).toArray(),
             (QJsonArray{QJsonArray{0, 0}, QJsonArray{}, QJsonArray{0}}));
    QVERIFY(!root.contains(QStringLiteral("last_folder")));
    const auto again = MakeStore();
    again->Load();
    const QList<Id> recent = again->GetRecentFolders();
    QCOMPARE(recent.size(), 3);
    QCOMPARE(again->Find(recent.at(0))->name, QStringLiteral("番外篇"));
    QCOMPARE(recent.at(1), BookmarkStore::kBar);
    QCOMPARE(again->Find(recent.at(2))->name, QStringLiteral("連載中"));
}

void TestBookmarkStore::recentFolders_goneOrNotAFolder_leftOut()
{
    const auto store = MakeStore();
    store->Load();
    const Id a = store->AddFolder(QStringLiteral("A"), BookmarkStore::kBar);
    const Id b = store->AddFolder(QStringLiteral("B"), BookmarkStore::kBar);
    const Id bookmark = store->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")),
                                           std::nullopt, BookmarkStore::kBar);
    store->SetLastFolder(a);
    store->SetLastFolder(b);
    store->SetLastFolder(bookmark);  // not a folder: unchanged
    QCOMPARE(store->GetRecentFolders(), (QList<Id>{b, a}));
    QVERIFY(store->Remove(b));
    QCOMPARE(store->GetRecentFolders(), QList<Id>{a});
    QCOMPARE(store->GetLastFolder(), a);
    // In the file: those not folders kept are left out.
    WriteFile(FilePath(), R"({"version": "1.0", "bar": [
        {"type": "folder", "name": "A", "children": []},
        {"type": "bookmark", "name": "C", "location": {"host": "D:/C", "inner": ""}}],
        "recent_folders": [[1], [5], "x", [0], [0]]})");
    store->Load();
    QCOMPARE(store->GetRecentFolders(), QList<Id>{store->GetBar().children.at(0).id});
}

void TestBookmarkStore::recentFolders_lastFolderOfTheFirstDelivery_isRead()
{
    // The files written before M18-04 have one folder only.
    WriteFile(FilePath(), R"({"version": "1.0", "bar": [
        {"type": "folder", "name": "A", "children": []},
        {"type": "folder", "name": "B", "children": []}],
        "last_folder": [1]})");
    const auto store = MakeStore();
    store->Load();
    QCOMPARE(store->GetRecentFolders(), QList<Id>{store->GetBar().children.at(1).id});
}

void TestBookmarkStore::recentFolders_largestPosition_leftOut()
{
    // Counted from 1 as the items are: the largest int is no overflow
    // (review; MSVC wrapped it around, so nothing showed).
    WriteFile(FilePath(), R"({"version": "1.0",
        "bar": [{"type": "folder", "name": "F", "children": []}],
        "recent_folders": [[2147483647], [0]]})");
    const auto store = MakeStore();
    store->Load();
    QCOMPARE(store->GetRecentFolders(), QList<Id>{store->GetBar().children.at(0).id});
}

void TestBookmarkStore::changed_eachChange_isSignalled()
{
    const auto store = MakeStore();
    store->Load();
    QSignalSpy changed(store.get(), &BookmarkStore::Changed);
    const Id folder = store->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    const Id bookmark = store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")),
                                           std::nullopt, BookmarkStore::kBar);
    store->Rename(bookmark, QStringLiteral("B"));
    store->Move(bookmark, folder, 0);
    store->Remove(bookmark);
    QCOMPARE(changed.count(), 5);
    store->Rename(folder, QStringLiteral("連載中"));  // the same name: no change
    QCOMPARE(changed.count(), 5);
}

void TestBookmarkStore::load_notJson_isRenamedAndStartsEmpty()
{
    // As the reading history and settings.json: kept aside for a look later.
    WriteFile(FilePath(), "{ not json");
    const auto store = MakeStore();
    const BookmarkStore::LoadResult result = store->Load();
    QVERIFY(!result.backup_file.isEmpty());
    QVERIFY(QFileInfo::exists(result.backup_file));
    QCOMPARE(ReadFile(result.backup_file), QByteArray("{ not json"));
    QVERIFY(!result.warnings.isEmpty());
    QVERIFY(store->GetBar().children.isEmpty());
    // Written again from scratch.
    store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                       BookmarkStore::kBar);
    const auto again = MakeStore();
    QVERIFY(again->Load().warnings.isEmpty());
    QCOMPARE(NamesIn(again->GetBar()), QStringList{QStringLiteral("A")});
}

void TestBookmarkStore::import_moreThanTheMost_nothingImported()
{
    // LB-05 (M31.5): no limit on the items imported, a file of 16 MB holding
    // hundreds of thousands: at most kMaxImportItems at a time; more, none
    // (Preview() says so first, without reading them all).
    QJsonArray bar;
    for (int i = 0; i <= BookmarkStore::kMaxImportItems; ++i) {
        bar.append(BookmarkJson(QStringLiteral("書%1").arg(i), QStringLiteral("書%1").arg(i)));
    }
    QVERIFY(BookmarkStore::Preview(bar).too_many);
    BookmarkStore store(FilePath());
    store.Load();
    const BookmarkStore::ImportResult result = store.Import(bar, BookmarkStore::kBar);
    QVERIFY(result.too_many);
    QVERIFY(result.items.isEmpty());
    QVERIFY(store.GetBar().children.isEmpty());
}

void TestBookmarkStore::import_theMost_allImported()
{
    QJsonArray bar;
    for (int i = 0; i < BookmarkStore::kMaxImportItems; ++i) {
        bar.append(BookmarkJson(QStringLiteral("書%1").arg(i), QStringLiteral("書%1").arg(i)));
    }
    QVERIFY(!BookmarkStore::Preview(bar).too_many);
    BookmarkStore store(FilePath());
    store.Load();
    const BookmarkStore::ImportResult result = store.Import(bar, BookmarkStore::kBar);
    QVERIFY(!result.too_many);
    QCOMPARE(result.bookmarks, BookmarkStore::kMaxImportItems);
}

void TestBookmarkStore::import_manyInvalid_aFewWarningsKeptAllCounted()
{
    // LB-05 (M31.5): every item skipped kept a warning (each one logged);
    // a few are kept, and all are counted (the dialog tells how many).
    QJsonArray bar;
    for (int i = 0; i < 500; ++i) {
        bar.append(QStringLiteral("text"));
    }
    bar.append(BookmarkJson(QStringLiteral("好的"), QStringLiteral("好的")));
    const BookmarkStore::ImportResult preview = BookmarkStore::Preview(bar);
    QCOMPARE(preview.skipped, 500);
    QVERIFY(preview.warnings.size() <= BookmarkStore::kMaxWarnings + 1);
    QCOMPARE(preview.bookmarks, 1);
}

void TestBookmarkStore::load_locationWrittenOtherwise_isCleaned()
{
    // LB-06 (M31.5): a location edited in the file (backslashes, a separator
    // at the end) was gone to as written: the folder above, the title and
    // the star were not right, and the star added it again. Read as a path
    // typed is, as the last location is.
    const QString folder = dir_->filePath(QStringLiteral("漫畫/作品A"));
    const QJsonObject edited{
        {QStringLiteral("type"), QStringLiteral("bookmark")},
        {QStringLiteral("name"), QStringLiteral("作品A")},
        {QStringLiteral("location"),
         QJsonObject{{QStringLiteral("host"), QDir::toNativeSeparators(folder) + QDir::separator()},
                     {QStringLiteral("inner"), QString()}}},
    };
    WriteFile(FilePath(),
              QJsonDocument(QJsonObject{{QStringLiteral("version"), QStringLiteral("1.0")},
                                        {QStringLiteral("bar"), QJsonArray{edited}}})
                  .toJson());
    BookmarkStore store(FilePath());
    store.Load();
    QCOMPARE(store.GetBar().children.size(), 1);
    QCOMPARE(store.GetBar().children.first().location.host, folder);
    QVERIFY(store.FindBookmark(VfsPath{folder, QString()}, std::nullopt) != nullptr);
}

void TestBookmarkStore::load_invalidItems_areSkippedWithWarnings()
{
    const QJsonObject good{
        {QStringLiteral("type"), QStringLiteral("bookmark")},
        {QStringLiteral("name"), QStringLiteral("好的")},
        {QStringLiteral("location"),
         QJsonObject{{QStringLiteral("host"), QStringLiteral("D:/漫畫/好的")},
                     {QStringLiteral("inner"), QString()}}},
    };
    const QJsonObject no_location{
        {QStringLiteral("type"), QStringLiteral("bookmark")},
        {QStringLiteral("name"), QStringLiteral("沒有位置")},
    };
    const QJsonObject unknown_type{
        {QStringLiteral("type"), QStringLiteral("separator")},
        {QStringLiteral("name"), QStringLiteral("不認得")},
    };
    QJsonObject bad_page = good;
    bad_page.insert(QStringLiteral("name"), QStringLiteral("頁面不對"));
    bad_page.insert(QStringLiteral("page_name"), QStringLiteral("045.jpg"));
    bad_page.insert(QStringLiteral("page_index"), -3);
    const QJsonObject folder{
        {QStringLiteral("type"), QStringLiteral("folder")},
        {QStringLiteral("name"), QStringLiteral("資料夾")},
        {QStringLiteral("children"), QJsonArray{no_location, good}},
    };
    WriteFile(FilePath(),
              QJsonDocument(QJsonObject{{QStringLiteral("version"), QStringLiteral("1.0")},
                                        {QStringLiteral("bar"),
                                         QJsonArray{good, no_location, unknown_type, bad_page,
                                                    folder, QStringLiteral("text")}}})
                  .toJson());
    const auto store = MakeStore();
    const BookmarkStore::LoadResult result = store->Load();
    QVERIFY(result.backup_file.isEmpty());
    QCOMPARE(result.warnings.size(), 5);  // four on the bar, one in the folder
    QCOMPARE(NamesIn(store->GetBar()),
             (QStringList{QStringLiteral("好的"), QStringLiteral("資料夾")}));
    QCOMPARE(NamesIn(store->GetBar().children.at(1)), QStringList{QStringLiteral("好的")});
}

void TestBookmarkStore::load_folderInsteadOfAFile_isNotReplaced()
{
    // Cannot be read: starts empty, and nothing is written over it.
    QVERIFY(QDir().mkpath(FilePath()));
    const auto store = MakeStore();
    const BookmarkStore::LoadResult result = store->Load();
    QVERIFY(!result.warnings.isEmpty());
    store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                       BookmarkStore::kBar);
    QCOMPARE(NamesIn(store->GetBar()), QStringList{QStringLiteral("A")});  // in memory
    QVERIFY(QFileInfo(FilePath()).isDir());
    QString error;
    QVERIFY(!store->Save(&error));
    QVERIFY(!error.isEmpty());
}

void TestBookmarkStore::setSaveEnabled_off_keepsTheFileAsItIs()
{
    // --screenshot: the user's bookmarks are not changed.
    const auto store = MakeStore();
    store->Load();
    store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                       BookmarkStore::kBar);
    const QByteArray before = ReadFile(FilePath());
    store->SetSaveEnabled(false);
    store->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                       BookmarkStore::kBar);
    QCOMPARE(NamesIn(store->GetBar()), (QStringList{QStringLiteral("A"), QStringLiteral("B")}));
    QCOMPARE(ReadFile(FilePath()), before);
}

void TestBookmarkStore::export_all_theSameFormatWithoutTheRecentFolders()
{
    // M18-07: what bookmarks.json has, but the folders chosen last (they are
    // this program's, not the bookmarks').
    const auto store = MakeStore();
    store->Load();
    store->AddBookmark(QStringLiteral("第01卷"), Book(QStringLiteral("第01卷.zip")),
                       Page{QStringLiteral("045.jpg"), 44, BookmarkStore::Mode::Reading},
                       BookmarkStore::kBar);
    const Id folder = store->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    store->AddBookmark(QStringLiteral("第02卷"), Book(QStringLiteral("第02卷")), std::nullopt,
                       folder);
    store->SetLastFolder(folder);
    const QString out = dir_->filePath(QStringLiteral("匯出.json"));
    QString error;
    QVERIFY2(store->Export(out, &error), qPrintable(error));
    const QJsonObject saved = QJsonDocument::fromJson(ReadFile(FilePath())).object();
    const QJsonObject exported = QJsonDocument::fromJson(ReadFile(out)).object();
    QVERIFY(saved.contains(QStringLiteral("recent_folders")));
    QCOMPARE(exported.keys(), (QStringList{QStringLiteral("bar"), QStringLiteral("version")}));
    QCOMPARE(exported.value(QStringLiteral("version")), saved.value(QStringLiteral("version")));
    QCOMPARE(exported.value(QStringLiteral("bar")), saved.value(QStringLiteral("bar")));
}

void TestBookmarkStore::export_cannotWrite_givesTheError()
{
    const auto store = MakeStore();
    store->Load();
    QString error;
    QVERIFY(!store->Export(dir_->filePath(QStringLiteral("沒有/匯出.json")), &error));
    QVERIFY(!error.isEmpty());
}

void TestBookmarkStore::readBookmarksFile_exported_givesItsBar()
{
    const auto store = MakeStore();
    store->Load();
    const Id folder = store->AddFolder(QStringLiteral("連載中"), BookmarkStore::kBar);
    store->AddBookmark(QStringLiteral("第02卷"), Book(QStringLiteral("第02卷")), std::nullopt,
                       folder);
    const QString out = dir_->filePath(QStringLiteral("匯出.json"));
    QVERIFY(store->Export(out));
    BookmarkStore::FileError error = BookmarkStore::FileError::CannotRead;
    const std::optional<QJsonArray> bar = BookmarkStore::ReadBookmarksFile(out, &error);
    QVERIFY(bar.has_value());
    QCOMPARE(QJsonValue(*bar),
             QJsonDocument::fromJson(ReadFile(out)).object().value(QStringLiteral("bar")));
    // bookmarks.json itself too.
    QVERIFY(BookmarkStore::ReadBookmarksFile(FilePath()).has_value());
}

void TestBookmarkStore::readBookmarksFile_byteOrderMark_isSkipped()
{
    // As Notepad may write it, edited.
    const QString path = dir_->filePath(QStringLiteral("bom.json"));
    WriteFile(path, QByteArray("\xEF\xBB\xBF") + R"({"version": "1.0", "bar": []})");
    const std::optional<QJsonArray> bar = BookmarkStore::ReadBookmarksFile(path);
    QVERIFY(bar.has_value());
    QVERIFY(bar->isEmpty());
}

void TestBookmarkStore::readBookmarksFile_notBookmarks_isRefusedWithTheReason()
{
    using FileError = BookmarkStore::FileError;
    const auto refused = [](const QString& path, FileError expected) {
        FileError error =
            expected == FileError::NotJson ? FileError::CannotRead : FileError::NotJson;
        QString reason;
        const bool read = BookmarkStore::ReadBookmarksFile(path, &error, &reason).has_value();
        return !read && error == expected &&
               (expected == FileError::NoBookmarks || !reason.isEmpty());
    };
    QVERIFY(refused(dir_->filePath(QStringLiteral("沒有.json")), FileError::CannotRead));
    QVERIFY(refused(dir_->path(), FileError::Folder));  // its own error (M18.5-R2)
    const QString text = dir_->filePath(QStringLiteral("text.json"));
    WriteFile(text, "not json");
    QVERIFY(refused(text, FileError::NotJson));
    const QString shortcuts = dir_->filePath(QStringLiteral("shortcuts.json"));
    WriteFile(shortcuts, R"({"format": "tsuzuku-keyboard-shortcuts", "version": 1})");
    QVERIFY(refused(shortcuts, FileError::NoBookmarks));
    const QString array = dir_->filePath(QStringLiteral("array.json"));
    WriteFile(array, "[]");
    QVERIFY(refused(array, FileError::NoBookmarks));
}

void TestBookmarkStore::readBookmarksFile_tooLarge_isRefusedUnread()
{
    // A video chosen by mistake is not read into memory (review of M18-07).
    const QString path = dir_->filePath(QStringLiteral("big.json"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.resize(BookmarkStore::kMaxFileSize + 1));
    file.close();
    BookmarkStore::FileError error = BookmarkStore::FileError::NotJson;
    QString reason;
    QVERIFY(!BookmarkStore::ReadBookmarksFile(path, &error, &reason).has_value());
    QCOMPARE(error, BookmarkStore::FileError::TooLarge);
    QVERIFY(!reason.isEmpty());
}

void TestBookmarkStore::import_items_addedAtTheEndOfTheFolderWithNewIds()
{
    // M18-07: at the end of the folder chosen, as copies: the file's own
    // recent folders are not taken.
    const auto store = MakeStore();
    store->Load();
    const Id a = store->AddBookmark(
        QStringLiteral("A"), Book(QStringLiteral("A")),
        Page{QStringLiteral("012.jpg"), 11, BookmarkStore::Mode::Reading}, BookmarkStore::kBar);
    const Id f = store->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, f);
    store->AddFolder(QStringLiteral("G"), f);
    store->SetLastFolder(f);
    const QString out = dir_->filePath(QStringLiteral("匯出.json"));
    QVERIFY(store->Export(out));
    const std::optional<QJsonArray> bar = BookmarkStore::ReadBookmarksFile(out);
    QVERIFY(bar.has_value());

    QSignalSpy changed(store.get(), &BookmarkStore::Changed);
    const BookmarkStore::ImportResult result = store->Import(*bar, f);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(result.folder, f);
    QCOMPARE(result.bookmarks, 2);  // A, and C in F
    QCOMPARE(result.folders, 2);    // F, and G in it
    QVERIFY(result.warnings.isEmpty());
    const BookmarkStore::Item* into = store->Find(f);
    QCOMPARE(NamesIn(*into), (QStringList{QStringLiteral("C"), QStringLiteral("G"),
                                          QStringLiteral("A"), QStringLiteral("F")}));
    QCOMPARE(result.items, (QList<Id>{into->children.at(2).id, into->children.at(3).id}));
    // New ids, each once.
    QVERIFY(!result.items.contains(a) && !result.items.contains(f));
    QVERIFY(result.items.at(0) != result.items.at(1));
    QCOMPARE(store->GetParent(result.items.at(0)), std::optional<Id>(f));
    const BookmarkStore::Item* copy = store->Find(result.items.at(0));
    QCOMPARE(copy->location, Book(QStringLiteral("A")));
    QCOMPARE(
        copy->page,
        (std::optional<Page>(Page{QStringLiteral("012.jpg"), 11, BookmarkStore::Mode::Reading})));
    QCOMPARE(NamesIn(*store->Find(result.items.at(1))),
             (QStringList{QStringLiteral("C"), QStringLiteral("G")}));
    QCOMPARE(store->GetRecentFolders(), QList<Id>{f});
    // Written.
    const auto again = MakeStore();
    again->Load();
    QCOMPARE(NamesIn(again->GetBar().children.at(1)),
             (QStringList{QStringLiteral("C"), QStringLiteral("G"), QStringLiteral("A"),
                          QStringLiteral("F")}));
}

void TestBookmarkStore::import_invalidItems_areSkippedWithWarnings()
{
    // Read as bookmarks.json is.
    const QJsonObject good{
        {QStringLiteral("type"), QStringLiteral("bookmark")},
        {QStringLiteral("name"), QStringLiteral("好的")},
        {QStringLiteral("location"),
         QJsonObject{{QStringLiteral("host"), QStringLiteral("D:/漫畫/好的")}}},
    };
    const QJsonObject no_location{
        {QStringLiteral("type"), QStringLiteral("bookmark")},
        {QStringLiteral("name"), QStringLiteral("沒有位置")},
    };
    const QJsonObject folder{
        {QStringLiteral("type"), QStringLiteral("folder")},
        {QStringLiteral("name"), QStringLiteral("資料夾")},
        {QStringLiteral("children"), QJsonArray{no_location, good}},
    };
    const auto store = MakeStore();
    store->Load();
    const BookmarkStore::ImportResult result =
        store->Import(QJsonArray{good, no_location, folder, 3}, BookmarkStore::kBar);
    QCOMPARE(result.warnings.size(), 3);
    QCOMPARE(result.bookmarks, 2);
    QCOMPARE(result.folders, 1);
    QCOMPARE(NamesIn(store->GetBar()),
             (QStringList{QStringLiteral("好的"), QStringLiteral("資料夾")}));
    QCOMPARE(NamesIn(store->GetBar().children.at(1)), QStringList{QStringLiteral("好的")});
}

void TestBookmarkStore::import_notAFolder_addedOnTheBar()
{
    // As AddBookmark() does.
    const auto store = MakeStore();
    store->Load();
    const Id a = store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                                    BookmarkStore::kBar);
    const QJsonArray bar{QJsonObject{{QStringLiteral("type"), QStringLiteral("folder")},
                                     {QStringLiteral("name"), QStringLiteral("F")}}};
    const BookmarkStore::ImportResult result = store->Import(bar, a);
    QCOMPARE(result.folder, BookmarkStore::kBar);
    QCOMPARE(NamesIn(store->GetBar()), (QStringList{QStringLiteral("A"), QStringLiteral("F")}));
    QCOMPARE(result.folders, 1);
    QCOMPARE(result.bookmarks, 0);
}

void TestBookmarkStore::import_nothing_changesNothing()
{
    const auto store = MakeStore();
    store->Load();
    QSignalSpy changed(store.get(), &BookmarkStore::Changed);
    const BookmarkStore::ImportResult result = store->Import(QJsonArray{}, BookmarkStore::kBar);
    QVERIFY(result.items.isEmpty());
    QCOMPARE(changed.count(), 0);
    QVERIFY(!QFileInfo::exists(FilePath()));
}

void TestBookmarkStore::preview_items_countedNothingAdded()
{
    // Whether a file has bookmarks to import, before asking where they go.
    const QJsonObject good{
        {QStringLiteral("type"), QStringLiteral("bookmark")},
        {QStringLiteral("name"), QStringLiteral("好的")},
        {QStringLiteral("location"),
         QJsonObject{{QStringLiteral("host"), QStringLiteral("D:/漫畫/好的")}}},
    };
    const QJsonObject folder{{QStringLiteral("type"), QStringLiteral("folder")},
                             {QStringLiteral("name"), QStringLiteral("資料夾")},
                             {QStringLiteral("children"), QJsonArray{good}}};
    const QJsonObject no_location{{QStringLiteral("type"), QStringLiteral("bookmark")},
                                  {QStringLiteral("name"), QStringLiteral("沒有位置")}};
    const BookmarkStore::ImportResult result =
        BookmarkStore::Preview(QJsonArray{good, folder, no_location});
    QCOMPARE(result.bookmarks, 2);
    QCOMPARE(result.folders, 1);
    QCOMPARE(result.warnings.size(), 1);
    QVERIFY(result.items.isEmpty());  // nothing added
    QCOMPARE(BookmarkStore::Preview(QJsonArray{no_location}).bookmarks, 0);
}

void TestBookmarkStore::load_deeperThanTheLimit_theDeepFoldersSkipped()
{
    // The JSON parser reads files at most 1024 levels deep, each folder
    // takes two: deeper folders are skipped (review of M18-07), so that
    // bookmarks.json can always be read again.
    WriteFile(FilePath(),
              QJsonDocument(QJsonObject{{QStringLiteral("version"), QStringLiteral("1.0")},
                                        {QStringLiteral("bar"),
                                         QJsonArray{Nested(BookmarkStore::kMaxDepth + 1)}}})
                  .toJson());
    const auto store = MakeStore();
    const BookmarkStore::LoadResult result = store->Load();
    QVERIFY(result.backup_file.isEmpty());
    QCOMPARE(result.warnings.size(), 1);  // the first too deep, with what is in it
    QCOMPARE(DepthOf(store->GetBar()), BookmarkStore::kMaxDepth);
}

void TestBookmarkStore::import_deeperThanTheLimit_theDeepFoldersSkipped()
{
    // From the folder they go into: in one on the bar, one level less.
    const auto store = MakeStore();
    store->Load();
    const Id folder = store->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    const BookmarkStore::ImportResult result =
        store->Import(QJsonArray{Nested(BookmarkStore::kMaxDepth)}, folder);
    QCOMPARE(result.folders, BookmarkStore::kMaxDepth - 1);
    QCOMPARE(result.warnings.size(), 1);
    QCOMPARE(DepthOf(store->GetBar()), BookmarkStore::kMaxDepth);
    // Written as it can be read again.
    const auto again = MakeStore();
    const BookmarkStore::LoadResult loaded = again->Load();
    QVERIFY(loaded.warnings.isEmpty());
    QCOMPARE(DepthOf(again->GetBar()), BookmarkStore::kMaxDepth);
}

void TestBookmarkStore::removeBookmarks_ofALocation_removesItsBookmarksWhereverTheyAre()
{
    // M18-12: the star's Remove, as Chrome's: every bookmark of the location
    // (twice there after an import), not those of its pages or of others.
    const auto store = MakeStore();
    store->Load();
    store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                       BookmarkStore::kBar);
    const Id f = store->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store->AddBookmark(QStringLiteral("A again"), Book(QStringLiteral("A")), std::nullopt, f);
    store->AddBookmark(QStringLiteral("A p3"), Book(QStringLiteral("A")),
                       Page{QStringLiteral("003.jpg"), 2, BookmarkStore::Mode::Preview}, f);
    store->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt, f);

    QSignalSpy changed(store.get(), &BookmarkStore::Changed);
    QCOMPARE(store->RemoveBookmarks(Book(QStringLiteral("A")), std::nullopt), 2);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(NamesIn(store->GetBar()), QStringList{QStringLiteral("F")});
    QCOMPARE(NamesIn(*store->Find(f)), (QStringList{QStringLiteral("A p3"), QStringLiteral("B")}));
    QVERIFY(store->FindBookmark(Book(QStringLiteral("A")), std::nullopt) == nullptr);
    // A page's: that page only.
    QCOMPARE(store->RemoveBookmarks(Book(QStringLiteral("A")), QStringLiteral("003.jpg")), 1);
    QCOMPARE(NamesIn(*store->Find(f)), QStringList{QStringLiteral("B")});
    // Written at once.
    const auto again = MakeStore();
    again->Load();
    QCOMPARE(NamesIn(again->GetBar()), QStringList{QStringLiteral("F")});
    QCOMPARE(NamesIn(again->GetBar().children.constFirst()), QStringList{QStringLiteral("B")});
}

void TestBookmarkStore::removeBookmarks_noneThere_changesNothing()
{
    const auto store = MakeStore();
    store->Load();
    store->AddBookmark(QStringLiteral("B"), Book(QStringLiteral("B")), std::nullopt,
                       BookmarkStore::kBar);
    QSignalSpy changed(store.get(), &BookmarkStore::Changed);
    QCOMPARE(store->RemoveBookmarks(Book(QStringLiteral("A")), std::nullopt), 0);
    QCOMPARE(changed.count(), 0);
    QCOMPARE(NamesIn(store->GetBar()), QStringList{QStringLiteral("B")});
}

void TestBookmarkStore::import_notSkipping_addsThoseBookmarkedAlreadyToo()
{
    // M18-12: unless asked, all of them (as Chrome's import).
    const auto store = MakeStore();
    store->Load();
    store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                       BookmarkStore::kBar);
    const BookmarkStore::ImportResult result = store->Import(
        QJsonArray{BookmarkJson(QStringLiteral("A2"), QStringLiteral("A"))}, BookmarkStore::kBar);
    QCOMPARE(result.bookmarks, 1);
    QCOMPARE(result.existing, 0);
    QCOMPARE(NamesIn(store->GetBar()), (QStringList{QStringLiteral("A"), QStringLiteral("A2")}));
}

void TestBookmarkStore::import_skipExisting_leavesOutThoseBookmarkedAlready()
{
    // M18-12: a location bookmarked already (wherever; by another name too)
    // is not imported, and the bookmark there stays as it is; a page's, the
    // same page only.
    const auto store = MakeStore();
    store->Load();
    const Id f = store->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    const Id a =
        store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt, f);
    store->AddBookmark(QStringLiteral("B p3"), Book(QStringLiteral("B")),
                       Page{QStringLiteral("003.jpg"), 2, BookmarkStore::Mode::Reading},
                       BookmarkStore::kBar);
    const QJsonArray bar{
        BookmarkJson(QStringLiteral("A by another name"), QStringLiteral("A")),
        BookmarkJson(QStringLiteral("B p3 again"), QStringLiteral("B"), QStringLiteral("003.jpg")),
        BookmarkJson(QStringLiteral("B p4"), QStringLiteral("B"), QStringLiteral("004.jpg")),
        BookmarkJson(QStringLiteral("B"), QStringLiteral("B")),
        BookmarkJson(QStringLiteral("C"), QStringLiteral("C"))};

    QSignalSpy changed(store.get(), &BookmarkStore::Changed);
    const BookmarkStore::ImportResult result = store->Import(bar, BookmarkStore::kBar, true);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(result.existing, 2);
    QCOMPARE(result.bookmarks, 3);
    QCOMPARE(result.folders, 0);
    QCOMPARE(result.items.size(), 3);
    QCOMPARE(NamesIn(store->GetBar()),
             (QStringList{QStringLiteral("F"), QStringLiteral("B p3"), QStringLiteral("B p4"),
                          QStringLiteral("B"), QStringLiteral("C")}));
    QCOMPARE(store->Find(a)->name, QStringLiteral("A"));
    QCOMPARE(store->GetParent(a), std::optional<Id>(f));
}

void TestBookmarkStore::import_skipExisting_onlyTheFirstOfThoseTwiceInTheFile()
{
    const auto store = MakeStore();
    store->Load();
    const QJsonArray bar{
        BookmarkJson(QStringLiteral("D"), QStringLiteral("D")),
        FolderJson(QStringLiteral("G"),
                   QJsonArray{BookmarkJson(QStringLiteral("D2"), QStringLiteral("D")),
                              BookmarkJson(QStringLiteral("E"), QStringLiteral("E"))})};
    const BookmarkStore::ImportResult result = store->Import(bar, BookmarkStore::kBar, true);
    QCOMPARE(result.existing, 1);
    QCOMPARE(result.bookmarks, 2);
    QCOMPARE(result.folders, 1);
    QCOMPARE(NamesIn(store->GetBar()), (QStringList{QStringLiteral("D"), QStringLiteral("G")}));
    QCOMPARE(NamesIn(store->GetBar().children.at(1)), QStringList{QStringLiteral("E")});
}

void TestBookmarkStore::import_skipExisting_foldersWithNoBookmarkLeftAreNotMade()
{
    // Those emptied by the bookmarks left out, and those empty in the file
    // too: importing a file again adds no empty folders.
    const auto store = MakeStore();
    store->Load();
    store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt,
                       BookmarkStore::kBar);
    const QJsonArray bar{
        FolderJson(QStringLiteral("F"),
                   QJsonArray{BookmarkJson(QStringLiteral("A"), QStringLiteral("A")),
                              FolderJson(QStringLiteral("F1"), QJsonArray())}),
        FolderJson(QStringLiteral("G"), QJsonArray()),
        FolderJson(QStringLiteral("H"),
                   QJsonArray{FolderJson(
                       QStringLiteral("H1"),
                       QJsonArray{BookmarkJson(QStringLiteral("E"), QStringLiteral("E"))})})};
    const BookmarkStore::ImportResult result = store->Import(bar, BookmarkStore::kBar, true);
    QCOMPARE(result.existing, 1);
    QCOMPARE(result.bookmarks, 1);
    QCOMPARE(result.folders, 2);  // H, and H1 in it
    QCOMPARE(NamesIn(store->GetBar()), (QStringList{QStringLiteral("A"), QStringLiteral("H")}));
    QCOMPARE(NamesIn(store->GetBar().children.at(1)), QStringList{QStringLiteral("H1")});
}

void TestBookmarkStore::import_skipExistingAllThere_addsNothing()
{
    // The same file again: nothing to add, nothing changes.
    const auto store = MakeStore();
    store->Load();
    const Id f = store->AddFolder(QStringLiteral("F"), BookmarkStore::kBar);
    store->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt, f);
    store->AddFolder(QStringLiteral("Empty"), BookmarkStore::kBar);
    const QString out = dir_->filePath(QStringLiteral("匯出.json"));
    QVERIFY(store->Export(out));
    const std::optional<QJsonArray> bar = BookmarkStore::ReadBookmarksFile(out);
    QVERIFY(bar.has_value());

    QSignalSpy changed(store.get(), &BookmarkStore::Changed);
    const BookmarkStore::ImportResult result = store->Import(*bar, f, true);
    QCOMPARE(changed.count(), 0);
    QVERIFY(result.items.isEmpty());
    QCOMPARE(result.existing, 1);
    QCOMPARE(result.bookmarks, 0);
    QCOMPARE(result.folders, 0);
    QCOMPARE(NamesIn(store->GetBar()), (QStringList{QStringLiteral("F"), QStringLiteral("Empty")}));
    QCOMPARE(NamesIn(*store->Find(f)), QStringList{QStringLiteral("A")});
}

void TestBookmarkStore::import_skipExistingHostInAnotherCase_isTheSameOnWindowsOnly()
{
    // As the star finds it (findBookmark_hostInAnotherCase_isTheSameOnWindowsOnly).
    const auto store = MakeStore();
    store->Load();
    store->AddBookmark(QStringLiteral("Book"), VfsPath{QStringLiteral("D:/Comics/Book"), QString()},
                       std::nullopt, BookmarkStore::kBar);
    const QJsonObject other{{QStringLiteral("type"), QStringLiteral("bookmark")},
                            {QStringLiteral("name"), QStringLiteral("book")},
                            {QStringLiteral("location"),
                             QJsonObject{{QStringLiteral("host"), QStringLiteral("d:/comics/BOOK")},
                                         {QStringLiteral("inner"), QString()}}}};
    const BookmarkStore::ImportResult result =
        store->Import(QJsonArray{other}, BookmarkStore::kBar, true);
#ifdef Q_OS_WIN
    QCOMPARE(result.existing, 1);
    QVERIFY(result.items.isEmpty());
#else
    QCOMPARE(result.existing, 0);
    QCOMPARE(result.items.size(), 1);
#endif
}

void TestBookmarkStore::load_laterMajorVersion_readButNotWrittenBack()
{
    // docs/milestones/M31-bug-fixes.md: read, but not written back.
    const QByteArray bytes =
        QJsonDocument(QJsonObject{{QStringLiteral("version"), QStringLiteral("2.0")},
                                  {QStringLiteral("bar"), QJsonArray{}},
                                  {QStringLiteral("later"), true}})
            .toJson();
    WriteFile(FilePath(), bytes);
    BookmarkStore store(FilePath());
    const BookmarkStore::LoadResult result = store.Load();
    QVERIFY(result.later_version);
    QVERIFY(store.IsSaveRefused());
    store.AddBookmark(QStringLiteral("作品A"), Book(QStringLiteral("作品A")), std::nullopt,
                      BookmarkStore::kBar);
    QVERIFY(!store.Save());
    QCOMPARE(ReadFile(FilePath()), bytes);
}

void TestBookmarkStore::save_firstOfTheSession_keepsTheFileBeforeAsBak()
{
    // docs/milestones/M31-bug-fixes.md: one copy back.
    const QByteArray before =
        QJsonDocument(QJsonObject{{QStringLiteral("version"), QStringLiteral("1.0")},
                                  {QStringLiteral("bar"), QJsonArray{}}})
            .toJson();
    WriteFile(FilePath(), before);
    BookmarkStore store(FilePath());
    store.Load();
    store.AddBookmark(QStringLiteral("作品A"), Book(QStringLiteral("作品A")), std::nullopt,
                      BookmarkStore::kBar);
    QVERIFY(store.Save());
    QCOMPARE(ReadFile(FilePath() + QStringLiteral(".bak")), before);
    store.AddBookmark(QStringLiteral("作品B"), Book(QStringLiteral("作品B")), std::nullopt,
                      BookmarkStore::kBar);
    QVERIFY(store.Save());
    QCOMPARE(ReadFile(FilePath() + QStringLiteral(".bak")), before);  // still the one before
}

void TestBookmarkStore::save_fileUnreadableAtTheStart_theBakOfTheRunBeforeKept_data()
{
    QTest::addColumn<bool>("damaged");
    QTest::newRow("damaged") << true;  // moved away when loaded
    QTest::newRow("gone") << false;
}

void TestBookmarkStore::save_fileUnreadableAtTheStart_theBakOfTheRunBeforeKept()
{
    // The file could not be read as this run started: the .bak the run
    // before left is the only good copy, kept through this run's saves
    // (docs/milestones/M33.5-bug-fixes.md).
    QFETCH(bool, damaged);
    const QByteArray good =
        QJsonDocument(QJsonObject{{QStringLiteral("version"), QStringLiteral("1.0")},
                                  {QStringLiteral("bar"), QJsonArray{}},
                                  {QStringLiteral("note"), QStringLiteral("the good copy")}})
            .toJson();
    WriteFile(FilePath() + QStringLiteral(".bak"), good);
    if (damaged) {
        WriteFile(FilePath(), "{ not json");
    }
    BookmarkStore store(FilePath());
    store.Load();
    store.AddBookmark(QStringLiteral("作品A"), Book(QStringLiteral("作品A")), std::nullopt,
                      BookmarkStore::kBar);
    QVERIFY(store.Save());
    QCOMPARE(ReadFile(FilePath() + QStringLiteral(".bak")), good);
    store.AddBookmark(QStringLiteral("作品B"), Book(QStringLiteral("作品B")), std::nullopt,
                      BookmarkStore::kBar);
    QVERIFY(store.Save());
    QCOMPARE(ReadFile(FilePath() + QStringLiteral(".bak")), good);
}

void TestBookmarkStore::save_cannotWrite_toldOnceUntilWritten()
{
    // Told once, until written again (docs/milestones/M31-bug-fixes.md): a
    // folder where the file goes cannot be written.
    BookmarkStore store(FilePath());
    store.Load();  // none yet
    QSignalSpy failed(&store, &BookmarkStore::SaveFailed);
    QVERIFY(QDir().mkpath(FilePath()));
    store.AddBookmark(QStringLiteral("作品A"), Book(QStringLiteral("作品A")), std::nullopt,
                      BookmarkStore::kBar);
    QVERIFY(!store.Save());
    QCOMPARE(failed.count(), 1);
    QVERIFY(QDir().rmdir(FilePath()));
    QVERIFY(store.Save());
    QVERIFY(QFile::remove(FilePath()));
    QVERIFY(QDir().mkpath(FilePath()));
    QVERIFY(!store.Save());
    QCOMPARE(failed.count(), 2);
}

void TestBookmarkStore::renamePaths_folderRenamed_bookmarksInItFollowNamesKept()
{
    // Renamed or moved in Tsuzuku (docs/milestones/M31-bug-fixes.md): the
    // bookmarks of it or in it by the new path, in folders too, a page's
    // name when the page itself was renamed; their names as the user has
    // them.
    BookmarkStore store(FilePath());
    store.Load();
    const BookmarkStore::Id folder = store.AddFolder(QStringLiteral("收藏"), BookmarkStore::kBar);
    store.AddBookmark(QStringLiteral("第1卷"),
                      VfsPath{QStringLiteral("D:/c/series/vol1"), QString()}, std::nullopt, folder);
    store.AddBookmark(QStringLiteral("第1卷 (3/9)"),
                      VfsPath{QStringLiteral("D:/c/series/vol1"), QString()},
                      BookmarkStore::Page{QStringLiteral("003.jpg"), 2}, BookmarkStore::kBar);
    store.AddBookmark(QStringLiteral("其他"), VfsPath{QStringLiteral("D:/c/other"), QString()},
                      std::nullopt, BookmarkStore::kBar);
    QSignalSpy changed(&store, &BookmarkStore::Changed);
    store.RenamePaths(QStringLiteral("D:/c/series"), QStringLiteral("D:/c/系列"));
    QCOMPARE(changed.count(), 1);
    const QList<BookmarkStore::Item>& bar = store.GetBar().children;
    QCOMPARE(bar[0].children[0].location, (VfsPath{QStringLiteral("D:/c/系列/vol1"), QString()}));
    QCOMPARE(bar[0].children[0].name, QStringLiteral("第1卷"));
    QCOMPARE(bar[1].location, (VfsPath{QStringLiteral("D:/c/系列/vol1"), QString()}));
    QCOMPARE(bar[2].location, (VfsPath{QStringLiteral("D:/c/other"), QString()}));
    store.RenamePaths(QStringLiteral("D:/c/系列/vol1/003.jpg"),
                      QStringLiteral("D:/c/系列/vol1/003a.jpg"));
    QCOMPARE(store.GetBar().children[1].page->name, QStringLiteral("003a.jpg"));
    store.RenamePaths(QStringLiteral("D:/elsewhere"), QStringLiteral("D:/else"));
    QCOMPARE(changed.count(), 2);  // nothing changed the last time
}

void TestBookmarkStore::renamePaths_pageMovedToAnotherFolder_leftAsItWas()
{
    // The page of a bookmark moved to another folder (under another name
    // there, or its own): no page of the book any more, not renamed in it,
    // nothing changed (code review).
    BookmarkStore store(FilePath());
    store.Load();
    store.AddBookmark(QStringLiteral("第1卷 (3/9)"),
                      VfsPath{QStringLiteral("D:/c/vol1"), QString()},
                      BookmarkStore::Page{QStringLiteral("003.jpg"), 2}, BookmarkStore::kBar);
    QSignalSpy changed(&store, &BookmarkStore::Changed);
    store.RenamePaths(QStringLiteral("D:/c/vol1/003.jpg"), QStringLiteral("D:/c/vol2/003 (2).jpg"));
    store.RenamePaths(QStringLiteral("D:/c/vol1/003.jpg"), QStringLiteral("D:/c/vol2/003.jpg"));
    QCOMPARE(store.GetBar().children[0].page->name, QStringLiteral("003.jpg"));
    QCOMPARE(changed.count(), 0);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestBookmarkStore)
#include "test_BookmarkStore.moc"
