#include <QLabel>
#include <QListView>
#include <QSignalSpy>
#include <QStackedLayout>
#include <QTest>

#include <memory>

#include "../vfs/FakeBackend.h"
#include "ui/Appearance.h"
#include "ui/Theme.h"
#include "ui/ThumbnailDelegate.h"
#include "ui/ThumbnailPanel.h"
#include "vfs/ContentNavigator.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

class TestThumbnailPanel : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void itemsReady_folder_showsItemsInGrid();
    void itemsReady_withoutSelection_selectsFirstItem();
    void itemsReady_withSelection_selectsAndScrollsToIt();
    void itemsReady_emptyFolder_showsEmptyMessage();
    void itemsReady_listingFailed_showsReasonAndPath();
    void locationChanged_slowListing_showsLoadingMessage();
    void showWelcome_noLocation_showsPrompt();
    void doubleClick_onItem_emitsItemActivated();
    void returnKey_onItem_emitsItemActivated();
    void setCurrentIndex_otherItem_reportsSelectionChange();
    void setThumbnailSize_smaller_shrinksCells();
    void setFont_larger_makesCellsTaller();
    void computeLayout_size200_squareThumbnailAndTwoLines();
    void construct_default_listHasNoFrame();
    void mouseMove_overItem_drawsHoverBox();

private:
    void NavigateAndWait(const QString& folder,
                         const std::optional<VfsPath>& select = std::nullopt);
    QListView* List() const
    {
        return panel_->findChild<QListView*>(QStringLiteral("thumbnailList"));
    }
    QLabel* Message() const { return panel_->findChild<QLabel*>(QStringLiteral("messageLabel")); }
    QLabel* Detail() const { return panel_->findChild<QLabel*>(QStringLiteral("detailLabel")); }
    bool IsShowingList() const { return List()->isVisible(); }

    const QString root_ = QStringLiteral("D:/");
    const QString work_ = QStringLiteral("D:/作品A");
    const QString many_ = QStringLiteral("D:/many");
    const QString empty_ = QStringLiteral("D:/empty");
    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ContentNavigator> navigator_;
    std::unique_ptr<ThumbnailPanel> panel_;
};

void TestThumbnailPanel::init()
{
    backend_ = std::make_unique<FakeBackend>();
    backend_->AddFolder(root_, {{QStringLiteral("作品A"), NodeKind::Folder},
                                {QStringLiteral("many"), NodeKind::Folder},
                                {QStringLiteral("empty"), NodeKind::Folder}});
    backend_->AddFolder(work_, {{QStringLiteral("第1卷"), NodeKind::Folder},
                                {QStringLiteral("第2卷.zip"), NodeKind::Archive},
                                {QStringLiteral("001.jpg")},
                                {QStringLiteral("002.jpg")}});
    QList<FakeBackend::Entry> pages;
    for (int i = 1; i <= 300; ++i) {
        pages.append({QStringLiteral("%1.jpg").arg(i, 3, 10, QLatin1Char('0'))});
    }
    backend_->AddFolder(many_, pages);
    backend_->AddFolder(empty_, {});
    vfs_ = std::make_unique<Vfs>(*backend_);
    navigator_ = std::make_unique<ContentNavigator>(*vfs_);
    panel_ = std::make_unique<ThumbnailPanel>(*navigator_, 200);
    panel_->resize(640, 480);
    panel_->show();
    QVERIFY(QTest::qWaitForWindowExposed(panel_.get()));
}

void TestThumbnailPanel::cleanup()
{
    panel_.reset();
    navigator_.reset();
    vfs_.reset();
    backend_.reset();
}

void TestThumbnailPanel::NavigateAndWait(const QString& folder,
                                         const std::optional<VfsPath>& select)
{
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{folder, QString()}, select);
    QVERIFY(ready.wait());
}

void TestThumbnailPanel::itemsReady_folder_showsItemsInGrid()
{
    NavigateAndWait(work_);
    QVERIFY(IsShowingList());
    QCOMPARE(List()->model()->rowCount(), 4);
    QCOMPARE(List()->viewMode(), QListView::IconMode);
    QCOMPARE(List()->model()->index(0, 0).data().toString(), QStringLiteral("第1卷"));
}

void TestThumbnailPanel::itemsReady_withoutSelection_selectsFirstItem()
{
    NavigateAndWait(work_);
    QCOMPARE(List()->currentIndex().row(), 0);
    QVERIFY(panel_->GetSelectedNode() != nullptr);
    QCOMPARE(panel_->GetSelectedNode()->name, QStringLiteral("第1卷"));
}

void TestThumbnailPanel::itemsReady_withSelection_selectsAndScrollsToIt()
{
    NavigateAndWait(many_, VfsPath{many_ + QStringLiteral("/250.jpg"), QString()});
    const QModelIndex current = List()->currentIndex();
    QCOMPARE(current.row(), 249);
    QVERIFY(List()->selectionModel()->isSelected(current));
    // Scrolled so that the item can be seen.
    QVERIFY(List()->viewport()->rect().intersects(List()->visualRect(current)));
}

void TestThumbnailPanel::itemsReady_emptyFolder_showsEmptyMessage()
{
    NavigateAndWait(empty_);
    QVERIFY(!IsShowingList());
    QCOMPARE(Message()->text(), QStringLiteral("This folder is empty"));
    QVERIFY(panel_->GetSelectedNode() == nullptr);
}

void TestThumbnailPanel::itemsReady_listingFailed_showsReasonAndPath()
{
    backend_->SetError(work_, VfsError::Kind::AccessDenied);
    NavigateAndWait(work_);
    QVERIFY(!IsShowingList());
    QCOMPARE(Message()->text(), QStringLiteral("Cannot open this folder"));
    QVERIFY2(Detail()->text().contains(QStringLiteral("Access denied")),
             qPrintable(Detail()->text()));
    QVERIFY2(Detail()->text().contains(VfsPath{work_, QString()}.ToDisplayString()),
             qPrintable(Detail()->text()));
    // The reason can be selected and copied.
    QVERIFY(Detail()->textInteractionFlags() & Qt::TextSelectableByMouse);
}

void TestThumbnailPanel::locationChanged_slowListing_showsLoadingMessage()
{
    backend_->Block(work_);
    navigator_->Navigate(VfsPath{work_, QString()});
    // After a short delay, so that quick listings do not flash it.
    QTRY_VERIFY(!IsShowingList() && Message()->text() == QStringLiteral("Loading…"));

    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    backend_->Unblock(work_);
    QVERIFY(ready.wait());
    QVERIFY(IsShowingList());
}

void TestThumbnailPanel::showWelcome_noLocation_showsPrompt()
{
    panel_->ShowWelcome();
    QVERIFY(!IsShowingList());
    QCOMPARE(Message()->text(),
             QStringLiteral("Drop a folder or image here, or open one from the File menu"));
}

void TestThumbnailPanel::doubleClick_onItem_emitsItemActivated()
{
    NavigateAndWait(work_);
    QSignalSpy activated(panel_.get(), &ThumbnailPanel::ItemActivated);
    const QRect rect = List()->visualRect(List()->model()->index(1, 0));
    // A real double click arrives as a press and release, then the double click;
    // QTest::mouseDClick() alone sends only the last one.
    QTest::mouseClick(List()->viewport(), Qt::LeftButton, {}, rect.center());
    QTest::mouseDClick(List()->viewport(), Qt::LeftButton, {}, rect.center());
    QCOMPARE(activated.count(), 1);
    QCOMPARE(activated[0][0].value<VfsNode>().name, QStringLiteral("第2卷.zip"));
}

void TestThumbnailPanel::returnKey_onItem_emitsItemActivated()
{
    NavigateAndWait(work_);
    QSignalSpy activated(panel_.get(), &ThumbnailPanel::ItemActivated);
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_Right);
    QTest::keyClick(List(), Qt::Key_Return);
    QCOMPARE(activated.count(), 1);
    QCOMPARE(activated[0][0].value<VfsNode>().name, QStringLiteral("第2卷.zip"));
}

void TestThumbnailPanel::setCurrentIndex_otherItem_reportsSelectionChange()
{
    NavigateAndWait(work_);
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::SelectedNodeChanged);
    List()->setCurrentIndex(List()->model()->index(2, 0));
    QVERIFY(changed.count() >= 1);
    QCOMPARE(panel_->GetSelectedNode()->name, QStringLiteral("001.jpg"));
}

void TestThumbnailPanel::setThumbnailSize_smaller_shrinksCells()
{
    const QSize at_200 = panel_->GetCellSize();
    panel_->SetThumbnailSize(128);
    const QSize at_128 = panel_->GetCellSize();
    QCOMPARE(panel_->GetThumbnailSize(), 128);
    QCOMPARE(at_200.width() - at_128.width(), 72);
    QCOMPARE(at_200.height() - at_128.height(), 72);
    QCOMPARE(List()->gridSize(), at_128);
}

void TestThumbnailPanel::setFont_larger_makesCellsTaller()
{
    const QSize before = panel_->GetCellSize();
    QFont font = panel_->font();
    font.setPointSize(font.pointSize() * 2);
    panel_->setFont(font);
    const QSize after = panel_->GetCellSize();
    QCOMPARE(after.width(), before.width());  // the width depends on the thumbnail size only
    QVERIFY(after.height() > before.height());
    QCOMPARE(List()->gridSize(), after);
}

void TestThumbnailPanel::computeLayout_size200_squareThumbnailAndTwoLines()
{
    const QFontMetrics metrics(panel_->font());
    const ThumbnailDelegate::Layout layout = ThumbnailDelegate::ComputeLayout(200, metrics);
    QCOMPARE(layout.thumbnail, 200);
    QCOMPARE(layout.name_height, 2 * metrics.lineSpacing());
    QCOMPARE(layout.cell.width(), 200 + 2 * layout.padding);
    QVERIFY(layout.icon.width() <= 200);
    QCOMPARE(layout.icon.width(), layout.icon.height());
}

void TestThumbnailPanel::construct_default_listHasNoFrame()
{
    // As in VS Code: the grid fills its area without a border.
    QCOMPARE(List()->frameShape(), QFrame::NoFrame);
}

void TestThumbnailPanel::mouseMove_overItem_drawsHoverBox()
{
    ApplyTheme(ThemePreference::Dark);
    NavigateAndWait(work_);
    QListView* list = List();
    const QRect second = list->visualRect(list->model()->index(1, 0));

    QTest::mouseMove(list->viewport(), second.center());

    // Inside the box, above the icon.
    const QPoint probe(second.center().x(), second.top() + 4);
    QTRY_COMPARE(list->viewport()->grab().toImage().pixelColor(probe), DarkTheme().list_hover);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestThumbnailPanel)
#include "test_ThumbnailPanel.moc"
