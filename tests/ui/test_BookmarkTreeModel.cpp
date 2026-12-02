#include <QAbstractItemModelTester>
#include <QCoreApplication>
#include <QDir>
#include <QIcon>
#include <QMimeData>
#include <QPixmap>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "library/BookmarkStore.h"
#include "ui/BookmarkTreeModel.h"

namespace tsuzuku {

namespace {

using Id = BookmarkStore::Id;
constexpr Id kBar = BookmarkStore::kBar;
constexpr int kLocation = BookmarkTreeModel::LocationColumn;

VfsPath Book(const QString& name)
{
    return VfsPath{QStringLiteral("D:/漫畫/") + name, QString()};
}

}  // namespace

class TestBookmarkTreeModel : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void construct_tree_theBarOnTopWithItsItemsInOrder();
    void modelTester_changes_staysConsistent();
    void data_bookmarks_theNameAndWhereTheyLead();
    void data_icons_givenForTheNameOnly();
    void flags_barFoldersAndBookmarks_whatEachCanDo();
    void setData_name_renamesTheItemWithoutAReset();
    void setData_emptyNameOrTheBar_refused();
    void storeChanged_beforeTheReset_theRowsAsTheyWere();
    void mimeData_aRowsColumns_carryItsIdOnce();
    void dropMimeData_ontoAFolder_movesItToItsEnd();
    void dropMimeData_betweenRows_movesItThere();
    void dropMimeData_aFolderIntoItself_refused();
    void canDropMimeData_aFolderIntoItselfOrOneInIt_refused();
    void dropMimeData_otherDataOrCopy_refused();
    void mimeData_anotherProgram_carriesNoIds();

private:
    // The names of the rows in folder, in order.
    QStringList Names(const QModelIndex& folder) const;
    // The names of the items in folder of the store, in order.
    QStringList StoreNames(Id folder) const;

    std::unique_ptr<QTemporaryDir> dir_;
    std::unique_ptr<BookmarkStore> store_;
    std::unique_ptr<BookmarkTreeModel> model_;
    // The bar: A, B (a folder: C, D (a folder: E)), F.
    Id a_ = kBar;
    Id b_ = kBar;
    Id c_ = kBar;
    Id d_ = kBar;
    Id e_ = kBar;
    Id f_ = kBar;
};

void TestBookmarkTreeModel::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    store_ = std::make_unique<BookmarkStore>(dir_->filePath(QStringLiteral("bookmarks.json")));
    store_->Load();
    a_ = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt, kBar);
    b_ = store_->AddFolder(QStringLiteral("B"), kBar);
    c_ = store_->AddBookmark(
        QStringLiteral("C"), Book(QStringLiteral("C.zip")),
        BookmarkStore::Page{QStringLiteral("045.jpg"), 44, BookmarkStore::Mode::Reading}, b_);
    d_ = store_->AddFolder(QStringLiteral("D"), b_);
    e_ = store_->AddBookmark(QStringLiteral("E"), Book(QStringLiteral("E")), std::nullopt, d_);
    f_ = store_->AddBookmark(QStringLiteral("F"), Book(QStringLiteral("F")), std::nullopt, kBar);
    model_ = std::make_unique<BookmarkTreeModel>(*store_);
}

void TestBookmarkTreeModel::cleanup()
{
    model_.reset();
    store_.reset();
    dir_.reset();
}

QStringList TestBookmarkTreeModel::Names(const QModelIndex& folder) const
{
    QStringList names;
    for (int row = 0; row < model_->rowCount(folder); ++row) {
        names << model_->index(row, 0, folder).data().toString();
    }
    return names;
}

QStringList TestBookmarkTreeModel::StoreNames(Id folder) const
{
    QStringList names;
    for (const BookmarkStore::Item& item : store_->Find(folder)->children) {
        names << item.name;
    }
    return names;
}

void TestBookmarkTreeModel::construct_tree_theBarOnTopWithItsItemsInOrder()
{
    QCOMPARE(model_->rowCount(), 1);
    QCOMPARE(model_->columnCount(), 2);
    const QModelIndex bar = model_->index(0, 0);
    QCOMPARE(bar.data().toString(), QStringLiteral("Bookmarks Bar"));
    QCOMPARE(BookmarkTreeModel::IdOf(bar), kBar);
    QCOMPARE(model_->IndexOf(kBar), bar);
    QVERIFY(!bar.parent().isValid());
    QCOMPARE(Names(bar),
             (QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("F")}));
    const QModelIndex b = model_->IndexOf(b_);
    QCOMPARE(b.parent(), bar);
    QCOMPARE(Names(b), (QStringList{QStringLiteral("C"), QStringLiteral("D")}));
    QCOMPARE(BookmarkTreeModel::IdOf(model_->index(1, 0, b)), d_);
    QCOMPARE(Names(model_->IndexOf(d_)), QStringList{QStringLiteral("E")});
    QCOMPARE(model_->IndexOf(e_).parent(), model_->IndexOf(d_));
    QCOMPARE(model_->IndexOf(e_, kLocation).row(), 0);
    QCOMPARE(model_->rowCount(model_->IndexOf(a_)), 0);
    QVERIFY(!model_->IndexOf(Id(9999)).isValid());
    QCOMPARE(model_->headerData(0, Qt::Horizontal).toString(), QStringLiteral("Name"));
    QCOMPARE(model_->headerData(1, Qt::Horizontal).toString(), QStringLiteral("Location"));
}

void TestBookmarkTreeModel::modelTester_changes_staysConsistent()
{
    QAbstractItemModelTester tester(model_.get(),
                                    QAbstractItemModelTester::FailureReportingMode::QtTest);
    store_->AddBookmark(QStringLiteral("G"), Book(QStringLiteral("G")), std::nullopt, d_, 0);
    store_->Move(b_, kBar, 2);
    store_->Move(e_, kBar, 0);
    QVERIFY(model_->setData(model_->IndexOf(c_), QStringLiteral("C2")));
    store_->AddFolder(QStringLiteral("H"), b_);
    store_->Remove(b_);
    QCOMPARE(Names(model_->IndexOf(kBar)),
             (QStringList{QStringLiteral("E"), QStringLiteral("A"), QStringLiteral("F")}));
}

void TestBookmarkTreeModel::data_bookmarks_theNameAndWhereTheyLead()
{
    const QString a = Book(QStringLiteral("A")).ToDisplayString();
    QCOMPARE(model_->IndexOf(a_).data().toString(), QStringLiteral("A"));
    QCOMPARE(model_->IndexOf(a_).data(Qt::EditRole).toString(), QStringLiteral("A"));
    QCOMPARE(model_->IndexOf(a_, kLocation).data().toString(), a);
    // A page: after its book, as the location field shows it.
    const QString c = Book(QStringLiteral("C.zip")).ToDisplayString() + QDir::separator() +
                      QStringLiteral("045.jpg");
    QCOMPARE(model_->IndexOf(c_, kLocation).data().toString(), c);
    QCOMPARE(model_->IndexOf(c_).data(Qt::ToolTipRole).toString(), QStringLiteral("C\n") + c);
    QCOMPARE(model_->IndexOf(c_, kLocation).data(Qt::ToolTipRole).toString(),
             QStringLiteral("C\n") + c);
    // A folder leads nowhere.
    QCOMPARE(model_->IndexOf(b_, kLocation).data().toString(), QString());
    QVERIFY(!model_->IndexOf(b_).data(Qt::ToolTipRole).isValid());
    QVERIFY(!model_->IndexOf(kBar).data(Qt::ToolTipRole).isValid());
}

void TestBookmarkTreeModel::data_icons_givenForTheNameOnly()
{
    QList<Id> asked;
    const BookmarkTreeModel model(*store_, [&asked](const BookmarkStore::Item& item) {
        asked << item.id;
        QPixmap pixmap(16, 16);
        pixmap.fill(item.folder ? Qt::yellow : Qt::blue);
        return QIcon(pixmap);
    });
    for (const Id id : {kBar, a_, b_, c_, d_, e_, f_}) {
        QVERIFY2(asked.contains(id), qPrintable(QString::number(id)));
    }
    const QIcon folder = model.IndexOf(b_).data(Qt::DecorationRole).value<QIcon>();
    QCOMPARE(folder.pixmap(16, 16).toImage().pixelColor(8, 8), QColor(Qt::yellow));
    const QIcon bookmark = model.IndexOf(a_).data(Qt::DecorationRole).value<QIcon>();
    QCOMPARE(bookmark.pixmap(16, 16).toImage().pixelColor(8, 8), QColor(Qt::blue));
    QVERIFY(!model.IndexOf(a_, kLocation).data(Qt::DecorationRole).isValid());
    // Without the function: none.
    QVERIFY(!model_->IndexOf(a_).data(Qt::DecorationRole).isValid());
}

void TestBookmarkTreeModel::flags_barFoldersAndBookmarks_whatEachCanDo()
{
    const Qt::ItemFlags bar = model_->flags(model_->IndexOf(kBar));
    QVERIFY(bar.testFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDropEnabled));
    QVERIFY(!bar.testFlag(Qt::ItemIsDragEnabled));
    QVERIFY(!bar.testFlag(Qt::ItemIsEditable));

    const Qt::ItemFlags folder = model_->flags(model_->IndexOf(b_));
    QVERIFY(folder.testFlags(Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled | Qt::ItemIsEditable));
    const Qt::ItemFlags folder_location = model_->flags(model_->IndexOf(b_, kLocation));
    QVERIFY(folder_location.testFlags(Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled));
    QVERIFY(!folder_location.testFlag(Qt::ItemIsEditable));

    const Qt::ItemFlags bookmark = model_->flags(model_->IndexOf(a_));
    QVERIFY(
        bookmark.testFlags(Qt::ItemIsDragEnabled | Qt::ItemIsEditable | Qt::ItemNeverHasChildren));
    QVERIFY(!bookmark.testFlag(Qt::ItemIsDropEnabled));

    // Not dropped outside the rows, nor beside the bar.
    QCOMPARE(model_->flags(QModelIndex()), Qt::NoItemFlags);
}

void TestBookmarkTreeModel::setData_name_renamesTheItemWithoutAReset()
{
    QSignalSpy reset(model_.get(), &QAbstractItemModel::modelReset);
    QSignalSpy changed(model_.get(), &QAbstractItemModel::dataChanged);
    const QModelIndex c = model_->IndexOf(c_);
    QVERIFY(model_->setData(c, QStringLiteral("  新的名稱 ")));
    QCOMPARE(store_->Find(c_)->name, QStringLiteral("新的名稱"));
    QCOMPARE(c.data().toString(), QStringLiteral("新的名稱"));
    QVERIFY(c.data(Qt::ToolTipRole).toString().startsWith(QStringLiteral("新的名稱\n")));
    QCOMPARE(reset.count(), 0);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed[0][0].value<QModelIndex>(), c);
    QCOMPARE(changed[0][1].value<QModelIndex>(), model_->IndexOf(c_, kLocation));
    // Still so after the next change.
    store_->AddFolder(QStringLiteral("G"), kBar);
    QCOMPARE(model_->IndexOf(c_).data().toString(), QStringLiteral("新的名稱"));
}

void TestBookmarkTreeModel::setData_emptyNameOrTheBar_refused()
{
    QVERIFY(!model_->setData(model_->IndexOf(c_), QStringLiteral("   ")));
    QVERIFY(!model_->setData(model_->IndexOf(c_, kLocation), QStringLiteral("X")));
    QVERIFY(!model_->setData(model_->IndexOf(c_), QStringLiteral("X"), Qt::DisplayRole));
    QCOMPARE(store_->Find(c_)->name, QStringLiteral("C"));
    QVERIFY(!model_->setData(model_->IndexOf(kBar), QStringLiteral("X")));
    QCOMPARE(model_->IndexOf(kBar).data().toString(), QStringLiteral("Bookmarks Bar"));
}

void TestBookmarkTreeModel::storeChanged_beforeTheReset_theRowsAsTheyWere()
{
    QSignalSpy reset(model_.get(), &QAbstractItemModel::modelReset);
    QStringList before;
    connect(model_.get(), &QAbstractItemModel::modelAboutToBeReset, this,
            [this, &before] { before = Names(model_->IndexOf(kBar)); });
    store_->AddBookmark(QStringLiteral("G"), Book(QStringLiteral("G")), std::nullopt, kBar, 1);
    QCOMPARE(reset.count(), 1);
    QCOMPARE(before, (QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("F")}));
    QCOMPARE(Names(model_->IndexOf(kBar)), (QStringList{QStringLiteral("A"), QStringLiteral("G"),
                                                        QStringLiteral("B"), QStringLiteral("F")}));
}

void TestBookmarkTreeModel::mimeData_aRowsColumns_carryItsIdOnce()
{
    QCOMPARE(model_->mimeTypes(), QStringList{QString::fromLatin1(BookmarkTreeModel::kMimeType)});
    const std::unique_ptr<QMimeData> data(model_->mimeData(
        {model_->IndexOf(c_), model_->IndexOf(c_, kLocation), model_->IndexOf(kBar)}));
    QVERIFY(data != nullptr);
    QVERIFY(data->hasFormat(QString::fromLatin1(BookmarkTreeModel::kMimeType)));
    QCOMPARE(BookmarkTreeModel::IdsOf(data.get()), QList<Id>{c_});
    // The bar does not move.
    QVERIFY(model_->mimeData({model_->IndexOf(kBar)}) == nullptr);
    QMimeData text;
    text.setText(QString::number(c_));
    QVERIFY(BookmarkTreeModel::IdsOf(&text).isEmpty());
}

void TestBookmarkTreeModel::dropMimeData_ontoAFolder_movesItToItsEnd()
{
    const std::unique_ptr<QMimeData> a(BookmarkTreeModel::MimeOf({a_}));
    QVERIFY(model_->dropMimeData(a.get(), Qt::MoveAction, -1, -1, model_->IndexOf(d_)));
    QCOMPARE(StoreNames(d_), (QStringList{QStringLiteral("E"), QStringLiteral("A")}));
    QCOMPARE(StoreNames(kBar), (QStringList{QStringLiteral("B"), QStringLiteral("F")}));
    QCOMPARE(Names(model_->IndexOf(d_)), (QStringList{QStringLiteral("E"), QStringLiteral("A")}));
    // Onto the folder's other column: the same.
    const std::unique_ptr<QMimeData> f(BookmarkTreeModel::MimeOf({f_}));
    QVERIFY(model_->dropMimeData(f.get(), Qt::MoveAction, -1, -1, model_->IndexOf(d_, kLocation)));
    QCOMPARE(StoreNames(d_),
             (QStringList{QStringLiteral("E"), QStringLiteral("A"), QStringLiteral("F")}));
}

void TestBookmarkTreeModel::dropMimeData_betweenRows_movesItThere()
{
    // Down in its folder: before F, after B.
    const std::unique_ptr<QMimeData> a(BookmarkTreeModel::MimeOf({a_}));
    QVERIFY(model_->dropMimeData(a.get(), Qt::MoveAction, 2, 0, model_->IndexOf(kBar)));
    QCOMPARE(StoreNames(kBar),
             (QStringList{QStringLiteral("B"), QStringLiteral("A"), QStringLiteral("F")}));
    // Up: before the first.
    const std::unique_ptr<QMimeData> f(BookmarkTreeModel::MimeOf({f_}));
    QVERIFY(model_->dropMimeData(f.get(), Qt::MoveAction, 0, 0, model_->IndexOf(kBar)));
    QCOMPARE(StoreNames(kBar),
             (QStringList{QStringLiteral("F"), QStringLiteral("B"), QStringLiteral("A")}));
    // From another folder, between two rows.
    const std::unique_ptr<QMimeData> e(BookmarkTreeModel::MimeOf({e_}));
    QVERIFY(model_->dropMimeData(e.get(), Qt::MoveAction, 1, 0, model_->IndexOf(b_)));
    QCOMPARE(StoreNames(b_),
             (QStringList{QStringLiteral("C"), QStringLiteral("E"), QStringLiteral("D")}));
    // Two at once keep their order.
    const std::unique_ptr<QMimeData> two(BookmarkTreeModel::MimeOf({f_, a_}));
    QVERIFY(model_->dropMimeData(two.get(), Qt::MoveAction, 3, 0, model_->IndexOf(kBar)));
    QCOMPARE(StoreNames(kBar),
             (QStringList{QStringLiteral("B"), QStringLiteral("F"), QStringLiteral("A")}));
}

void TestBookmarkTreeModel::dropMimeData_aFolderIntoItself_refused()
{
    const std::unique_ptr<QMimeData> b(BookmarkTreeModel::MimeOf({b_}));
    QVERIFY(!model_->dropMimeData(b.get(), Qt::MoveAction, -1, -1, model_->IndexOf(b_)));
    QVERIFY(!model_->dropMimeData(b.get(), Qt::MoveAction, -1, -1, model_->IndexOf(d_)));
    // Nor onto a bookmark.
    QVERIFY(!model_->dropMimeData(b.get(), Qt::MoveAction, -1, -1, model_->IndexOf(a_)));
    QCOMPARE(StoreNames(kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("F")}));
    QCOMPARE(StoreNames(b_), (QStringList{QStringLiteral("C"), QStringLiteral("D")}));
}

void TestBookmarkTreeModel::canDropMimeData_aFolderIntoItselfOrOneInIt_refused()
{
    // M23 (the full review): the bar's drags come to the manager without
    // their source, which the view's own check needs: the cursor said B
    // could go into itself, or into D in it, and the drop was refused.
    const std::unique_ptr<QMimeData> b(BookmarkTreeModel::MimeOf({b_}));
    QVERIFY(!model_->canDropMimeData(b.get(), Qt::MoveAction, -1, -1, model_->IndexOf(b_)));
    QVERIFY(!model_->canDropMimeData(b.get(), Qt::MoveAction, -1, -1, model_->IndexOf(d_)));
    QVERIFY(model_->canDropMimeData(b.get(), Qt::MoveAction, -1, -1, model_->IndexOf(kBar)));
    const std::unique_ptr<QMimeData> e(BookmarkTreeModel::MimeOf({e_}));
    QVERIFY(model_->canDropMimeData(e.get(), Qt::MoveAction, -1, -1, model_->IndexOf(b_)));
}

void TestBookmarkTreeModel::dropMimeData_otherDataOrCopy_refused()
{
    QMimeData text;
    text.setText(QString::number(a_));
    QVERIFY(!model_->dropMimeData(&text, Qt::MoveAction, -1, -1, model_->IndexOf(d_)));
    const std::unique_ptr<QMimeData> a(BookmarkTreeModel::MimeOf({a_}));
    QVERIFY(!model_->dropMimeData(a.get(), Qt::CopyAction, -1, -1, model_->IndexOf(d_)));
    QCOMPARE(StoreNames(kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("F")}));
    QCOMPARE(model_->supportedDropActions(), Qt::MoveAction);
}

void TestBookmarkTreeModel::mimeData_anotherProgram_carriesNoIds()
{
    // Another Tsuzuku's items: its ids are not this one's.
    QMimeData other;
    other.setData(
        QString::fromLatin1(BookmarkTreeModel::kMimeType),
        QByteArray::number(QCoreApplication::applicationPid() + 1) + ':' + QByteArray::number(a_));
    QVERIFY(BookmarkTreeModel::IdsOf(&other).isEmpty());
    QVERIFY(!model_->canDropMimeData(&other, Qt::MoveAction, -1, -1, model_->IndexOf(d_)));
    QVERIFY(!model_->dropMimeData(&other, Qt::MoveAction, -1, -1, model_->IndexOf(d_)));
    QCOMPARE(StoreNames(d_), QStringList{QStringLiteral("E")});
    // This program's: into a folder only.
    const std::unique_ptr<QMimeData> own(BookmarkTreeModel::MimeOf({a_}));
    QVERIFY(model_->canDropMimeData(own.get(), Qt::MoveAction, -1, -1, model_->IndexOf(d_)));
    QVERIFY(!model_->canDropMimeData(own.get(), Qt::MoveAction, -1, -1, model_->IndexOf(a_)));
    QVERIFY(!model_->canDropMimeData(own.get(), Qt::CopyAction, -1, -1, model_->IndexOf(d_)));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestBookmarkTreeModel)
#include "test_BookmarkTreeModel.moc"
