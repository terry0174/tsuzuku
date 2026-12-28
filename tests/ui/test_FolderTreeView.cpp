#include <QClipboard>
#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QHelpEvent>
#include <QImage>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSignalSpy>
#include <QStandardItemModel>
#include <QTest>
#include <QToolTip>
#include <QWheelEvent>

#include <memory>

#include "../vfs/FakeBackend.h"
#include "core/NameFilter.h"
#include "ui/FolderTreeModel.h"
#include "ui/FolderTreeView.h"
#include "ui/Icons.h"
#include "ui/OverlayScrollBar.h"
#include "ui/ThumbnailModel.h"
#include "vfs/Vfs.h"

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
    void scrollTo_theTreeNotMovedSideways_itsBarNotShown();
    void scrollTo_itsStartOutOfSight_scrolledSidewaysToIt();
    void scrollTo_belowTheTree_scrolledDownOnly();
    void scrollTo_nameEndOutOfSightAtTheRight_scrolledSoItsEndIsSeen();
    void scrollTo_nameWiderThanTheTree_itsArrowAtTheLeft();
    void countMatches_rowsSeen_howManyAndWhichIsTheCurrent();
    void setFindHighlight_thePartsMatched_otherRowsAsBefore();
    void findRowsChanged_whileHighlighting_afterTheRowsChange();
    void press_deeperItemCutOffAtTheRight_scrolledToItsEndAtOnce();
    void doubleClick_afterTheScrollAtThePress_opensTheItemPressed();
    void click_deeperItemCutOffAtTheRight_scrolledToItsEnd();
    void reveal_deepLocation_itsItemsUnderItSeenToo();
    void reveal_itemsListedAfter_seenTooUnlessTheTreeWasUsed();
    void click_selectsTheItemOnly();
    void find_forward_theNextMatchSeenWrappingAtTheEnd();
    void edit_tab_endsTheEditingAsEnter();
    void find_backward_theOneBeforeWrappingAtTheStart();
    void find_fromCurrent_theCurrentOneIfItMatches();
    void find_collapsedLevelsAndNoMatch_notFound();
    void doubleClick_leftButton_opensNeitherExpandedNorCollapsed();
    void doubleClick_otherButtonOrTheArrow_opensNothing();
    void longName_countsAsWideAsTheMostCharactersAtMost();
    void longName_shortenedInItsItem_wholeInItsTooltip();
    void sizeHint_nameFontOrIconSizeChanged_measuredAgain();
    void holdPaintWhileRevealing_drawnOnceThereOrAfterAWhile();
    void holdPaint_inputMeanwhile_showsTheTreeDoingNothingElse();
    void holdPaintAtNextReveal_drawnBefore_notHeld();
    void holdPaint_atTheLocationNotYetSideways_aPaintDrawsNothingYet();
    void holdPaint_keyTheTreeDoesNotTake_goesOnToTheWindow();
    void holdPaint_modifiedKeyOrMenuKey_doNothingElse();
    void holdPaint_pressDraggedOrAltKey_selectNothingWindowKeysGoOn();
    void holdPaint_loadingAtOnceTheLeastTime_thenTheTreeAndItsScrollBars();
    void holdPaint_leastTimeOfTheLoadingLook_threeTenthsOfASecond();
    void holdPaint_atTheLocationNotDrawnYet_inputShowsTheTreeOnly();
    void holdPaint_atADeepLocation_drawnWithItsStartInSight();
    void drag_pressedAndMovedFarEnough_requestedOnceNothingSelectedOnTheWay();
    void drag_emptySpaceOtherButtonOrModifier_notRequested();
    void keyPress_copy_clipboardKept();
    void doubleClick_nameLongerThanTheTree_opensTheItemPressed();
    void click_rowCutOffBelowAndAtTheRight_scrolledIntoSight();
    void findPartsShown_rowNotEnabledOrAcrossTheEllipsis_none();

private:
    // A double click there: a click, the double click (all that
    // QTest::mouseDClick() sends) and a release.
    void DoubleClick(Qt::MouseButton button, QPoint pos)
    {
        QTest::mouseClick(tree_->viewport(), button, Qt::NoModifier, pos);
        QTest::mouseDClick(tree_->viewport(), button, Qt::NoModifier, pos);
        QTest::mouseRelease(tree_->viewport(), button, Qt::NoModifier, pos);
    }
    // Something besides the background drawn in area of the tree's viewport
    // (the offscreen platform has no fonts: the items' arrows and icons, the
    // loading look's arc).
    static bool DrawnIn(FolderTreeView& tree, const QRect& area)
    {
        QWidget* viewport = tree.viewport();
        const QRgb background = viewport->palette().color(viewport->backgroundRole()).rgb();
        const QImage image = viewport->grab().toImage();
        const QRect within = area.intersected(image.rect());
        for (int y = within.top(); y <= within.bottom(); ++y) {
            for (int x = within.left(); x <= within.right(); ++x) {
                if (image.pixel(x, y) != background) {
                    return true;
                }
            }
        }
        return false;
    }
    // Its items drawn (M28.5-11): its first rows, in its top quarter.
    static bool ItemsDrawn(FolderTreeView& tree)
    {
        const QRect rect = tree.viewport()->rect();
        return DrawnIn(tree, QRect(0, 0, rect.width(), rect.height() / 4));
    }
    // The loading look drawn (M28.5-15): in its middle.
    static bool LoadingDrawn(FolderTreeView& tree)
    {
        const QRect rect = tree.viewport()->rect();
        return DrawnIn(tree, QRect(0, rect.height() * 3 / 8, rect.width(), rect.height() / 4));
    }
    // Its start (after its arrow) in the tree, seen.
    bool IsStartInSight(const QModelIndex& index) const
    {
        const int left = tree_->visualRect(index).left();
        return left >= 0 && left < tree_->viewport()->width();
    }
    // Where its name ends: its start and its width.
    int EndOf(const QModelIndex& index) const
    {
        return tree_->visualRect(index).left() + tree_->sizeHintForIndex(index).width();
    }
    // The folder of level (from 0) down to the volumes.
    QModelIndex LevelAt(int level) const
    {
        QModelIndex index = model_->index(0, 0);
        for (int i = 0; i < level; ++i) {
            index = model_->index(0, 0, index);
        }
        return index;
    }
    // The first folder down from the top whose start is in sight and whose
    // name goes on past the right of the tree.
    QModelIndex FirstCutOffAtTheRight() const
    {
        QModelIndex index = model_->index(0, 0);
        while (index.isValid() && EndOf(index) <= tree_->viewport()->width()) {
            index = model_->index(0, 0, index);
        }
        return index;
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

void TestFolderTreeView::edit_tab_endsTheEditingAsEnter()
{
    // R2-U104 (M31.5): as the thumbnails' names, Tab put the name in and
    // began to edit the next folder's: it ends the editing as Enter does.
    QVERIFY(QTest::qWaitForWindowActive(tree_.get()));
    const QModelIndex volume = model_->index(0, 0, deepest_);
    tree_->setCurrentIndex(volume);
    tree_->edit(volume);
    auto* editor = tree_->findChild<QLineEdit*>();
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    editor->setText(QStringLiteral("Volume A"));
    QTest::keyClick(editor, Qt::Key_Tab);
    QCOMPARE(volume.data().toString(), QStringLiteral("Volume A"));
    QTRY_VERIFY(tree_->findChild<QLineEdit*>() == nullptr);
    QCOMPARE(tree_->currentIndex(), volume);
}

void TestFolderTreeView::cleanup()
{
    tree_.reset();
    model_.reset();
}

void TestFolderTreeView::scrollTo_theTreeNotMovedSideways_itsBarNotShown()
{
    // docs/milestones/M30-startup-history.md, M30-06: the tree scrolled to
    // the right, an item wholly in sight scrolled to (as ↑↓ and a click do):
    // the tree does not move sideways, nor does its scroll bar show (Qt's
    // scrollTo() goes to the start of the column and back).
    auto* bar = tree_->findChild<OverlayScrollBar*>(QStringLiteral("overlayHorizontalScrollBar"));
    QVERIFY(bar != nullptr);
    QScrollBar* sideways = tree_->horizontalScrollBar();
    sideways->setValue(sideways->maximum());
    QTRY_COMPARE_WITH_TIMEOUT(bar->GetOpacity(), 0.0, 3000);
    const int before = sideways->value();
    QVERIFY(before > 0);
    tree_->scrollTo(model_->index(5, 0, deepest_));
    QCOMPARE(sideways->value(), before);
    QCOMPARE(bar->GetOpacity(), 0.0);
    // Moved sideways after all: shown.
    tree_->scrollTo(LevelAt(0));
    QVERIFY(sideways->value() < before);
    QCOMPARE(bar->GetOpacity(), 1.0);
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

void TestFolderTreeView::scrollTo_nameEndOutOfSightAtTheRight_scrolledSoItsEndIsSeen()
{
    // M29-17 (docs/milestones/M29.5-tree-jump-redo.md, 設計重點 4): its start
    // in sight, its name going on past the right: scrolled so that its end is
    // at the right, its arrow still in sight.
    QScrollBar* sideways = tree_->horizontalScrollBar();
    sideways->setValue(0);
    const QModelIndex index = FirstCutOffAtTheRight();
    QVERIFY(index.isValid());
    QVERIFY(IsStartInSight(index));
    tree_->scrollTo(index);
    QCOMPARE(EndOf(index), tree_->viewport()->width());
    QVERIFY(tree_->visualRect(index).left() - tree_->indentation() >= 0);
}

void TestFolderTreeView::scrollTo_nameWiderThanTheTree_itsArrowAtTheLeft()
{
    // Its name wider than the tree: its start at the left, one indentation
    // (its arrow) before it, rather than its end at the right.
    tree_->resize(90, 200);
    QCoreApplication::processEvents();
    QScrollBar* sideways = tree_->horizontalScrollBar();
    sideways->setValue(0);
    const QModelIndex volume = model_->index(5, 0, deepest_);
    QVERIFY(tree_->sizeHintForIndex(volume).width() + tree_->indentation() >
            tree_->viewport()->width());
    tree_->scrollTo(volume);
    QCOMPARE(tree_->visualRect(volume).left(), tree_->indentation());
    // Its start in sight already: the same.
    sideways->setValue(sideways->value() - 10);
    QVERIFY(IsStartInSight(volume));
    tree_->scrollTo(volume);
    QCOMPARE(tree_->visualRect(volume).left(), tree_->indentation());
}

void TestFolderTreeView::countMatches_rowsSeen_howManyAndWhichIsTheCurrent()
{
    // docs/milestones/M29.5-tree-jump-redo.md, M29.5-03: the rows of the
    // levels expanded, as the find goes; the current one's place among them.
    const NameFilter filter(QStringLiteral("Level 1"));  // 1, 10 to 15
    FolderTreeView::FindCount count = tree_->CountMatches(filter);
    QCOMPARE(count.total, 7);
    QCOMPARE(count.current, 0);
    tree_->setCurrentIndex(LevelAt(10));
    count = tree_->CountMatches(filter);
    QCOMPARE(count.total, 7);
    QCOMPARE(count.current, 2);
    tree_->setCurrentIndex(LevelAt(3));  // not one of them
    QCOMPARE(tree_->CountMatches(filter).current, 0);
    // Collapsed: the levels under it not seen.
    tree_->collapse(LevelAt(11));
    QCOMPARE(tree_->CountMatches(filter).total, 3);
    QCOMPARE(tree_->CountMatches(NameFilter()).total, 0);
}

void TestFolderTreeView::setFindHighlight_thePartsMatched_otherRowsAsBefore()
{
    // M29.5-03: the rows whose names hold the words drawn otherwise (their
    // parts behind the text); the others as before; none again without
    // words.
    tree_->horizontalScrollBar()->setValue(0);
    tree_->verticalScrollBar()->setValue(0);
    const auto row = [this](const QModelIndex& index, const QImage& image) {
        const QRect rect = tree_->visualRect(index);
        const qreal ratio = image.devicePixelRatio();
        return image.copy(QRect(QPoint(0, int(rect.top() * ratio)),
                                QSize(image.width(), int(rect.height() * ratio))));
    };
    const QImage before = tree_->viewport()->grab().toImage();
    tree_->SetFindHighlight(NameFilter(QStringLiteral("Level 1")));
    QCOMPARE(tree_->GetFindHighlight().IsEmpty(), false);
    const QImage after = tree_->viewport()->grab().toImage();
    QVERIFY(row(LevelAt(1), after) != row(LevelAt(1), before));
    QCOMPARE(row(LevelAt(0), after), row(LevelAt(0), before));
    QCOMPARE(row(LevelAt(2), after), row(LevelAt(2), before));
    tree_->SetFindHighlight(NameFilter());
    QCOMPARE(tree_->viewport()->grab().toImage(), before);
}

void TestFolderTreeView::findRowsChanged_whileHighlighting_afterTheRowsChange()
{
    // M29.5-03: while a highlight is set, the rows seen changing (expanded,
    // collapsed, another current, a name) are told, after them; without
    // one, not.
    QSignalSpy changed(tree_.get(), &FolderTreeView::FindRowsChanged);
    tree_->collapse(LevelAt(12));
    QVERIFY(!changed.wait(200));
    tree_->SetFindHighlight(NameFilter(QStringLiteral("Level")));
    tree_->expand(LevelAt(12));
    tree_->collapse(LevelAt(13));
    tree_->setCurrentIndex(LevelAt(2));
    QCOMPARE(changed.count(), 0);  // not at once
    QVERIFY(changed.wait());
    changed.clear();
    model_->itemFromIndex(LevelAt(2))->setText(QStringLiteral("Level 2b"));
    QVERIFY(changed.wait());
    tree_->SetFindHighlight(NameFilter());
    changed.clear();
    tree_->collapse(LevelAt(3));
    QVERIFY(!changed.wait(200));
}

void TestFolderTreeView::press_deeperItemCutOffAtTheRight_scrolledToItsEndAtOnce()
{
    // M29.5-02 (docs/milestones/M29.5-tree-jump-redo.md): at the press, not
    // a moment after it as Qt's delayed auto scroll (after a double click's
    // time).
    QScrollBar* sideways = tree_->horizontalScrollBar();
    sideways->setValue(0);
    const int width = tree_->viewport()->width();
    const QModelIndex index = FirstCutOffAtTheRight();
    QVERIFY(index.isValid());
    const QPoint at = tree_->visualRect(index).topLeft() + QPoint(4, 4);
    QTest::mousePress(tree_->viewport(), Qt::LeftButton, Qt::NoModifier, at);
    QCOMPARE(tree_->currentIndex(), index);
    QCOMPARE(EndOf(index), width);
    QTest::mouseRelease(tree_->viewport(), Qt::LeftButton, Qt::NoModifier, at);
    QCOMPARE(EndOf(index), width);
}

void TestFolderTreeView::doubleClick_afterTheScrollAtThePress_opensTheItemPressed()
{
    // M29.5-02: scrolled at the first press, the second of a double-click is
    // taken where it was in the items: the item opens, rather than its
    // arrow, which the scroll (to the left, its start out of sight there)
    // brought under the mouse, being clicked.
    QScrollBar* sideways = tree_->horizontalScrollBar();
    sideways->setValue(sideways->maximum());
    QModelIndex level;
    for (QModelIndex index = model_->index(0, 0); index.isValid() && index != deepest_;
         index = model_->index(0, 0, index)) {
        const int left = tree_->visualRect(index).left();
        if (left > -tree_->sizeHintForIndex(index).width() + 10 && left < -5) {
            level = index;
            break;
        }
    }
    QVERIFY(level.isValid());
    QVERIFY(tree_->isExpanded(level));
    const QPoint at(5, tree_->visualRect(level).center().y());
    QVERIFY(at.y() > 0 && at.y() < tree_->viewport()->height());
    QSignalSpy opened(tree_.get(), &FolderTreeView::OpenRequested);
    QTest::mouseClick(tree_->viewport(), Qt::LeftButton, Qt::NoModifier, at);
    QCOMPARE(tree_->currentIndex(), level);
    QCOMPARE(tree_->visualRect(level).left(), tree_->indentation());  // its arrow at the left
    QTest::mouseDClick(tree_->viewport(), Qt::LeftButton, Qt::NoModifier, at);
    QTest::mouseRelease(tree_->viewport(), Qt::LeftButton, Qt::NoModifier, at);
    QCOMPARE(opened.count(), 1);
    QCOMPARE(opened.first().first().value<QModelIndex>(), level);
    QVERIFY(tree_->isExpanded(level));
}

void TestFolderTreeView::click_deeperItemCutOffAtTheRight_scrolledToItsEnd()
{
    // M29-17: the tree at its start, a deeper folder clicked whose name goes
    // on past the right: scrolled so that it is seen, as back up (to the
    // left) it was, a moment after the click (Qt's delayed auto scroll,
    // after a double click's time); ↓ to the next one too. Back up with ↑,
    // its end seen already: the tree stays.
    QScrollBar* sideways = tree_->horizontalScrollBar();
    sideways->setValue(0);
    const int width = tree_->viewport()->width();
    const QModelIndex index = FirstCutOffAtTheRight();
    QVERIFY(index.isValid());
    QTest::mouseClick(tree_->viewport(), Qt::LeftButton, Qt::NoModifier,
                      tree_->visualRect(index).topLeft() + QPoint(4, 4));
    QCOMPARE(tree_->currentIndex(), index);
    QTRY_COMPARE(EndOf(index), width);
    QTest::keyClick(tree_.get(), Qt::Key_Down);
    const QModelIndex next = model_->index(0, 0, index);
    QCOMPARE(tree_->currentIndex(), next);
    QCOMPARE(EndOf(next), width);
    const int value = sideways->value();
    QTest::keyClick(tree_.get(), Qt::Key_Up);
    QCOMPARE(tree_->currentIndex(), index);
    QCOMPARE(sideways->value(), value);
}

void TestFolderTreeView::reveal_deepLocation_itsItemsUnderItSeenToo()
{
    // M29-17 (設計重點 4): gone to, the location expanded, its items under it
    // one level deeper: their names seen too, as far as they need, its arrow
    // not out of sight at the left.
    using Entry = FakeBackend::Entry;
    FakeBackend backend;
    QString folder = QStringLiteral("D:/");
    QString name = QStringLiteral("L0");
    backend.AddFolder(folder, {Entry{name, NodeKind::Folder}});
    for (int level = 1; level < 12; ++level) {
        folder += (level == 1 ? QString() : QStringLiteral("/")) + name;
        name = QStringLiteral("L%1").arg(level);
        backend.AddFolder(folder, {Entry{name, NodeKind::Folder}});
    }
    folder += QStringLiteral("/") + name;
    backend.AddFolder(folder, {Entry{QStringLiteral("V1"), NodeKind::Folder},
                               Entry{QStringLiteral("V2"), NodeKind::Folder}});
    backend.AddFolder(folder + QStringLiteral("/V1"), {});
    backend.AddFolder(folder + QStringLiteral("/V2"), {});
    const VfsPath location{folder, QString()};
    Vfs vfs(backend);
    FolderTreeModel model(vfs, {{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}});
    FolderTreeView tree;
    tree.setModel(&model);
    tree.resize(150, 300);
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));

    tree.Reveal(location);
    QTRY_VERIFY(!tree.IsRevealing());
    const QModelIndex index = model.IndexOf(location);
    QCOMPARE(tree.currentIndex(), index);
    QTRY_COMPARE(model.rowCount(index), 2);
    const auto end_of = [&tree](const QModelIndex& item) {
        return tree.visualRect(item).left() + tree.sizeHintForIndex(item).width();
    };
    const QModelIndex first = model.index(0, 0, index);
    const QModelIndex second = model.index(1, 0, index);
    QTRY_COMPARE(std::max(end_of(first), end_of(second)), tree.viewport()->width());
    QVERIFY(tree.visualRect(index).left() - tree.indentation() >= 0);
}

void TestFolderTreeView::reveal_itemsListedAfter_seenTooUnlessTheTreeWasUsed()
{
    // The location's items listed after it was gone to (the thumbnails'
    // listing): seen then, as at once; not once the tree was used meanwhile
    // (a key, the wheel), which would make it jump.
    using Entry = FakeBackend::Entry;
    FakeBackend backend;
    QString folder = QStringLiteral("D:/");
    QString name = QStringLiteral("L0");
    backend.AddFolder(folder, {Entry{name, NodeKind::Folder}});
    for (int level = 1; level < 12; ++level) {
        folder += (level == 1 ? QString() : QStringLiteral("/")) + name;
        name = QStringLiteral("L%1").arg(level);
        backend.AddFolder(folder, {Entry{name, NodeKind::Folder}});
    }
    // The last level, beside the location: another one, its items' names
    // long.
    const QString parent = folder;
    backend.AddFolder(
        parent, {Entry{name, NodeKind::Folder}, Entry{QStringLiteral("M"), NodeKind::Folder}});
    folder += QStringLiteral("/") + name;
    backend.AddFolder(folder, {Entry{QStringLiteral("V1"), NodeKind::Folder},
                               Entry{QStringLiteral("V2"), NodeKind::Folder}});
    backend.AddFolder(folder + QStringLiteral("/V1"), {});
    backend.AddFolder(folder + QStringLiteral("/V2"), {});
    const QString other = parent + QStringLiteral("/M");
    backend.AddFolder(other, {Entry{QStringLiteral("A long name of a volume"), NodeKind::Folder}});
    backend.AddFolder(other + QStringLiteral("/A long name of a volume"), {});
    const VfsPath location{folder, QString()};
    Vfs vfs(backend);
    FolderTreeModel model(vfs, {{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}});
    FolderTreeView tree;
    tree.setModel(&model);
    tree.resize(150, 300);
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));
    const auto end_of = [&tree](const QModelIndex& item) {
        return tree.visualRect(item).left() + tree.sizeHintForIndex(item).width();
    };

    backend.Block(folder);
    auto unblock = qScopeGuard([&backend, folder] { backend.Unblock(folder); });
    tree.Reveal(location);
    QTRY_VERIFY(!tree.IsRevealing());
    const QModelIndex index = model.IndexOf(location);
    QCOMPARE(tree.currentIndex(), index);
    QVERIFY(!model.IsListed(index));
    backend.Unblock(folder);
    unblock.dismiss();
    QTRY_COMPARE(model.rowCount(index), 2);
    QTRY_COMPARE(std::max(end_of(model.index(0, 0, index)), end_of(model.index(1, 0, index))),
                 tree.viewport()->width());

    // The one beside, gone to from the left, the tree used before its items
    // come (the wheel): it stays, where they would be seen otherwise.
    backend.Block(other);
    auto unblock_other = qScopeGuard([&backend, other] { backend.Unblock(other); });
    const VfsPath beside{other, QString()};
    tree.horizontalScrollBar()->setValue(0);
    tree.Reveal(beside);
    QTRY_VERIFY(!tree.IsRevealing());
    QCoreApplication::processEvents();  // scrolled sideways there (queued)
    const QModelIndex other_index = model.IndexOf(beside);
    QCOMPARE(tree.currentIndex(), other_index);
    QVERIFY(tree.visualRect(other_index).left() - tree.indentation() > 0);  // can go on
    QWheelEvent wheel(QPointF(10, 10), tree.viewport()->mapToGlobal(QPointF(10, 10)), QPoint(),
                      QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(tree.viewport(), &wheel);
    const int value = tree.horizontalScrollBar()->value();
    backend.Unblock(other);
    unblock_other.dismiss();
    QTRY_COMPARE(model.rowCount(other_index), 1);
    QVERIFY(end_of(model.index(0, 0, other_index)) > tree.viewport()->width());
    QCoreApplication::processEvents();
    QCOMPARE(tree.horizontalScrollBar()->value(), value);
}

// docs/milestones/M29.5-tree-jump-redo.md, 設計重點 2: the folders seen, in
// order (Level 0 … Level 15, then Volume 0 … Volume 29), matched as the
// thumbnails' search: every word in the name ("volume 2": Volume 2,
// Volume 12, Volume 20 … Volume 29).
void TestFolderTreeView::find_forward_theNextMatchSeenWrappingAtTheEnd()
{
    const NameFilter filter(QStringLiteral("volume 2"));
    tree_->setCurrentIndex(shallow_);
    FolderTreeView::Found found = tree_->Find(filter, true, false);
    QCOMPARE(found.index, model_->index(2, 0, deepest_));
    QVERIFY(!found.wrapped);
    tree_->setCurrentIndex(found.index);
    found = tree_->Find(filter, true, false);
    QCOMPARE(found.index, model_->index(12, 0, deepest_));
    QVERIFY(!found.wrapped);
    // The last: past it, from the top again.
    tree_->setCurrentIndex(model_->index(29, 0, deepest_));
    found = tree_->Find(filter, true, false);
    QCOMPARE(found.index, model_->index(2, 0, deepest_));
    QVERIFY(found.wrapped);
    // Full width and case do not count.
    found = tree_->Find(NameFilter(QStringLiteral("ＶＯＬＵＭＥ　２９")), true, false);
    QCOMPARE(found.index, model_->index(29, 0, deepest_));  // the current one, last
    QVERIFY(!found.wrapped);
}

void TestFolderTreeView::find_backward_theOneBeforeWrappingAtTheStart()
{
    const NameFilter filter(QStringLiteral("volume 2"));
    tree_->setCurrentIndex(model_->index(20, 0, deepest_));
    FolderTreeView::Found found = tree_->Find(filter, false, false);
    QCOMPARE(found.index, model_->index(12, 0, deepest_));
    QVERIFY(!found.wrapped);
    tree_->setCurrentIndex(model_->index(2, 0, deepest_));
    found = tree_->Find(filter, false, false);
    QCOMPARE(found.index, model_->index(29, 0, deepest_));
    QVERIFY(found.wrapped);
    // Without a current item: from the bottom.
    tree_->setCurrentIndex(QModelIndex());
    found = tree_->Find(filter, false, false);
    QCOMPARE(found.index, model_->index(29, 0, deepest_));
    QVERIFY(!found.wrapped);
}

void TestFolderTreeView::find_fromCurrent_theCurrentOneIfItMatches()
{
    // As the text is typed: the one selected stays while it matches.
    tree_->setCurrentIndex(model_->index(21, 0, deepest_));
    FolderTreeView::Found found = tree_->Find(NameFilter(QStringLiteral("volume 2")), true, true);
    QCOMPARE(found.index, model_->index(21, 0, deepest_));
    // Not matching any more: on from it ("volume 0": Volume 0, 10 and 20),
    // from the top again.
    found = tree_->Find(NameFilter(QStringLiteral("volume 0")), true, true);
    QCOMPARE(found.index, model_->index(0, 0, deepest_));
    QVERIFY(found.wrapped);
}

void TestFolderTreeView::find_collapsedLevelsAndNoMatch_notFound()
{
    // Only the levels expanded (設計重點 2.4): collapsed, the volumes are
    // not looked in.
    tree_->setCurrentIndex(shallow_);
    QVERIFY(!tree_->Find(NameFilter(QStringLiteral("zzz")), true, false).index.isValid());
    tree_->collapse(deepest_);
    QVERIFY(!tree_->Find(NameFilter(QStringLiteral("volume")), true, false).index.isValid());
    QCOMPARE(tree_->Find(NameFilter(QStringLiteral("level 15")), true, false).index, deepest_);
}

void TestFolderTreeView::click_selectsTheItemOnly()
{
    // M28.5-04 (設計重點 7.4): a click selects the item, as ↑↓ do; it opens
    // nothing.
    QSignalSpy open(tree_.get(), &FolderTreeView::OpenRequested);
    const QModelIndex volume = model_->index(2, 0, deepest_);
    tree_->scrollTo(volume);
    QTest::mouseClick(tree_->viewport(), Qt::LeftButton, Qt::NoModifier,
                      tree_->visualRect(volume).center());
    QCOMPARE(tree_->currentIndex(), volume);
    QVERIFY(tree_->selectionModel()->isSelected(volume));
    QCOMPARE(open.count(), 0);
}

void TestFolderTreeView::doubleClick_leftButton_opensNeitherExpandedNorCollapsed()
{
    // M28.5-04 (設計重點 7.4): a double click opens the item, by the mouse
    // (the keys back to the view); a folder open stays open, a closed one
    // closed (QTreeView's would have toggled it: closed, then open again
    // once the tree follows the location).
    QSignalSpy open(tree_.get(), &FolderTreeView::OpenRequested);
    QVERIFY(tree_->isExpanded(deepest_));
    tree_->scrollTo(deepest_);
    DoubleClick(Qt::LeftButton, tree_->visualRect(deepest_).center());
    QCOMPARE(open.count(), 1);
    QCOMPARE(open.first().at(0).value<QModelIndex>(), deepest_);
    QCOMPARE(open.first().at(1).toBool(), true);
    QVERIFY(tree_->isExpanded(deepest_));

    tree_->collapse(deepest_);
    DoubleClick(Qt::LeftButton, tree_->visualRect(deepest_).center());
    QCOMPARE(open.count(), 2);
    QVERIFY(!tree_->isExpanded(deepest_));
}

void TestFolderTreeView::doubleClick_otherButtonOrTheArrow_opensNothing()
{
    // The right button's opens nothing (its menu has Open); on the arrow,
    // which expands and collapses, nothing either.
    QSignalSpy open(tree_.get(), &FolderTreeView::OpenRequested);
    tree_->scrollTo(deepest_);
    DoubleClick(Qt::RightButton, tree_->visualRect(deepest_).center());
    QCOMPARE(open.count(), 0);

    tree_->scrollTo(deepest_);
    const QRect rect = tree_->visualRect(deepest_);
    DoubleClick(Qt::LeftButton, QPoint(rect.left() - tree_->indentation() / 2, rect.center().y()));
    QCOMPARE(open.count(), 0);
}

void TestFolderTreeView::longName_countsAsWideAsTheMostCharactersAtMost()
{
    // M28.5-10 (docs/milestones/M28.5-left-bar.md, 設計重點 4.5): the column
    // as wide as its names, each counted as wide as kMostNameChars CJK
    // characters at most (the widths by the same fonts, whatever they are).
    const auto width_with = [](const QString& name) {
        QStandardItemModel model;
        model.appendRow(new QStandardItem(name));
        FolderTreeView tree;
        tree.setModel(&model);
        tree.resizeColumnToContents(0);
        return tree.columnWidth(0);
    };
    const int most = width_with(QString(FolderTreeView::kMostNameChars, QChar(0x4E00)));
    QVERIFY(width_with(QString(FolderTreeView::kMostNameChars / 3, QChar(0x4E00))) < most);
    QCOMPARE(width_with(QString(3 * FolderTreeView::kMostNameChars, QChar(0x4E00))), most);
}

void TestFolderTreeView::sizeHint_nameFontOrIconSizeChanged_measuredAgain()
{
    // docs/milestones/M29.5-tree-jump-redo.md, 設計重點 3: each name is
    // measured once and kept (the tree measures its rows at each layout);
    // another name, font or icon size, measured again.
    QStandardItemModel model;
    auto* item = new QStandardItem(ThemedIcon(QStringLiteral("folder")), QStringLiteral("vol1"));
    model.appendRow(item);
    auto* plain = new QStandardItem(QStringLiteral("vol1"));  // the same name, no icon
    model.appendRow(plain);
    FolderTreeView tree;
    tree.setModel(&model);
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));
    const QModelIndex index = model.indexFromItem(item);
    const int first = tree.sizeHintForIndex(index).width();
    QCOMPARE(tree.sizeHintForIndex(index).width(), first);
    QVERIFY(tree.sizeHintForIndex(model.indexFromItem(plain)).width() < first);

    item->setText(QStringLiteral("volume 1"));
    const int renamed = tree.sizeHintForIndex(index).width();
    QVERIFY(renamed > first);

    QFont font = tree.font();
    font.setPointSizeF(font.pointSizeF() * 2);
    tree.setFont(font);
    const int larger = tree.sizeHintForIndex(index).width();
    QVERIFY(larger > renamed);

    tree.setIconSize(QSize(48, 48));
    QVERIFY(tree.sizeHintForIndex(index).width() > larger);
}

void TestFolderTreeView::longName_shortenedInItsItem_wholeInItsTooltip()
{
    // M28.5-10: a name longer than its item has room for, shortened, is
    // whole in its tooltip, why it shows no items after it (the model's);
    // a name whole in sight has the model's tooltip only.
    const QString long_name =
        QString(2 * FolderTreeView::kMostNameChars, QChar(0x4E00)) + QStringLiteral("01");
    QStandardItemModel model;
    auto* longer = new QStandardItem(long_name);
    longer->setToolTip(QStringLiteral("Access denied"));
    model.appendRow(longer);
    auto* shorter = new QStandardItem(QStringLiteral("vol1"));
    shorter->setToolTip(QStringLiteral("Not found"));
    model.appendRow(shorter);
    FolderTreeView tree;
    tree.setModel(&model);
    tree.resize(600, 200);
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));
    const auto tooltip_at = [&tree](const QModelIndex& index) {
        const QPoint pos = tree.visualRect(index).center();
        QHelpEvent event(QEvent::ToolTip, pos, tree.viewport()->mapToGlobal(pos));
        QCoreApplication::sendEvent(tree.viewport(), &event);
        const QString text = QToolTip::isVisible() ? QToolTip::text() : QString();
        QToolTip::hideText();
        return text;
    };
    QCOMPARE(tooltip_at(model.index(0, 0)), long_name + QStringLiteral("\nAccess denied"));
    QCOMPARE(tooltip_at(model.index(1, 0)), QStringLiteral("Not found"));
}

void TestFolderTreeView::holdPaintWhileRevealing_drawnOnceThereOrAfterAWhile()
{
    // M28.5-11 (設計重點 5.7): held while a reveal goes on, its items not
    // drawn but the loading look in their place (M28.5-15; its background
    // only before then); drawn once it is at the location; a level that does
    // not list (a slow drive), drawn after kHoldPaintMs anyway. None going
    // on, nothing held.
    using Entry = FakeBackend::Entry;
    FakeBackend backend;
    backend.AddFolder(QStringLiteral("D:/"), {Entry{QStringLiteral("Comics"), NodeKind::Folder},
                                              Entry{QStringLiteral("Slow"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Comics"),
                      {Entry{QStringLiteral("series"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Comics/series"), {});
    backend.AddFolder(QStringLiteral("D:/Slow"), {Entry{QStringLiteral("deep"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Slow/deep"), {});
    Vfs vfs(backend);
    FolderTreeModel model(vfs, {{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}});
    FolderTreeView tree;
    tree.setModel(&model);
    tree.resize(300, 300);
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));
    QVERIFY(ItemsDrawn(tree));  // the root
    tree.HoldPaintWhileRevealing();
    QVERIFY(!tree.IsPaintHeld());

    const VfsPath series{QStringLiteral("D:/Comics/series"), QString()};
    tree.Reveal(series);
    QVERIFY(tree.IsRevealing());
    tree.HoldPaintWhileRevealing();
    QVERIFY(tree.IsPaintHeld());
    QVERIFY(!ItemsDrawn(tree));
    QVERIFY(LoadingDrawn(tree));
    QTRY_VERIFY(!tree.IsPaintHeld());
    QCOMPARE(tree.currentIndex(), model.IndexOf(series));
    QVERIFY(ItemsDrawn(tree));
    QVERIFY(!LoadingDrawn(tree));  // a few rows, its middle empty

    backend.Block(QStringLiteral("D:/Slow"));
    const auto unblock = qScopeGuard([&backend] { backend.Unblock(QStringLiteral("D:/Slow")); });
    tree.Reveal(VfsPath{QStringLiteral("D:/Slow/deep"), QString()});
    QVERIFY(tree.IsRevealing());
    tree.HoldPaintWhileRevealing();
    QVERIFY(tree.IsPaintHeld());
    QTRY_VERIFY(!tree.IsPaintHeld());
    QVERIFY(tree.IsRevealing());
    QVERIFY(ItemsDrawn(tree));
}

void TestFolderTreeView::holdPaint_inputMeanwhile_showsTheTreeDoingNothingElse()
{
    // M28.5-14 (code review): held, nothing of it seen: a click, a key or a
    // drag over it shows the tree, and does nothing else (nothing selected,
    // opened or dropped onto out of sight).
    using Entry = FakeBackend::Entry;
    FakeBackend backend;
    backend.AddFolder(QStringLiteral("D:/"), {Entry{QStringLiteral("Comics"), NodeKind::Folder},
                                              Entry{QStringLiteral("Slow"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Comics"), {});
    backend.AddFolder(QStringLiteral("D:/Slow"), {Entry{QStringLiteral("deep"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Slow/deep"), {});
    Vfs vfs(backend);
    FolderTreeModel model(vfs, {{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}});
    FolderTreeView tree;
    tree.setModel(&model);
    tree.resize(300, 300);
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));
    backend.Block(QStringLiteral("D:/Slow"));
    const auto unblock = qScopeGuard([&backend] { backend.Unblock(QStringLiteral("D:/Slow")); });
    tree.Reveal(VfsPath{QStringLiteral("D:/Slow/deep"), QString()});
    QTRY_VERIFY(model.IndexOf(VfsPath{QStringLiteral("D:/Comics"), QString()}).isValid());
    const QModelIndex comics = model.IndexOf(VfsPath{QStringLiteral("D:/Comics"), QString()});
    tree.setCurrentIndex(QModelIndex());
    QSignalSpy open(&tree, &FolderTreeView::OpenRequested);

    tree.HoldPaintWhileRevealing();
    QVERIFY(tree.IsPaintHeld());
    QTest::mouseClick(tree.viewport(), Qt::LeftButton, {}, tree.visualRect(comics).center());
    QVERIFY(!tree.IsPaintHeld());
    QVERIFY(!tree.currentIndex().isValid());

    tree.HoldPaintWhileRevealing();
    QVERIFY(tree.IsPaintHeld());
    QTest::keyClick(&tree, Qt::Key_Down);
    QVERIFY(!tree.IsPaintHeld());
    QVERIFY(!tree.currentIndex().isValid());

    tree.HoldPaintWhileRevealing();
    const std::unique_ptr<QMimeData> payload(
        ThumbnailModel::MimeOf({VfsPath{QStringLiteral("C:/x.png"), QString()}}));
    const QPoint over = tree.viewport()->mapToGlobal(tree.visualRect(comics).center());
    QCOMPARE(tree.DragOver(*payload, over), DropAnswer::None);
    QVERIFY(!tree.IsPaintHeld());
    QCOMPARE(tree.DragOver(*payload, over), DropAnswer::Take);  // seen now
    tree.DragLeft();
    QCOMPARE(open.count(), 0);
    QVERIFY(tree.IsRevealing());
}

void TestFolderTreeView::holdPaintAtNextReveal_drawnBefore_notHeld()
{
    // M28.5-14 (code review): the next reveal held unless the tree is drawn
    // before it (the panel shown with no location open, the drives seen: a
    // location opened later is gone to in sight).
    using Entry = FakeBackend::Entry;
    FakeBackend backend;
    backend.AddFolder(QStringLiteral("D:/"), {Entry{QStringLiteral("Comics"), NodeKind::Folder},
                                              Entry{QStringLiteral("Other"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Comics"), {});
    backend.AddFolder(QStringLiteral("D:/Other"),
                      {Entry{QStringLiteral("deep"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Other/deep"), {});
    Vfs vfs(backend);
    FolderTreeModel model(vfs, {{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}});
    FolderTreeView tree;
    tree.setModel(&model);
    tree.resize(300, 300);
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));
    const VfsPath comics{QStringLiteral("D:/Comics"), QString()};

    tree.HoldPaintAtNextReveal();
    tree.Reveal(comics);
    QVERIFY(tree.IsRevealing());
    QVERIFY(tree.IsPaintHeld());
    QTRY_VERIFY(!tree.IsPaintHeld());
    QCOMPARE(tree.currentIndex(), model.IndexOf(comics));

    tree.HoldPaintAtNextReveal();
    tree.viewport()->repaint();
    const VfsPath deep{QStringLiteral("D:/Other/deep"), QString()};
    tree.Reveal(deep);
    QVERIFY(tree.IsRevealing());  // D:/Other to be listed
    QVERIFY(!tree.IsPaintHeld());
    QTRY_COMPARE(tree.currentIndex(), model.IndexOf(deep));
}

void TestFolderTreeView::holdPaint_atTheLocationNotYetSideways_aPaintDrawsNothingYet()
{
    // M28.5-14 (code review): at the location, the tree drawn once it is
    // scrolled sideways (queued after it): a paint asked for before then
    // draws nothing yet, not the tree where it was sideways.
    using Entry = FakeBackend::Entry;
    FakeBackend backend;
    backend.AddFolder(QStringLiteral("D:/"), {Entry{QStringLiteral("Slow"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Slow"), {Entry{QStringLiteral("deep"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Slow/deep"), {});
    Vfs vfs(backend);
    FolderTreeModel model(vfs, {{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}});
    FolderTreeView tree;
    tree.setModel(&model);
    tree.resize(300, 300);
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));
    backend.Block(QStringLiteral("D:/Slow"));
    const auto unblock = qScopeGuard([&backend] { backend.Unblock(QStringLiteral("D:/Slow")); });
    tree.Reveal(VfsPath{QStringLiteral("D:/Slow/deep"), QString()});
    QTRY_VERIFY(model.IndexOf(VfsPath{QStringLiteral("D:/Slow"), QString()}).isValid());
    tree.HoldPaintWhileRevealing();
    QVERIFY(tree.IsPaintHeld());
    tree.Reveal(VfsPath{QStringLiteral("D:/"), QString()});  // there at once
    QVERIFY(!tree.IsRevealing());
    QVERIFY(tree.IsPaintHeld());
    tree.viewport()->repaint();
    QVERIFY(tree.IsPaintHeld());
    QTRY_VERIFY(!tree.IsPaintHeld());
}

void TestFolderTreeView::holdPaint_keyTheTreeDoesNotTake_goesOnToTheWindow()
{
    // M28.5-14 (code review): held, nothing seen, a key the tree does not
    // take (Esc: the window's, out of full screen) is not taken by it either;
    // the tree is shown.
    using Entry = FakeBackend::Entry;
    FakeBackend backend;
    backend.AddFolder(QStringLiteral("D:/"), {Entry{QStringLiteral("Slow"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Slow"), {Entry{QStringLiteral("deep"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Slow/deep"), {});
    Vfs vfs(backend);
    FolderTreeModel model(vfs, {{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}});
    FolderTreeView tree;
    tree.setModel(&model);
    tree.resize(300, 300);
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));
    backend.Block(QStringLiteral("D:/Slow"));
    const auto unblock = qScopeGuard([&backend] { backend.Unblock(QStringLiteral("D:/Slow")); });
    tree.Reveal(VfsPath{QStringLiteral("D:/Slow/deep"), QString()});
    QVERIFY(tree.IsRevealing());
    tree.HoldPaintWhileRevealing();
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(&tree, &escape);
    QVERIFY(!escape.isAccepted());
    QVERIFY(!tree.IsPaintHeld());
}

void TestFolderTreeView::holdPaint_modifiedKeyOrMenuKey_doNothingElse()
{
    // M28.5-14 (code review): held, nothing seen, any key but Esc only shows
    // the tree: with Ctrl too (moving, selecting), * + - (expanding,
    // collapsing), the keyboard's menu key; so does a name typed with an
    // input method (注音). A menu following such a key or click (the
    // system's, after it: on Windows at the release, the tree maybe drawn
    // meanwhile) is not shown; one after a key or click on the tree drawn is.
    using Entry = FakeBackend::Entry;
    FakeBackend backend;
    backend.AddFolder(QStringLiteral("D:/"), {Entry{QStringLiteral("Comics"), NodeKind::Folder},
                                              Entry{QStringLiteral("Slow"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Comics"), {});
    backend.AddFolder(QStringLiteral("D:/Slow"), {Entry{QStringLiteral("deep"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Slow/deep"), {});
    Vfs vfs(backend);
    FolderTreeModel model(vfs, {{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}});
    FolderTreeView tree;
    tree.setModel(&model);
    tree.resize(300, 300);
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));
    backend.Block(QStringLiteral("D:/Slow"));
    const auto unblock = qScopeGuard([&backend] { backend.Unblock(QStringLiteral("D:/Slow")); });
    tree.Reveal(VfsPath{QStringLiteral("D:/Slow/deep"), QString()});
    QTRY_VERIFY(model.IndexOf(VfsPath{QStringLiteral("D:/Comics"), QString()}).isValid());
    const QModelIndex root = model.IndexOf(VfsPath{QStringLiteral("D:/"), QString()});
    QVERIFY(tree.isExpanded(root));
    QSignalSpy menu(&tree, &QWidget::customContextMenuRequested);

    tree.setCurrentIndex(QModelIndex());
    tree.HoldPaintWhileRevealing();
    QTest::keyClick(&tree, Qt::Key_Down, Qt::ControlModifier);
    QVERIFY(!tree.IsPaintHeld());
    QVERIFY(!tree.currentIndex().isValid());

    tree.setCurrentIndex(root);
    tree.HoldPaintWhileRevealing();
    QTest::keyClick(&tree, Qt::Key_Minus, Qt::ControlModifier);
    QVERIFY(tree.isExpanded(root));
    tree.HoldPaintWhileRevealing();
    QTest::keyClick(&tree, Qt::Key_Space, Qt::ControlModifier);
    QVERIFY(!tree.IsPaintHeld());
    QCOMPARE(tree.currentIndex(), root);

    tree.setCurrentIndex(QModelIndex());
    tree.HoldPaintWhileRevealing();
    QInputMethodEvent typed;
    typed.setCommitString(QStringLiteral("C"));
    QCoreApplication::sendEvent(&tree, &typed);
    QVERIFY(!tree.IsPaintHeld());
    QVERIFY(!tree.currentIndex().isValid());

    // The menu key, the system's menu after it, the tree not drawn yet.
    tree.HoldPaintWhileRevealing();
    QKeyEvent menu_key(QEvent::KeyPress, Qt::Key_Menu, Qt::NoModifier);
    QCoreApplication::sendEvent(&tree, &menu_key);
    QVERIFY(menu_key.isAccepted());
    QVERIFY(!tree.IsPaintHeld());
    tree.viewport()->repaint();
    QContextMenuEvent by_keyboard(QContextMenuEvent::Keyboard, QPoint(10, 10),
                                  tree.mapToGlobal(QPoint(10, 10)));
    QCoreApplication::sendEvent(&tree, &by_keyboard);
    QCOMPARE(menu.count(), 0);
    // A right click, its menu after it.
    tree.HoldPaintWhileRevealing();
    QTest::mousePress(tree.viewport(), Qt::RightButton, {}, QPoint(10, 10));
    QVERIFY(!tree.IsPaintHeld());
    tree.viewport()->repaint();
    QTest::mouseRelease(tree.viewport(), Qt::RightButton, {}, QPoint(10, 10));
    QContextMenuEvent by_mouse(QContextMenuEvent::Mouse, QPoint(10, 10),
                               tree.viewport()->mapToGlobal(QPoint(10, 10)));
    QCoreApplication::sendEvent(tree.viewport(), &by_mouse);
    QCOMPARE(menu.count(), 0);
    // A key or a click on the tree drawn: its menu is shown.
    QKeyEvent seen_key(QEvent::KeyPress, Qt::Key_Menu, Qt::NoModifier);
    QCoreApplication::sendEvent(&tree, &seen_key);
    QCoreApplication::sendEvent(&tree, &by_keyboard);
    QCOMPARE(menu.count(), 1);
    QTest::mousePress(tree.viewport(), Qt::RightButton, {}, QPoint(10, 10));
    QTest::mouseRelease(tree.viewport(), Qt::RightButton, {}, QPoint(10, 10));
    QCoreApplication::sendEvent(tree.viewport(), &by_mouse);
    QCOMPARE(menu.count(), 2);
}

void TestFolderTreeView::holdPaint_pressDraggedOrAltKey_selectNothingWindowKeysGoOn()
{
    // M28.5-14 (code review): held, nothing seen, a press shows the tree and
    // nothing else, the mouse moved with it held and let go too (no item
    // selected as by a drag); a key with Alt the tree does not take (Alt+F4,
    // the system's) goes on as ever.
    using Entry = FakeBackend::Entry;
    FakeBackend backend;
    backend.AddFolder(QStringLiteral("D:/"), {Entry{QStringLiteral("Comics"), NodeKind::Folder},
                                              Entry{QStringLiteral("Slow"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Comics"), {});
    backend.AddFolder(QStringLiteral("D:/Slow"), {Entry{QStringLiteral("deep"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Slow/deep"), {});
    Vfs vfs(backend);
    FolderTreeModel model(vfs, {{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}});
    FolderTreeView tree;
    tree.setModel(&model);
    tree.resize(300, 300);
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));
    backend.Block(QStringLiteral("D:/Slow"));
    const auto unblock = qScopeGuard([&backend] { backend.Unblock(QStringLiteral("D:/Slow")); });
    tree.Reveal(VfsPath{QStringLiteral("D:/Slow/deep"), QString()});
    QTRY_VERIFY(model.IndexOf(VfsPath{QStringLiteral("D:/Comics"), QString()}).isValid());
    const QModelIndex comics = model.IndexOf(VfsPath{QStringLiteral("D:/Comics"), QString()});
    tree.setCurrentIndex(QModelIndex());
    tree.clearSelection();
    QSignalSpy clicked(&tree, &QAbstractItemView::clicked);

    tree.HoldPaintWhileRevealing();
    const QPoint at = tree.visualRect(comics).center();
    QTest::mousePress(tree.viewport(), Qt::LeftButton, {}, at + QPoint(0, -20));
    QVERIFY(!tree.IsPaintHeld());
    QMouseEvent moved(QEvent::MouseMove, at, tree.viewport()->mapToGlobal(at), Qt::NoButton,
                      Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(tree.viewport(), &moved);
    QTest::mouseRelease(tree.viewport(), Qt::LeftButton, {}, at);
    QVERIFY(!tree.currentIndex().isValid());
    QVERIFY(!tree.selectionModel()->hasSelection());
    QCOMPARE(clicked.count(), 0);

    tree.HoldPaintWhileRevealing();
    QKeyEvent close(QEvent::KeyPress, Qt::Key_F4, Qt::AltModifier);
    QCoreApplication::sendEvent(&tree, &close);
    QVERIFY(!close.isAccepted());
    QVERIFY(!tree.IsPaintHeld());
}

void TestFolderTreeView::holdPaint_loadingAtOnceTheLeastTime_thenTheTreeAndItsScrollBars()
{
    // M28.5-15 (設計重點 5.7): held, the loading look at once, no scroll bars
    // (not for the items listed meanwhile either); then the tree and its
    // scroll bars together. At the location sooner than kLeastLoadingMs
    // after the look showed, still held until then.
    using Entry = FakeBackend::Entry;
    FakeBackend backend;
    QList<Entry> folders{Entry{QStringLiteral("Comics"), NodeKind::Folder},
                         Entry{QStringLiteral("Quick"), NodeKind::Folder}};
    for (int i = 0; i < 60; ++i) {
        folders << Entry{QStringLiteral("Other %1").arg(i, 2, 10, QLatin1Char('0')),
                         NodeKind::Folder};
    }
    backend.AddFolder(QStringLiteral("D:/"), folders);
    backend.AddFolder(QStringLiteral("D:/Comics"),
                      {Entry{QStringLiteral("series"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Comics/series"), {});
    backend.AddFolder(QStringLiteral("D:/Quick"),
                      {Entry{QStringLiteral("deep"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Quick/deep"), {});
    Vfs vfs(backend);
    FolderTreeModel model(vfs, {{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}});
    FolderTreeView tree;
    tree.setModel(&model);
    tree.resize(300, 300);
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));
    // The scroll bars drawn over the tree (M29.5, 設計重點 6; Qt's off).
    const auto bar = [&tree](const char* name) {
        return tree.findChild<OverlayScrollBar*>(QLatin1String(name));
    };
    QVERIFY(!bar("overlayVerticalScrollBar")->isVisible());  // the drive only
    backend.Block(QStringLiteral("D:/Comics"));
    const auto unblock = qScopeGuard([&backend] { backend.Unblock(QStringLiteral("D:/Comics")); });
    const VfsPath series{QStringLiteral("D:/Comics/series"), QString()};
    tree.Reveal(series);
    QVERIFY(tree.IsRevealing());
    tree.HoldPaintWhileRevealing();
    QVERIFY(tree.IsPaintHeld());
    QVERIFY(LoadingDrawn(tree));
    QVERIFY(!ItemsDrawn(tree));
    // The drive listed, more folders than the tree shows: no scroll bars yet
    // (shown or hidden after their range changes, queued).
    QTRY_VERIFY(model.IndexOf(VfsPath{QStringLiteral("D:/Other 59"), QString()}).isValid());
    QTRY_VERIFY(tree.verticalScrollBar()->maximum() > 0);  // laid out
    QCoreApplication::sendPostedEvents();
    QVERIFY(tree.IsPaintHeld());
    QVERIFY(!bar("overlayVerticalScrollBar")->isVisible());
    QVERIFY(!bar("overlayHorizontalScrollBar")->isVisible());

    backend.Unblock(QStringLiteral("D:/Comics"));
    QTRY_VERIFY(!tree.IsPaintHeld());
    QCOMPARE(tree.currentIndex(), model.IndexOf(series));
    QVERIFY(bar("overlayVerticalScrollBar")->isVisible());
    QVERIFY(ItemsDrawn(tree));

    // A level listed at once: still held until the look has shown its least.
    QElapsedTimer shown;
    shown.start();
    const VfsPath deep{QStringLiteral("D:/Quick/deep"), QString()};
    tree.Reveal(deep);
    QVERIFY(tree.IsRevealing());  // D:/Quick to be listed
    tree.HoldPaintWhileRevealing();
    QTRY_VERIFY(!tree.IsPaintHeld());
    QVERIFY(shown.elapsed() >= FolderTreeView::kLeastLoadingMs);
    QCOMPARE(tree.currentIndex(), model.IndexOf(deep));
}

void TestFolderTreeView::holdPaint_leastTimeOfTheLoadingLook_threeTenthsOfASecond()
{
    // docs/milestones/M29.5-tree-jump-redo.md, M29.5-06 (the owner, to try):
    // the tree reaches the location sooner since M29.5's work item 5, so the
    // loading look shows 0.3 s at least rather than 0.4 s (M28.5-15).
    QCOMPARE(FolderTreeView::kLeastLoadingMs, 300);
}

void TestFolderTreeView::holdPaint_atTheLocationNotDrawnYet_inputShowsTheTreeOnly()
{
    // M28.5-15 (設計重點 5.7): at the location already, the loading look still
    // shown (kLeastLoadingMs; before, only until it was scrolled sideways): a
    // click or a key there shows the tree and does nothing else, as while it
    // goes down to it (nothing selected out of sight).
    using Entry = FakeBackend::Entry;
    FakeBackend backend;
    backend.AddFolder(QStringLiteral("D:/"), {Entry{QStringLiteral("Comics"), NodeKind::Folder},
                                              Entry{QStringLiteral("Slow"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Comics"), {});
    backend.AddFolder(QStringLiteral("D:/Slow"), {Entry{QStringLiteral("deep"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Slow/deep"), {});
    Vfs vfs(backend);
    FolderTreeModel model(vfs, {{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}});
    FolderTreeView tree;
    tree.setModel(&model);
    tree.resize(300, 300);
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));
    backend.Block(QStringLiteral("D:/Slow"));
    const auto unblock = qScopeGuard([&backend] { backend.Unblock(QStringLiteral("D:/Slow")); });
    const VfsPath deep{QStringLiteral("D:/Slow/deep"), QString()};
    const VfsPath drive{QStringLiteral("D:/"), QString()};
    tree.Reveal(deep);
    QTRY_VERIFY(model.IndexOf(VfsPath{QStringLiteral("D:/Comics"), QString()}).isValid());
    const QModelIndex comics = model.IndexOf(VfsPath{QStringLiteral("D:/Comics"), QString()});
    const QModelIndex root = model.IndexOf(drive);
    QSignalSpy clicked(&tree, &QAbstractItemView::clicked);

    tree.HoldPaintWhileRevealing();
    tree.Reveal(drive);  // there at once
    QVERIFY(!tree.IsRevealing());
    QVERIFY(tree.IsPaintHeld());
    QCOMPARE(tree.currentIndex(), root);
    QTest::mouseClick(tree.viewport(), Qt::LeftButton, {}, tree.visualRect(comics).center());
    QVERIFY(!tree.IsPaintHeld());
    QCOMPARE(tree.currentIndex(), root);
    QCOMPARE(clicked.count(), 0);

    tree.Reveal(deep);
    QVERIFY(tree.IsRevealing());
    tree.HoldPaintWhileRevealing();
    tree.Reveal(drive);
    QVERIFY(tree.IsPaintHeld());
    QTest::keyClick(&tree, Qt::Key_Down);
    QVERIFY(!tree.IsPaintHeld());
    QCOMPARE(tree.currentIndex(), root);
}

void TestFolderTreeView::holdPaint_atADeepLocation_drawnWithItsStartInSight()
{
    // M28.5-15 (code review): gone to while held, without the scroll bars,
    // then kept in sight once they show: sideways too, a deep location's
    // start seen (not the tree back at its left), whether the hold ends by
    // itself or by a click.
    using Entry = FakeBackend::Entry;
    FakeBackend backend;
    QString folder = QStringLiteral("D:/");
    QString name = QStringLiteral("L0");
    backend.AddFolder(
        folder, {Entry{name, NodeKind::Folder}, Entry{QStringLiteral("Slow"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Slow"), {Entry{QStringLiteral("deep"), NodeKind::Folder}});
    backend.AddFolder(QStringLiteral("D:/Slow/deep"), {});
    for (int level = 1; level < 12; ++level) {
        folder += (level == 1 ? QString() : QStringLiteral("/")) + name;
        name = QStringLiteral("L%1").arg(level);
        backend.AddFolder(folder, {Entry{name, NodeKind::Folder}});
    }
    folder += QStringLiteral("/") + name;
    backend.AddFolder(folder, {});
    const VfsPath deepest{folder, QString()};
    Vfs vfs(backend);
    FolderTreeModel model(vfs, {{VfsPath{QStringLiteral("D:/"), QString()}, QStringLiteral("D:")}});
    FolderTreeView tree;
    tree.setModel(&model);
    tree.resize(150, 120);  // the deepest out of sight from the top
    tree.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tree));
    const auto start_in_sight = [&tree] {
        const int left = tree.visualRect(tree.currentIndex()).left();
        return left >= 0 && left < tree.viewport()->width();
    };

    tree.Reveal(deepest);
    QVERIFY(tree.IsRevealing());
    tree.HoldPaintWhileRevealing();
    QTRY_VERIFY(!tree.IsPaintHeld());
    QCOMPARE(tree.currentIndex(), model.IndexOf(deepest));
    QVERIFY(tree.horizontalScrollBar()->value() > 0);
    QVERIFY(start_in_sight());

    // Back at the top left, held, gone to again at once (listed): a click
    // while the loading look still shows draws it there.
    backend.Block(QStringLiteral("D:/Slow"));
    const auto unblock = qScopeGuard([&backend] { backend.Unblock(QStringLiteral("D:/Slow")); });
    tree.verticalScrollBar()->setValue(0);
    tree.horizontalScrollBar()->setValue(0);
    tree.Reveal(VfsPath{QStringLiteral("D:/Slow/deep"), QString()});
    QVERIFY(tree.IsRevealing());
    tree.HoldPaintWhileRevealing();
    tree.Reveal(deepest);
    QVERIFY(tree.IsPaintHeld());
    QVERIFY(start_in_sight());
    QTest::mouseClick(tree.viewport(), Qt::LeftButton, {}, QPoint(5, 5));
    QVERIFY(!tree.IsPaintHeld());
    QCOMPARE(tree.currentIndex(), model.IndexOf(deepest));
    QVERIFY(start_in_sight());
}

void TestFolderTreeView::drag_pressedAndMovedFarEnough_requestedOnceNothingSelectedOnTheWay()
{
    // docs/milestones/M28.5-left-bar.md, M28.5-19: an item pressed with the
    // left button and moved far enough, its drag asked for once (its row's
    // image, the mouse where it is); moved less, nothing. The moves do not
    // select the items they go over (QTreeView's did); let go, another press
    // asks again.
    QSignalSpy asked(tree_.get(), &FolderTreeView::DragRequested);
    const QModelIndex volume = model_->index(2, 0, deepest_);
    const QModelIndex next = model_->index(3, 0, deepest_);
    tree_->scrollTo(volume);
    QWidget* viewport = tree_->viewport();
    const QPoint at = tree_->visualRect(volume).center();
    const int distance = QApplication::startDragDistance();
    QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, at);
    QCOMPARE(tree_->currentIndex(), volume);
    QTest::mouseMove(viewport, at + QPoint(distance - 1, 0));
    QCOMPARE(asked.count(), 0);
    const QPoint below = tree_->visualRect(next).center();
    QVERIFY((below - at).manhattanLength() >= distance);
    QTest::mouseMove(viewport, below);
    QCOMPARE(asked.count(), 1);
    QCOMPARE(asked.at(0).at(0).value<QModelIndex>(), volume);
    QVERIFY(!asked.at(0).at(1).value<QPixmap>().isNull());
    QCOMPARE(asked.at(0).at(2).toPoint(), viewport->mapToGlobal(below));
    QCOMPARE(tree_->currentIndex(), volume);  // not the one under the mouse
    QTest::mouseMove(viewport, below + QPoint(0, 20));
    QCOMPARE(asked.count(), 1);
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, below + QPoint(0, 20));
    QCOMPARE(tree_->currentIndex(), volume);
    QVERIFY(tree_->selectionModel()->isSelected(volume));

    QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, below);
    QTest::mouseMove(viewport, below + QPoint(distance + 2, 0));
    QCOMPARE(asked.count(), 2);
    QCOMPARE(asked.at(1).at(0).value<QModelIndex>(), next);
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, below + QPoint(distance + 2, 0));

    // Pressed at the bottom of its row, moved less than the distance into
    // the next one: that one not selected either.
    const QPoint edge(tree_->visualRect(volume).center().x(), tree_->visualRect(volume).bottom());
    QVERIFY(distance > 2);
    QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, edge);
    QCOMPARE(tree_->currentIndex(), volume);
    QCOMPARE(tree_->indexAt(edge + QPoint(0, 2)), next);
    QTest::mouseMove(viewport, edge + QPoint(0, 2));
    QCOMPARE(tree_->currentIndex(), volume);
    QCOMPARE(asked.count(), 2);
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, edge + QPoint(0, 2));
}

void TestFolderTreeView::drag_emptySpaceOtherButtonOrModifier_notRequested()
{
    // M28.5-19: an item pressed with the left button alone only.
    QSignalSpy asked(tree_.get(), &FolderTreeView::DragRequested);
    QWidget* viewport = tree_->viewport();
    const QModelIndex volume = model_->index(2, 0, deepest_);
    tree_->scrollTo(volume);
    const QPoint at = tree_->visualRect(volume).center();
    const QPoint far(QApplication::startDragDistance() + 2, 0);
    QTest::mousePress(viewport, Qt::LeftButton, Qt::ControlModifier, at);
    QTest::mouseMove(viewport, at + far);
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::ControlModifier, at + far);
    QTest::mousePress(viewport, Qt::MiddleButton, Qt::NoModifier, at);
    QTest::mouseMove(viewport, at + far);
    QTest::mouseRelease(viewport, Qt::MiddleButton, Qt::NoModifier, at + far);
    tree_->collapseAll();
    const QPoint empty(5, viewport->height() - 5);
    QVERIFY(!tree_->indexAt(empty).isValid());
    QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, empty);
    QTest::mouseMove(viewport, empty - far);
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, empty - far);
    QCOMPARE(asked.count(), 0);
}

void TestFolderTreeView::keyPress_copy_clipboardKept()
{
    // Ctrl+C reaching the tree (the copy action off): nothing done, not the
    // item's name put on the clipboard in place of the files cut or copied
    // (docs/milestones/M31-bug-fixes.md).
    QGuiApplication::clipboard()->setText(QStringLiteral("kept"));
    tree_->setCurrentIndex(shallow_);
    QTest::keyClick(tree_.get(), Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("kept"));
}

void TestFolderTreeView::doubleClick_nameLongerThanTheTree_opensTheItemPressed()
{
    // A narrow tree scrolled to the right; a folder above, its start out at
    // the left, double-clicked on the part of its name in sight: opened, not
    // dropped where the tree moved meanwhile (docs/milestones/
    // M31-bug-fixes.md).
    tree_->resize(90, 200);
    QCoreApplication::processEvents();
    tree_->horizontalScrollBar()->setValue(160);
    const QModelIndex level = LevelAt(4);
    QVERIFY(tree_->visualRect(level).left() < -20);
    const QPoint at(35, tree_->visualRect(level).center().y());
    QVERIFY(at.y() > 0 && at.y() < tree_->viewport()->height());
    QSignalSpy opened(tree_.get(), &FolderTreeView::OpenRequested);
    QTest::mouseClick(tree_->viewport(), Qt::LeftButton, Qt::NoModifier, at);
    QCOMPARE(tree_->currentIndex(), level);
    QTest::mouseDClick(tree_->viewport(), Qt::LeftButton, Qt::NoModifier, at);
    QTest::mouseRelease(tree_->viewport(), Qt::LeftButton, Qt::NoModifier, at);
    QCOMPARE(opened.count(), 1);
    QCOMPARE(opened.first().first().toModelIndex(), QModelIndex(level));
}

void TestFolderTreeView::click_rowCutOffBelowAndAtTheRight_scrolledIntoSight()
{
    // The last row in sight cut off below, its name past the right: clicked,
    // it is scrolled sideways at once, and into sight after the time of a
    // double click, as a row whose name fits (docs/milestones/
    // M31-bug-fixes.md).
    tree_->resize(220, 190);
    QCoreApplication::processEvents();
    tree_->horizontalScrollBar()->setValue(0);
    tree_->verticalScrollBar()->setValue(0);
    const QModelIndex row = LevelAt(9);
    const QRect rect = tree_->visualRect(row);
    QVERIFY(rect.top() < tree_->viewport()->height());
    QVERIFY(rect.bottom() >= tree_->viewport()->height());
    QTest::mouseClick(tree_->viewport(), Qt::LeftButton, Qt::NoModifier,
                      rect.topLeft() + QPoint(4, 4));
    QTRY_VERIFY(tree_->visualRect(row).bottom() < tree_->viewport()->height());
}

void TestFolderTreeView::findPartsShown_rowNotEnabledOrAcrossTheEllipsis_none()
{
    // As the find counts and finds them (docs/milestones/M31-bug-fixes.md):
    // not on a row that is not enabled ("Loading…"); not the "…" of a name
    // shortened in the middle, which a "." finds.
    auto* loading = new QStandardItem(QStringLiteral("Loading…"));
    loading->setEnabled(false);
    auto* name = new QStandardItem(QStringLiteral("a.b.c.d.e.f.g.h"));
    model_->invisibleRootItem()->appendRow(loading);
    model_->invisibleRootItem()->appendRow(name);
    tree_->SetFindHighlight(NameFilter(QStringLiteral("load")));
    QVERIFY(tree_->FindPartsShown(loading->index(), loading->text()).isEmpty());
    tree_->SetFindHighlight(NameFilter(QStringLiteral(".")));
    const QString shown = QStringLiteral("a.b.…g.h");
    // The dots in sight, those beside each other maybe as one part; not "…".
    QString marked(shown.size(), u' ');
    for (const auto& [start, length] : tree_->FindPartsShown(name->index(), shown)) {
        marked.replace(start, length, QString(length, u'^'));
    }
    QCOMPARE(marked, QStringLiteral(" ^ ^  ^ "));
    // A name in full: every dot.
    QString whole(name->text().size(), u' ');
    for (const auto& [start, length] : tree_->FindPartsShown(name->index(), name->text())) {
        whole.replace(start, length, QString(length, u'^'));
    }
    QCOMPARE(whole, QStringLiteral(" ^ ^ ^ ^ ^ ^ ^ "));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestFolderTreeView)
#include "test_FolderTreeView.moc"
