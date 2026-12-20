#include <QScrollBar>
#include <QStandardItemModel>
#include <QTest>

#include <memory>

#include "ui/FolderTreeView.h"

namespace tsuzuku {

// docs/milestones/M28.5-left-bar.md, 設計重點 7 (the folder tree's view): on
// a model of its own, folders deep enough for the tree to scroll sideways,
// each as wide as given (the column's width not up to the fonts, which the
// offscreen platform has none of).
class TestFolderTreeView : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void scrollTo_itsStartInSight_theTreeStaysSideways();
    void scrollTo_itsStartOutOfSight_scrolledSidewaysToIt();
    void scrollTo_belowTheTree_scrolledDownOnly();

private:
    // Its start (after its arrow) in the tree, seen.
    bool IsStartInSight(const QModelIndex& index) const
    {
        const int left = tree_->visualRect(index).left();
        return left >= 0 && left < tree_->viewport()->width();
    }

    static constexpr int kLevels = 16;   // the folders down to the volumes
    static constexpr int kVolumes = 30;  // more than the tree's height shows
    std::unique_ptr<QStandardItemModel> model_;
    std::unique_ptr<FolderTreeView> tree_;
    QModelIndex shallow_;  // the second level's folder
    QModelIndex deepest_;  // the folder the volumes are in
};

void TestFolderTreeView::init()
{
    model_ = std::make_unique<QStandardItemModel>();
    QStandardItem* parent = model_->invisibleRootItem();
    for (int level = 0; level < kLevels; ++level) {
        auto* item = new QStandardItem(QStringLiteral("Level %1").arg(level));
        item->setSizeHint(QSize(100, 20));
        parent->appendRow(item);
        parent = item;
    }
    for (int volume = 0; volume < kVolumes; ++volume) {
        auto* item = new QStandardItem(QStringLiteral("Volume %1").arg(volume));
        item->setSizeHint(QSize(100, 20));
        parent->appendRow(item);
    }
    tree_ = std::make_unique<FolderTreeView>();
    tree_->setIndentation(20);
    tree_->setModel(model_.get());
    tree_->expandAll();
    tree_->resize(220, 200);
    tree_->show();
    QVERIFY(QTest::qWaitForWindowExposed(tree_.get()));
    shallow_ = model_->index(0, 0, model_->index(0, 0));
    deepest_ = model_->indexFromItem(parent);
    // As wide as its deepest items: wider than the tree.
    QVERIFY(tree_->horizontalScrollBar()->maximum() > 0);
}

void TestFolderTreeView::cleanup()
{
    tree_.reset();
    model_.reset();
}

void TestFolderTreeView::scrollTo_itsStartInSight_theTreeStaysSideways()
{
    // M28.5-01: the tree scrolled sideways to the deep volumes, an item whose
    // start is in sight leaves it where it is; Qt's went back to the start of
    // the column whenever the column is wider than the tree. It scrolls to
    // an item a moment after a click or a right click on it (unless clicked
    // again: its delayed auto scroll), and when the current item changes
    // (↑↓).
    QScrollBar* sideways = tree_->horizontalScrollBar();
    sideways->setValue(sideways->maximum());
    const int value = sideways->value();
    const QModelIndex volume = model_->index(5, 0, deepest_);
    QVERIFY(IsStartInSight(volume));

    tree_->scrollTo(volume);
    QCOMPARE(sideways->value(), value);
    tree_->setCurrentIndex(volume);
    QCOMPARE(sideways->value(), value);
    QTest::keyClick(tree_.get(), Qt::Key_Down);
    QCOMPARE(tree_->currentIndex(), model_->index(6, 0, deepest_));
    QCOMPARE(sideways->value(), value);
    QTest::keyClick(tree_.get(), Qt::Key_Up);
    QCOMPARE(sideways->value(), value);
}

void TestFolderTreeView::scrollTo_itsStartOutOfSight_scrolledSidewaysToIt()
{
    // Its start out of sight, at the left: scrolled to it, one indentation
    // (its arrow) before it.
    QScrollBar* sideways = tree_->horizontalScrollBar();
    sideways->setValue(sideways->maximum());
    QVERIFY(tree_->visualRect(shallow_).left() < 0);
    tree_->scrollTo(shallow_);
    QCOMPARE(tree_->visualRect(shallow_).left(), tree_->indentation());

    // At the right, the tree at its start: as far as it goes.
    sideways->setValue(0);
    const QModelIndex volume = model_->index(5, 0, deepest_);
    QVERIFY(tree_->visualRect(volume).left() >= tree_->viewport()->width());
    tree_->scrollTo(volume);
    QVERIFY(IsStartInSight(volume));
}

void TestFolderTreeView::scrollTo_belowTheTree_scrolledDownOnly()
{
    // Out of sight below, its start in sight sideways: down to it, as Qt's,
    // the tree where it is sideways.
    QScrollBar* sideways = tree_->horizontalScrollBar();
    sideways->setValue(sideways->maximum());
    const int value = sideways->value();
    tree_->verticalScrollBar()->setValue(0);
    const QModelIndex last = model_->index(kVolumes - 1, 0, deepest_);
    QVERIFY(tree_->visualRect(last).top() >= tree_->viewport()->height());

    tree_->scrollTo(last);
    const QRect rect = tree_->visualRect(last);
    QVERIFY(rect.top() >= 0);
    QVERIFY(rect.bottom() < tree_->viewport()->height());
    QCOMPARE(sideways->value(), value);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestFolderTreeView)
#include "test_FolderTreeView.moc"
