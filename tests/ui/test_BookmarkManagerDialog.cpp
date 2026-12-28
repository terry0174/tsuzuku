#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDir>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QProxyStyle>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeView>

#include <memory>

#include "FakeBookmarkPrompts.h"
#include "library/BookmarkStore.h"
#include "ui/BookmarkManagerDialog.h"
#include "ui/BookmarkPrompts.h"
#include "ui/BookmarkTreeModel.h"

namespace tsuzuku {

namespace {

using Id = BookmarkStore::Id;
constexpr Id kBar = BookmarkStore::kBar;

VfsPath Book(const QString& name)
{
    return VfsPath{QStringLiteral("D:/漫畫/") + name, QString()};
}

void WriteFile(const QString& path, const QByteArray& data)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    file.write(data);
}

}  // namespace

class TestBookmarkManagerDialog : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void construct_bookmarks_theBarOpenAndChosen();
    void setCurrent_inAFolder_itsFoldersOpened();
    void newFolder_folderChosen_addedAtItsEnd();
    void newFolder_bookmarkChosen_addedAfterIt();
    void newFolder_cancelled_nothingAdded();
    void rename_f2_editsTheNameWhereItIs();
    void rename_button_editsTheName();
    void rename_theBar_notPossible();
    void delete_bookmark_removedAndTheNextChosen();
    void delete_folderWithItems_askedFirst();
    void delete_emptyFolder_notAsked();
    void buttons_clickedAndCancelled_theFocusStaysInTheTree();
    void doubleClick_bookmark_asksToOpenIt();
    void click_platformOpensWithOneClick_doesNotOpen();
    void storeChangedElsewhere_keepsWhereItIsScrolled();
    void enter_bookmarkOrFolder_opensItOrOpensTheFolder();
    void storeChanged_elsewhere_foldersStayOpenAndTheChoiceStays();
    void storeChanged_chosenRemoved_theBarChosen();
    void drop_fromTheBookmarksBar_movesIntoTheFolder();
    void drop_anotherProgram_isRefused();
    void dragMove_aFolderOverAFolderInIt_isRefused();
    void contextMenu_onBookmark_openAndTheActions();
    void contextMenu_outsideTheRows_theBarChosen();
    void export_clicked_writesTheFileChosen();
    void export_cannotWrite_warns();
    void export_nameWithoutASuffix_getsJson();
    void import_clicked_addedAtTheEndOfTheFolderChosen();
    void import_folderCancelled_addsNothing();
    void import_notBookmarks_warnsWithoutAskingTheFolder();
    void import_itemsLeftOut_toldHowMany();
    void import_skipExistingTicked_leavesThemOutAndToldHowMany();
    void import_skipExistingAllThere_toldNothingAdded();

private:
    QTreeView* Tree() const
    {
        return dialog_->findChild<QTreeView*>(QStringLiteral("bookmarkTree"));
    }
    BookmarkTreeModel* Model() const { return static_cast<BookmarkTreeModel*>(Tree()->model()); }
    QModelIndex IndexOf(Id id) const { return Model()->IndexOf(id); }
    QPushButton* Button(const QString& text) const;
    // The names of the items in folder of the store, in order.
    QStringList StoreNames(Id folder) const;
    // data dragged from elsewhere onto the tree's viewport at pos: entered,
    // moved, and dropped; whether the drop was taken.
    bool DropOnTree(const QMimeData* data, const QPoint& pos);
    // The editor of a name being edited; null when there is none.
    QLineEdit* Editor() const;
    // The context menu at pos of the tree's viewport, opened (closed by the
    // caller).
    QMenu* OpenContextMenu(const QPoint& pos);
    static QStringList TextsOf(const QMenu* menu);

    std::unique_ptr<QTemporaryDir> dir_;
    std::unique_ptr<BookmarkStore> store_;
    std::unique_ptr<FakeBookmarkPrompts> prompts_;
    std::unique_ptr<BookmarkManagerDialog> dialog_;
    // The bar: A, B (a folder: C, D (a folder: E)), F.
    Id a_ = kBar;
    Id b_ = kBar;
    Id c_ = kBar;
    Id d_ = kBar;
    Id e_ = kBar;
    Id f_ = kBar;
};

void TestBookmarkManagerDialog::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    store_ = std::make_unique<BookmarkStore>(dir_->filePath(QStringLiteral("bookmarks.json")));
    store_->Load();
    a_ = store_->AddBookmark(QStringLiteral("A"), Book(QStringLiteral("A")), std::nullopt, kBar);
    b_ = store_->AddFolder(QStringLiteral("B"), kBar);
    c_ = store_->AddBookmark(QStringLiteral("C"), Book(QStringLiteral("C")), std::nullopt, b_);
    d_ = store_->AddFolder(QStringLiteral("D"), b_);
    e_ = store_->AddBookmark(QStringLiteral("E"), Book(QStringLiteral("E")), std::nullopt, d_);
    f_ = store_->AddBookmark(QStringLiteral("F"), Book(QStringLiteral("F")), std::nullopt, kBar);
    prompts_ = std::make_unique<FakeBookmarkPrompts>();
    dialog_ =
        std::make_unique<BookmarkManagerDialog>(*store_, *prompts_, BookmarkTreeModel::IconOf{});
    dialog_->show();
    dialog_->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(dialog_.get()));
}

void TestBookmarkManagerDialog::cleanup()
{
    dialog_.reset();
    prompts_.reset();
    store_.reset();
    dir_.reset();
}

QPushButton* TestBookmarkManagerDialog::Button(const QString& text) const
{
    for (QPushButton* button : dialog_->findChildren<QPushButton*>()) {
        if (button->text() == text) {
            return button;
        }
    }
    return nullptr;
}

QStringList TestBookmarkManagerDialog::StoreNames(Id folder) const
{
    QStringList names;
    for (const BookmarkStore::Item& item : store_->Find(folder)->children) {
        names << item.name;
    }
    return names;
}

QLineEdit* TestBookmarkManagerDialog::Editor() const
{
    for (QLineEdit* editor : Tree()->findChildren<QLineEdit*>()) {
        if (editor->isVisible()) {
            return editor;
        }
    }
    return nullptr;
}

QMenu* TestBookmarkManagerDialog::OpenContextMenu(const QPoint& pos)
{
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, Tree()->viewport()->mapToGlobal(pos));
    QApplication::sendEvent(Tree()->viewport(), &event);
    QMenu* menu = nullptr;
    if (!QTest::qWaitFor([&menu] {
            menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            return menu != nullptr;
        })) {
        return nullptr;
    }
    return menu;
}

QStringList TestBookmarkManagerDialog::TextsOf(const QMenu* menu)
{
    QStringList texts;
    for (const QAction* action : menu->actions()) {
        texts << (action->isSeparator() ? QStringLiteral("-") : action->text());
    }
    return texts;
}

void TestBookmarkManagerDialog::construct_bookmarks_theBarOpenAndChosen()
{
    QCOMPARE(dialog_->windowTitle(), QStringLiteral("Bookmark Manager"));
    QVERIFY(!dialog_->isModal());
    QCOMPARE(dialog_->GetCurrent(), kBar);
    QCOMPARE(Tree()->currentIndex(), IndexOf(kBar));
    QVERIFY(Tree()->isExpanded(IndexOf(kBar)));
    QVERIFY(!Tree()->isExpanded(IndexOf(b_)));
    // Not only its own rows: the bookmarks bar's buttons too.
    QCOMPARE(Tree()->dragDropMode(), QAbstractItemView::DragDrop);
    QCOMPARE(Tree()->defaultDropAction(), Qt::MoveAction);
    QVERIFY(Button(QStringLiteral("&New Folder…"))->isEnabled());
    // Not the first button above: Close.
    QVERIFY(Button(QStringLiteral("Close"))->isDefault());
    QVERIFY(!Button(QStringLiteral("&New Folder…"))->isDefault());
    // The bar is not renamed nor deleted.
    QVERIFY(!Button(QStringLiteral("&Rename"))->isEnabled());
    QVERIFY(!Button(QStringLiteral("&Delete"))->isEnabled());
    dialog_->SetCurrent(a_);
    QVERIFY(Button(QStringLiteral("&Rename"))->isEnabled());
    QVERIFY(Button(QStringLiteral("&Delete"))->isEnabled());
}

void TestBookmarkManagerDialog::setCurrent_inAFolder_itsFoldersOpened()
{
    dialog_->SetCurrent(e_);
    QCOMPARE(dialog_->GetCurrent(), e_);
    QCOMPARE(Tree()->currentIndex(), IndexOf(e_));
    QVERIFY(Tree()->selectionModel()->isSelected(IndexOf(e_)));
    QVERIFY(Tree()->isExpanded(IndexOf(b_)));
    QVERIFY(Tree()->isExpanded(IndexOf(d_)));
    // One that is not there: the bar.
    dialog_->SetCurrent(Id(9999));
    QCOMPARE(dialog_->GetCurrent(), kBar);
}

void TestBookmarkManagerDialog::newFolder_folderChosen_addedAtItsEnd()
{
    prompts_->name = QStringLiteral("新資料夾");
    dialog_->SetCurrent(b_);
    Button(QStringLiteral("&New Folder…"))->click();
    QCOMPARE(prompts_->titles, QStringList{QStringLiteral("New Folder")});
    QCOMPARE(prompts_->initials, QStringList{QStringLiteral("New Folder")});
    QCOMPARE(StoreNames(b_),
             (QStringList{QStringLiteral("C"), QStringLiteral("D"), QStringLiteral("新資料夾")}));
    const BookmarkStore::Item& added = store_->Find(b_)->children.last();
    QVERIFY(added.folder);
    QCOMPARE(dialog_->GetCurrent(), added.id);
    QCOMPARE(Tree()->currentIndex(), IndexOf(added.id));
    QVERIFY(Tree()->isExpanded(IndexOf(b_)));
}

void TestBookmarkManagerDialog::newFolder_bookmarkChosen_addedAfterIt()
{
    prompts_->name = QStringLiteral("X");
    dialog_->SetCurrent(a_);
    Button(QStringLiteral("&New Folder…"))->click();
    QCOMPARE(StoreNames(kBar), (QStringList{QStringLiteral("A"), QStringLiteral("X"),
                                            QStringLiteral("B"), QStringLiteral("F")}));
    QCOMPARE(dialog_->GetCurrent(), store_->Find(kBar)->children.at(1).id);
}

void TestBookmarkManagerDialog::newFolder_cancelled_nothingAdded()
{
    dialog_->SetCurrent(c_);
    Button(QStringLiteral("&New Folder…"))->click();
    QCOMPARE(prompts_->titles.size(), 1);
    QCOMPARE(StoreNames(b_), (QStringList{QStringLiteral("C"), QStringLiteral("D")}));
    QCOMPARE(dialog_->GetCurrent(), c_);
}

void TestBookmarkManagerDialog::rename_f2_editsTheNameWhereItIs()
{
    dialog_->SetCurrent(c_);
    QTest::keyClick(Tree(), Qt::Key_F2);
    QLineEdit* editor = Editor();
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->text(), QStringLiteral("C"));
    editor->setText(QStringLiteral("新名稱"));  // keyClicks() types ASCII only
    QTest::keyClick(editor, Qt::Key_Return);
    // Committed later (queued by the delegate).
    QTRY_COMPARE(store_->Find(c_)->name, QStringLiteral("新名稱"));
    QTRY_VERIFY(Editor() == nullptr);
    // Enter went no further: no button pressed.
    QVERIFY(dialog_->isVisible());
    QVERIFY(prompts_->titles.isEmpty());
    // Where it was, the focus back on the tree.
    QCOMPARE(dialog_->GetCurrent(), c_);
    QCOMPARE(Tree()->currentIndex(), IndexOf(c_));
    QTRY_COMPARE(QApplication::focusWidget(), static_cast<QWidget*>(Tree()));
}

void TestBookmarkManagerDialog::rename_button_editsTheName()
{
    dialog_->SetCurrent(d_);
    Button(QStringLiteral("&Rename"))->click();
    QLineEdit* editor = Editor();
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->text(), QStringLiteral("D"));
    // Esc: as it was, the dialog still open.
    QTest::keyClick(editor, Qt::Key_Escape);
    QVERIFY(Editor() == nullptr);
    QCOMPARE(store_->Find(d_)->name, QStringLiteral("D"));
    QVERIFY(dialog_->isVisible());
}

void TestBookmarkManagerDialog::rename_theBar_notPossible()
{
    dialog_->SetCurrent(kBar);
    QTest::keyClick(Tree(), Qt::Key_F2);
    QVERIFY(Editor() == nullptr);
}

void TestBookmarkManagerDialog::delete_bookmark_removedAndTheNextChosen()
{
    // The row after it.
    dialog_->SetCurrent(a_);
    QTest::keyClick(Tree(), Qt::Key_Delete);
    QVERIFY(store_->Find(a_) == nullptr);
    QCOMPARE(dialog_->GetCurrent(), b_);
    QCOMPARE(Tree()->currentIndex(), IndexOf(b_));
    // The last: the one before it.
    dialog_->SetCurrent(f_);
    Button(QStringLiteral("&Delete"))->click();
    QVERIFY(store_->Find(f_) == nullptr);
    QCOMPARE(dialog_->GetCurrent(), b_);
    // The only one: its folder.
    dialog_->SetCurrent(e_);
    Button(QStringLiteral("&Delete"))->click();
    QVERIFY(store_->Find(e_) == nullptr);
    QCOMPARE(dialog_->GetCurrent(), d_);
    QVERIFY(prompts_->asked_to_delete.isEmpty());
}

void TestBookmarkManagerDialog::delete_folderWithItems_askedFirst()
{
    dialog_->SetCurrent(b_);
    Button(QStringLiteral("&Delete"))->click();
    QCOMPARE(prompts_->asked_to_delete, QStringList{QStringLiteral("B")});
    QVERIFY(store_->Find(b_) != nullptr);
    QCOMPARE(dialog_->GetCurrent(), b_);
    prompts_->confirm = true;
    Button(QStringLiteral("&Delete"))->click();
    QVERIFY(store_->Find(b_) == nullptr);
    QVERIFY(store_->Find(c_) == nullptr);
    QVERIFY(store_->Find(e_) == nullptr);
    QCOMPARE(StoreNames(kBar), (QStringList{QStringLiteral("A"), QStringLiteral("F")}));
    QCOMPARE(dialog_->GetCurrent(), f_);
}

void TestBookmarkManagerDialog::delete_emptyFolder_notAsked()
{
    const Id empty = store_->AddFolder(QStringLiteral("空"), kBar);
    dialog_->SetCurrent(empty);
    Button(QStringLiteral("&Delete"))->click();
    QVERIFY(prompts_->asked_to_delete.isEmpty());
    QVERIFY(store_->Find(empty) == nullptr);
}

void TestBookmarkManagerDialog::buttons_clickedAndCancelled_theFocusStaysInTheTree()
{
    // M18-06: the keys stay with the item chosen (Delete, F2, the arrows),
    // not with the button clicked.
    dialog_->SetCurrent(b_);
    Tree()->setFocus();
    QTRY_COMPARE(QApplication::focusWidget(), static_cast<QWidget*>(Tree()));
    QTest::mouseClick(Button(QStringLiteral("&Delete")), Qt::LeftButton);
    QCOMPARE(prompts_->asked_to_delete, QStringList{QStringLiteral("B")});  // cancelled
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(Tree()));
    QCOMPARE(dialog_->GetCurrent(), b_);
    QTest::mouseClick(Button(QStringLiteral("&New Folder…")), Qt::LeftButton);
    QCOMPARE(prompts_->titles.size(), 1);  // cancelled
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(Tree()));
}

void TestBookmarkManagerDialog::doubleClick_bookmark_asksToOpenIt()
{
    QSignalSpy open(dialog_.get(), &BookmarkManagerDialog::OpenRequested);
    // A double click is a click, the double click and a release; QTest
    // sends the double click only.
    const QPoint f = Tree()->visualRect(IndexOf(f_)).center();
    QTest::mouseClick(Tree()->viewport(), Qt::LeftButton, {}, f);
    QTest::mouseDClick(Tree()->viewport(), Qt::LeftButton, {}, f);
    QTest::mouseRelease(Tree()->viewport(), Qt::LeftButton, {}, f);
    QCOMPARE(open.count(), 1);
    QCOMPARE(open[0][0].value<Id>(), f_);
    QVERIFY(dialog_->isVisible());
    // A folder opens, and nothing is asked.
    const QPoint b = Tree()->visualRect(IndexOf(b_)).center();
    QTest::mouseClick(Tree()->viewport(), Qt::LeftButton, {}, b);
    QTest::mouseDClick(Tree()->viewport(), Qt::LeftButton, {}, b);
    QTest::mouseRelease(Tree()->viewport(), Qt::LeftButton, {}, b);
    QVERIFY(Tree()->isExpanded(IndexOf(b_)));
    QCOMPARE(open.count(), 1);
}

void TestBookmarkManagerDialog::click_platformOpensWithOneClick_doesNotOpen()
{
    // R2-P33 (M31.5): KDE set to open items with one click: a click on a
    // bookmark opened it and the manager went, as one chooses an item to
    // rename, move or delete. A double click and Enter open.
    class OneClick : public QProxyStyle {
    public:
        int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                      QStyleHintReturn* data) const override
        {
            return hint == SH_ItemView_ActivateItemOnSingleClick
                       ? 1
                       : QProxyStyle::styleHint(hint, option, widget, data);
        }
    };
    auto* style = new OneClick;
    style->setParent(dialog_.get());  // deleted with it
    Tree()->setStyle(style);
    QSignalSpy open(dialog_.get(), &BookmarkManagerDialog::OpenRequested);
    const QPoint f = Tree()->visualRect(IndexOf(f_)).center();
    QTest::mouseClick(Tree()->viewport(), Qt::LeftButton, {}, f);
    QCOMPARE(open.count(), 0);
    QCOMPARE(Tree()->currentIndex(), IndexOf(f_));
    QVERIFY(dialog_->isVisible());
    QTest::mouseDClick(Tree()->viewport(), Qt::LeftButton, {}, f);
    QTest::mouseRelease(Tree()->viewport(), Qt::LeftButton, {}, f);
    QCOMPARE(open.count(), 1);
}

void TestBookmarkManagerDialog::storeChangedElsewhere_keepsWhereItIsScrolled()
{
    // R2-U155 (M31.5): the bookmarks changed elsewhere while the manager was
    // open (a star clicked, the bar dragged; since M31 a rename in the
    // window too): the list went back to the item selected. It stays where
    // it was scrolled to.
    for (int i = 0; i < 100; ++i) {
        const QString name = QStringLiteral("書籤 %1").arg(i);
        store_->AddBookmark(name, Book(name), std::nullopt, kBar);
    }
    QScrollBar* bar = Tree()->verticalScrollBar();
    QTRY_VERIFY(bar->maximum() > 0);
    Tree()->setCurrentIndex(IndexOf(a_));  // at the top
    bar->setValue(bar->maximum());
    const int scrolled = bar->value();
    QVERIFY(scrolled > 0);
    store_->AddBookmark(QStringLiteral("新的"), Book(QStringLiteral("新的")), std::nullopt,
                        b_);  // in a folder closed
    QCoreApplication::processEvents();
    QCOMPARE(bar->value(), scrolled);
    QCOMPARE(Tree()->currentIndex(), IndexOf(a_));
}

void TestBookmarkManagerDialog::enter_bookmarkOrFolder_opensItOrOpensTheFolder()
{
    QSignalSpy open(dialog_.get(), &BookmarkManagerDialog::OpenRequested);
    dialog_->SetCurrent(a_);
    QTest::keyClick(Tree(), Qt::Key_Return);
    QCOMPARE(open.count(), 1);
    QCOMPARE(open[0][0].value<Id>(), a_);
    QVERIFY(dialog_->isVisible());
    QVERIFY(Editor() == nullptr);
    dialog_->SetCurrent(b_);
    QTest::keyClick(Tree(), Qt::Key_Enter, Qt::KeypadModifier);
    QVERIFY(Tree()->isExpanded(IndexOf(b_)));
    QTest::keyClick(Tree(), Qt::Key_Return);
    QVERIFY(!Tree()->isExpanded(IndexOf(b_)));
    QCOMPARE(open.count(), 1);
}

void TestBookmarkManagerDialog::storeChanged_elsewhere_foldersStayOpenAndTheChoiceStays()
{
    dialog_->SetCurrent(e_);  // B and D opened
    Tree()->collapse(IndexOf(d_));
    dialog_->SetCurrent(c_);
    // Added elsewhere (the star).
    store_->AddBookmark(QStringLiteral("G"), Book(QStringLiteral("G")), std::nullopt, kBar, 0);
    QVERIFY(Tree()->isExpanded(IndexOf(kBar)));
    QVERIFY(Tree()->isExpanded(IndexOf(b_)));
    QVERIFY(!Tree()->isExpanded(IndexOf(d_)));
    QCOMPARE(dialog_->GetCurrent(), c_);
    QCOMPARE(Tree()->currentIndex(), IndexOf(c_));
    QVERIFY(Tree()->selectionModel()->isSelected(IndexOf(c_)));
    // Dragged elsewhere: still chosen.
    const std::unique_ptr<QMimeData> c(BookmarkTreeModel::MimeOf({c_}));
    QVERIFY(Model()->dropMimeData(c.get(), Qt::MoveAction, -1, -1, IndexOf(kBar)));
    QCOMPARE(StoreNames(kBar),
             (QStringList{QStringLiteral("G"), QStringLiteral("A"), QStringLiteral("B"),
                          QStringLiteral("F"), QStringLiteral("C")}));
    QCOMPARE(dialog_->GetCurrent(), c_);
    QCOMPARE(Tree()->currentIndex(), IndexOf(c_));
    QVERIFY(Tree()->isExpanded(IndexOf(b_)));
}

void TestBookmarkManagerDialog::storeChanged_chosenRemoved_theBarChosen()
{
    dialog_->SetCurrent(c_);
    store_->Remove(c_);  // elsewhere (the bookmark's bubble)
    QCOMPARE(dialog_->GetCurrent(), kBar);
    QCOMPARE(Tree()->currentIndex(), IndexOf(kBar));
    QVERIFY(!Button(QStringLiteral("&Delete"))->isEnabled());
}

void TestBookmarkManagerDialog::contextMenu_onBookmark_openAndTheActions()
{
    QSignalSpy open(dialog_.get(), &BookmarkManagerDialog::OpenRequested);
    QMenu* menu = OpenContextMenu(Tree()->visualRect(IndexOf(f_)).center());
    QVERIFY(menu != nullptr);
    QCOMPARE(dialog_->GetCurrent(), f_);
    QCOMPARE(TextsOf(menu), (QStringList{QStringLiteral("&Open"), QStringLiteral("-"),
                                         QStringLiteral("&New Folder…"), QStringLiteral("&Rename"),
                                         QStringLiteral("&Delete")}));
    menu->actions().constFirst()->trigger();
    QCOMPARE(open.count(), 1);
    QCOMPARE(open[0][0].value<Id>(), f_);
    menu->close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
    // On a folder: no Open.
    menu = OpenContextMenu(Tree()->visualRect(IndexOf(b_)).center());
    QVERIFY(menu != nullptr);
    QCOMPARE(dialog_->GetCurrent(), b_);
    QCOMPARE(TextsOf(menu), (QStringList{QStringLiteral("&New Folder…"), QStringLiteral("&Rename"),
                                         QStringLiteral("&Delete")}));
    menu->close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
}

void TestBookmarkManagerDialog::contextMenu_outsideTheRows_theBarChosen()
{
    dialog_->SetCurrent(a_);
    const QPoint below = Tree()->viewport()->rect().bottomLeft() + QPoint(5, -5);
    QVERIFY(!Tree()->indexAt(below).isValid());
    QMenu* menu = OpenContextMenu(below);
    QVERIFY(menu != nullptr);
    QCOMPARE(dialog_->GetCurrent(), kBar);
    const QList<QAction*> actions = menu->actions();
    QCOMPARE(TextsOf(menu), (QStringList{QStringLiteral("&New Folder…"), QStringLiteral("&Rename"),
                                         QStringLiteral("&Delete")}));
    QVERIFY(actions.at(0)->isEnabled());
    QVERIFY(!actions.at(1)->isEnabled());
    QVERIFY(!actions.at(2)->isEnabled());
    menu->close();
    QTRY_VERIFY(QApplication::activePopupWidget() == nullptr);
}

bool TestBookmarkManagerDialog::DropOnTree(const QMimeData* data, const QPoint& pos)
{
    QWidget* viewport = Tree()->viewport();
    QDragEnterEvent enter(QPointF(pos), Qt::MoveAction, data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &enter);
    if (!enter.isAccepted()) {
        return false;
    }
    QDragMoveEvent move(QPointF(pos), Qt::MoveAction, data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &move);
    if (!move.isAccepted()) {
        QDragLeaveEvent leave;
        QApplication::sendEvent(viewport, &leave);
        return false;
    }
    QDropEvent drop(QPointF(pos), Qt::MoveAction, data, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &drop);
    return drop.isAccepted();
}

void TestBookmarkManagerDialog::drop_fromTheBookmarksBar_movesIntoTheFolder()
{
    // A drag from another widget (as the bookmarks bar's): onto the middle
    // of a folder's row, into it.
    dialog_->SetCurrent(e_);  // D shown
    const std::unique_ptr<QMimeData> data(BookmarkTreeModel::MimeOf({a_}));
    QVERIFY(DropOnTree(data.get(), Tree()->visualRect(IndexOf(d_)).center()));
    QCOMPARE(StoreNames(d_), (QStringList{QStringLiteral("E"), QStringLiteral("A")}));
    QCOMPARE(StoreNames(kBar), (QStringList{QStringLiteral("B"), QStringLiteral("F")}));
}

void TestBookmarkManagerDialog::drop_anotherProgram_isRefused()
{
    // Another Tsuzuku's: its ids are not these.
    dialog_->SetCurrent(e_);
    QMimeData other;
    other.setData(
        QString::fromLatin1(BookmarkTreeModel::kMimeType),
        QByteArray::number(QCoreApplication::applicationPid() + 1) + ':' + QByteArray::number(a_));
    QVERIFY(!DropOnTree(&other, Tree()->visualRect(IndexOf(d_)).center()));
    QCOMPARE(StoreNames(d_), QStringList{QStringLiteral("E")});
}

void TestBookmarkManagerDialog::dragMove_aFolderOverAFolderInIt_isRefused()
{
    // M23 (the full review): from the bookmarks bar, whose drags come
    // without their source: B over D, a folder in it, was taken as it went
    // over (the cursor said so), and refused only on the drop.
    dialog_->SetCurrent(e_);  // D shown
    const std::unique_ptr<QMimeData> data(BookmarkTreeModel::MimeOf({b_}));
    QWidget* viewport = Tree()->viewport();
    const QPoint pos = Tree()->visualRect(IndexOf(d_)).center();
    QDragEnterEvent enter(QPointF(pos), Qt::MoveAction, data.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &enter);
    QDragMoveEvent move(QPointF(pos), Qt::MoveAction, data.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &move);
    QVERIFY(!move.isAccepted());
    QDragLeaveEvent leave;
    QApplication::sendEvent(viewport, &leave);
    QCOMPARE(StoreNames(d_), QStringList{QStringLiteral("E")});
}

void TestBookmarkManagerDialog::export_clicked_writesTheFileChosen()
{
    // M18-07: every bookmark, to the file chosen (at first
    // tsuzuku-bookmarks.json in the documents folder); the keys stay with
    // the item chosen.
    Tree()->setFocus();
    QTRY_COMPARE(QApplication::focusWidget(), static_cast<QWidget*>(Tree()));
    const QString out = dir_->filePath(QStringLiteral("匯出.json"));
    prompts_->export_file = out;
    QTest::mouseClick(Button(QStringLiteral("&Export…")), Qt::LeftButton);
    QCOMPARE(prompts_->export_initials.size(), 1);
    QCOMPARE(QFileInfo(prompts_->export_initials.first()).fileName(),
             QStringLiteral("tsuzuku-bookmarks.json"));
    const std::optional<QJsonArray> bar = BookmarkStore::ReadBookmarksFile(out);
    QVERIFY(bar.has_value());
    QCOMPARE(bar->size(), qsizetype(3));  // A, B, F
    QVERIFY(prompts_->warned.isEmpty());
    QVERIFY(prompts_->informed.isEmpty());
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(Tree()));
    // Cancelled: nothing written.
    QVERIFY(QFile::remove(out));
    prompts_->export_file.reset();
    QTest::mouseClick(Button(QStringLiteral("&Export…")), Qt::LeftButton);
    QCOMPARE(prompts_->export_initials.size(), 2);
    QVERIFY(!QFileInfo::exists(out));
}

void TestBookmarkManagerDialog::export_nameWithoutASuffix_getsJson()
{
    // As the shortcuts' (M31.5, R2-P34).
    const QString out = dir_->filePath(QStringLiteral("書籤"));
    prompts_->export_file = out;
    Button(QStringLiteral("&Export…"))->click();
    QVERIFY(BookmarkStore::ReadBookmarksFile(out + QStringLiteral(".json")).has_value());
    QVERIFY(!QFileInfo::exists(out));
}

void TestBookmarkManagerDialog::export_cannotWrite_warns()
{
    const QString out = dir_->filePath(QStringLiteral("沒有/匯出.json"));
    prompts_->export_file = out;
    Button(QStringLiteral("&Export…"))->click();
    QCOMPARE(prompts_->warned.size(), 1);
    QVERIFY2(
        prompts_->warned.first().startsWith(QStringLiteral("Export Bookmarks: Cannot write %1: ")
                                                .arg(QDir::toNativeSeparators(out))),
        qPrintable(prompts_->warned.first()));
}

void TestBookmarkManagerDialog::import_clicked_addedAtTheEndOfTheFolderChosen()
{
    // M18-07: the file, then the folder (the bar at first); at its end, the
    // first of them chosen; told how many.
    BookmarkStore other(dir_->filePath(QStringLiteral("other.json")));
    other.Load();
    other.AddBookmark(QStringLiteral("X"), Book(QStringLiteral("X")), std::nullopt, kBar);
    const Id y = other.AddFolder(QStringLiteral("Y"), kBar);
    other.AddBookmark(QStringLiteral("Z"), Book(QStringLiteral("Z")), std::nullopt, y);
    const QString file = dir_->filePath(QStringLiteral("匯入.json"));
    QVERIFY(other.Export(file));
    Tree()->setFocus();
    QTRY_COMPARE(QApplication::focusWidget(), static_cast<QWidget*>(Tree()));
    prompts_->import_file = file;
    prompts_->chosen_folder = b_;
    QTest::mouseClick(Button(QStringLiteral("&Import…")), Qt::LeftButton);
    QCOMPARE(prompts_->import_files_asked, 1);
    QCOMPARE(prompts_->folder_titles, QStringList{QStringLiteral("Import Bookmarks Into")});
    QCOMPARE(prompts_->folder_initials, QList<Id>{kBar});
    QCOMPARE(StoreNames(b_), (QStringList{QStringLiteral("C"), QStringLiteral("D"),
                                          QStringLiteral("X"), QStringLiteral("Y")}));
    const Id x = store_->Find(b_)->children.at(2).id;
    QCOMPARE(dialog_->GetCurrent(), x);
    QCOMPARE(Tree()->currentIndex(), IndexOf(x));
    QCOMPARE(prompts_->informed,
             QStringList{QStringLiteral("Import Bookmarks: Imported from 匯入.json into “B”.\n\n"
                                        "Bookmarks: 2\nFolders: 1")});
    QVERIFY(prompts_->warned.isEmpty());
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(Tree()));
}

void TestBookmarkManagerDialog::import_folderCancelled_addsNothing()
{
    const QString file = dir_->filePath(QStringLiteral("匯入.json"));
    QVERIFY(store_->Export(file));
    prompts_->import_file = file;
    Button(QStringLiteral("&Import…"))->click();
    QCOMPARE(prompts_->folder_titles.size(), 1);  // cancelled
    QCOMPARE(StoreNames(kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("F")}));
    QVERIFY(prompts_->informed.isEmpty());
    QVERIFY(prompts_->warned.isEmpty());
    // The file not chosen either: nothing asked after.
    prompts_->import_file.reset();
    Button(QStringLiteral("&Import…"))->click();
    QCOMPARE(prompts_->import_files_asked, 2);
    QCOMPARE(prompts_->folder_titles.size(), 1);
}

void TestBookmarkManagerDialog::import_notBookmarks_warnsWithoutAskingTheFolder()
{
    const auto import = [this](const QString& path) {
        prompts_->import_file = path;
        Button(QStringLiteral("&Import…"))->click();
        return prompts_->warned.isEmpty() ? QString() : prompts_->warned.last();
    };
    const QString text = dir_->filePath(QStringLiteral("text.json"));
    WriteFile(text, "not json");
    QCOMPARE(import(text), QStringLiteral("Import Bookmarks: text.json is not a JSON file."));
    const QString shortcuts = dir_->filePath(QStringLiteral("shortcuts.json"));
    WriteFile(shortcuts, R"({"format": "tsuzuku-keyboard-shortcuts", "version": 1})");
    QCOMPARE(import(shortcuts),
             QStringLiteral("Import Bookmarks: shortcuts.json is not a file of bookmarks."));
    const QString empty = dir_->filePath(QStringLiteral("empty.json"));
    WriteFile(empty, R"({"version": "1.0", "bar": []})");
    QCOMPARE(import(empty),
             QStringLiteral("Import Bookmarks: There are no bookmarks to import in empty.json."));
    const QString missing = dir_->filePath(QStringLiteral("沒有.json"));
    QVERIFY(import(missing).startsWith(QStringLiteral("Import Bookmarks: Cannot read %1: ")
                                           .arg(QDir::toNativeSeparators(missing))));
    const QString big = dir_->filePath(QStringLiteral("big.json"));
    QFile file(big);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.resize(BookmarkStore::kMaxFileSize + 1));
    file.close();
    QCOMPARE(import(big),
             QStringLiteral("Import Bookmarks: big.json is too large to be a file of bookmarks."));
    // A folder: told so, without the log's English (M18.5-R2).
    const QString folder = dir_->filePath(QStringLiteral("書籤.json"));
    QVERIFY(QDir().mkpath(folder));
    QCOMPARE(import(folder),
             QStringLiteral("Import Bookmarks: 書籤.json is a folder, not a file."));
    QCOMPARE(prompts_->warned.size(), 6);
    QVERIFY(prompts_->folder_titles.isEmpty());
    QCOMPARE(StoreNames(kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("F")}));
}

void TestBookmarkManagerDialog::import_itemsLeftOut_toldHowMany()
{
    // As in bookmarks.json, those not valid are skipped (and logged).
    const QString file = dir_->filePath(QStringLiteral("x.json"));
    WriteFile(file, R"({"version": "1.0", "bar": [
        {"type": "bookmark", "name": "X", "location": {"host": "D:/漫畫/X"}},
        {"type": "bookmark", "name": "沒有位置"}]})");
    prompts_->import_file = file;
    prompts_->chosen_folder = kBar;
    Button(QStringLiteral("&Import…"))->click();
    QCOMPARE(StoreNames(kBar), (QStringList{QStringLiteral("A"), QStringLiteral("B"),
                                            QStringLiteral("F"), QStringLiteral("X")}));
    QCOMPARE(prompts_->informed,
             QStringList{
                 QStringLiteral("Import Bookmarks: Imported from x.json into “Bookmarks Bar”.\n\n"
                                "Bookmarks: 1\nFolders: 0\n"
                                "Left out, as they could not be read: 1 (see the log)")});
    // None could be read: a warning, no folder asked (a new folder made
    // there would be left empty; review).
    const QString bad = dir_->filePath(QStringLiteral("bad.json"));
    WriteFile(bad, R"({"version": "1.0", "bar": [{"type": "bookmark", "name": "沒有位置"}]})");
    prompts_->import_file = bad;
    Button(QStringLiteral("&Import…"))->click();
    QCOMPARE(prompts_->warned,
             QStringList{
                 QStringLiteral("Import Bookmarks: There are no bookmarks to import in bad.json.\n"
                                "Left out, as they could not be read: 1 (see the log)")});
    QCOMPARE(prompts_->informed.size(), 1);
    QCOMPARE(prompts_->folder_titles.size(), 1);  // for x.json
    QCOMPARE(store_->GetBar().children.size(), qsizetype(4));
}

void TestBookmarkManagerDialog::import_skipExistingTicked_leavesThemOutAndToldHowMany()
{
    // M18-12: ticked, the bookmarks there already (A, and C in B, by other
    // names) are left out, and so their folder; told how many.
    const QString file = dir_->filePath(QStringLiteral("x.json"));
    WriteFile(file, R"({"version": "1.0", "bar": [
        {"type": "bookmark", "name": "A again", "location": {"host": "D:/漫畫/A"}},
        {"type": "folder", "name": "G", "children": [
            {"type": "bookmark", "name": "C again", "location": {"host": "D:/漫畫/C"}}]},
        {"type": "bookmark", "name": "X", "location": {"host": "D:/漫畫/X"}},
        {"type": "bookmark", "name": "沒有位置"}]})");
    prompts_->import_file = file;
    prompts_->chosen_folder = kBar;
    prompts_->skip_existing = true;
    Button(QStringLiteral("&Import…"))->click();
    QCOMPARE(StoreNames(kBar), (QStringList{QStringLiteral("A"), QStringLiteral("B"),
                                            QStringLiteral("F"), QStringLiteral("X")}));
    QCOMPARE(prompts_->informed,
             QStringList{
                 QStringLiteral("Import Bookmarks: Imported from x.json into “Bookmarks Bar”.\n\n"
                                "Bookmarks: 1\nFolders: 0\n"
                                "Left out, as they are bookmarked already: 2\n"
                                "Left out, as they could not be read: 1 (see the log)")});
    QVERIFY(prompts_->warned.isEmpty());
}

void TestBookmarkManagerDialog::import_skipExistingAllThere_toldNothingAdded()
{
    // The same bookmarks again: nothing added, and told so (nothing is
    // wrong: not a warning).
    const QString file = dir_->filePath(QStringLiteral("匯出.json"));
    QVERIFY(store_->Export(file));
    prompts_->import_file = file;
    prompts_->chosen_folder = b_;
    prompts_->skip_existing = true;
    Button(QStringLiteral("&Import…"))->click();
    QCOMPARE(StoreNames(kBar),
             (QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("F")}));
    QCOMPARE(StoreNames(b_), (QStringList{QStringLiteral("C"), QStringLiteral("D")}));
    QCOMPARE(prompts_->informed,
             QStringList{QStringLiteral(
                 "Import Bookmarks: The bookmarks in 匯出.json are all bookmarked already.")});
    QVERIFY(prompts_->warned.isEmpty());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestBookmarkManagerDialog)
#include "test_BookmarkManagerDialog.moc"
