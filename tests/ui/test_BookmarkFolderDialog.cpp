#include <QAbstractItemModel>
#include <QApplication>
#include <QCheckBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeView>

#include <memory>

#include "FakeBookmarkPrompts.h"
#include "library/BookmarkStore.h"
#include "ui/BookmarkFolderDialog.h"

namespace tsuzuku {

namespace {

using Id = BookmarkStore::Id;
constexpr Id kBar = BookmarkStore::kBar;

VfsPath Book(const QString& name)
{
    return VfsPath{QStringLiteral("D:/漫畫/") + name, QString()};
}

}  // namespace

class TestBookmarkFolderDialog : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void construct_tree_theFoldersOnlyTheBarOnTopAllOpen();
    void construct_initial_isChosen();
    void newFolder_inTheOneChosen_madeAndChosen();
    void newFolder_cancelled_nothingMade();
    void accept_anotherChosen_isTheFolder();
    void reject_foldersMadeHere_goAgainWhenEmpty();
    void accept_foldersMadeHere_stay();
    void showSkipExisting_forImporting_aBoxUnderTheTreeNotTicked();

private:
    QTreeView* Tree() const
    {
        return dialog_->findChild<QTreeView*>(QStringLiteral("bookmarkFolderTree"));
    }
    // The names under index of the tree, in order.
    QStringList NamesUnder(const QModelIndex& index) const;
    QString CurrentName() const { return Tree()->currentIndex().data().toString(); }
    // The names of the items in folder of the store, in order.
    QStringList StoreNames(Id folder) const;
    // A new folder called name made with the dialog's button.
    void NewFolder(const QString& name);
    // skip_existing: with the box of an import (ShowSkipExisting()).
    void MakeDialog(Id initial, bool skip_existing = false);

    std::unique_ptr<QTemporaryDir> dir_;
    std::unique_ptr<BookmarkStore> store_;
    std::unique_ptr<FakeBookmarkPrompts> prompts_;
    std::unique_ptr<BookmarkFolderDialog> dialog_;
    // The bar: A (a bookmark), F (a folder: C, a bookmark, and G, a folder),
    // H (a folder).
    Id f_ = kBar;
    Id g_ = kBar;
    Id h_ = kBar;
};

void TestBookmarkFolderDialog::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    store_ = std::make_unique<BookmarkStore>(dir_->filePath(QStringLiteral("bookmarks.json")));
    store_->Load();
    store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt, kBar);
    f_ = store_->AddFolder(QStringLiteral("F"), kBar);
    store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, f_);
    g_ = store_->AddFolder(QStringLiteral("G"), f_);
    h_ = store_->AddFolder(QStringLiteral("H"), kBar);
    prompts_ = std::make_unique<FakeBookmarkPrompts>();
}

void TestBookmarkFolderDialog::cleanup()
{
    dialog_.reset();
    prompts_.reset();
    store_.reset();
    dir_.reset();
}

void TestBookmarkFolderDialog::MakeDialog(Id initial, bool skip_existing)
{
    dialog_ = std::make_unique<BookmarkFolderDialog>(*store_, *prompts_,
                                                     QStringLiteral("Choose Folder"), initial);
    if (skip_existing) {
        dialog_->ShowSkipExisting();
    }
    dialog_->show();
    QVERIFY(QTest::qWaitForWindowExposed(dialog_.get()));
}

QStringList TestBookmarkFolderDialog::NamesUnder(const QModelIndex& index) const
{
    QStringList names;
    const QAbstractItemModel* model = Tree()->model();
    for (int row = 0; row < model->rowCount(index); ++row) {
        names << model->index(row, 0, index).data().toString();
    }
    return names;
}

QStringList TestBookmarkFolderDialog::StoreNames(Id folder) const
{
    QStringList names;
    for (const BookmarkStore::Item& item : store_->Find(folder)->children) {
        names << item.name;
    }
    return names;
}

void TestBookmarkFolderDialog::NewFolder(const QString& name)
{
    prompts_->name = name;
    dialog_->findChild<QPushButton*>(QStringLiteral("newFolderButton"))->click();
}

void TestBookmarkFolderDialog::construct_tree_theFoldersOnlyTheBarOnTopAllOpen()
{
    // M18-04: no bookmarks, the names only; every folder shown.
    MakeDialog(kBar);
    QCOMPARE(dialog_->windowTitle(), QStringLiteral("Choose Folder"));
    const QAbstractItemModel* model = Tree()->model();
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->columnCount(), 1);
    const QModelIndex bar = model->index(0, 0);
    QCOMPARE(bar.data().toString(), QStringLiteral("Bookmarks Bar"));
    QCOMPARE(NamesUnder(bar), (QStringList{QStringLiteral("F"), QStringLiteral("H")}));
    const QModelIndex f = model->index(0, 0, bar);
    QCOMPARE(NamesUnder(f), QStringList{QStringLiteral("G")});
    QVERIFY(Tree()->isExpanded(bar));
    QVERIFY(Tree()->isExpanded(f));
}

void TestBookmarkFolderDialog::construct_initial_isChosen()
{
    MakeDialog(g_);
    QCOMPARE(dialog_->GetFolder(), g_);
    QCOMPARE(CurrentName(), QStringLiteral("G"));
    // Not a folder there: the bar.
    MakeDialog(Id(9999));
    QCOMPARE(dialog_->GetFolder(), kBar);
    QCOMPARE(CurrentName(), QStringLiteral("Bookmarks Bar"));
}

void TestBookmarkFolderDialog::newFolder_inTheOneChosen_madeAndChosen()
{
    MakeDialog(f_);
    prompts_->name = QStringLiteral("X");
    dialog_->findChild<QPushButton*>(QStringLiteral("newFolderButton"))->click();
    QCOMPARE(prompts_->titles, QStringList{QStringLiteral("New Folder")});
    const BookmarkStore::Item* f = store_->Find(f_);
    QCOMPARE(f->children.size(), qsizetype(3));
    const BookmarkStore::Item& made = f->children.last();
    QCOMPARE(made.name, QStringLiteral("X"));
    QVERIFY(made.folder);
    QCOMPARE(dialog_->GetFolder(), made.id);
    QCOMPARE(CurrentName(), QStringLiteral("X"));
    QVERIFY(Tree()->isExpanded(Tree()->currentIndex().parent()));
}

void TestBookmarkFolderDialog::newFolder_cancelled_nothingMade()
{
    MakeDialog(h_);
    dialog_->findChild<QPushButton*>(QStringLiteral("newFolderButton"))->click();
    QVERIFY(store_->Find(h_)->children.isEmpty());
    QCOMPARE(dialog_->GetFolder(), h_);
}

void TestBookmarkFolderDialog::accept_anotherChosen_isTheFolder()
{
    MakeDialog(kBar);
    dialog_->SetFolder(h_);
    QCOMPARE(CurrentName(), QStringLiteral("H"));
    dialog_->accept();
    QCOMPARE(dialog_->result(), int(QDialog::Accepted));
    QCOMPARE(dialog_->GetFolder(), h_);
}

void TestBookmarkFolderDialog::reject_foldersMadeHere_goAgainWhenEmpty()
{
    // Cancelled, as Chrome's editor: the folders made in it go again (review
    // of M18-04), one made in another too; one something went into stays.
    MakeDialog(f_);
    NewFolder(QStringLiteral("X"));
    NewFolder(QStringLiteral("Y"));  // in X, chosen
    QCOMPARE(StoreNames(f_),
             (QStringList{QStringLiteral("C"), QStringLiteral("G"), QStringLiteral("X")}));
    dialog_->reject();
    QCOMPARE(StoreNames(f_), (QStringList{QStringLiteral("C"), QStringLiteral("G")}));
    MakeDialog(h_);
    NewFolder(QStringLiteral("Z"));
    const Id z = dialog_->GetFolder();
    store_->AddBookmark(QStringLiteral("D"), Book(QStringLiteral("D")), std::nullopt, z);
    dialog_->reject();
    QCOMPARE(StoreNames(h_), QStringList{QStringLiteral("Z")});
}

void TestBookmarkFolderDialog::accept_foldersMadeHere_stay()
{
    MakeDialog(h_);
    NewFolder(QStringLiteral("X"));
    dialog_->SetFolder(f_);  // another chosen: X stays all the same
    dialog_->accept();
    QCOMPARE(StoreNames(h_), QStringList{QStringLiteral("X")});
}

void TestBookmarkFolderDialog::showSkipExisting_forImporting_aBoxUnderTheTreeNotTicked()
{
    // M18-12: importing, whether the bookmarks there already are left out;
    // not ticked. Choosing a folder for a bookmark (the bubble's) has none.
    MakeDialog(kBar);
    QVERIFY(dialog_->findChild<QCheckBox*>() == nullptr);
    QVERIFY(!dialog_->GetSkipExisting());
    MakeDialog(kBar, true);
    auto* box = dialog_->findChild<QCheckBox*>(QStringLiteral("bookmarkSkipExisting"));
    QVERIFY(box != nullptr);
    QVERIFY(box->isVisible());
    QVERIFY(!box->isChecked());
    QVERIFY(!dialog_->GetSkipExisting());
    QVERIFY(box->geometry().top() > Tree()->geometry().bottom());
    // Ticked by the mouse: the keys stay in the tree (M18-06); Tab goes
    // there from the tree.
    Tree()->setFocus();
    QTRY_COMPARE(QApplication::focusWidget(), static_cast<QWidget*>(Tree()));
    QTest::mouseClick(box, Qt::LeftButton, {}, QPoint(5, box->height() / 2));
    QVERIFY(box->isChecked());
    QVERIFY(dialog_->GetSkipExisting());
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(Tree()));
    QTest::keyClick(Tree(), Qt::Key_Tab);
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(box));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestBookmarkFolderDialog)
#include "test_BookmarkFolderDialog.moc"
