#include <QLabel>
#include <QListView>
#include <QSignalSpy>
#include <QStackedLayout>
#include <QTest>

#include <memory>

#include "../vfs/FakeBackend.h"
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

    void itemsReady_showsItemsInGrid();
    void itemsReady_withoutSelection_selectsFirstItem();
    void itemsReady_withSelection_selectsAndScrollsToIt();
    void emptyFolder_showsEmptyMessage();
    void listingFails_showsReasonAndPath();
    void slowListing_showsLoadingMessage();
    void showWelcome_showsPrompt();
    void doubleClick_emitsItemActivated();
    void returnKey_emitsItemActivated();
    void selectionChange_isReported();
    void mouseBackAndForwardButtons_navigate();
    void cellSize_followsThumbnailSize();
    void cellSize_followsFont();
    void computeLayout_squareThumbnailAndTwoLines();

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

void TestThumbnailPanel::itemsReady_showsItemsInGrid()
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

void TestThumbnailPanel::emptyFolder_showsEmptyMessage()
{
    NavigateAndWait(empty_);
    QVERIFY(!IsShowingList());
    QCOMPARE(Message()->text(), QStringLiteral("This folder is empty"));
    QVERIFY(panel_->GetSelectedNode() == nullptr);
}

void TestThumbnailPanel::listingFails_showsReasonAndPath()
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

void TestThumbnailPanel::slowListing_showsLoadingMessage()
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

void TestThumbnailPanel::showWelcome_showsPrompt()
{
    panel_->ShowWelcome();
    QVERIFY(!IsShowingList());
    QCOMPARE(Message()->text(),
             QStringLiteral("Drop a folder or image here, or open one from the File menu"));
}

void TestThumbnailPanel::doubleClick_emitsItemActivated()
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

void TestThumbnailPanel::returnKey_emitsItemActivated()
{
    NavigateAndWait(work_);
    QSignalSpy activated(panel_.get(), &ThumbnailPanel::ItemActivated);
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_Right);
    QTest::keyClick(List(), Qt::Key_Return);
    QCOMPARE(activated.count(), 1);
    QCOMPARE(activated[0][0].value<VfsNode>().name, QStringLiteral("第2卷.zip"));
}

void TestThumbnailPanel::selectionChange_isReported()
{
    NavigateAndWait(work_);
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::SelectedNodeChanged);
    List()->setCurrentIndex(List()->model()->index(2, 0));
    QVERIFY(changed.count() >= 1);
    QCOMPARE(panel_->GetSelectedNode()->name, QStringLiteral("001.jpg"));
}

void TestThumbnailPanel::mouseBackAndForwardButtons_navigate()
{
    NavigateAndWait(root_);
    NavigateAndWait(work_);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QTest::mouseClick(List()->viewport(), Qt::XButton1);
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), (VfsPath{root_, QString()}));
    QTest::mouseClick(List()->viewport(), Qt::XButton2);
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), (VfsPath{work_, QString()}));
}

void TestThumbnailPanel::cellSize_followsThumbnailSize()
{
    const QSize at_200 = panel_->GetCellSize();
    panel_->SetThumbnailSize(128);
    const QSize at_128 = panel_->GetCellSize();
    QCOMPARE(panel_->GetThumbnailSize(), 128);
    QCOMPARE(at_200.width() - at_128.width(), 72);
    QCOMPARE(at_200.height() - at_128.height(), 72);
    QCOMPARE(List()->gridSize(), at_128);
}

void TestThumbnailPanel::cellSize_followsFont()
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

void TestThumbnailPanel::computeLayout_squareThumbnailAndTwoLines()
{
    const QFontMetrics metrics(panel_->font());
    const ThumbnailDelegate::Layout layout = ThumbnailDelegate::ComputeLayout(200, metrics);
    QCOMPARE(layout.thumbnail, 200);
    QCOMPARE(layout.name_height, 2 * metrics.lineSpacing());
    QCOMPARE(layout.cell.width(), 200 + 2 * layout.padding);
    QVERIFY(layout.icon.width() <= 200);
    QCOMPARE(layout.icon.width(), layout.icon.height());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestThumbnailPanel)
#include "test_ThumbnailPanel.moc"
