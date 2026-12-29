#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColor>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QGuiApplication>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSignalSpy>
#include <QStackedLayout>
#include <QTest>
#include <QToolButton>
#include <QWheelEvent>

#include <memory>
#include <optional>

#include "../image/TestImages.h"
#include "../vfs/FakeBackend.h"
#include "core/KeyboardShortcutManager.h"
#include "image/ImageDecoder.h"
#include "image/ImageLoader.h"
#include "image/ThumbnailService.h"
#include "ui/Appearance.h"
#include "ui/OverlayScrollBar.h"
#include "ui/SearchBar.h"
#include "ui/Theme.h"
#include "ui/ThumbnailDelegate.h"
#include "ui/ThumbnailModel.h"
#include "ui/ThumbnailPanel.h"
#include "ui/WelcomeView.h"
#include "utils/TaskScheduler.h"
#include "vfs/ContentNavigator.h"
#include "vfs/FolderImagesCheck.h"
#include "vfs/SubfolderSearch.h"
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
    void itemsReady_emptyFolderFromTheList_theKeysStayInThePanel();
    void message_clicked_takesTheKeys();
    void setFocus_messageShown_theKeysGoToIt();
    void itemsReady_listingFailed_showsReasonAndPath();
    void itemsReady_archiveCannotBeOpened_saysWhy_data();
    void itemsReady_archiveCannotBeOpened_saysWhy();
    void itemsReady_afterAnError_showsTheMessageAlone();
    void locationChanged_slowListing_emptyListUntilListed();
    void showWelcome_noLocation_showsTheWelcomeScreen();
    void doubleClick_onItem_emitsItemActivated();
    void returnKey_onItem_emitsItemActivated();
    void setCurrentIndex_otherItem_reportsSelectionChange();
    void click_withShiftAndCtrl_selectsSeveralItems();
    void getSelectionSummary_severalItems_countsThemAndAddsUpTheFiles();
    void getSelectionSummary_oneItem_isThatItem();
    void hasSelection_followsTheSelection();
    void selectItems_selectsThemWithTheFirstCurrent();
    void setCutPaths_marksThemFaint();
    void editSelectedName_file_hasTheNameWithoutTheExtensionSelected();
    void editSelectedName_folder_hasTheWholeNameSelected();
    void editSelectedName_tab_endsTheEditingAsEnter();
    void editSelectedName_enter_asksForTheRename();
    void editSelectedName_rowChangedWhileEditing_keepsTheTextTyped();
    void editSelectedName_escape_asksForNothing();
    void editSelectedName_hiddenWhileEditing_asksForTheRename();
    void editSelectedName_destroyedWhileEditing_asksForNothing();
    void editSelectedName_keys_stayInTheEditor();
    void editSelectedName_severalSelected_doesNothing();
    void selectAll_shortcut_selectsEveryItem();
    void selectAll_remapped_newKeySelectsAllAndCtrlADoesNot();
    void selectNext_remapped_movesWithTheNewKey();
    void returnKey_withSeveralSelected_activatesTheCurrentItem();
    void enterKeyOfKeypad_onItem_emitsItemActivated();
    void enterKeys_openingOnCtrlReturn_openOnlyWithCtrl();
    void computeLayout_withoutNames_isTheSquareAndPaddingOnly();
    void setShowFilenames_false_makesCellsSquare();
    void sizeShortcuts_ctrlPlusAndMinus_stepThroughTheSizes();
    void sizeShortcuts_ctrlAndKeypadPlus_largerAsCtrlEquals();
    void sizeShortcuts_ctrlPlusOfTheKeyboard_largerToo();
    void sizeShortcuts_globalZoomKeysChanged_changeTheSize();
    void ctrlWheel_steps_changeTheSizeAndStopAtTheEnds();
    void ctrlWheel_smallDeltas_addUpToOneStep();
    void wheel_withoutCtrl_keepsTheSize();
    void sizeShortcuts_currentItem_staysInView();
    void ctrlWheel_itemUnderTheMouse_staysUnderTheMouse();
    void contextMenu_onUnselectedItem_selectsItAndAsksForTheItemMenu();
    void contextMenu_onSelectedItem_keepsTheSelection();
    void contextMenu_onEmptySpace_clearsTheSelectionAndAsksForTheViewMenu();
    void contextMenu_onTheMessage_isTheEmptySpacesButNotTheWelcomes();
    void contextMenu_fromKeyboard_isForTheSelection();
    void setThumbnailSize_smaller_shrinksCells();
    void setFont_larger_makesCellsTaller();
    void fitCellsToWidth_widthLeft_isSharedAmongTheCells();
    void searchKind_imagesOrFolders_filtersTheFolderSearched();
    // The folders without images left out (docs/milestones/
    // M29-search-covers-sort.md, M29-01).
    void searchExclude_folderSearched_foldersShownOnceKnownToHoldImages();
    void searchExclude_noneYet_saysSearchingThenNothingFound();
    void searchExclude_searchBegunAgain_lookedIntoAgain();
    void searchExclude_subfolders_walkedKnownBelowTheLevelsLookedInto();
    void searchConditions_shownOrHidden_barTallerToldToSave();
    void searchConditions_narrowView_oneUnderAnotherInIt();
    // Browsing the results (docs/milestones/M29-search-covers-sort.md,
    // M29-02).
    void resultStops_foldersAndArchivesInTheOrderShown_foldedLeftOut();
    void keepSearchForBrowsing_folderSearch_shownAgainComingBack();
    void selectOnReturn_resultLeft_selectedComingBack();
    void browsedResults_walkFindsMore_theyFollow();
    // Code review (high) of M29-01, M29-02.
    void keepSearchForBrowsing_backAndForward_keptEachTime();
    void browsedResults_foldersLookedIntoLater_theyFollow();
    void browsedResults_folderSearchLookedIntoLater_theyFollow();
    // The search of the subfolders (docs/milestones/M29-search-covers-sort.md,
    // 設計重點 2).
    void subfolderSearch_typed_showsWhatWasFoundWithItsFolder();
    void subfolderSearch_kind_filtersTheResults();
    void subfolderSearch_noText_showsTheLocationsItems();
    void subfolderSearch_foldersAndArchives_walkedForThemOnlyAgainForAll();
    void subfolderSearch_allStoppedAtTheLimit_foldersAndArchivesWalkedFurther();
    void subfolderSearch_relistReachesTheLimit_foldersAndArchivesWalkedAgain();
    void subfolderSearch_noneFoundStoppedAtTheLimit_theMessageSaysSo();
    void subfolderSearch_toggleLitWithTheBarOpen_walksAndPutOutDropsIt();
    void subfolderSearch_barOpenedWithTheToggleOut_doesNotWalk();
    void subfolderSearch_closedOrLeft_stopsOnlyWhenClosed();
    void subfolderSearch_whileWalking_saysSearchingThenNothingFound();
    void subfolderSearch_sortedAgain_resultsFollowWithoutWalking();
    void subfolderSearch_manyResults_shownOnceTypingPauses();
    void subfolderSearch_moreFoundWhileScrolled_keepsTheItemAtTheTop();
    void subfolderSearch_levels_goAsFarDownAsSet();
    void subfolderSearch_back_shownAgainAsLeftWithoutWalking();
    void subfolderSearch_backAndForward_shownAgainEachTime();
    void subfolderSearch_backAfterAnotherSearch_walkedAgain();
    void subfolderSearch_closedThenLeft_notShownAgain();
    void subfolderSearch_sameFolderOpenedAgain_notShownAgain();
    void subfolderSearch_leftWhileWalking_walkGoesOn();
    void refreshSubfolderSearch_walksAgainKeepingTheView();
    void refreshSubfolderSearch_parked_walkedAgainComingBack();
    void setSearchLevels_changed_walksAgain();
    void subfolderSearch_renamed_followsTheNewNameSelected();
    void subfolderSearch_deleted_theOneInItsPlaceSelected();
    void subfolderSearch_renamedWhileLeft_selectedByTheNewNameComingBack();
    // The results in groups (docs/milestones/M29-search-covers-sort.md,
    // 設計重點 2.5).
    void grouped_aGroupForEachFolderInTheTreesOrder();
    void grouped_descending_theGroupsReversed();
    void grouped_headerClicked_foldsAndUnfolds();
    void grouped_folded_arrowKeysSelectAllAndRangesPassItBy();
    void grouped_folded_notWantedForThumbnails();
    void grouped_lastGroupFolded_itsHeaderCanBeScrolledTo();
    void grouped_headerMenu_expandOnlySelectAndOpen();
    void grouped_headerMenu_groupsOrderedAgainWhileOpen_actsOnItsFolder();
    void grouped_headerPressedAndMoved_selectionKept();
    void subfolderSearch_changedWhileANameIsEdited_editorKeptShownAfter();
    void subfolderSearch_changedBetweenTheClicksOfADoubleClick_opened();
    void subfolderSearch_releaseTakenBeforeTheList_shownAfter();
    void subfolderSearch_relistedSame_notShownAgain();
    void subfolderSearch_manyResultsShownAfterThePause_filterChangedTold();
    void searchAccepted_manyResultsWaitingToBeShown_shownTheFirstSelected();
    void keyPress_copyNotTakenByAnAction_clipboardKept();
    void dragOver_resultsOfTwoFoldersOntoTheFolderOfOne_takesThem();
    void subfolderSearch_topResultGone_theNextKeptWhereItWas();
    void grouped_allFolded_noCurrentItemToOpen();
    void subfolderSearch_allSelectedShownAgain_oneRange();
    void refreshThumbnails_subfolderResults_theirsForgottenToo();
    void openSearch_foldersLookedInto_keptAndLookedIntoAgain();
    void grouped_arrowDown_withinAGroupAndIntoANarrowerOne();
    void grouped_arrowUp_intoANarrowerGroupItsLastLine();
    void grouped_newSearch_unfoldedComingBackAsLeft();
    void grouped_itemsInTheView_notDraggedOrDroppedThere();
    void groupActions_onlyWhileGrouped();
    void subfolderSearch_leftNotGrouped_theNextFoldersCellsWithoutTheLine();
    void subfolderSearch_restoredAndLeftAgain_keptAsTheLatest();
    void refreshContainerThumbnails_resultsCovers_madeAgainInTheNewOrder();
    void fitCellsToWidth_resized_followsTheWidth();
    void fitCellsToWidth_narrowerThanACell_keepsTheCell();
    void fitCellsToWidth_overlayScrollBar_takesNoRoom();
    void overlayScrollBar_cellWiderThanTheList_scrollsAcross();
    void fitCellsToWidth_items_asWideAsBeforeInTheMiddle();
    void contextMenu_besideAnItem_isTheEmptySpaces();
    void grouped_items_inTheMiddleOfTheirCells();
    void setFilenameFontSize_larger_makesCellsTallerAtOnce();
    void computeLayout_size200_squareThumbnailAndTwoLines();
    void construct_default_listHasNoFrame();
    void mouseMove_overItem_drawsHoverBox();
    void boxFor_screenScale_isThePhysicalSize_data();
    void boxFor_screenScale_isThePhysicalSize();
    void wantedNodes_scrolled_areTheVisibleThenTheNextAndPreviousPages();
    void thumbnails_cacheSmallerThanTheScreen_keepsThoseInView();
    void currentItem_movedWhileSorting_keptOnceSorted();
    void thumbnails_firstScreen_areDrawnAndSignalled();
    void thumbnails_shownAfterBeingHidden_areMadeForTheItemsInView();
    void thumbnails_heldOff_areAskedForAgainUntilMade();
    void firstScreen_withoutThumbnails_isSignalledAtOnce();
    void failedThumbnail_isReportedOncePerVisit();
    void failedThumbnail_fileNotRead_madeAgainTheNextVisit();
    void failedThumbnail_archiveThatCannotBeOpened_isReported();
    void failedThumbnail_folderThatCannotBeListed_isReportedAndSaysWhy();
    void refreshThumbnails_forgetsThemAndTheyAreMadeAgain();
    void refreshThumbnails_someItems_onlyTheyAreMadeAgain();
    void setThumbnailSize_otherSize_makesThumbnailsOfThatSize();
    void locationChanged_dropsTheJobsOfThePreviousLocation();
    void firstScreen_scrolledAwayBeforeItIsMade_endsWithWhatIsLeft();
    void locationCleared_dropsTheJobsOfThePreviousLocation();
    // The search (docs/milestones/M16.6-thumbnail-search.md).
    void setFilterText_text_showsTheMatchingItemsInOrder();
    void setFilterText_fullWidthAndSeveralWords_matchAsTheNameFilterDoes();
    void setFilterText_empty_showsEveryItem();
    void setFilterText_noMatch_saysSoInPlaceOfTheList();
    void setFilterText_currentItemStillShown_staysCurrentAndSelected();
    void setFilterText_currentItemHidden_firstMatchCurrentAtTheTop();
    void selectAll_filtered_selectsTheShownItemsOnly();
    void itemsReady_sortedAgainWhileFiltered_filtersTheNewOrder();
    void itemsReady_listedAgainWhileFiltered_filtersTheNewItems();
    void itemsReady_selectionHiddenBySearch_clearsTheSearch();
    void locationChanged_filtered_clearsTheSearch();
    void selectItems_hiddenBySearch_clearsTheSearchAndSelectsThem();
    void selectItems_shownBySearch_keepsTheSearch();
    void searchAction_ctrlF_opensTheBarAtTheTopRight();
    void searchBar_typed_filtersTheItems();
    void searchBar_enter_firstItemFoundGetsTheKeys();
    void searchUsed_enterOrAnItemOpened_toldWithTheText();
    void searchUsed_typingPaused_keptTypedOnInItsPlace();
    void searchUsed_fieldLeftOrClosed_keptAtOnceOrNot();
    void searchUsed_enterThenTypedOn_notReplaced();
    void searchUsed_historySteppedSoonAfterTyping_notKept();
    void searchBar_enterWithNothingFound_keysStayInTheBar();
    void searchBar_escapeOrCloseButton_closesItAndShowsEveryItem();
    void searchBar_openedAgain_hasItsTextSelected();
    void searchBar_locationChanged_closesIt();
    void searchBar_itemToSelectHidden_closesIt();
    void searchBar_nothingFound_staysOverTheMessage();
    void searchBar_narrowView_fitsInIt();
    void setFilterText_fromOutside_showsTheBarWithTheText();
    void refreshThumbnails_whileSearching_forgetsTheHiddenItemsToo();
    void itemsReady_searchTypedWhileANewLocationIsListed_keepsTheSearch();
    void setFilterText_textLikeHtml_saidAsTyped();

    void drag_onASelectedItem_asksToDragTheSelection();
    void drag_onAnUnselectedItem_selectsItAloneAndAsksToDragIt();
    void drag_onTheEmptySpace_selectsWithABandAsBefore();
    void dragOver_aFolder_takesItAndShowsItAsTheTarget();
    void dragOver_notAFolderOfTheFileSystem_takesNothing();
    void dragOver_itemsInAnArchiveOrMovingOff_takesNothing();
    void drop_onAFolder_asksToMoveTheItemsThere();
    void dragOver_nearTheBottomEdge_scrollsDown();
    void drag_firstSelectedScrolledAway_theImageIsThePressedItems();
    void drag_ctrlPressTookTheItemOut_movingSelectsNothingElse();
    void dragOver_nothingToMoveNearTheEdge_doesNotScroll();
    void drag_endedElsewhere_theMouseIsTheListsAgain();
    void dragOver_theDraggedItemsThemselves_nothingThere();
    void dragOver_itemsFromElsewhere_notWhereTheyAreOrNotMovable();

private:
    // The row of the item called name; -1 when none.
    int RowOf(const QString& name) const
    {
        for (int row = 0; row < Model()->rowCount(); ++row) {
            if (Model()->index(row).data().toString() == name) {
                return row;
            }
        }
        return -1;
    }
    // The middle of row's cell, in the viewport and on the screen.
    QPoint CenterOf(int row) const { return List()->visualRect(Model()->index(row)).center(); }
    QPoint GlobalOf(int row) const { return List()->viewport()->mapToGlobal(CenterOf(row)); }
    // The thumbnails' drag data of paths (M18.3).
    static std::unique_ptr<QMimeData> ItemsData(const QList<VfsPath>& paths)
    {
        return std::unique_ptr<QMimeData>(ThumbnailModel::MimeOf(paths));
    }
    QStringList SelectedNames() const
    {
        QStringList names;
        for (const VfsNode& node : panel_->GetSelectedNodes()) {
            names << node.name;
        }
        return names;
    }
    // Gives the panel thumbnails (the earlier tests show system icons only).
    void UseThumbnails();
    const ThumbnailModel* Model() const
    {
        return static_cast<const ThumbnailModel*>(List()->model());
    }
    int StateOf(int row) const
    {
        return Model()->index(row).data(ThumbnailModel::ThumbnailStateRole).toInt();
    }
    QList<int> VisibleRows() const;
    // How many items the first row of the grid holds.
    int FirstRowCount() const
    {
        int count = 0;
        const int top = List()->visualRect(Model()->index(0)).top();
        while (count < Model()->rowCount() &&
               List()->visualRect(Model()->index(count)).top() == top) {
            ++count;
        }
        return count;
    }
    // Turns the mouse wheel over the view at pos (by default its middle).
    void Wheel(int delta, Qt::KeyboardModifiers modifiers = Qt::ControlModifier,
               std::optional<QPoint> pos = std::nullopt) const
    {
        QWidget* viewport = List()->viewport();
        const QPointF at = pos.value_or(viewport->rect().center());
        QWheelEvent event(at, viewport->mapToGlobal(at), QPoint(), QPoint(0, delta), Qt::NoButton,
                          modifiers, Qt::NoScrollPhase, false);
        QApplication::sendEvent(viewport, &event);
    }
    bool IsInView(const QModelIndex& index) const
    {
        return List()->viewport()->rect().intersects(List()->visualRect(index));
    }
    // The name being edited in a cell; nullptr when none is.
    QLineEdit* NameEditor() const
    {
        return List()->findChild<QLineEdit*>(QStringLiteral("nameEdit"));
    }
    static QStringList Names(const QList<VfsNode>& nodes)
    {
        QStringList names;
        for (const VfsNode& node : nodes) {
            names << node.name;
        }
        return names;
    }
    void NavigateAndWait(const QString& folder,
                         const std::optional<VfsPath>& select = std::nullopt);
    QListView* List() const
    {
        return panel_->findChild<QListView*>(QStringLiteral("thumbnailList"));
    }
    QLabel* Message() const { return panel_->findChild<QLabel*>(QStringLiteral("messageLabel")); }
    // The error shown in place of the list, as a page's (PageErrorView).
    QWidget* ErrorView() const { return panel_->findChild<QWidget*>(QStringLiteral("errorView")); }
    // The text of the error's label called name; empty when it is not shown.
    QString ErrorText(const char* name) const
    {
        const auto* label = panel_->findChild<QLabel*>(QLatin1String(name));
        return label != nullptr && label->isVisible() ? label->text() : QString();
    }
    // Whether the error's icon has a pixel of colour, its lines'.
    bool ErrorIconHas(const QColor& colour) const
    {
        const auto* icon = panel_->findChild<QLabel*>(QStringLiteral("errorIcon"));
        if (icon == nullptr || !icon->isVisible()) {
            return false;
        }
        const QImage image = icon->pixmap().toImage().convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (image.pixel(x, y) == colour.rgba()) {
                    return true;
                }
            }
        }
        return false;
    }
    bool IsShowingList() const { return List()->isVisible(); }
    SearchBar* Bar() const { return panel_->findChild<SearchBar*>(); }
    QLineEdit* SearchField() const { return panel_->GetSearchField(); }
    // The list's viewport in the panel.
    QRect ViewportArea() const
    {
        const QWidget* viewport = List()->viewport();
        return QRect(viewport->mapTo(panel_.get(), QPoint(0, 0)), viewport->size());
    }
    // The keys to the panel, as in the window running.
    void ActivatePanel()
    {
        panel_->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(panel_.get()));
        List()->setFocus();
    }

    const QString root_ = QStringLiteral("D:/");
    const QString work_ = QStringLiteral("D:/作品A");
    const QString many_ = QStringLiteral("D:/many");
    const QString empty_ = QStringLiteral("D:/empty");
    const QString pictures_ = QStringLiteral("D:/pictures");
    const QString slow_ = QStringLiteral("D:/slow");
    const QString slow_and_many_ = QStringLiteral("D:/slow and many");
    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ContentNavigator> navigator_;
    std::unique_ptr<ImageLoader> loader_;
    std::unique_ptr<TaskScheduler> scheduler_;
    std::unique_ptr<ThumbnailService> service_;
    std::unique_ptr<KeyboardShortcutManager> shortcuts_;
    std::unique_ptr<ThumbnailPanel> panel_;
    std::unique_ptr<SubfolderSearch> search_;
    std::unique_ptr<FolderImagesCheck> images_check_;

    // The search of the subfolders, as the window gives it (UseSubfolderSearch()),
    // over D:/c/series: two volumes, the first with a folder of extras.
    const QString series_ = QStringLiteral("D:/c/series");
    void AddSeries();
    void UseSubfolderSearch();
    // Folders A, B and C under D:/c/g, for groups of different widths
    // (columns: how many in a line).
    void AddGroupsOfWidths(int columns);
    // How many items the first group has in its first line.
    int ColumnsOfTheGroups() const;
    // How many items the groups have in a line: a group of many measured
    // (D:/c/w/Many), the search closed after.
    int MeasureColumns();
    // Opens the search bar with the subfolders toggle lit, types text and
    // waits until the walk ends.
    void SearchSubfolders(const QString& text);
    // The folders looked into for whether they hold images, as the window
    // gives them (docs/milestones/M29-search-covers-sort.md, M29-01).
    void UseFolderImagesCheck();
    // The search bar's conditions (M29-01).
    QComboBox* KindCombo() const
    {
        return panel_->findChild<QComboBox*>(QStringLiteral("searchKindCombo"));
    }
    QCheckBox* SearchCheck(const char* name) const
    {
        return panel_->findChild<QCheckBox*>(QLatin1String(name));
    }
    // FolderRole of the items shown.
    QStringList Folders() const
    {
        QStringList folders;
        for (int row = 0; row < Model()->rowCount(); ++row) {
            folders << Model()->index(row).data(ThumbnailModel::FolderRole).toString();
        }
        return folders;
    }
};

void TestThumbnailPanel::init()
{
    backend_ = std::make_unique<FakeBackend>();
    backend_->AddFolder(root_, {{QStringLiteral("作品A"), NodeKind::Folder},
                                {QStringLiteral("many"), NodeKind::Folder},
                                {QStringLiteral("empty"), NodeKind::Folder}});
    // A folder's size is not its content's: it is not added up.
    backend_->AddFolder(work_, {{QStringLiteral("第1卷"), NodeKind::Folder, 4096},
                                {QStringLiteral("第2卷.zip"), NodeKind::Archive, 5000},
                                {QStringLiteral("001.jpg"), NodeKind::Image, 1000},
                                {QStringLiteral("002.jpg"), NodeKind::Image, 200}});
    QList<FakeBackend::Entry> pages;
    for (int i = 1; i <= 300; ++i) {
        pages.append({QStringLiteral("%1.jpg").arg(i, 3, 10, QLatin1Char('0'))});
    }
    backend_->AddFolder(many_, pages);
    backend_->AddFolder(empty_, {});
    // Real images, and a broken one.
    QList<FakeBackend::Entry> pictures;
    for (int i = 1; i <= 6; ++i) {
        const QString name = QStringLiteral("%1.png").arg(i, 2, 10, QLatin1Char('0'));
        pictures.append({name});
        backend_->AddFile(pictures_ + u'/' + name, ReadTestImage(QStringLiteral("png/rgb.png")));
    }
    pictures.append({QStringLiteral("broken.jpg")});
    backend_->AddFile(pictures_ + QStringLiteral("/broken.jpg"),
                      ReadTestImage(QStringLiteral("broken/jpeg-corrupt.jpg")));
    backend_->AddFolder(pictures_, pictures);
    // Folders whose covers take long to find.
    QList<FakeBackend::Entry> slow;
    for (int i = 1; i <= 4; ++i) {
        const QString name = QStringLiteral("Vol %1").arg(i);
        slow.append({name, NodeKind::Folder});
        backend_->AddFolder(slow_ + u'/' + name, {});
        backend_->Block(slow_ + u'/' + name);
    }
    backend_->AddFolder(slow_, slow);
    // The same covers first, then many images (whose files are missing:
    // their thumbnails fail at once).
    QList<FakeBackend::Entry> slow_and_many;
    for (int i = 1; i <= 4; ++i) {
        const QString name = QStringLiteral("Vol %1").arg(i);
        slow_and_many.append({name, NodeKind::Folder});
        backend_->AddFolder(slow_and_many_ + u'/' + name, {});
        backend_->Block(slow_and_many_ + u'/' + name);
    }
    for (int i = 1; i <= 100; ++i) {
        slow_and_many.append({QStringLiteral("%1.jpg").arg(i, 3, 10, QLatin1Char('0'))});
    }
    backend_->AddFolder(slow_and_many_, slow_and_many);
    vfs_ = std::make_unique<Vfs>(*backend_);
    navigator_ = std::make_unique<ContentNavigator>(*vfs_);
    loader_ = std::make_unique<ImageLoader>(*vfs_);
    scheduler_ = std::make_unique<TaskScheduler>(2);
    service_ = std::make_unique<ThumbnailService>(*vfs_, *loader_, *scheduler_);
    shortcuts_ = std::make_unique<KeyboardShortcutManager>();
    panel_ = std::make_unique<ThumbnailPanel>(*navigator_, 200);
    panel_->SetShortcuts(*shortcuts_);  // as the main window does
    panel_->resize(640, 480);
    panel_->show();
    QVERIFY(QTest::qWaitForWindowExposed(panel_.get()));
}

void TestThumbnailPanel::cleanup()
{
    for (int i = 1; i <= 4; ++i) {
        backend_->Unblock(slow_ + QStringLiteral("/Vol %1").arg(i));
        backend_->Unblock(slow_and_many_ + QStringLiteral("/Vol %1").arg(i));
    }
    backend_->Unblock(series_ + QStringLiteral("/Vol 2"));
    panel_.reset();
    search_.reset();        // the window keeps it longer than the panel
    images_check_.reset();  // so too
    shortcuts_.reset();
    service_.reset();
    scheduler_.reset();  // waits for the tasks, which use the loader
    loader_.reset();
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

void TestThumbnailPanel::AddSeries()
{
    backend_->AddFolder(series_, {{QStringLiteral("Vol 1"), NodeKind::Folder},
                                  {QStringLiteral("Vol 2"), NodeKind::Folder},
                                  {QStringLiteral("extras.zip"), NodeKind::Archive},
                                  {QStringLiteral("cover.jpg")}});
    backend_->AddFolder(series_ + QStringLiteral("/Vol 1"),
                        {{QStringLiteral("extra"), NodeKind::Folder},
                         {QStringLiteral("extra 01.jpg")},
                         {QStringLiteral("001.jpg")}});
    backend_->AddFolder(series_ + QStringLiteral("/Vol 1/extra"),
                        {{QStringLiteral("extra 02.jpg")}});
    backend_->AddFolder(series_ + QStringLiteral("/Vol 2"),
                        {{QStringLiteral("extra 03.jpg")}, {QStringLiteral("001.jpg")}});
}

void TestThumbnailPanel::UseSubfolderSearch()
{
    search_ = std::make_unique<SubfolderSearch>(*vfs_);
    panel_->SetSubfolderSearch(search_.get());
    // The results as a list, the folder under each name; the tests of the
    // groups (docs/milestones/M29-search-covers-sort.md, 設計重點 2.5) group.
    panel_->SetSearchGrouping(SearchGrouping{false, false});
}

void TestThumbnailPanel::SearchSubfolders(const QString& text)
{
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    panel_->OpenSearch();
    QVERIFY(panel_->IsSearchingSubfolders());
    panel_->SetFilterText(text);
    QVERIFY(finished.wait());
}

void TestThumbnailPanel::UseFolderImagesCheck()
{
    images_check_ = std::make_unique<FolderImagesCheck>(*vfs_);
    images_check_->SetBatchInterval(0);
    panel_->SetFolderImagesCheck(images_check_.get());
}

void TestThumbnailPanel::UseThumbnails()
{
    panel_->SetThumbnailService(service_.get());
}

QList<int> TestThumbnailPanel::VisibleRows() const
{
    QList<int> rows;
    for (int row = 0; row < Model()->rowCount(); ++row) {
        if (List()->viewport()->rect().intersects(List()->visualRect(Model()->index(row)))) {
            rows << row;
        }
    }
    return rows;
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
    QVERIFY(panel_->GetCurrentNode() != nullptr);
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("第1卷"));
    QCOMPARE(Names(panel_->GetSelectedNodes()), QStringList{QStringLiteral("第1卷")});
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

void TestThumbnailPanel::itemsReady_emptyFolderFromTheList_theKeysStayInThePanel()
{
    // M18-01: the list hidden for the message, the keys stay in the panel
    // (the window's Backspace goes up), not on to the next widget, which
    // in the window is the location field.
    auto* next = new QLineEdit(panel_.get());  // as the location field
    next->show();
    NavigateAndWait(work_);
    ActivatePanel();
    QTRY_VERIFY(List()->hasFocus());
    NavigateAndWait(empty_);
    QVERIFY(!IsShowingList());
    QWidget* focus = QApplication::focusWidget();
    QVERIFY2(focus != next && focus != nullptr && panel_->isAncestorOf(focus),
             focus != nullptr ? focus->metaObject()->className() : "none");
}

void TestThumbnailPanel::message_clicked_takesTheKeys()
{
    // Clicking the message (an empty folder) takes the keys from where they
    // were (the location field), as clicking the list does.
    auto* elsewhere = new QLineEdit(panel_.get());  // as the location field
    elsewhere->show();
    NavigateAndWait(empty_);
    panel_->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(panel_.get()));
    elsewhere->setFocus();
    QTRY_COMPARE(QApplication::focusWidget(), static_cast<QWidget*>(elsewhere));
    QTest::mouseClick(Message(), Qt::LeftButton, {}, Message()->rect().center());
    QWidget* focus = QApplication::focusWidget();
    QVERIFY2(focus != elsewhere && focus != nullptr && panel_->isAncestorOf(focus),
             focus != nullptr ? focus->metaObject()->className() : "none");
}

void TestThumbnailPanel::setFocus_messageShown_theKeysGoToIt()
{
    // As the window gives its view the keys after a path typed (M18-01):
    // with the message in place of the list (empty, cannot be opened),
    // the message takes them; not the hidden list, which leaves them where
    // they were (the location field).
    auto* elsewhere = new QLineEdit(panel_.get());  // as the location field
    elsewhere->show();
    NavigateAndWait(empty_);
    panel_->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(panel_.get()));
    elsewhere->setFocus();
    QTRY_COMPARE(QApplication::focusWidget(), static_cast<QWidget*>(elsewhere));
    panel_->setFocus();
    QWidget* focus = QApplication::focusWidget();
    QVERIFY2(focus != elsewhere && focus != nullptr && panel_->isAncestorOf(focus),
             focus != nullptr ? focus->metaObject()->className() : "none");
    // The list back: it has them again.
    NavigateAndWait(work_);
    QTRY_VERIFY(List()->hasFocus());
    elsewhere->setFocus();
    panel_->setFocus();
    QVERIFY(List()->hasFocus());
}

void TestThumbnailPanel::itemsReady_emptyFolder_showsEmptyMessage()
{
    NavigateAndWait(empty_);
    QVERIFY(!IsShowingList());
    QCOMPARE(Message()->text(), QStringLiteral("This folder is empty"));
    QVERIFY(panel_->GetCurrentNode() == nullptr);
    QVERIFY(panel_->GetSelectedNodes().isEmpty());
}

void TestThumbnailPanel::itemsReady_listingFailed_showsReasonAndPath()
{
    // As a page that cannot be shown (docs/milestones/M17-rar-7z.md, M17-01):
    // the error icon and a title, then the reason, the name and the path on
    // lines of their own.
    backend_->SetError(work_, VfsError::Kind::AccessDenied);
    NavigateAndWait(work_);
    QVERIFY(!IsShowingList());
    QVERIFY(!Message()->isVisible());
    QVERIFY(ErrorView()->isVisible());
    QCOMPARE(ErrorText("errorTitle"), QStringLiteral("Cannot open this folder"));
    QCOMPARE(ErrorText("errorReason"), QStringLiteral("Access denied"));
    QCOMPARE(ErrorText("errorName"), QStringLiteral("作品A"));
    QCOMPARE(ErrorText("errorPath"), (VfsPath{work_, QString()}.ToDisplayString()));
    QCOMPARE(ErrorText("errorDetail"), QString());  // the system's message: the reason says it
    QVERIFY(ErrorIconHas(QColor(0xF8, 0x51, 0x49)));
    // The reason can be selected and copied.
    QVERIFY(panel_->findChild<QLabel*>(QStringLiteral("errorReason"))->textInteractionFlags() &
            Qt::TextSelectableByMouse);
}

void TestThumbnailPanel::itemsReady_archiveCannotBeOpened_saysWhy_data()
{
    QTest::addColumn<VfsError::Kind>("kind");
    QTest::addColumn<QString>("reason");
    QTest::addColumn<bool>("with_detail");  // the library's message on a line of its own
    // Not supported: its own icon, not the error icon (M17-02).
    QTest::addColumn<bool>("unsupported");
    // The fake gives "fake" as the detail: the library's message for
    // Corrupt; the format for Unsupported and Encrypted (not a known one
    // here), which the reason names already.
    QTest::newRow("corrupt") << VfsError::Kind::Corrupt << QStringLiteral("Corrupt archive") << true
                             << false;
    QTest::newRow("unsupported") << VfsError::Kind::Unsupported
                                 << QStringLiteral("Archive format not supported (fake)") << false
                                 << true;
    QTest::newRow("encrypted") << VfsError::Kind::Encrypted
                               << QStringLiteral("Encrypted archives are not supported") << false
                               << true;
}

void TestThumbnailPanel::itemsReady_archiveCannotBeOpened_saysWhy()
{
    QFETCH(VfsError::Kind, kind);
    QFETCH(QString, reason);
    QFETCH(bool, with_detail);
    QFETCH(bool, unsupported);
    const QString archive = work_ + QStringLiteral("/第02卷.cbz");
    backend_->SetError(archive, kind);
    NavigateAndWait(archive);
    QCOMPARE(ErrorText("errorTitle"), QStringLiteral("Cannot open this archive"));
    QCOMPARE(ErrorText("errorReason"), reason);
    QCOMPARE(ErrorText("errorName"), QStringLiteral("第02卷.cbz"));
    QCOMPARE(ErrorText("errorPath"), (VfsPath{archive, QString()}.ToDisplayString()));
    QCOMPARE(ErrorText("errorDetail"), with_detail ? QStringLiteral("fake") : QString());
    QCOMPARE(ErrorIconHas(QColor(0xBF, 0x88, 0x03)), unsupported);
    QCOMPARE(ErrorIconHas(QColor(0xF8, 0x51, 0x49)), !unsupported);
}

void TestThumbnailPanel::itemsReady_afterAnError_showsTheMessageAlone()
{
    backend_->SetError(work_, VfsError::Kind::AccessDenied);
    NavigateAndWait(work_);
    QVERIFY(ErrorView()->isVisible());
    NavigateAndWait(empty_);
    QCOMPARE(Message()->text(), QStringLiteral("This folder is empty"));
    QVERIFY(Message()->isVisible());
    QVERIFY(!ErrorView()->isVisible());
}

void TestThumbnailPanel::locationChanged_slowListing_emptyListUntilListed()
{
    // The window's loading indicator shows the wait (docs/milestones/
    // M16.5-loading-and-reading-animation.md; "Loading…" here before): the
    // list stays, empty, while the navigator is busy.
    backend_->Block(work_);
    navigator_->Navigate(VfsPath{work_, QString()});
    QVERIFY(navigator_->IsBusy());
    QVERIFY(IsShowingList());
    QCOMPARE(List()->model()->rowCount(), 0);

    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    backend_->Unblock(work_);
    QVERIFY(ready.wait());
    QVERIFY(IsShowingList());
}

void TestThumbnailPanel::showWelcome_noLocation_showsTheWelcomeScreen()
{
    // docs/milestones/M30-startup-history.md, 設計重點 2: in place of the
    // one line before; gone as a location is listed.
    panel_->ShowWelcome();
    QVERIFY(!IsShowingList());
    QVERIFY(panel_->IsShowingWelcome());
    QVERIFY(panel_->GetWelcomeView()->isVisible());
    QVERIFY(!Message()->isVisible());

    NavigateAndWait(work_);
    QVERIFY(IsShowingList());
    QVERIFY(!panel_->IsShowingWelcome());
    QVERIFY(!panel_->GetWelcomeView()->isVisible());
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
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::SelectionChanged);
    List()->setCurrentIndex(List()->model()->index(2, 0));
    QVERIFY(changed.count() >= 1);
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("001.jpg"));
}

void TestThumbnailPanel::click_withShiftAndCtrl_selectsSeveralItems()
{
    NavigateAndWait(work_);  // 第1卷, 第2卷.zip, 001.jpg, 002.jpg
    const auto center = [this](int row) {
        return List()->visualRect(Model()->index(row)).center();
    };
    QTest::mouseClick(List()->viewport(), Qt::LeftButton, {}, center(1));
    QTest::mouseClick(List()->viewport(), Qt::LeftButton, Qt::ShiftModifier, center(3));
    QCOMPARE(Names(panel_->GetSelectedNodes()),
             (QStringList{QStringLiteral("第2卷.zip"), QStringLiteral("001.jpg"),
                          QStringLiteral("002.jpg")}));
    // Ctrl takes one out again; it becomes the current item all the same.
    QTest::mouseClick(List()->viewport(), Qt::LeftButton, Qt::ControlModifier, center(2));
    QCOMPARE(Names(panel_->GetSelectedNodes()),
             (QStringList{QStringLiteral("第2卷.zip"), QStringLiteral("002.jpg")}));
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("001.jpg"));
}

void TestThumbnailPanel::getSelectionSummary_severalItems_countsThemAndAddsUpTheFiles()
{
    NavigateAndWait(work_);  // 第1卷, 第2卷.zip, 001.jpg, 002.jpg
    panel_->SelectAll();
    ThumbnailPanel::SelectionSummary summary = panel_->GetSelectionSummary();
    QCOMPARE(summary.count, 4);
    QCOMPARE(summary.file_bytes, 6200);
    QVERIFY(summary.has_files);
    QVERIFY(summary.single == nullptr);
    // Only the folder: no files.
    List()->selectionModel()->select(Model()->index(0), QItemSelectionModel::ClearAndSelect);
    summary = panel_->GetSelectionSummary();
    QCOMPARE(summary.count, 1);
    QCOMPARE(summary.file_bytes, 0);
    QVERIFY(!summary.has_files);
}

void TestThumbnailPanel::getSelectionSummary_oneItem_isThatItem()
{
    NavigateAndWait(work_);
    List()->selectionModel()->select(Model()->index(2), QItemSelectionModel::ClearAndSelect);
    const ThumbnailPanel::SelectionSummary summary = panel_->GetSelectionSummary();
    QCOMPARE(summary.count, 1);
    QVERIFY(summary.single != nullptr);
    QCOMPARE(summary.single->name, QStringLiteral("001.jpg"));
    QCOMPARE(summary.file_bytes, 1000);
}

void TestThumbnailPanel::hasSelection_followsTheSelection()
{
    NavigateAndWait(work_);
    QVERIFY(panel_->HasSelection());  // the first item, after listing
    List()->selectionModel()->clearSelection();
    QVERIFY(!panel_->HasSelection());
    QCOMPARE(panel_->GetSelectionSummary().count, 0);
}

void TestThumbnailPanel::selectItems_selectsThemWithTheFirstCurrent()
{
    // What was just pasted (docs/milestones/M6.5-file-management.md).
    NavigateAndWait(work_);  // 第1卷, 第2卷.zip, 001.jpg, 002.jpg
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::SelectionChanged);
    panel_->SelectItems({work_ + QStringLiteral("/002.jpg"), work_ + QStringLiteral("/第1卷"),
                         work_ + QStringLiteral("/gone.jpg")});
    QStringList names;
    for (const VfsNode& node : panel_->GetSelectedNodes()) {
        names << node.name;
    }
    names.sort();
    QCOMPARE(names, (QStringList{QStringLiteral("002.jpg"), QStringLiteral("第1卷")}));
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("002.jpg"));
    QVERIFY(!changed.isEmpty());
}

void TestThumbnailPanel::setCutPaths_marksThemFaint()
{
    NavigateAndWait(work_);
    panel_->SetCutPaths({work_ + QStringLiteral("/001.jpg")});
    QVERIFY(Model()->data(Model()->index(2), ThumbnailModel::CutRole).toBool());
    QVERIFY(!Model()->data(Model()->index(3), ThumbnailModel::CutRole).toBool());
}

void TestThumbnailPanel::editSelectedName_file_hasTheNameWithoutTheExtensionSelected()
{
    NavigateAndWait(work_);  // 第1卷, 第2卷.zip, 001.jpg, 002.jpg
    QVERIFY(QTest::qWaitForWindowActive(panel_.get()));
    List()->selectionModel()->setCurrentIndex(Model()->index(2),
                                              QItemSelectionModel::ClearAndSelect);
    QVERIFY(panel_->EditSelectedName());
    QLineEdit* editor = NameEditor();
    QVERIFY(editor != nullptr);
    QCOMPARE(editor->text(), QStringLiteral("001.jpg"));
    QTRY_VERIFY(editor->hasFocus());
    QCOMPARE(editor->selectedText(), QStringLiteral("001"));
    // Where the name is: in the cell, under the thumbnail.
    const QRect cell = List()->visualRect(Model()->index(2));
    QVERIFY(cell.contains(editor->geometry().center()));
    QVERIFY(editor->geometry().top() > cell.top() + panel_->GetThumbnailSize() / 2);
}

void TestThumbnailPanel::editSelectedName_tab_endsTheEditingAsEnter()
{
    // R2-U104 (M31.5): Tab put the name in and began to edit the next
    // item's, which the listing again after a rename closed at once (and
    // kept, the name unchanged): Tab ends the editing as Enter does.
    NavigateAndWait(work_);  // 第1卷, 第2卷.zip, 001.jpg, 002.jpg
    QVERIFY(QTest::qWaitForWindowActive(panel_.get()));
    List()->selectionModel()->setCurrentIndex(Model()->index(2),
                                              QItemSelectionModel::ClearAndSelect);
    QVERIFY(panel_->EditSelectedName());
    QLineEdit* editor = NameEditor();
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    QTest::keyClick(editor, Qt::Key_Tab);
    QTRY_VERIFY(NameEditor() == nullptr);
    QCOMPARE(List()->currentIndex().row(), 2);
}

void TestThumbnailPanel::editSelectedName_folder_hasTheWholeNameSelected()
{
    NavigateAndWait(work_);
    QVERIFY(QTest::qWaitForWindowActive(panel_.get()));
    List()->selectionModel()->setCurrentIndex(Model()->index(0),
                                              QItemSelectionModel::ClearAndSelect);
    QVERIFY(panel_->EditSelectedName());
    QLineEdit* editor = NameEditor();
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    QCOMPARE(editor->selectedText(), QStringLiteral("第1卷"));
}

void TestThumbnailPanel::editSelectedName_enter_asksForTheRename()
{
    NavigateAndWait(work_);
    QVERIFY(QTest::qWaitForWindowActive(panel_.get()));
    List()->selectionModel()->setCurrentIndex(Model()->index(2),
                                              QItemSelectionModel::ClearAndSelect);
    QSignalSpy requested(panel_.get(), &ThumbnailPanel::RenameRequested);
    QSignalSpy activated(panel_.get(), &ThumbnailPanel::ItemActivated);
    QVERIFY(panel_->EditSelectedName());
    QLineEdit* editor = NameEditor();
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    QTest::keyClicks(editor, QStringLiteral("cover"));  // in place of the selected "001"
    QTest::keyClick(editor, Qt::Key_Return);
    // Qt commits after the editor has had the key, through the event loop.
    QTRY_COMPARE(requested.count(), 1);
    QCOMPARE(requested[0][0].value<VfsNode>().name, QStringLiteral("001.jpg"));
    QCOMPARE(requested[0][1].toString(), QStringLiteral("cover.jpg"));
    QCOMPARE(activated.count(), 0);  // Enter confirmed the name, it did not open the item
    QTRY_VERIFY(NameEditor() == nullptr);
}

void TestThumbnailPanel::editSelectedName_rowChangedWhileEditing_keepsTheTextTyped()
{
    // M23 (the full review): the row changing while its name is edited (its
    // thumbnail made, the cut mark as the clipboard changes) put the name
    // back in the editor: what was typed was gone, and could not be undone.
    NavigateAndWait(work_);
    QVERIFY(QTest::qWaitForWindowActive(panel_.get()));
    const QModelIndex index = Model()->index(2);
    List()->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
    QVERIFY(panel_->EditSelectedName());
    QLineEdit* editor = NameEditor();
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    QTest::keyClicks(editor, QStringLiteral("cover"));
    emit const_cast<ThumbnailModel*>(Model())->dataChanged(index, index,
                                                           {ThumbnailModel::ThumbnailRole});
    QCOMPARE(editor->text(), QStringLiteral("cover.jpg"));
}

void TestThumbnailPanel::editSelectedName_escape_asksForNothing()
{
    NavigateAndWait(work_);
    QVERIFY(QTest::qWaitForWindowActive(panel_.get()));
    List()->selectionModel()->setCurrentIndex(Model()->index(2),
                                              QItemSelectionModel::ClearAndSelect);
    QSignalSpy requested(panel_.get(), &ThumbnailPanel::RenameRequested);
    QVERIFY(panel_->EditSelectedName());
    QLineEdit* editor = NameEditor();
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    QTest::keyClicks(editor, QStringLiteral("cover"));
    QTest::keyClick(editor, Qt::Key_Escape);
    QTRY_VERIFY(NameEditor() == nullptr);
    QCOMPARE(requested.count(), 0);
}

void TestThumbnailPanel::editSelectedName_hiddenWhileEditing_asksForTheRename()
{
    // Closing the window hides it first: the editor loses the focus and the
    // name typed is kept, as when another window is clicked (M6-05).
    NavigateAndWait(work_);
    QVERIFY(QTest::qWaitForWindowActive(panel_.get()));
    List()->selectionModel()->setCurrentIndex(Model()->index(2),
                                              QItemSelectionModel::ClearAndSelect);
    QSignalSpy requested(panel_.get(), &ThumbnailPanel::RenameRequested);
    QVERIFY(panel_->EditSelectedName());
    QLineEdit* editor = NameEditor();
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    QTest::keyClicks(editor, QStringLiteral("cover"));
    panel_->hide();
    QTRY_COMPARE(requested.count(), 1);
    QCOMPARE(requested[0][1].toString(), QStringLiteral("cover.jpg"));
}

void TestThumbnailPanel::editSelectedName_destroyedWhileEditing_asksForNothing()
{
    // Destroyed with the editor still open (not hidden first): the editor
    // commits as it goes with the panel's children, when the panel is half
    // destroyed already. Nothing is asked then (M19.5: the sanitizers caught
    // the call into the half destroyed panel).
    NavigateAndWait(work_);
    QVERIFY(QTest::qWaitForWindowActive(panel_.get()));
    List()->selectionModel()->setCurrentIndex(Model()->index(2),
                                              QItemSelectionModel::ClearAndSelect);
    QSignalSpy requested(panel_.get(), &ThumbnailPanel::RenameRequested);
    QVERIFY(panel_->EditSelectedName());
    QLineEdit* editor = NameEditor();
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    QTest::keyClicks(editor, QStringLiteral("cover"));
    panel_.reset();
    QCOMPARE(requested.count(), 0);
}

void TestThumbnailPanel::editSelectedName_keys_stayInTheEditor()
{
    // Down and Ctrl+A act on the name, not on the selection of the items.
    NavigateAndWait(work_);
    QVERIFY(QTest::qWaitForWindowActive(panel_.get()));
    List()->selectionModel()->setCurrentIndex(Model()->index(2),
                                              QItemSelectionModel::ClearAndSelect);
    QVERIFY(panel_->EditSelectedName());
    QLineEdit* editor = NameEditor();
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    QTest::keyClick(editor, Qt::Key_Down);
    QTest::keyClick(editor, Qt::Key_A, Qt::ControlModifier);
    QCOMPARE(editor->selectedText(), QStringLiteral("001.jpg"));
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("001.jpg"));
    QCOMPARE(panel_->GetSelectedNodes().size(), 1);
}

void TestThumbnailPanel::editSelectedName_severalSelected_doesNothing()
{
    NavigateAndWait(work_);
    QItemSelectionModel* selection = List()->selectionModel();
    selection->setCurrentIndex(Model()->index(2), QItemSelectionModel::ClearAndSelect);
    selection->select(Model()->index(3), QItemSelectionModel::Select);
    QVERIFY(!panel_->EditSelectedName());
    QVERIFY(NameEditor() == nullptr);
}

void TestThumbnailPanel::selectAll_shortcut_selectsEveryItem()
{
    NavigateAndWait(work_);
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_A, Qt::ControlModifier);
    QCOMPARE(panel_->GetSelectedNodes().size(), 4);
}

void TestThumbnailPanel::selectAll_remapped_newKeySelectsAllAndCtrlADoesNot()
{
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::ThumbnailMode, KeyAction::SelectAll,
                                     {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A)}));
    NavigateAndWait(work_);
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_A, Qt::ControlModifier);
    QCOMPARE(panel_->GetSelectedNodes().size(), 1);
    QTest::keyClick(List(), Qt::Key_A, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(panel_->GetSelectedNodes().size(), 4);
}

void TestThumbnailPanel::selectNext_remapped_movesWithTheNewKey()
{
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::ThumbnailMode, KeyAction::SelectNext,
                                     {QKeySequence(Qt::Key_L)}));
    NavigateAndWait(work_);
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_L);
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("第2卷.zip"));
    QCOMPARE(Names(panel_->GetSelectedNodes()), QStringList{QStringLiteral("第2卷.zip")});
}

void TestThumbnailPanel::returnKey_withSeveralSelected_activatesTheCurrentItem()
{
    NavigateAndWait(work_);
    QSignalSpy activated(panel_.get(), &ThumbnailPanel::ItemActivated);
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_A, Qt::ControlModifier);  // the first stays current
    QTest::keyClick(List(), Qt::Key_Return);
    QCOMPARE(activated.count(), 1);
    QCOMPARE(activated[0][0].value<VfsNode>().name, QStringLiteral("第1卷"));
}

void TestThumbnailPanel::computeLayout_withoutNames_isTheSquareAndPaddingOnly()
{
    const QFontMetrics metrics(panel_->font());
    const ThumbnailDelegate::Layout layout = ThumbnailDelegate::ComputeLayout(200, metrics, false);
    QCOMPARE(layout.name_height, 0);
    QCOMPARE(layout.cell, QSize(200 + 2 * layout.padding, 200 + 2 * layout.padding));
}

void TestThumbnailPanel::setShowFilenames_false_makesCellsSquare()
{
    const QSize with_names = panel_->GetCellSize();
    panel_->SetShowFilenames(false);
    QCOMPARE(panel_->GetCellSize().width(), with_names.width());
    QCOMPARE(panel_->GetCellSize().height(), with_names.width());
    QCOMPARE(List()->gridSize().height(), panel_->GetCellSize().height());
    panel_->SetShowFilenames(true);
    QCOMPARE(panel_->GetCellSize(), with_names);
}

void TestThumbnailPanel::sizeShortcuts_ctrlPlusAndMinus_stepThroughTheSizes()
{
    NavigateAndWait(work_);
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::ThumbnailSizeChanged);
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_Equal, Qt::ControlModifier);
    QCOMPARE(panel_->GetThumbnailSize(), 256);
    QTest::keyClick(List(), Qt::Key_Minus, Qt::ControlModifier);
    QTest::keyClick(List(), Qt::Key_Minus, Qt::ControlModifier);
    QCOMPARE(panel_->GetThumbnailSize(), 160);
    QCOMPARE(changed.count(), 3);
    QCOMPARE(changed.last().first().toInt(), 160);
}

void TestThumbnailPanel::sizeShortcuts_ctrlAndKeypadPlus_largerAsCtrlEquals()
{
    // M23, as in the preview mode: Ctrl and the keypad's "+" did nothing
    // (Ctrl++, not Ctrl+=), its "-" did what Ctrl+- does.
    NavigateAndWait(work_);
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_Plus, Qt::ControlModifier | Qt::KeypadModifier);
    QCOMPARE(panel_->GetThumbnailSize(), 256);
    QTest::keyClick(List(), Qt::Key_Minus, Qt::ControlModifier | Qt::KeypadModifier);
    QCOMPARE(panel_->GetThumbnailSize(), 200);
}

void TestThumbnailPanel::sizeShortcuts_ctrlPlusOfTheKeyboard_largerToo()
{
    // M26 (表 1): Ctrl++, as Windows gives Ctrl, Shift and = on a US
    // keyboard.
    NavigateAndWait(work_);
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_Plus, Qt::ControlModifier);
    QCOMPARE(panel_->GetThumbnailSize(), 256);
}

void TestThumbnailPanel::sizeShortcuts_globalZoomKeysChanged_changeTheSize()
{
    // M26.5 (設計重點 1.1): the size by zooming in and out, global, its keys
    // set once for the three modes. + and - alone stay the list's (the
    // names starting with them).
    NavigateAndWait(work_);
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::Global, KeyAction::ZoomIn,
                                     {QKeySequence(Qt::Key_F7)}));
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::Global, KeyAction::ZoomOut,
                                     {QKeySequence(Qt::Key_F8)}));
    QCOMPARE(panel_->GetAction(KeyAction::ZoomIn)->shortcut(), QKeySequence(Qt::Key_F7));
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_F7);
    QCOMPARE(panel_->GetThumbnailSize(), 256);
    QTest::keyClick(List(), Qt::Key_F8);
    QTest::keyClick(List(), Qt::Key_F8);
    QCOMPARE(panel_->GetThumbnailSize(), 160);
    // The keys before: no longer.
    QTest::keyClick(List(), Qt::Key_Equal, Qt::ControlModifier);
    QTest::keyClick(List(), Qt::Key_Plus);
    QCOMPARE(panel_->GetThumbnailSize(), 160);
}

void TestThumbnailPanel::ctrlWheel_steps_changeTheSizeAndStopAtTheEnds()
{
    NavigateAndWait(work_);
    Wheel(120);
    QCOMPARE(panel_->GetThumbnailSize(), 256);
    Wheel(240);  // two steps at once
    QCOMPARE(panel_->GetThumbnailSize(), 400);
    Wheel(1200);
    QCOMPARE(panel_->GetThumbnailSize(), 512);
    Wheel(-120);
    QCOMPARE(panel_->GetThumbnailSize(), 400);
    for (int i = 0; i < 12; ++i) {
        Wheel(-120);
    }
    QCOMPARE(panel_->GetThumbnailSize(), 64);
}

void TestThumbnailPanel::ctrlWheel_smallDeltas_addUpToOneStep()
{
    NavigateAndWait(work_);
    Wheel(60);  // a touchpad
    QCOMPARE(panel_->GetThumbnailSize(), 200);
    Wheel(60);
    QCOMPARE(panel_->GetThumbnailSize(), 256);
}

void TestThumbnailPanel::wheel_withoutCtrl_keepsTheSize()
{
    NavigateAndWait(many_);
    Wheel(-120, Qt::NoModifier);
    QCOMPARE(panel_->GetThumbnailSize(), 200);
}

void TestThumbnailPanel::sizeShortcuts_currentItem_staysInView()
{
    NavigateAndWait(many_, VfsPath{many_ + QStringLiteral("/250.jpg"), QString()});
    List()->setFocus();
    const QModelIndex current = List()->currentIndex();
    for (int i = 0; i < 3; ++i) {
        QTest::keyClick(List(), Qt::Key_Minus, Qt::ControlModifier);
        QVERIFY(IsInView(current));
    }
    for (int i = 0; i < 6; ++i) {
        QTest::keyClick(List(), Qt::Key_Equal, Qt::ControlModifier);
        QVERIFY(IsInView(current));
    }
}

void TestThumbnailPanel::ctrlWheel_itemUnderTheMouse_staysUnderTheMouse()
{
    NavigateAndWait(many_, VfsPath{many_ + QStringLiteral("/150.jpg"), QString()});
    // At the middle of the view's height, on an item: beside the items is
    // empty space (M29-04).
    QPoint mouse = List()->viewport()->rect().center();
    mouse.setX(List()->visualRect(Model()->index(0)).center().x());
    const QModelIndex under = List()->indexAt(mouse);
    QVERIFY(under.isValid());
    Wheel(-120, Qt::ControlModifier, mouse);
    QCOMPARE(panel_->GetThumbnailSize(), 160);
    const QRect rect = List()->visualRect(under);
    QVERIFY2(rect.top() <= mouse.y() && mouse.y() <= rect.bottom(),
             qPrintable(QStringLiteral("item at %1-%2, mouse at %3")
                            .arg(rect.top())
                            .arg(rect.bottom())
                            .arg(mouse.y())));
}

void TestThumbnailPanel::contextMenu_onUnselectedItem_selectsItAndAsksForTheItemMenu()
{
    NavigateAndWait(work_);  // 第1卷 selected
    QSignalSpy requested(panel_.get(), &ThumbnailPanel::ContextMenuRequested);
    const QPoint pos = List()->visualRect(Model()->index(2)).center();
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, List()->viewport()->mapToGlobal(pos));
    QApplication::sendEvent(List()->viewport(), &event);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested[0][0].toPoint(), List()->viewport()->mapToGlobal(pos));
    QCOMPARE(requested[0][1].toBool(), true);
    QCOMPARE(Names(panel_->GetSelectedNodes()), QStringList{QStringLiteral("001.jpg")});
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("001.jpg"));
}

void TestThumbnailPanel::contextMenu_onSelectedItem_keepsTheSelection()
{
    NavigateAndWait(work_);
    List()->selectionModel()->select(Model()->index(2), QItemSelectionModel::Select);
    QSignalSpy requested(panel_.get(), &ThumbnailPanel::ContextMenuRequested);
    const QPoint pos = List()->visualRect(Model()->index(2)).center();
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, List()->viewport()->mapToGlobal(pos));
    QApplication::sendEvent(List()->viewport(), &event);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested[0][1].toBool(), true);
    QCOMPARE(panel_->GetSelectedNodes().size(), 2);
}

void TestThumbnailPanel::contextMenu_onEmptySpace_clearsTheSelectionAndAsksForTheViewMenu()
{
    NavigateAndWait(work_);  // four items in the first row
    QSignalSpy requested(panel_.get(), &ThumbnailPanel::ContextMenuRequested);
    const QPoint pos = List()->viewport()->rect().bottomRight() - QPoint(5, 5);
    QVERIFY(!List()->indexAt(pos).isValid());
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, List()->viewport()->mapToGlobal(pos));
    QApplication::sendEvent(List()->viewport(), &event);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested[0][1].toBool(), false);
    QVERIFY(panel_->GetSelectedNodes().isEmpty());
}

void TestThumbnailPanel::contextMenu_onTheMessage_isTheEmptySpacesButNotTheWelcomes()
{
    // docs/milestones/M29-search-covers-sort.md, M29-03: an empty folder (or
    // nothing found, or one that cannot be opened) has the empty space's
    // menu, also over the message and from the keyboard; before a location
    // is opened, none.
    QWidget* page = Message()->parentWidget();
    QSignalSpy requested(panel_.get(), &ThumbnailPanel::ContextMenuRequested);
    const QPoint at(10, 10);
    QContextMenuEvent welcome(QContextMenuEvent::Mouse, at, page->mapToGlobal(at));
    QCoreApplication::sendEvent(page, &welcome);
    QCOMPARE(requested.count(), 0);
    NavigateAndWait(empty_);
    QVERIFY(!IsShowingList());
    QContextMenuEvent mouse(QContextMenuEvent::Mouse, at, page->mapToGlobal(at));
    QCoreApplication::sendEvent(page, &mouse);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested.last().at(0).toPoint(), page->mapToGlobal(at));
    QCOMPARE(requested.last().at(1).toBool(), false);
    QContextMenuEvent over(QContextMenuEvent::Mouse, QPoint(1, 1),
                           Message()->mapToGlobal(QPoint(1, 1)));
    QCoreApplication::sendEvent(Message(), &over);
    QCOMPARE(requested.count(), 2);
    QContextMenuEvent key(QContextMenuEvent::Keyboard, QPoint(), page->mapToGlobal(QPoint()));
    QCoreApplication::sendEvent(page, &key);
    QCOMPARE(requested.count(), 3);
    QCOMPARE(requested.last().at(0).toPoint(), page->mapToGlobal(page->rect().center()));
}

void TestThumbnailPanel::contextMenu_fromKeyboard_isForTheSelection()
{
    NavigateAndWait(work_);
    QSignalSpy requested(panel_.get(), &ThumbnailPanel::ContextMenuRequested);
    // The menu key: sent to the list with the focus, at no particular place.
    QContextMenuEvent event(QContextMenuEvent::Keyboard, QPoint(), QPoint());
    QApplication::sendEvent(List(), &event);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested[0][1].toBool(), true);
    // Shown at the current item.
    const QRect item = List()->visualRect(Model()->index(0));
    QVERIFY(QRect(List()->viewport()->mapToGlobal(item.topLeft()), item.size())
                .contains(requested[0][0].toPoint()));
}

void TestThumbnailPanel::enterKeyOfKeypad_onItem_emitsItemActivated()
{
    // A key of opening since M26, fixed before; with the main one, Return,
    // since M26-01 (the action has "Enter" too, which Qt finds again without
    // the keypad).
    NavigateAndWait(work_);
    QSignalSpy activated(panel_.get(), &ThumbnailPanel::ItemActivated);
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_Enter, Qt::KeypadModifier);
    QCOMPARE(activated.count(), 1);
    QCOMPARE(activated[0][0].value<VfsNode>().name, QStringLiteral("第1卷"));
}

void TestThumbnailPanel::enterKeys_openingOnCtrlReturn_openOnlyWithCtrl()
{
    // M26: the keypad's could not be taken off before. Since M26-01 it goes
    // with the main one, Return.
    QVERIFY(shortcuts_->SetShortcuts(KeyContext::ThumbnailMode, KeyAction::OpenSelected,
                                     {QKeySequence(Qt::CTRL | Qt::Key_Return)}));
    NavigateAndWait(work_);
    QSignalSpy activated(panel_.get(), &ThumbnailPanel::ItemActivated);
    List()->setFocus();
    QTest::keyClick(List(), Qt::Key_Enter, Qt::KeypadModifier);
    QTest::keyClick(List(), Qt::Key_Return);
    QCOMPARE(activated.count(), 0);
    QTest::keyClick(List(), Qt::Key_Enter, Qt::KeypadModifier | Qt::ControlModifier);
    QCOMPARE(activated.count(), 1);
    QTest::keyClick(List(), Qt::Key_Return, Qt::ControlModifier);
    QCOMPARE(activated.count(), 2);
}

void TestThumbnailPanel::setThumbnailSize_smaller_shrinksCells()
{
    const QSize at_200 = panel_->GetCellSize();
    panel_->SetThumbnailSize(128);
    const QSize at_128 = panel_->GetCellSize();
    QCOMPARE(panel_->GetThumbnailSize(), 128);
    QCOMPARE(at_200.width() - at_128.width(), 72);
    QCOMPARE(at_200.height() - at_128.height(), 72);
    QCOMPARE(List()->gridSize().height(), at_128.height());
}

void TestThumbnailPanel::setFilenameFontSize_larger_makesCellsTallerAtOnce()
{
    const QSize cell = panel_->GetCellSize();
    panel_->SetFilenameFontSize(panel_->font().pointSize() * 3);
    QVERIFY(panel_->GetCellSize().height() > cell.height());
    QCOMPARE(panel_->GetCellSize().width(), cell.width());
    QCOMPARE(List()->gridSize().height(), panel_->GetCellSize().height());
    panel_->SetFilenameFontSize(0);  // the interface's again
    QCOMPARE(panel_->GetCellSize(), cell);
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
    QCOMPARE(List()->gridSize().height(), after.height());
}

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.1: the kinds when the
// subfolders are not searched too; only with a text, as the search itself.
void TestThumbnailPanel::searchKind_imagesOrFolders_filtersTheFolderSearched()
{
    backend_->AddFolder(QStringLiteral("D:/c/kinds"),
                        {{QStringLiteral("特典"), NodeKind::Folder},
                         {QStringLiteral("特典.zip"), NodeKind::Archive},
                         {QStringLiteral("特典.jpg"), NodeKind::Image},
                         {QStringLiteral("特典.txt"), NodeKind::Other},
                         {QStringLiteral("001.jpg"), NodeKind::Image}});
    NavigateAndWait(QStringLiteral("D:/c/kinds"));
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::SearchOptionsChanged);
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("特典"));
    QCOMPARE(Names(Model()->GetNodes()).size(), 4);
    KindCombo()->setCurrentIndex(1);  // images
    QCOMPARE(Names(Model()->GetNodes()), QStringList{QStringLiteral("特典.jpg")});
    QCOMPARE(panel_->GetSearchOptions().kind, SearchKind::Images);
    KindCombo()->setCurrentIndex(2);  // folders and archives
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{QStringLiteral("特典"), QStringLiteral("特典.zip")}));
    QCOMPARE(changed.count(), 2);
    // No text: everything, whatever the kind.
    panel_->SetFilterText(QString());
    QCOMPARE(Model()->rowCount(), 5);
    // Set from outside (the settings): shown, without a change to save.
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::Images});
    QCOMPARE(KindCombo()->currentIndex(), 1);
    QCOMPARE(changed.count(), 2);
}

void TestThumbnailPanel::searchExclude_folderSearched_foldersShownOnceKnownToHoldImages()
{
    // Images of their own: not below them, nor covers only, nor other
    // files. Only the folders matched are looked into, in the background;
    // archives and images are shown as they are.
    backend_->AddFolder(QStringLiteral("D:/c/ex"),
                        {{QStringLiteral("extra"), NodeKind::Folder},
                         {QStringLiteral("extra set"), NodeKind::Folder},
                         {QStringLiteral("extra covers"), NodeKind::Folder},
                         {QStringLiteral("other"), NodeKind::Folder},
                         {QStringLiteral("extra.zip"), NodeKind::Archive},
                         {QStringLiteral("extra.jpg")},
                         {QStringLiteral("001.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/c/ex/extra"), {{QStringLiteral("001.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/c/ex/extra set"),
                        {{QStringLiteral("v1"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/ex/extra set/v1"), {{QStringLiteral("001.jpg")}});
    backend_->AddFolder(
        QStringLiteral("D:/c/ex/extra covers"),
        {{QStringLiteral("cover.jpg")}, {QStringLiteral("notes.txt"), NodeKind::Other}});
    backend_->AddFolder(QStringLiteral("D:/c/ex/other"), {{QStringLiteral("001.jpg")}});
    UseFolderImagesCheck();
    NavigateAndWait(QStringLiteral("D:/c/ex"));
    const auto sorted_names = [this] {
        QStringList names = Names(Model()->GetNodes());
        names.sort();
        return names;
    };
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::SearchOptionsChanged);
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("extra"));
    QCOMPARE(Model()->rowCount(), 5);
    const int names_listed = backend_->GetNamesListCount();
    SearchCheck("searchExcludeCheck")->click();
    QCOMPARE(changed.count(), 1);
    QVERIFY(panel_->GetSearchOptions().exclude_folders_without_images);
    // Not known yet: not shown until they are.
    QVERIFY(panel_->IsLookingIntoFolders());
    QCOMPARE(sorted_names(), (QStringList{"extra.jpg", "extra.zip"}));
    QTRY_VERIFY(!panel_->IsLookingIntoFolders());
    QCOMPARE(sorted_names(), (QStringList{"extra", "extra.jpg", "extra.zip"}));
    QCOMPARE(backend_->GetNamesListCount(), names_listed + 3);  // not "other"
    // Folders and archives: the folders known.
    KindCombo()->setCurrentIndex(2);
    QVERIFY(!panel_->IsLookingIntoFolders());
    QCOMPARE(sorted_names(), (QStringList{"extra", "extra.zip"}));
    // The images only: not for them.
    KindCombo()->setCurrentIndex(1);
    QCOMPARE(sorted_names(), QStringList{QStringLiteral("extra.jpg")});
    // Put out: every folder again.
    KindCombo()->setCurrentIndex(0);
    SearchCheck("searchExcludeCheck")->click();
    QCOMPARE(Model()->rowCount(), 5);
    QCOMPARE(backend_->GetNamesListCount(), names_listed + 3);
}

void TestThumbnailPanel::searchExclude_noneYet_saysSearchingThenNothingFound()
{
    backend_->AddFolder(QStringLiteral("D:/c/ex"),
                        {{QStringLiteral("set"), NodeKind::Folder}, {QStringLiteral("001.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/c/ex/set"), {{QStringLiteral("v1"), NodeKind::Folder}});
    UseFolderImagesCheck();
    NavigateAndWait(QStringLiteral("D:/c/ex"));
    backend_->Block(QStringLiteral("D:/c/ex/set"));
    panel_->SetSearchOptions(SearchOptions{false, SearchKind::All, true});
    QSignalSpy filter_changed(panel_.get(), &ThumbnailPanel::FilterChanged);
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("set"));
    QVERIFY(!IsShowingList());
    QCOMPARE(Message()->text(), QStringLiteral("Searching…"));
    const int changes = int(filter_changed.count());
    backend_->Unblock(QStringLiteral("D:/c/ex/set"));
    QTRY_VERIFY(!panel_->IsLookingIntoFolders());
    QCOMPARE(Message()->text(), QStringLiteral("No names contain \"set\""));
    QVERIFY(filter_changed.count() > changes);  // the status bar told
}

void TestThumbnailPanel::searchExclude_searchBegunAgain_lookedIntoAgain()
{
    // Kept while the search is used; a new search (the bar opened again)
    // looks into them again: changes made elsewhere are seen.
    backend_->AddFolder(QStringLiteral("D:/c/ex"),
                        {{QStringLiteral("set"), NodeKind::Folder}, {QStringLiteral("001.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/c/ex/set"), {{QStringLiteral("v1"), NodeKind::Folder}});
    UseFolderImagesCheck();
    NavigateAndWait(QStringLiteral("D:/c/ex"));
    panel_->SetSearchOptions(SearchOptions{false, SearchKind::All, true});
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("set"));
    QTRY_VERIFY(!panel_->IsLookingIntoFolders());
    QCOMPARE(Model()->rowCount(), 0);
    const int names_listed = backend_->GetNamesListCount();
    // Typed again: known.
    panel_->SetFilterText(QStringLiteral("se"));
    panel_->SetFilterText(QStringLiteral("set"));
    QVERIFY(!panel_->IsLookingIntoFolders());
    QCOMPARE(backend_->GetNamesListCount(), names_listed);
    // Images put there elsewhere; a new search.
    backend_->AddFolder(QStringLiteral("D:/c/ex/set"), {{QStringLiteral("001.jpg")}});
    panel_->CloseSearch();
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("set"));
    QVERIFY(panel_->IsLookingIntoFolders());
    QTRY_COMPARE(Names(Model()->GetNodes()), QStringList{QStringLiteral("set")});
    QCOMPARE(backend_->GetNamesListCount(), names_listed + 1);
}

void TestThumbnailPanel::searchExclude_subfolders_walkedKnownBelowTheLevelsLookedInto()
{
    // The folders walked are known by the walk, not listed again; those
    // below the levels are looked into.
    AddSeries();
    backend_->AddFolder(series_, {{QStringLiteral("Vol 1"), NodeKind::Folder},
                                  {QStringLiteral("Vol 2"), NodeKind::Folder},
                                  {QStringLiteral("Vol 3"), NodeKind::Folder},
                                  {QStringLiteral("extras.zip"), NodeKind::Archive},
                                  {QStringLiteral("cover.jpg")}});
    backend_->AddFolder(series_ + QStringLiteral("/Vol 3"), {{QStringLiteral("cover.jpg")}});
    UseSubfolderSearch();
    UseFolderImagesCheck();
    panel_->SetSearchLevels(1);
    NavigateAndWait(series_);
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::All, true});
    panel_->OpenSearch();
    QVERIFY(finished.wait());
    const int names_listed = backend_->GetNamesListCount();
    panel_->SetFilterText(QStringLiteral("vol"));
    QVERIFY(!panel_->IsLookingIntoFolders());
    QCOMPARE(Names(Model()->GetNodes()), (QStringList{"Vol 1", "Vol 2"}));
    QCOMPARE(backend_->GetNamesListCount(), names_listed);
    // "extra" in Vol 1 is below the level walked.
    panel_->SetFilterText(QStringLiteral("extra"));
    QVERIFY(panel_->IsLookingIntoFolders());
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extras.zip", "extra 01.jpg", "extra 03.jpg"}));
    QTRY_VERIFY(!panel_->IsLookingIntoFolders());
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extra", "extras.zip", "extra 01.jpg", "extra 03.jpg"}));
    QCOMPARE(Folders().first(), QStringLiteral("Vol 1"));
    QCOMPARE(backend_->GetNamesListCount(), names_listed + 1);
}

void TestThumbnailPanel::searchConditions_shownOrHidden_barTallerToldToSave()
{
    // M29-01: ⋯ shows the conditions under the field, the bar taller; to be
    // saved. Set from outside (the settings): not.
    panel_->OpenSearch();
    auto* bar = panel_->findChild<SearchBar*>();
    const int height = bar->height();
    QVERIFY(!panel_->IsShowingSearchConditions());
    QSignalSpy shown(panel_.get(), &ThumbnailPanel::SearchConditionsShownChanged);
    QTest::mouseClick(panel_->findChild<QToolButton*>(QStringLiteral("searchConditionsButton")),
                      Qt::LeftButton);
    QCOMPARE(shown.count(), 1);
    QVERIFY(panel_->IsShowingSearchConditions());
    QVERIFY(bar->height() > height);
    QVERIFY(bar->geometry().right() < List()->viewport()->mapTo(panel_.get(), QPoint(0, 0)).x() +
                                          List()->viewport()->width());
    panel_->SetShowSearchConditions(false);
    QCOMPARE(shown.count(), 1);
    QCOMPARE(bar->height(), height);
}

void TestThumbnailPanel::searchConditions_narrowView_oneUnderAnotherInIt()
{
    // Too narrow for the conditions on one line: one under another, in the
    // view (English, a large font).
    panel_->SetShowSearchConditions(true);
    panel_->OpenSearch();
    auto* bar = panel_->findChild<SearchBar*>();
    QCheckBox* subfolders = SearchCheck("searchSubfoldersCheck");
    QCheckBox* exclude = SearchCheck("searchExcludeCheck");
    // Room for them on one line, the margins and a scroll bar beside.
    panel_->resize(bar->GetPreferredWidth() + 80, 480);
    QTRY_VERIFY(exclude->isVisible());
    QTRY_COMPARE(subfolders->mapTo(bar, QPoint(0, 0)).y(), exclude->mapTo(bar, QPoint(0, 0)).y());
    QCOMPARE(bar->width(), bar->GetPreferredWidth());
    panel_->resize(bar->GetPreferredWidth() - 40, 480);
    QTRY_VERIFY(exclude->mapTo(bar, QPoint(0, 0)).y() >
                subfolders->mapTo(bar, QPoint(0, 0)).y() + subfolders->height() - 1);
    QVERIFY(bar->geometry().left() >= 0);
    QVERIFY(exclude->mapTo(bar, QPoint(0, 0)).y() + exclude->height() <= bar->height());
}

void TestThumbnailPanel::resultStops_foldersAndArchivesInTheOrderShown_foldedLeftOut()
{
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    QVERIFY(panel_->GetResultStops().isEmpty());  // no search
    SearchSubfolders(QStringLiteral("extra"));
    const VfsPath extra{series_ + QStringLiteral("/Vol 1/extra"), QString()};
    const VfsPath extras{series_ + QStringLiteral("/extras.zip"), QString()};
    QCOMPARE(panel_->GetResultStops(), (QList<VfsPath>{extra, extras}));
    // Grouped: the groups' order, the location's first; a folded one's not.
    panel_->SetSearchGrouping(SearchGrouping{true, false});
    QCOMPARE(panel_->GetResultStops(), (QList<VfsPath>{extras, extra}));
    int vol1 = -1;
    for (int group = 0; group < panel_->GetGroupCount(); ++group) {
        if (panel_->GetGroupFolder(group).host.endsWith(QStringLiteral("/Vol 1"))) {
            vol1 = group;
        }
    }
    QVERIFY(vol1 >= 0);
    panel_->SetGroupFolded(vol1, true);
    QCOMPARE(panel_->GetResultStops(), QList<VfsPath>{extras});
}

void TestThumbnailPanel::keepSearchForBrowsing_folderSearch_shownAgainComingBack()
{
    // A search of the location alone, a result opened from it: kept with
    // its place, shown again coming back, as a search of the subfolders.
    AddSeries();
    NavigateAndWait(series_);
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("vol"));
    QCOMPARE(Model()->rowCount(), 2);
    const VfsPath vol2{series_ + QStringLiteral("/Vol 2"), QString()};
    panel_->SelectItems({vol2});
    QCOMPARE(panel_->GetResultStops(),
             (QList<VfsPath>{VfsPath{series_ + QStringLiteral("/Vol 1"), QString()}, vol2}));
    const quint64 tag = panel_->KeepSearchForBrowsing();
    QVERIFY(tag != 0);
    QCOMPARE(navigator_->GetHistoryTag(), tag);
    NavigateAndWait(vol2.host);
    QVERIFY(!panel_->IsSearchOpen());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QVERIFY(panel_->IsSearchOpen());
    QCOMPARE(panel_->GetFilterText(), QStringLiteral("vol"));
    QCOMPARE(panel_->GetSearchField()->text(), QStringLiteral("vol"));
    QCOMPARE(Model()->rowCount(), 2);
    QCOMPARE(panel_->GetCurrentNode()->path, vol2);
    // Left again, elsewhere too: kept each time, as a search of the
    // subfolders (code review).
    NavigateAndWait(work_);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QVERIFY(panel_->IsSearchOpen());
    // Closed, then left: not kept (M16.6).
    panel_->CloseSearch();
    NavigateAndWait(work_);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QVERIFY(!panel_->IsSearchOpen());
    // Nor a search of the location alone whose results were not opened.
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("vol"));
    NavigateAndWait(work_);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QVERIFY(!panel_->IsSearchOpen());
}

void TestThumbnailPanel::selectOnReturn_resultLeft_selectedComingBack()
{
    // Back to the results from those browsed: the one left, not the one
    // opened first.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    const VfsPath extra{series_ + QStringLiteral("/Vol 1/extra"), QString()};
    const VfsPath extras{series_ + QStringLiteral("/extras.zip"), QString()};
    panel_->SelectItems({extra});
    panel_->KeepSearchForBrowsing();
    NavigateAndWait(extra.host);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoBack());
    panel_->SelectOnReturn(extras);
    QVERIFY(ready.wait());
    QTRY_VERIFY(panel_->IsShowingSubfolderResults());
    QTRY_COMPARE(panel_->GetCurrentNode()->path, extras);
    QCOMPARE(panel_->GetSelectedNodes().size(), 1);
    QCOMPARE(panel_->GetSelectedNodes().first().path, extras);
}

void TestThumbnailPanel::browsedResults_walkFindsMore_theyFollow()
{
    // A result opened while the walk goes on: what it finds later is
    // browsed too.
    AddSeries();
    backend_->AddFolder(
        series_ + QStringLiteral("/Vol 2"),
        {{QStringLiteral("extra 2"), NodeKind::Folder}, {QStringLiteral("extra 03.jpg")}});
    backend_->AddFolder(series_ + QStringLiteral("/Vol 2/extra 2"), {{QStringLiteral("001.jpg")}});
    UseSubfolderSearch();
    search_->SetBatchInterval(0);  // what was found before Vol 2, handed over
    NavigateAndWait(series_);
    backend_->Block(series_ + QStringLiteral("/Vol 2"));
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("extra"));
    const VfsPath extra{series_ + QStringLiteral("/Vol 1/extra"), QString()};
    QTRY_VERIFY(panel_->GetResultStops().contains(extra));
    const QList<VfsPath> stops = panel_->GetResultStops();
    QCOMPARE(stops.size(), 2);  // extra, extras.zip
    const quint64 tag = panel_->KeepSearchForBrowsing();
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->OpenResult(tag, QStringLiteral("extra"), stops, extra);
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetResultCount(), 2);
    backend_->Unblock(series_ + QStringLiteral("/Vol 2"));
    QVERIFY(finished.wait());
    QTRY_COMPARE(navigator_->GetResultCount(), 3);
    QVERIFY(navigator_->IsBrowsingResults());
    QCOMPARE(navigator_->GetResultIndex(), 0);
}

void TestThumbnailPanel::keepSearchForBrowsing_backAndForward_keptEachTime()
{
    // A search of the location alone kept for browsing: shown again coming
    // back, kept again leaving, as often (code review).
    AddSeries();
    NavigateAndWait(series_);
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("vol"));
    const VfsPath vol2{series_ + QStringLiteral("/Vol 2"), QString()};
    const QList<VfsPath> stops = panel_->GetResultStops();
    const quint64 tag = panel_->KeepSearchForBrowsing();
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->OpenResult(tag, QStringLiteral("vol"), stops, vol2);
    QVERIFY(ready.wait());
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QVERIFY(panel_->IsSearchOpen());
    QVERIFY(navigator_->GoForward());
    QVERIFY(ready.wait());
    QVERIFY(navigator_->IsBrowsingResults());
    QVERIFY(navigator_->GoBackToResults());
    QVERIFY(ready.wait());
    QVERIFY(panel_->IsSearchOpen());
    QCOMPARE(panel_->GetFilterText(), QStringLiteral("vol"));
    QCOMPARE(Model()->rowCount(), 2);
}

void TestThumbnailPanel::browsedResults_foldersLookedIntoLater_theyFollow()
{
    // A result opened while the folders below the levels are looked into:
    // they are looked into still, and those with pictures browsed too (code
    // review).
    AddSeries();
    backend_->AddFolder(series_ + QStringLiteral("/Vol 1"),
                        {{QStringLiteral("extra"), NodeKind::Folder},
                         {QStringLiteral("extra set"), NodeKind::Folder},
                         {QStringLiteral("001.jpg")}});
    backend_->AddFolder(series_ + QStringLiteral("/Vol 1/extra set"),
                        {{QStringLiteral("001.jpg")}});
    UseSubfolderSearch();
    UseFolderImagesCheck();
    panel_->SetSearchLevels(1);
    NavigateAndWait(series_);
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::All, true});
    panel_->OpenSearch();
    QVERIFY(finished.wait());
    backend_->Block(series_ + QStringLiteral("/Vol 1/extra set"));
    panel_->SetFilterText(QStringLiteral("extra"));
    const VfsPath extra{series_ + QStringLiteral("/Vol 1/extra"), QString()};
    QTRY_VERIFY(panel_->GetResultStops().contains(extra));
    QVERIFY(panel_->IsLookingIntoFolders());  // extra set waits
    const QList<VfsPath> stops = panel_->GetResultStops();
    QCOMPARE(stops.size(), 2);  // extra, extras.zip
    const quint64 tag = panel_->KeepSearchForBrowsing();
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->OpenResult(tag, QStringLiteral("extra"), stops, extra);
    QVERIFY(ready.wait());
    backend_->Unblock(series_ + QStringLiteral("/Vol 1/extra set"));
    QTRY_COMPARE(navigator_->GetResultCount(), 3);
    QCOMPARE(navigator_->GetResultIndex(), 0);
}

void TestThumbnailPanel::browsedResults_folderSearchLookedIntoLater_theyFollow()
{
    // So for a search of the location alone (code review).
    backend_->AddFolder(QStringLiteral("D:/c/ex"), {{QStringLiteral("set 1"), NodeKind::Folder},
                                                    {QStringLiteral("set 2"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/ex/set 1"), {{QStringLiteral("001.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/c/ex/set 2"), {{QStringLiteral("001.jpg")}});
    UseFolderImagesCheck();
    NavigateAndWait(QStringLiteral("D:/c/ex"));
    backend_->Block(QStringLiteral("D:/c/ex/set 2"));
    panel_->SetSearchOptions(SearchOptions{false, SearchKind::All, true});
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("set"));
    const VfsPath first{QStringLiteral("D:/c/ex/set 1"), QString()};
    QTRY_COMPARE(panel_->GetResultStops(), QList<VfsPath>{first});
    const quint64 tag = panel_->KeepSearchForBrowsing();
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->OpenResult(tag, QStringLiteral("set"), panel_->GetResultStops(), first);
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetResultCount(), 1);
    backend_->Unblock(QStringLiteral("D:/c/ex/set 2"));
    QTRY_COMPARE(navigator_->GetResultCount(), 2);
}

void TestThumbnailPanel::subfolderSearch_typed_showsWhatWasFoundWithItsFolder()
{
    // 設計重點 2.4: in the order of the results, folders and archives first;
    // under each name the folder it is in, the location's name for those in
    // it; the cells a line taller for it.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    const int height = List()->gridSize().height();
    SearchSubfolders(QStringLiteral("extra"));
    QVERIFY(panel_->IsShowingSubfolderResults());
    QVERIFY(IsShowingList());
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extra", "extras.zip", "extra 01.jpg", "extra 02.jpg", "extra 03.jpg"}));
    QCOMPARE(Folders(), (QStringList{"Vol 1", "series", "Vol 1", "Vol 1/extra", "Vol 2"}));
    QCOMPARE(Model()->GetNodes().at(3).path,
             (VfsPath{series_ + QStringLiteral("/Vol 1/extra/extra 02.jpg"), QString()}));
    QCOMPARE(Model()->GetNodes().at(1).kind, NodeKind::Archive);
    QCOMPARE(
        List()->gridSize().height(),
        height + QFontMetrics(panel_->findChild<ThumbnailDelegate*>()->NameFont(panel_->font()))
                     .lineSpacing());
    QCOMPARE(panel_->GetShownNodes().size(), 5);
}

void TestThumbnailPanel::subfolderSearch_kind_filtersTheResults()
{
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    const int listed = backend_->GetListCount();
    KindCombo()->setCurrentIndex(1);  // images
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extra 01.jpg", "extra 02.jpg", "extra 03.jpg"}));
    KindCombo()->setCurrentIndex(2);  // folders and archives
    QCOMPARE(Names(Model()->GetNodes()), (QStringList{"extra", "extras.zip"}));
    QCOMPARE(backend_->GetListCount(), listed);  // not walked again
}

void TestThumbnailPanel::subfolderSearch_foldersAndArchives_walkedForThemOnlyAgainForAll()
{
    // M29-10: searching folders and archives, the walk keeps them only;
    // images wanted, walked again for all; and back, that walk kept, all of
    // it found.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::FoldersAndArchives});
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("extra"));
    QVERIFY(finished.wait());
    QVERIFY(search_->IsContainersOnly());
    QCOMPARE(search_->GetItems().size(), 4);  // Vol 1, Vol 2, extras.zip, extra
    QCOMPARE(Names(Model()->GetNodes()), (QStringList{"extra", "extras.zip"}));
    KindCombo()->setCurrentIndex(0);  // all
    QVERIFY(finished.wait());
    QVERIFY(!search_->IsContainersOnly());
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extra", "extras.zip", "extra 01.jpg", "extra 02.jpg", "extra 03.jpg"}));
    const int listed = backend_->GetListCount();
    KindCombo()->setCurrentIndex(2);  // folders and archives
    QCOMPARE(Names(Model()->GetNodes()), (QStringList{"extra", "extras.zip"}));
    QCOMPARE(backend_->GetListCount(), listed);  // not walked again
    KindCombo()->setCurrentIndex(1);             // images
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extra 01.jpg", "extra 02.jpg", "extra 03.jpg"}));
    QCOMPARE(backend_->GetListCount(), listed);
}

void TestThumbnailPanel::subfolderSearch_allStoppedAtTheLimit_foldersAndArchivesWalkedFurther()
{
    // M29-10: the walk of all stopped at the limit; for folders and archives,
    // walked again counting them only, further.
    AddSeries();
    UseSubfolderSearch();
    search_->SetMaxItems(4);  // the series' four: Vol 1 not walked
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    QVERIFY(search_->IsPartial());
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    KindCombo()->setCurrentIndex(2);  // folders and archives
    QVERIFY(finished.wait());
    QVERIFY(search_->IsContainersOnly());
    QVERIFY(!search_->IsPartial());
    QCOMPARE(Names(Model()->GetNodes()), (QStringList{"extra", "extras.zip"}));
}

void TestThumbnailPanel::subfolderSearch_relistReachesTheLimit_foldersAndArchivesWalkedAgain()
{
    // Code review: the walk of all, found to the end, kept for folders and
    // archives; listed again after a file operation, it reaches the limit:
    // walked again for them, counting those only.
    AddSeries();
    UseSubfolderSearch();
    search_->SetMaxItems(10);  // the series' ten, all of them
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    QVERIFY(!search_->IsPartial());
    const int listed = backend_->GetListCount();
    KindCombo()->setCurrentIndex(2);             // folders and archives
    QCOMPARE(backend_->GetListCount(), listed);  // kept, as found to the end
    QVERIFY(!search_->IsContainersOnly());
    backend_->AddFolder(series_, {{QStringLiteral("Vol 1"), NodeKind::Folder},
                                  {QStringLiteral("Vol 2"), NodeKind::Folder},
                                  {QStringLiteral("extras.zip"), NodeKind::Archive},
                                  {QStringLiteral("cover.jpg")},
                                  {QStringLiteral("back.jpg")}});
    QSignalSpy changed(search_.get(), &SubfolderSearch::Changed);
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    search_->Relist({series_});
    QVERIFY(changed.wait());
    QVERIFY(finished.wait());
    QVERIFY(search_->IsContainersOnly());
    QVERIFY(!search_->IsPartial());
    QCOMPARE(Names(Model()->GetNodes()), (QStringList{"extra", "extras.zip"}));
}

void TestThumbnailPanel::subfolderSearch_noneFoundStoppedAtTheLimit_theMessageSaysSo()
{
    // M29-20: none found in what the walk found up to the limit: where the
    // results would be, that some deeper folders were not searched.
    AddSeries();
    UseSubfolderSearch();
    search_->SetMaxItems(4);
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("zzz"));
    QVERIFY(search_->IsPartial());
    QCOMPARE(Message()->text(),
             QStringLiteral("No names contain \"zzz\"\n") + ThumbnailPanel::LimitNotice());
    // Found to the end: as before.
    panel_->CloseSearch();
    search_->SetMaxItems(100);
    SearchSubfolders(QStringLiteral("zzz"));
    QVERIFY(!search_->IsPartial());
    QCOMPARE(Message()->text(), QStringLiteral("No names contain \"zzz\""));
}

void TestThumbnailPanel::subfolderSearch_noText_showsTheLocationsItems()
{
    // 設計重點 2.2: no text, the location as it is; the walk kept for the
    // next text.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    const int height = List()->gridSize().height();
    SearchSubfolders(QStringLiteral("extra"));
    const int listed = backend_->GetListCount();
    panel_->SetFilterText(QString());
    QVERIFY(!panel_->IsShowingSubfolderResults());
    QVERIFY(panel_->IsSearchingSubfolders());
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extras.zip", "Vol 1", "Vol 2", "cover.jpg"}));
    QCOMPARE(Folders(), (QStringList{"", "", "", ""}));
    QCOMPARE(List()->gridSize().height(), height);
    panel_->SetFilterText(QStringLiteral("001"));
    QCOMPARE(Names(Model()->GetNodes()), (QStringList{"001.jpg", "001.jpg"}));
    QCOMPARE(Folders(), (QStringList{"Vol 1", "Vol 2"}));
    QCOMPARE(backend_->GetListCount(), listed);  // typing does not walk again
}

void TestThumbnailPanel::subfolderSearch_toggleLitWithTheBarOpen_walksAndPutOutDropsIt()
{
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("extra"));
    QVERIFY(!panel_->IsSearchingSubfolders());
    QCOMPARE(Names(Model()->GetNodes()), QStringList{QStringLiteral("extras.zip")});
    QCheckBox* subfolders = SearchCheck("searchSubfoldersCheck");
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    QSignalSpy filter_changed(panel_.get(), &ThumbnailPanel::FilterChanged);
    subfolders->click();
    QVERIFY(panel_->IsSearchingSubfolders());
    QVERIFY(search_->IsRunning());
    QVERIFY(filter_changed.count() >= 1);
    QVERIFY(finished.wait());
    QCOMPARE(Model()->rowCount(), 5);
    // Put out: the location searched alone again, what was found forgotten.
    subfolders->click();
    QVERIFY(!panel_->IsSearchingSubfolders());
    QVERIFY(!search_->IsStarted());
    QCOMPARE(Names(Model()->GetNodes()), QStringList{QStringLiteral("extras.zip")});
    QCOMPARE(Folders(), QStringList{QString()});
}

void TestThumbnailPanel::subfolderSearch_barOpenedWithTheToggleOut_doesNotWalk()
{
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    QVERIFY(!panel_->IsSearchingSubfolders());  // the bar closed: not yet
    panel_->SetSearchOptions(SearchOptions{false, SearchKind::All});
    panel_->OpenSearch();
    QVERIFY(!panel_->IsSearchingSubfolders());
    QVERIFY(!search_->IsStarted());
}

void TestThumbnailPanel::subfolderSearch_closedOrLeft_stopsOnlyWhenClosed()
{
    // 設計重點 2.3: Esc or closing the bar stops the walk; going elsewhere
    // keeps it, for coming back (設計重點 2.7).
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    backend_->Block(series_ + QStringLiteral("/Vol 2"));
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("extra"));
    QVERIFY(search_->IsRunning());
    panel_->CloseSearch();
    QVERIFY(!panel_->IsSearchingSubfolders());
    QVERIFY(!search_->IsRunning());
    QVERIFY(!search_->IsStarted());
    QCOMPARE(Model()->rowCount(), 4);  // the location's items
    // Another location: not shown there, the walk going on.
    panel_->OpenSearch();
    QVERIFY(panel_->IsSearchingSubfolders());
    NavigateAndWait(work_);
    QVERIFY(!panel_->IsSearchingSubfolders());
    QVERIFY(!panel_->IsSearchOpen());
    QVERIFY(search_->IsStarted());
    QVERIFY(search_->IsRunning());
}

void TestThumbnailPanel::subfolderSearch_whileWalking_saysSearchingThenNothingFound()
{
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    backend_->Block(series_ + QStringLiteral("/Vol 2"));
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("xyz"));
    QVERIFY(!IsShowingList());
    QCOMPARE(Message()->text(), QStringLiteral("Searching…"));
    backend_->Unblock(series_ + QStringLiteral("/Vol 2"));
    QVERIFY(finished.wait());
    QCOMPARE(Message()->text(), QStringLiteral("No names contain \"xyz\""));
}

void TestThumbnailPanel::subfolderSearch_sortedAgain_resultsFollowWithoutWalking()
{
    // 設計重點 2.7: another sort orders what was found.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    const int listed = backend_->GetListCount();
    QSignalSpy ordered(search_.get(), &SubfolderSearch::Ordered);
    navigator_->SetSortOptions(SortOptions{SortKey::Name, true});
    QVERIFY(ordered.count() == 1 || ordered.wait());
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extras.zip", "extra", "extra 03.jpg", "extra 02.jpg", "extra 01.jpg"}));
    QCOMPARE(backend_->GetListCount(), listed);  // sorted in memory, not walked again
}

void TestThumbnailPanel::subfolderSearch_manyResults_shownOnceTypingPauses()
{
    // 設計重點 2.2: more than 10,000 results are shown once typing pauses
    // (0.2 s); fewer at once.
    QList<FakeBackend::Entry> pages;
    for (int i = 0; i <= 10'000; ++i) {
        pages.append({QStringLiteral("p%1.jpg").arg(i)});
    }
    backend_->AddFolder(QStringLiteral("D:/c/huge"), {{QStringLiteral("all"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/huge/all"), pages);
    UseSubfolderSearch();
    NavigateAndWait(QStringLiteral("D:/c/huge"));
    SearchSubfolders(QStringLiteral("p1"));
    const int few = Model()->rowCount();
    QCOMPARE(few, 1 + 10 + 100 + 1000 + 1);  // p1, p10-p19, p100-p199, p1000-p1999, p10000
    panel_->SetFilterText(QStringLiteral("p"));
    QCOMPARE(Model()->rowCount(), few);  // not yet
    QTRY_COMPARE(Model()->rowCount(), 10'001);
    panel_->SetFilterText(QStringLiteral("p2"));
    QCOMPARE(Model()->rowCount(), 1 + 10 + 100 + 1000);  // at once
}

void TestThumbnailPanel::subfolderSearch_moreFoundWhileScrolled_keepsTheItemAtTheTop()
{
    // 設計重點 2.2: batches found while walking do not move the view.
    QList<FakeBackend::Entry> pages;
    for (int i = 1; i <= 120; ++i) {
        pages.append({QStringLiteral("x%1.jpg").arg(i, 3, 10, QLatin1Char('0'))});
    }
    backend_->AddFolder(QStringLiteral("D:/c/two"), {{QStringLiteral("A"), NodeKind::Folder},
                                                     {QStringLiteral("B"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/two/A"), pages);
    backend_->AddFolder(QStringLiteral("D:/c/two/B"), {{QStringLiteral("a.jpg")}});
    backend_->Block(QStringLiteral("D:/c/two/B"));
    UseSubfolderSearch();
    search_->SetBatchInterval(0);
    NavigateAndWait(QStringLiteral("D:/c/two"));
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("jpg"));
    QTRY_COMPARE(Model()->rowCount(), 120);  // A's
    List()->scrollTo(Model()->index(60), QAbstractItemView::PositionAtTop);
    List()->verticalScrollBar()->setValue(List()->verticalScrollBar()->value() + 7);
    // The first column's at the top: beside the items is empty space (M29-04).
    const QModelIndex top =
        List()->indexAt(QPoint(List()->visualRect(Model()->index(0)).center().x(), 0));
    QVERIFY(top.isValid());
    const VfsPath path = Model()->GetNode(top.row())->path;
    const int offset = List()->visualRect(top).top();
    QCOMPARE(offset, -7);
    backend_->Unblock(QStringLiteral("D:/c/two/B"));
    QVERIFY(finished.wait());
    QTRY_COMPARE(Model()->rowCount(), 121);
    QCOMPARE(Model()->GetNode(0)->name, QStringLiteral("a.jpg"));  // before them
    // The item at the top stays there, in the row it moved to.
    QCOMPARE(List()->visualRect(Model()->index(Model()->FindRow(path))).top(), offset);
}

void TestThumbnailPanel::subfolderSearch_levels_goAsFarDownAsSet()
{
    AddSeries();
    UseSubfolderSearch();
    panel_->SetSearchLevels(1);
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extra", "extras.zip", "extra 01.jpg", "extra 03.jpg"}));
    QCOMPARE(search_->GetLevels(), 1);
}

void TestThumbnailPanel::subfolderSearch_back_shownAgainAsLeftWithoutWalking()
{
    // 設計重點 2.7, 2.8: a result opened, then back: the bar, the text, the
    // results, the selection and the scroll as they were, not walked again.
    QList<FakeBackend::Entry> pages;
    for (int i = 1; i <= 120; ++i) {
        pages.append({QStringLiteral("x%1.jpg").arg(i, 3, 10, QLatin1Char('0'))});
    }
    backend_->AddFolder(QStringLiteral("D:/c/two"), {{QStringLiteral("A"), NodeKind::Folder},
                                                     {QStringLiteral("B"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/two/A"), pages);
    backend_->AddFolder(QStringLiteral("D:/c/two/B"), {{QStringLiteral("x.jpg")}});
    UseSubfolderSearch();
    NavigateAndWait(QStringLiteral("D:/c/two"));
    SearchSubfolders(QStringLiteral("x"));
    QCOMPARE(Model()->rowCount(), 121);
    List()->scrollTo(Model()->index(90), QAbstractItemView::PositionAtTop);
    const int scroll = List()->verticalScrollBar()->value();
    QVERIFY(scroll > 0);
    const VfsPath opened = Model()->GetNode(91)->path;
    List()->selectionModel()->setCurrentIndex(Model()->index(91),
                                              QItemSelectionModel::ClearAndSelect);
    const int listed = backend_->GetListCount();
    NavigateAndWait(QStringLiteral("D:/c/two/A"), opened);  // as the image opened
    QVERIFY(!panel_->IsSearchOpen());
    QVERIFY(!panel_->IsSearchingSubfolders());
    QCOMPARE(Model()->rowCount(), 120);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QVERIFY(panel_->IsSearchOpen());
    QCOMPARE(panel_->GetFilterText(), QStringLiteral("x"));
    QCOMPARE(panel_->GetSearchField()->text(), QStringLiteral("x"));
    QVERIFY(panel_->GetSearchOptions().subfolders);
    QVERIFY(panel_->IsShowingSubfolderResults());
    QCOMPARE(Model()->rowCount(), 121);
    QCOMPARE(panel_->GetCurrentNode()->path, opened);
    QCOMPARE(panel_->GetSelectedNodes().size(), 1);
    QCOMPARE(List()->verticalScrollBar()->value(), scroll);
    QCOMPARE(backend_->GetListCount(), listed + 2);  // A, then the location: not walked
    QVERIFY(!search_->IsRunning());
}

void TestThumbnailPanel::subfolderSearch_backAndForward_shownAgainEachTime()
{
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    NavigateAndWait(series_ + QStringLiteral("/Vol 1/extra"));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    for (int i = 0; i < 2; ++i) {
        QVERIFY(navigator_->GoBack());
        QVERIFY(ready.wait());
        QVERIFY(panel_->IsShowingSubfolderResults());
        QCOMPARE(Model()->rowCount(), 5);
        QVERIFY(navigator_->GoForward());
        QVERIFY(ready.wait());
        QVERIFY(!panel_->IsSearchOpen());
        QCOMPARE(Names(Model()->GetNodes()), QStringList{QStringLiteral("extra 02.jpg")});
    }
}

void TestThumbnailPanel::subfolderSearch_backAfterAnotherSearch_walkedAgain()
{
    // 設計重點 2.7: only the latest search's items are kept; an earlier one
    // is walked again, its text and toggles as they were.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    NavigateAndWait(series_ + QStringLiteral("/Vol 1"));
    SearchSubfolders(QStringLiteral("001"));
    QCOMPARE(search_->GetRoot(), (VfsPath{series_ + QStringLiteral("/Vol 1"), QString()}));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QCOMPARE(panel_->GetFilterText(), QStringLiteral("extra"));
    QCOMPARE(search_->GetRoot(), (VfsPath{series_, QString()}));
    QVERIFY(finished.count() == 1 || finished.wait());
    QCOMPARE(Model()->rowCount(), 5);
}

void TestThumbnailPanel::subfolderSearch_closedThenLeft_notShownAgain()
{
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    panel_->CloseSearch();
    NavigateAndWait(series_ + QStringLiteral("/Vol 1"));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QVERIFY(!panel_->IsSearchOpen());
    QVERIFY(!panel_->IsSearchingSubfolders());
    QCOMPARE(Model()->rowCount(), 4);
}

void TestThumbnailPanel::subfolderSearch_sameFolderOpenedAgain_notShownAgain()
{
    // From a bookmark or the reading history: another visit, not back.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    NavigateAndWait(series_ + QStringLiteral("/Vol 1"));
    NavigateAndWait(series_);
    QVERIFY(!panel_->IsSearchOpen());
    QVERIFY(!panel_->IsShowingSubfolderResults());
    QCOMPARE(Model()->rowCount(), 4);
}

void TestThumbnailPanel::subfolderSearch_leftWhileWalking_walkGoesOn()
{
    // A result opened before the walk ends: it goes on, for coming back.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    backend_->Block(series_ + QStringLiteral("/Vol 2"));
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("extra"));
    NavigateAndWait(series_ + QStringLiteral("/Vol 1"));
    QVERIFY(search_->IsRunning());
    backend_->Unblock(series_ + QStringLiteral("/Vol 2"));
    QVERIFY(finished.wait());
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extra", "001.jpg", "extra 01.jpg"}));  // Vol 1's, untouched
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    const int listed = backend_->GetListCount();
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QCOMPARE(Model()->rowCount(), 5);
    QCOMPARE(backend_->GetListCount(), listed + 1);  // the location only
}

void TestThumbnailPanel::refreshSubfolderSearch_walksAgainKeepingTheView()
{
    // F5 while showing the results (設計重點 2.7): what changed is found.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    const VfsPath kept = Model()->GetNodes().at(2).path;
    List()->selectionModel()->setCurrentIndex(Model()->index(2),
                                              QItemSelectionModel::ClearAndSelect);
    backend_->AddFolder(series_ + QStringLiteral("/Vol 2"), {{QStringLiteral("extra 03.jpg")},
                                                             {QStringLiteral("extra 04.jpg")},
                                                             {QStringLiteral("001.jpg")}});
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    panel_->RefreshSubfolderSearch();
    QVERIFY(search_->IsRunning());
    QVERIFY(finished.wait());
    QCOMPARE(Model()->rowCount(), 6);
    QCOMPARE(panel_->GetCurrentNode()->path, kept);
    QCOMPARE(panel_->GetSelectedNodes().size(), 1);
}

void TestThumbnailPanel::refreshSubfolderSearch_parked_walkedAgainComingBack()
{
    // Not showing them (the hidden items shown or not): what is kept for
    // going back is walked again then.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    NavigateAndWait(series_ + QStringLiteral("/Vol 1"));
    panel_->RefreshSubfolderSearch();
    QVERIFY(!search_->IsStarted());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QVERIFY(panel_->IsShowingSubfolderResults());
    QVERIFY(finished.count() == 1 || finished.wait());
    QCOMPARE(Model()->rowCount(), 5);
}

void TestThumbnailPanel::setSearchLevels_changed_walksAgain()
{
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    QCOMPARE(Model()->rowCount(), 5);
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    panel_->SetSearchLevels(1);
    QVERIFY(search_->IsRunning());
    QVERIFY(finished.wait());
    QCOMPARE(Model()->rowCount(), 4);  // not in Vol 1/extra
    panel_->SetSearchLevels(1);        // the same: nothing
    QVERIFY(!search_->IsRunning());
}

void TestThumbnailPanel::subfolderSearch_renamed_followsTheNewNameSelected()
{
    // 設計重點 2.7: a file operation's change shown at once; the item renamed
    // still selected, by its new name.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    List()->selectionModel()->setCurrentIndex(Model()->index(2),  // extra 01.jpg in Vol 1
                                              QItemSelectionModel::ClearAndSelect);
    backend_->AddFolder(series_ + QStringLiteral("/Vol 1"),
                        {{QStringLiteral("extra"), NodeKind::Folder},
                         {QStringLiteral("extra 1.jpg")},
                         {QStringLiteral("001.jpg")}});
    const VfsPath renamed{series_ + QStringLiteral("/Vol 1/extra 1.jpg"), QString()};
    panel_->RenamePaths(series_ + QStringLiteral("/Vol 1/extra 01.jpg"), renamed.host);
    QSignalSpy changed(search_.get(), &SubfolderSearch::Changed);
    search_->Relist({series_ + QStringLiteral("/Vol 1")});
    QVERIFY(changed.wait());
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extra", "extras.zip", "extra 1.jpg", "extra 02.jpg", "extra 03.jpg"}));
    QCOMPARE(panel_->GetCurrentNode()->path, renamed);
    QCOMPARE(panel_->GetSelectedNodes().size(), 1);
}

void TestThumbnailPanel::subfolderSearch_deleted_theOneInItsPlaceSelected()
{
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    List()->selectionModel()->setCurrentIndex(Model()->index(3),  // extra 02.jpg
                                              QItemSelectionModel::ClearAndSelect);
    backend_->AddFolder(series_ + QStringLiteral("/Vol 1/extra"), {});
    QSignalSpy changed(search_.get(), &SubfolderSearch::Changed);
    search_->Relist({series_ + QStringLiteral("/Vol 1/extra")});
    QVERIFY(changed.wait());
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extra", "extras.zip", "extra 01.jpg", "extra 03.jpg"}));
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("extra 03.jpg"));
    QCOMPARE(panel_->GetSelectedNodes().size(), 1);
}

void TestThumbnailPanel::subfolderSearch_renamedWhileLeft_selectedByTheNewNameComingBack()
{
    // Renamed in its folder, opened from the results: what was found and
    // the selection kept for coming back follow.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    const QString from = series_ + QStringLiteral("/Vol 1/extra 01.jpg");
    panel_->SelectItems(QList<VfsPath>{VfsPath{from, QString()}});
    NavigateAndWait(series_ + QStringLiteral("/Vol 1"));
    backend_->AddFolder(series_ + QStringLiteral("/Vol 1"),
                        {{QStringLiteral("extra"), NodeKind::Folder},
                         {QStringLiteral("extra 1.jpg")},
                         {QStringLiteral("001.jpg")}});
    const VfsPath renamed{series_ + QStringLiteral("/Vol 1/extra 1.jpg"), QString()};
    panel_->RenamePaths(from, renamed.host);
    QSignalSpy changed(search_.get(), &SubfolderSearch::Changed);
    search_->Relist({series_ + QStringLiteral("/Vol 1")});
    QVERIFY(changed.wait());
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QVERIFY(panel_->IsShowingSubfolderResults());
    QCOMPARE(panel_->GetCurrentNode()->path, renamed);
    QCOMPARE(panel_->GetSelectedNodes().size(), 1);
}

void TestThumbnailPanel::grouped_aGroupForEachFolderInTheTreesOrder()
{
    // The location's first, then the tree's order; in each, the results'
    // order; no folder under the names (the headers say it).
    AddSeries();
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    NavigateAndWait(series_);
    const int height = List()->gridSize().height();
    SearchSubfolders(QStringLiteral("extra"));
    QVERIFY(panel_->IsGrouped());
    QCOMPARE(panel_->GetGroupCount(), 4);
    QCOMPARE(panel_->GetGroupFolder(0), (VfsPath{series_, QString()}));
    QCOMPARE(panel_->GetGroupFolder(1), (VfsPath{series_ + QStringLiteral("/Vol 1"), QString()}));
    QCOMPARE(panel_->GetGroupFolder(2),
             (VfsPath{series_ + QStringLiteral("/Vol 1/extra"), QString()}));
    QCOMPARE(panel_->GetGroupFolder(3), (VfsPath{series_ + QStringLiteral("/Vol 2"), QString()}));
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extras.zip", "extra", "extra 01.jpg", "extra 02.jpg", "extra 03.jpg"}));
    QCOMPARE(List()->gridSize().height(), height);
    // Each header above its items, the next group below them.
    for (int group = 0; group < 4; ++group) {
        QVERIFY(!panel_->GetGroupHeaderRect(group).isEmpty());
    }
    QVERIFY(panel_->GetGroupHeaderRect(0).bottom() <= List()->visualRect(Model()->index(0)).top());
    QVERIFY(List()->visualRect(Model()->index(0)).bottom() < panel_->GetGroupHeaderRect(1).top());
    QVERIFY(panel_->GetGroupHeaderRect(1).bottom() <= List()->visualRect(Model()->index(1)).top());
    QCOMPARE(List()->visualRect(Model()->index(1)).top(),
             List()->visualRect(Model()->index(2)).top());  // a row, side by side
    QCOMPARE(List()->indexAt(panel_->GetGroupHeaderRect(1).center()), QModelIndex());
    QCOMPARE(List()->indexAt(List()->visualRect(Model()->index(3)).center()).row(), 3);
    // Not grouped: the list, as before.
    panel_->SetSearchGrouping(SearchGrouping{false, false});
    QVERIFY(!panel_->IsGrouped());
    QCOMPARE(panel_->GetGroupCount(), 0);
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extra", "extras.zip", "extra 01.jpg", "extra 02.jpg", "extra 03.jpg"}));
}

void TestThumbnailPanel::grouped_items_inTheMiddleOfTheirCells()
{
    // M29-04: as the list's own layout places them.
    AddSeries();
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    NavigateAndWait(series_);
    panel_->resize(600, 480);
    SearchSubfolders(QStringLiteral("extra"));
    QVERIFY(panel_->IsGrouped());
    QTRY_VERIFY(List()->gridSize().width() >= 212 + 20);
    // extra and extra 01.jpg, side by side in their group.
    const QRect left = List()->visualRect(Model()->index(1));
    const QRect right = List()->visualRect(Model()->index(2));
    QCOMPARE(left.top(), right.top());
    QCOMPARE(left.width(), panel_->GetCellSize().width());
    QCOMPARE(left.left(), (List()->gridSize().width() - 212) / 2);
    QCOMPARE(right.left(), left.left() + List()->gridSize().width());
    QVERIFY(!List()->indexAt(QPoint(left.right() + 5, left.center().y())).isValid());
}

void TestThumbnailPanel::grouped_descending_theGroupsReversed()
{
    AddSeries();
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{true, true});
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    QCOMPARE(panel_->GetGroupFolder(0), (VfsPath{series_ + QStringLiteral("/Vol 2"), QString()}));
    QCOMPARE(panel_->GetGroupFolder(3), (VfsPath{series_, QString()}));
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{"extra 03.jpg", "extra 02.jpg", "extra", "extra 01.jpg", "extras.zip"}));
}

void TestThumbnailPanel::grouped_headerClicked_foldsAndUnfolds()
{
    AddSeries();
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    const int next = panel_->GetGroupHeaderRect(2).top();
    QSignalSpy selection_changed(panel_.get(), &ThumbnailPanel::SelectionChanged);
    QTest::mouseClick(List()->viewport(), Qt::LeftButton, {},
                      panel_->GetGroupHeaderRect(1).center());
    QVERIFY(panel_->IsGroupFolded(1));
    QVERIFY(List()->isRowHidden(1));
    QVERIFY(List()->isRowHidden(2));
    QVERIFY(!List()->isRowHidden(3));
    QVERIFY(panel_->GetGroupHeaderRect(2).top() < next);  // moved up
    QVERIFY(selection_changed.count() >= 1);
    QTest::mouseClick(List()->viewport(), Qt::LeftButton, {},
                      panel_->GetGroupHeaderRect(1).center());
    QVERIFY(!panel_->IsGroupFolded(1));
    QVERIFY(!List()->isRowHidden(1));
    QCOMPARE(panel_->GetGroupHeaderRect(2).top(), next);
    QVERIFY(panel_->GetSelectedNodes().isEmpty());  // a header is not an item
}

void TestThumbnailPanel::grouped_folded_arrowKeysSelectAllAndRangesPassItBy()
{
    // 設計重點 2.5: what cannot be seen is not deleted or moved with the rest.
    AddSeries();
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    ActivatePanel();
    panel_->SetGroupFolded(1, true);             // extra, extra 01.jpg
    List()->setCurrentIndex(Model()->index(0));  // extras.zip
    QTest::keyClick(List(), Qt::Key_Down);
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("extra 02.jpg"));
    panel_->SelectAll();
    QCOMPARE(Names(panel_->GetSelectedNodes()),
             (QStringList{"extras.zip", "extra 02.jpg", "extra 03.jpg"}));
    // A range over the folded group, as Shift with a click makes it.
    List()->selectionModel()->select(QItemSelection(Model()->index(0), Model()->index(4)),
                                     QItemSelectionModel::ClearAndSelect);
    QCOMPARE(Names(panel_->GetSelectedNodes()),
             (QStringList{"extras.zip", "extra 02.jpg", "extra 03.jpg"}));
    // Folded while selected: not any more.
    panel_->SetGroupFolded(2, true);
    QCOMPARE(Names(panel_->GetSelectedNodes()), (QStringList{"extras.zip", "extra 03.jpg"}));
}

void TestThumbnailPanel::grouped_folded_notWantedForThumbnails()
{
    AddSeries();
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    QCOMPARE(Names(panel_->GetWantedNodes()).size(), 5);
    panel_->SetGroupFolded(1, true);
    QCOMPARE(Names(panel_->GetWantedNodes()),
             (QStringList{"extras.zip", "extra 02.jpg", "extra 03.jpg"}));
}

void TestThumbnailPanel::grouped_lastGroupFolded_itsHeaderCanBeScrolledTo()
{
    // The view taller than its items: the last headers count too.
    QList<FakeBackend::Entry> pages;
    for (int i = 1; i <= 40; ++i) {
        pages.append({QStringLiteral("x%1.jpg").arg(i, 3, 10, QLatin1Char('0'))});
    }
    backend_->AddFolder(QStringLiteral("D:/c/two"), {{QStringLiteral("A"), NodeKind::Folder},
                                                     {QStringLiteral("B"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/two/A"), pages);
    backend_->AddFolder(QStringLiteral("D:/c/two/B"), pages);
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    NavigateAndWait(QStringLiteral("D:/c/two"));
    SearchSubfolders(QStringLiteral("x"));
    QCOMPARE(panel_->GetGroupCount(), 2);
    panel_->SetGroupFolded(1, true);
    List()->verticalScrollBar()->setValue(List()->verticalScrollBar()->maximum());
    const QRect last = panel_->GetGroupHeaderRect(1);
    QVERIFY(List()->viewport()->rect().contains(last));
}

void TestThumbnailPanel::grouped_headerMenu_expandOnlySelectAndOpen()
{
    AddSeries();
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    const auto trigger = [this](int group, const char* name) {
        const std::unique_ptr<QMenu> menu(panel_->CreateGroupMenu(group, panel_.get()));
        for (QAction* action : menu->actions()) {
            if (action->objectName() == QLatin1String(name)) {
                action->trigger();
                return;
            }
        }
        QFAIL(name);
    };
    {
        const std::unique_ptr<QMenu> menu(panel_->CreateGroupMenu(1, panel_.get()));
        QStringList names;
        for (const QAction* action : menu->actions()) {
            names << (action->isSeparator() ? QStringLiteral("|") : action->objectName());
        }
        QCOMPARE(names,
                 (QStringList{"actionExpandOnlyGroup", "action_thumbnail_mode_expand_all_groups",
                              "action_thumbnail_mode_collapse_all_groups", "|", "actionSelectGroup",
                              "actionOpenGroupFolder"}));
    }
    trigger(1, "action_thumbnail_mode_collapse_all_groups");
    for (int group = 0; group < 4; ++group) {
        QVERIFY(panel_->IsGroupFolded(group));
    }
    trigger(2, "actionExpandOnlyGroup");
    QVERIFY(panel_->IsGroupFolded(1));
    QVERIFY(!panel_->IsGroupFolded(2));
    trigger(0, "action_thumbnail_mode_expand_all_groups");
    QVERIFY(!panel_->IsGroupFolded(1));
    panel_->SetGroupFolded(1, true);
    trigger(1, "actionSelectGroup");  // unfolded first
    QVERIFY(!panel_->IsGroupFolded(1));
    QCOMPARE(Names(panel_->GetSelectedNodes()), (QStringList{"extra", "extra 01.jpg"}));
    // Its folder, the search kept for coming back; the location's own, the
    // search closed.
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    trigger(3, "actionOpenGroupFolder");
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), (VfsPath{series_ + QStringLiteral("/Vol 2"), QString()}));
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QVERIFY(panel_->IsGrouped());
    trigger(0, "actionOpenGroupFolder");
    QVERIFY(!panel_->IsSearchOpen());
    QCOMPARE(navigator_->GetLocation(), (VfsPath{series_, QString()}));
}

void TestThumbnailPanel::grouped_newSearch_unfoldedComingBackAsLeft()
{
    AddSeries();
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    panel_->SetGroupFolded(1, true);
    NavigateAndWait(series_ + QStringLiteral("/Vol 2"));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QVERIFY(panel_->IsGroupFolded(1));  // as left
    QVERIFY(!panel_->IsGroupFolded(0));
    panel_->CloseSearch();
    SearchSubfolders(QStringLiteral("extra"));
    QVERIFY(!panel_->IsGroupFolded(1));  // a new search
}

void TestThumbnailPanel::grouped_itemsInTheView_notDraggedOrDroppedThere()
{
    // Free movement lets QListView drag items and take drops: the panel's
    // drags are its own (M18.3).
    AddSeries();
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    QCOMPARE(List()->movement(), QListView::Free);
    QVERIFY(!List()->dragEnabled());
    QVERIFY(!List()->viewport()->acceptDrops());
    panel_->CloseSearch();
    QCOMPARE(List()->movement(), QListView::Static);
}

void TestThumbnailPanel::groupActions_onlyWhileGrouped()
{
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    QAction* expand = panel_->GetAction(KeyAction::ExpandAllGroups);
    QAction* collapse = panel_->GetAction(KeyAction::CollapseAllGroups);
    QVERIFY(expand != nullptr && collapse != nullptr);
    QCOMPARE(expand->text(), QStringLiteral("E&xpand All"));
    QVERIFY(!expand->isEnabled());
    SearchSubfolders(QStringLiteral("extra"));
    QVERIFY(!expand->isEnabled());  // not grouped
    panel_->SetSearchGrouping(SearchGrouping{});
    QVERIFY(expand->isEnabled());
    QVERIFY(collapse->isEnabled());
    collapse->trigger();
    QVERIFY(panel_->IsGroupFolded(0) && panel_->IsGroupFolded(3));
    expand->trigger();
    QVERIFY(!panel_->IsGroupFolded(0));
    panel_->SetFilterText(QString());  // the location's items
    QVERIFY(!expand->isEnabled());
    QVERIFY(!collapse->isEnabled());
}

void TestThumbnailPanel::subfolderSearch_leftNotGrouped_theNextFoldersCellsWithoutTheLine()
{
    // The folder line of the results not grouped stays with them (code
    // review): elsewhere, the cells as tall as before.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    const int height = List()->gridSize().height();
    SearchSubfolders(QStringLiteral("extra"));
    QVERIFY(List()->gridSize().height() > height);
    NavigateAndWait(series_ + QStringLiteral("/Vol 1"));  // a result opened
    QCOMPARE(List()->gridSize().height(), height);
}

void TestThumbnailPanel::subfolderSearch_restoredAndLeftAgain_keptAsTheLatest()
{
    // The searches kept for going back go by when they were left, the
    // oldest first, not by when they were started (code review).
    QList<FakeBackend::Entry> places;
    for (int i = 0; i <= 21; ++i) {
        const QString name = QStringLiteral("P%1").arg(i, 2, 10, QLatin1Char('0'));
        places.append({name, NodeKind::Folder});
        backend_->AddFolder(QStringLiteral("D:/p/") + name, {{QStringLiteral("x.jpg")}});
    }
    backend_->AddFolder(QStringLiteral("D:/p"), places);
    UseSubfolderSearch();
    // 21 searches, each kept when left: the first one dropped.
    for (int i = 0; i <= 20; ++i) {
        NavigateAndWait(QStringLiteral("D:/p/P%1").arg(i, 2, 10, QLatin1Char('0')));
        SearchSubfolders(QStringLiteral("x"));
    }
    NavigateAndWait(QStringLiteral("D:/p/P21"));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    // Back to P01 (each shown and kept again on the way), then on to P02:
    // P01 left last of all.
    for (int i = 0; i < 20; ++i) {
        QVERIFY(navigator_->GoBack());
        QVERIFY(ready.wait());
    }
    QCOMPARE(navigator_->GetLocation(), (VfsPath{QStringLiteral("D:/p/P01"), QString()}));
    QVERIFY(panel_->IsSearchingSubfolders());
    QVERIFY(navigator_->GoForward());
    QVERIFY(ready.wait());
    // One more search: the oldest left goes (P21's way back, not P01).
    NavigateAndWait(QStringLiteral("D:/p"));
    SearchSubfolders(QStringLiteral("x"));
    NavigateAndWait(QStringLiteral("D:/p/P00"));
    for (int i = 0; i < 2; ++i) {
        QVERIFY(navigator_->GoBack());
        QVERIFY(ready.wait());
    }
    // D:/p, then P02: back to P01 shows its search.
    QVERIFY(navigator_->GoBack());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation(), (VfsPath{QStringLiteral("D:/p/P01"), QString()}));
    QVERIFY(panel_->IsSearchingSubfolders());
    QCOMPARE(panel_->GetFilterText(), QStringLiteral("x"));
}

void TestThumbnailPanel::refreshContainerThumbnails_resultsCovers_madeAgainInTheNewOrder()
{
    // Numbers by value changed while a result's cover is being found: found
    // again in the new order, not kept from the old (code review).
    backend_->AddFolder(QStringLiteral("D:/c/nat"), {{QStringLiteral("sub"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/nat/sub"), {{QStringLiteral("F"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/nat/sub/F"),
                        {{QStringLiteral("10.jpg")}, {QStringLiteral("2.jpg")}});
    backend_->Block(QStringLiteral("D:/c/nat/sub/F"));
    UseSubfolderSearch();
    UseThumbnails();
    NavigateAndWait(QStringLiteral("D:/c/nat"));
    QSignalSpy finished(search_.get(), &SubfolderSearch::Finished);
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("F"));
    backend_->Unblock(QStringLiteral("D:/c/nat/sub/F"));
    QVERIFY(finished.wait());
    // The cover's folder listed for the walk; now held for the cover's job.
    backend_->Block(QStringLiteral("D:/c/nat/sub/F"));
    QTRY_COMPARE(Names(Model()->GetNodes()), QStringList{QStringLiteral("F")});
    const VfsNode folder = Model()->GetNodes().first();
    QTRY_COMPARE(service_->GetJobStage(folder, panel_->GetThumbnailBox()),
                 ThumbnailService::JobStage::Reading);
    service_->SetNumbersByValue(false);  // 10.jpg first now
    panel_->RefreshContainerThumbnails();
    QSignalSpy changed(service_.get(), &ThumbnailService::ThumbnailChanged);
    backend_->Unblock(QStringLiteral("D:/c/nat/sub/F"));
    QTRY_VERIFY(backend_->GetReadCount(QStringLiteral("D:/c/nat/sub/F/10.jpg")) >= 1);
}

// The cells as many in a row as fit at their size, the width left shared
// among them (docs/milestones/M29-search-covers-sort.md, 設計重點 4).
void TestThumbnailPanel::fitCellsToWidth_widthLeft_isSharedAmongTheCells()
{
    NavigateAndWait(slow_and_many_);
    const int width = panel_->GetRowWidth();
    QCOMPARE(panel_->GetCellSize().width(), 212);  // the thumbnails' 200 and padding
    QVERIFY(width % 212 != 0);                     // some left
    const int columns = width / 212;
    QCOMPARE(List()->gridSize(), QSize(width / columns, panel_->GetCellSize().height()));
    QCOMPARE(List()->visualRect(Model()->index(0)).size(), panel_->GetCellSize());  // M29-04
    // As many in a row as fit at their size: none wrapped early.
    QCOMPARE(FirstRowCount(), columns);
    // The thumbnails as large as before.
    QCOMPARE(panel_->GetThumbnailBox(),
             ThumbnailPanel::BoxFor(200, List()->viewport()->devicePixelRatioF()));
}

void TestThumbnailPanel::fitCellsToWidth_resized_followsTheWidth()
{
    NavigateAndWait(slow_and_many_);
    for (const int panel_width : {900, 500, 700}) {
        panel_->resize(panel_width, 480);
        const auto shared = [this] {
            return panel_->GetRowWidth() / std::max(1, panel_->GetRowWidth() / 212);
        };
        QTRY_COMPARE(List()->gridSize().width(), shared());
        QCOMPARE(List()->gridSize().height(), panel_->GetCellSize().height());
        QCOMPARE(List()->visualRect(Model()->index(0)).size(), panel_->GetCellSize());  // M29-04
        QCOMPARE(FirstRowCount(), panel_->GetRowWidth() / 212);
    }
}

void TestThumbnailPanel::fitCellsToWidth_narrowerThanACell_keepsTheCell()
{
    NavigateAndWait(work_);
    panel_->resize(120, 480);  // one column: with the scroll bar too
    QTRY_VERIFY(List()->viewport()->width() < panel_->GetCellSize().width());
    QCOMPARE(List()->gridSize(), panel_->GetCellSize());
}

void TestThumbnailPanel::overlayScrollBar_cellWiderThanTheList_scrollsAcross()
{
    // docs/milestones/M30-startup-history.md, M30-06: a cell wider than the
    // list (the largest thumbnails, a narrow window) is cut off at its
    // right; a scroll bar across the bottom, drawn over them, reaches it.
    NavigateAndWait(work_);
    auto* across =
        List()->findChild<OverlayScrollBar*>(QStringLiteral("overlayHorizontalScrollBar"));
    QVERIFY(across != nullptr);
    QVERIFY(!across->isVisible());  // nothing to scroll across
    panel_->SetThumbnailSize(512);
    panel_->resize(300, panel_->height());
    QTRY_VERIFY(List()->horizontalScrollBar()->maximum() > 0);
    QTRY_VERIFY(across->isVisible());
    QCOMPARE(across->geometry().bottom(), List()->viewport()->geometry().bottom());
    QCOMPARE(across->GetMaximum(), double(List()->horizontalScrollBar()->maximum()));
}

void TestThumbnailPanel::fitCellsToWidth_overlayScrollBar_takesNoRoom()
{
    // docs/milestones/M29.5-tree-jump-redo.md, 設計重點 6.5: the scroll bar is
    // drawn over the thumbnails, Qt's off: the cells use the whole width,
    // the same whether there is something to scroll or not (M29 kept the
    // room of Qt's bar).
    NavigateAndWait(work_);
    QCOMPARE(List()->verticalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
    auto* overlay =
        List()->findChild<OverlayScrollBar*>(QStringLiteral("overlayVerticalScrollBar"));
    QVERIFY(overlay != nullptr);
    panel_->resize(panel_->width(), 1000);  // its two rows in view
    QTRY_COMPARE(List()->verticalScrollBar()->maximum(), 0);
    QVERIFY(!overlay->isVisible());                                    // nothing to scroll
    QCOMPARE(panel_->GetRowWidth(), List()->viewport()->width() - 1);  // as Qt lays it out
    const QSize without = List()->gridSize();
    panel_->resize(panel_->width(), 480);
    NavigateAndWait(slow_and_many_);  // a hundred items
    QTRY_VERIFY(overlay->isVisible());
    QCOMPARE(List()->gridSize(), without);
    QCOMPARE(panel_->GetRowWidth(), List()->viewport()->width() - 1);  // as Qt lays it out
    // Along the thumbnails' right edge, over them.
    const QRect viewport = List()->viewport()->geometry();
    QCOMPARE(overlay->geometry().right(), viewport.right());
    QCOMPARE(overlay->geometry().height(), viewport.height());
}

void TestThumbnailPanel::fitCellsToWidth_items_asWideAsBeforeInTheMiddle()
{
    // M29-04: the items (the box, the thumbnail and the name) as wide as
    // before the cells filled the width, in the middle of their cells; beside
    // them is empty space.
    NavigateAndWait(slow_and_many_);
    panel_->resize(600, 480);
    QTRY_COMPARE(FirstRowCount(), panel_->GetRowWidth() / 212);
    const QSize grid = List()->gridSize();
    QVERIFY2(grid.width() >= 212 + 20, qPrintable(QString::number(grid.width())));
    for (int column = 0; column < FirstRowCount(); ++column) {
        const QRect item = List()->visualRect(Model()->index(column));
        QCOMPARE(item.size(), panel_->GetCellSize());
        QCOMPARE(item.left(), column * grid.width() + (grid.width() - 212) / 2);
    }
    // The thumbnails as large as before.
    QCOMPARE(panel_->GetThumbnailBox(),
             ThumbnailPanel::BoxFor(200, List()->viewport()->devicePixelRatioF()));
}

void TestThumbnailPanel::contextMenu_besideAnItem_isTheEmptySpaces()
{
    // M29-04: the cells wider than their items, beside an item is empty
    // space, as File Explorer's: its menu, a click and a band select none.
    NavigateAndWait(slow_and_many_);
    panel_->resize(600, 480);
    QTRY_COMPARE(FirstRowCount(), panel_->GetRowWidth() / 212);
    const QRect first = List()->visualRect(Model()->index(0));
    const QPoint beside(first.right() + 5, first.center().y());  // before the second
    QVERIFY(!List()->indexAt(beside).isValid());
    List()->selectionModel()->select(Model()->index(0), QItemSelectionModel::ClearAndSelect);
    QSignalSpy requested(panel_.get(), &ThumbnailPanel::ContextMenuRequested);
    QContextMenuEvent event(QContextMenuEvent::Mouse, beside,
                            List()->viewport()->mapToGlobal(beside));
    QApplication::sendEvent(List()->viewport(), &event);
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested[0][1].toBool(), false);
    QVERIFY(panel_->GetSelectedNodes().isEmpty());
    // A click there.
    List()->selectionModel()->select(Model()->index(0), QItemSelectionModel::ClearAndSelect);
    QTest::mouseClick(List()->viewport(), Qt::LeftButton, {}, beside);
    QVERIFY(panel_->GetSelectedNodes().isEmpty());
    // A band there, down the room between the first two columns.
    QTest::mousePress(List()->viewport(), Qt::LeftButton, {}, beside);
    QTest::mouseMove(List()->viewport(), beside + QPoint(4, first.height()));
    QTest::mouseRelease(List()->viewport(), Qt::LeftButton, {}, beside + QPoint(4, first.height()));
    QVERIFY(panel_->GetSelectedNodes().isEmpty());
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

void TestThumbnailPanel::boxFor_screenScale_isThePhysicalSize_data()
{
    QTest::addColumn<int>("size");
    QTest::addColumn<double>("scale");
    QTest::addColumn<QSize>("expected");
    QTest::newRow("100%") << 200 << 1.0 << QSize(200, 200);
    QTest::newRow("125%") << 64 << 1.25 << QSize(80, 80);
    QTest::newRow("150%") << 200 << 1.5 << QSize(300, 300);
    QTest::newRow("175%") << 200 << 1.75 << QSize(350, 350);
    QTest::newRow("200%") << 512 << 2.0 << QSize(1024, 1024);
}

void TestThumbnailPanel::boxFor_screenScale_isThePhysicalSize()
{
    QFETCH(int, size);
    QFETCH(double, scale);
    QFETCH(QSize, expected);
    QCOMPARE(ThumbnailPanel::BoxFor(size, scale), expected);
}

void TestThumbnailPanel::wantedNodes_scrolled_areTheVisibleThenTheNextAndPreviousPages()
{
    UseThumbnails();
    NavigateAndWait(many_);
    List()->verticalScrollBar()->setValue(List()->verticalScrollBar()->maximum() / 2);
    const QList<int> visible = VisibleRows();
    QVERIFY(visible.size() >= 2);
    const int first = visible.first();
    const int last = visible.last();
    const int page = last - first + 1;
    QList<int> expected;
    for (int row = first; row <= last; ++row) {
        expected << row;  // left to right, top to bottom
    }
    for (int row = last + 1; row <= last + page; ++row) {
        expected << row;  // scrolling on
    }
    for (int row = first - 1; row >= first - page; --row) {
        expected << row;  // nearest first
    }
    QList<int> wanted;
    for (const VfsNode& node : panel_->GetWantedNodes()) {
        wanted << Model()->FindRow(node.path);
    }
    QCOMPARE(wanted, expected);
}

void TestThumbnailPanel::thumbnails_shownAfterBeingHidden_areMadeForTheItemsInView()
{
    // Back from the preview mode: the view was hidden while its folder was
    // listed, and asked for nothing.
    UseThumbnails();
    panel_->hide();
    NavigateAndWait(pictures_);
    panel_->show();
    QVERIFY(QTest::qWaitForWindowExposed(panel_.get()));
    QTRY_VERIFY(StateOf(0) != int(ThumbnailModel::ThumbnailState::Loading));
    QCOMPARE(StateOf(0), int(ThumbnailModel::ThumbnailState::Ready));
}

void TestThumbnailPanel::thumbnails_cacheSmallerThanTheScreen_keepsThoseInView()
{
    // The thumbnails' memory at its smallest on a large screen
    // (docs/milestones/M32-performance-settings.md, IMP 的觀察 1): those in
    // view stay, past the limit; room for three of the 64 x 48 thumbnails.
    service_->SetMaxCacheBytes(3 * (64 * 48 * 4 + 256));
    UseThumbnails();
    NavigateAndWait(pictures_);
    const QList<int> rows = VisibleRows();
    QVERIFY(rows.size() > 3);
    for (const int row : rows) {
        QTRY_VERIFY2(StateOf(row) != int(ThumbnailModel::ThumbnailState::Loading),
                     qPrintable(QString::number(row)));
    }
}

void TestThumbnailPanel::currentItem_movedWhileSorting_keptOnceSorted()
{
    // Sorted again in the background (docs/milestones/
    // M32-performance-settings.md, VFS-09): the item made current meanwhile
    // stays current, not the one current when the order changed.
    QList<FakeBackend::Entry> pages;
    for (int i = 0; i < ContentNavigator::kBackgroundSortItems; ++i) {
        pages.append({QStringLiteral("%1.jpg").arg(i, 4, 10, QLatin1Char('0'))});
    }
    const QString folder = root_ + QStringLiteral("thousand");
    backend_->AddFolder(folder, pages);
    NavigateAndWait(folder);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    // As the window does: the current item to select once sorted.
    navigator_->SetSortOptions(SortOptions{SortKey::Name, true}, Model()->GetNode(0)->path);
    List()->setCurrentIndex(Model()->index(3));
    const VfsPath moved = Model()->GetNode(3)->path;
    QVERIFY(ready.wait());
    QCOMPARE(Model()->GetNode(List()->currentIndex().row())->path, moved);
}

void TestThumbnailPanel::thumbnails_firstScreen_areDrawnAndSignalled()
{
    UseThumbnails();
    QSignalSpy first_screen(panel_.get(), &ThumbnailPanel::FirstScreenShown);
    NavigateAndWait(pictures_);
    QVERIFY(first_screen.wait());
    QCOMPARE(first_screen.count(), 1);
    QVERIFY(!panel_->IsFirstScreenPending());
    for (const int row : VisibleRows()) {
        QVERIFY(StateOf(row) != int(ThumbnailModel::ThumbnailState::Loading));
    }
    QCOMPARE(StateOf(0), int(ThumbnailModel::ThumbnailState::Ready));
    QCOMPARE(panel_->GetThumbnailBox(), ThumbnailPanel::BoxFor(200, List()->devicePixelRatioF()));

    // Drawn in the first cell: the 64 x 48 test image, not enlarged, in the
    // middle of the 200 x 200 square below the 6-pixel padding.
    const QRect cell = List()->visualRect(Model()->index(0));
    const QPoint image_corner(cell.left() + (cell.width() - 200) / 2 + 68, cell.top() + 6 + 76);
    const QImage grab = List()->viewport()->grab().toImage();
    const QImage reference = LoadReference(QStringLiteral("reference/pattern-rgb.png"));
    for (const QPoint point : {QPoint(16, 12), QPoint(48, 12), QPoint(16, 36), QPoint(48, 36)}) {
        QCOMPARE(grab.pixelColor(image_corner + point).rgb(), reference.pixelColor(point).rgb());
    }
}

void TestThumbnailPanel::firstScreen_withoutThumbnails_isSignalledAtOnce()
{
    // An empty folder, or one with archives and other files only.
    UseThumbnails();
    QSignalSpy first_screen(panel_.get(), &ThumbnailPanel::FirstScreenShown);
    NavigateAndWait(empty_);
    QTRY_COMPARE(first_screen.count(), 1);
    QVERIFY(!panel_->IsFirstScreenPending());
}

void TestThumbnailPanel::failedThumbnail_isReportedOncePerVisit()
{
    UseThumbnails();
    QSignalSpy failed(panel_.get(), &ThumbnailPanel::ThumbnailFailed);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));
    NavigateAndWait(pictures_);
    QTRY_COMPARE(failed.count(), 1);
    const LoadError error = failed.first().first().value<LoadError>();
    QCOMPARE(error.path, (VfsPath{pictures_ + QStringLiteral("/broken.jpg"), QString()}));
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);

    // Asked again, from the cache: not reported again in the same visit.
    panel_->RequestThumbnails();
    QCOMPARE(failed.count(), 1);

    // Coming back: reported for the new visit, from the cache.
    NavigateAndWait(work_);
    NavigateAndWait(pictures_);
    QTRY_COMPARE(failed.count(), 2);
}

void TestThumbnailPanel::failedThumbnail_fileNotRead_madeAgainTheNextVisit()
{
    // docs/milestones/M29-search-covers-sort.md, M29-13: deleted elsewhere,
    // then put back with its size and date: made again as the folder is
    // opened again; a damaged one is not.
    const QString folder = QStringLiteral("D:/c/gone");
    backend_->AddFolder(folder, {{QStringLiteral("001.png")}});  // not there
    UseThumbnails();
    QSignalSpy failed(panel_.get(), &ThumbnailPanel::ThumbnailFailed);
    NavigateAndWait(folder);
    QTRY_COMPARE(failed.count(), 1);
    QVERIFY(failed.first().first().value<LoadError>().read_error.has_value());
    backend_->AddFile(folder + QStringLiteral("/001.png"),
                      ReadTestImage(QStringLiteral("png/rgb.png")));
    NavigateAndWait(work_);
    NavigateAndWait(folder);
    const VfsNode node = Model()->GetNodes().first();
    QTRY_VERIFY(service_->Find(node, panel_->GetThumbnailBox()) != nullptr &&
                !service_->Find(node, panel_->GetThumbnailBox())->image.isNull());
    QCOMPARE(failed.count(), 1);
}

void TestThumbnailPanel::failedThumbnail_archiveThatCannotBeOpened_isReported()
{
    // For the error list, as a broken image is (M10).
    const QString volumes = QStringLiteral("D:/c/volumes");
    backend_->AddFolder(volumes, {{QStringLiteral("第1卷.zip"), NodeKind::Archive}});
    backend_->SetError(volumes + QStringLiteral("/第1卷.zip"), VfsError::Kind::Corrupt);
    UseThumbnails();
    QSignalSpy failed(panel_.get(), &ThumbnailPanel::ThumbnailFailed);
    NavigateAndWait(volumes);
    QTRY_COMPARE(failed.count(), 1);
    const LoadError error = failed.first().first().value<LoadError>();
    QCOMPARE(error.path, (VfsPath{volumes + QStringLiteral("/第1卷.zip"), QString()}));
    QVERIFY(error.read_error);
    QCOMPARE(error.read_error->kind, VfsError::Kind::Corrupt);
}

void TestThumbnailPanel::failedThumbnail_folderThatCannotBeListed_isReportedAndSaysWhy()
{
    // M10: a folder that cannot be listed is drawn as a folder still, its
    // tooltip says why, and the error list has it; a folder whose cover
    // failed is fine itself.
    const QString shelf = QStringLiteral("D:/c/shelf");
    backend_->AddFolder(shelf, {{QStringLiteral("私人"), NodeKind::Folder},
                                {QStringLiteral("壞的封面"), NodeKind::Folder}});
    backend_->AddFolder(shelf + QStringLiteral("/私人"), {});
    backend_->SetError(shelf + QStringLiteral("/私人"), VfsError::Kind::AccessDenied);
    backend_->AddFolder(shelf + QStringLiteral("/壞的封面"), {{QStringLiteral("001.jpg")}});
    backend_->AddFile(shelf + QStringLiteral("/壞的封面/001.jpg"),
                      ReadTestImage(QStringLiteral("broken/jpeg-corrupt.jpg")));
    UseThumbnails();
    QSignalSpy failed(panel_.get(), &ThumbnailPanel::ThumbnailFailed);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Decode failed")));

    NavigateAndWait(shelf);

    // By name: their order depends on how the system sorts Chinese.
    const VfsPath denied{shelf + QStringLiteral("/私人"), QString()};
    const int denied_row = Model()->FindRow(denied);
    const int broken_cover_row = Model()->FindRow(VfsPath{shelf + QStringLiteral("/壞的封面"), {}});
    QTRY_COMPARE(StateOf(broken_cover_row), int(ThumbnailModel::ThumbnailState::Failed));
    QTRY_COMPARE(failed.count(), 1);
    const LoadError error = failed.first().first().value<LoadError>();
    QCOMPARE(error.path, denied);
    QCOMPARE(StateOf(denied_row), int(ThumbnailModel::ThumbnailState::Failed));
    const QString tooltip = Model()->data(Model()->index(denied_row), Qt::ToolTipRole).toString();
    QVERIFY2(tooltip.contains(QStringLiteral("Access denied")), qPrintable(tooltip));
}

void TestThumbnailPanel::refreshThumbnails_forgetsThemAndTheyAreMadeAgain()
{
    UseThumbnails();
    QSignalSpy first_screen(panel_.get(), &ThumbnailPanel::FirstScreenShown);
    NavigateAndWait(pictures_);
    QVERIFY(first_screen.wait());
    const VfsNode node = *Model()->GetNode(0);
    panel_->RefreshThumbnails();
    QVERIFY(service_->Find(node, panel_->GetThumbnailBox()) == nullptr);
    QCOMPARE(StateOf(0), int(ThumbnailModel::ThumbnailState::Loading));
    navigator_->Refresh();
    QTRY_COMPARE(StateOf(0), int(ThumbnailModel::ThumbnailState::Ready));
}

void TestThumbnailPanel::refreshThumbnails_someItems_onlyTheyAreMadeAgain()
{
    // An archive's cover after another encoding of its names (M17): its
    // thumbnail is made again without listing the folder again; the others
    // are kept.
    UseThumbnails();
    QSignalSpy first_screen(panel_.get(), &ThumbnailPanel::FirstScreenShown);
    NavigateAndWait(pictures_);
    QVERIFY(first_screen.wait());
    QTRY_COMPARE(StateOf(1), int(ThumbnailModel::ThumbnailState::Ready));
    const VfsNode first = *Model()->GetNode(0);
    const VfsNode second = *Model()->GetNode(1);
    panel_->RefreshThumbnails({first});
    QVERIFY(service_->Find(first, panel_->GetThumbnailBox()) == nullptr);
    QVERIFY(service_->Find(second, panel_->GetThumbnailBox()) != nullptr);
    QTRY_COMPARE(StateOf(0), int(ThumbnailModel::ThumbnailState::Ready));
}

void TestThumbnailPanel::setThumbnailSize_otherSize_makesThumbnailsOfThatSize()
{
    UseThumbnails();
    QSignalSpy first_screen(panel_.get(), &ThumbnailPanel::FirstScreenShown);
    NavigateAndWait(pictures_);
    QVERIFY(first_screen.wait());
    panel_->SetThumbnailSize(32);
    QCOMPARE(panel_->GetThumbnailBox(), ThumbnailPanel::BoxFor(32, List()->devicePixelRatioF()));
    QTRY_COMPARE(StateOf(0), int(ThumbnailModel::ThumbnailState::Ready));
    const QImage thumbnail = Model()->index(0).data(ThumbnailModel::ThumbnailRole).value<QImage>();
    QCOMPARE(thumbnail.size(), FitWithin(QSize(64, 48), panel_->GetThumbnailBox()));
}

void TestThumbnailPanel::locationChanged_dropsTheJobsOfThePreviousLocation()
{
    // Both reading threads wait for covers; leaving the folder drops them all.
    UseThumbnails();
    NavigateAndWait(slow_);
    QTRY_COMPARE(service_->GetJobCount(), 4);
    using Stage = ThumbnailService::JobStage;
    QTRY_VERIFY(
        service_->GetJobStage(*Model()->GetNode(0), panel_->GetThumbnailBox()) == Stage::Reading &&
        service_->GetJobStage(*Model()->GetNode(1), panel_->GetThumbnailBox()) == Stage::Reading);
    QSignalSpy location_changed(navigator_.get(), &ContentNavigator::LocationChanged);
    navigator_->Navigate(VfsPath{empty_, QString()});
    QCOMPARE(location_changed.count(), 1);
    QCOMPARE(service_->GetJobCount(), 0);
}

void TestThumbnailPanel::firstScreen_scrolledAwayBeforeItIsMade_endsWithWhatIsLeft()
{
    // Scrolled before the covers in view are found: their jobs are dropped,
    // so the first screen ends without them instead of waiting for ever (and
    // --screenshot with it).
    UseThumbnails();
    QSignalSpy first_screen(panel_.get(), &ThumbnailPanel::FirstScreenShown);
    NavigateAndWait(slow_and_many_);
    QTRY_VERIFY(service_->GetJobCount() > 0);
    QVERIFY(panel_->IsFirstScreenPending());
    List()->verticalScrollBar()->setValue(List()->verticalScrollBar()->maximum());
    QTRY_COMPARE(first_screen.count(), 1);
    QVERIFY(!panel_->IsFirstScreenPending());
}

void TestThumbnailPanel::locationCleared_dropsTheJobsOfThePreviousLocation()
{
    // Back to the prompt: nothing of the previous location keeps working.
    UseThumbnails();
    NavigateAndWait(slow_);
    QTRY_COMPARE(service_->GetJobCount(), 4);
    navigator_->Clear();
    QCOMPARE(service_->GetJobCount(), 0);
}

void TestThumbnailPanel::setFilterText_text_showsTheMatchingItemsInOrder()
{
    NavigateAndWait(work_);
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::FilterChanged);
    panel_->SetFilterText(QStringLiteral("卷"));
    QCOMPARE(changed.count(), 1);
    QVERIFY(panel_->IsFiltered());
    QCOMPARE(panel_->GetFilterText(), QStringLiteral("卷"));
    QVERIFY(IsShowingList());
    const QStringList volumes{QStringLiteral("第1卷"), QStringLiteral("第2卷.zip")};
    QCOMPARE(Names(Model()->GetNodes()), volumes);
    QCOMPARE(Names(panel_->GetShownNodes()), volumes);
    // The navigator keeps them all: the pages of the other modes.
    QCOMPARE(navigator_->GetItems().size(), 4);
}

void TestThumbnailPanel::setFilterText_fullWidthAndSeveralWords_matchAsTheNameFilterDoes()
{
    // Case and width do not count; every word is needed (NameFilter).
    NavigateAndWait(work_);
    panel_->SetFilterText(QStringLiteral("１ 卷"));  // a full-width 1
    QCOMPARE(Names(Model()->GetNodes()), QStringList{QStringLiteral("第1卷")});
    panel_->SetFilterText(QStringLiteral(".JPG"));
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{QStringLiteral("001.jpg"), QStringLiteral("002.jpg")}));
}

void TestThumbnailPanel::setFilterText_empty_showsEveryItem()
{
    NavigateAndWait(work_);
    panel_->SetFilterText(QStringLiteral("卷"));
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::FilterChanged);
    panel_->SetFilterText(QString());
    QCOMPARE(changed.count(), 1);
    QVERIFY(!panel_->IsFiltered());
    QCOMPARE(Model()->rowCount(), 4);
    // Spaces only: no words, every item.
    panel_->SetFilterText(QStringLiteral("  "));
    QVERIFY(!panel_->IsFiltered());
    QCOMPARE(Model()->rowCount(), 4);
}

void TestThumbnailPanel::setFilterText_noMatch_saysSoInPlaceOfTheList()
{
    // docs/milestones/M16.6-thumbnail-search.md, 圖 2.
    NavigateAndWait(work_);
    panel_->SetFilterText(QStringLiteral(" xyz "));
    QVERIFY(!IsShowingList());
    QCOMPARE(Message()->text(), QStringLiteral("No names contain \"xyz\""));
    QVERIFY(!ErrorView()->isVisible());
    QVERIFY(panel_->GetCurrentNode() == nullptr);
    QVERIFY(panel_->GetSelectedNodes().isEmpty());
    panel_->SetFilterText(QStringLiteral("卷"));
    QVERIFY(IsShowingList());
    QCOMPARE(Model()->rowCount(), 2);
}

void TestThumbnailPanel::setFilterText_currentItemStillShown_staysCurrentAndSelected()
{
    NavigateAndWait(many_, VfsPath{many_ + QStringLiteral("/250.jpg"), QString()});
    panel_->SetFilterText(QStringLiteral("25"));
    QCOMPARE(Model()->rowCount(), 13);  // 025, 125, 225, 250 to 259
    QVERIFY(panel_->GetCurrentNode() != nullptr);
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("250.jpg"));
    QCOMPARE(Names(panel_->GetSelectedNodes()), QStringList{QStringLiteral("250.jpg")});
    QVERIFY(IsInView(List()->currentIndex()));
}

void TestThumbnailPanel::setFilterText_currentItemHidden_firstMatchCurrentAtTheTop()
{
    NavigateAndWait(many_, VfsPath{many_ + QStringLiteral("/300.jpg"), QString()});
    QVERIFY(List()->verticalScrollBar()->value() > 0);
    panel_->SetFilterText(QStringLiteral("1"));  // more than a screen of them
    QVERIFY(List()->verticalScrollBar()->maximum() > 0);
    QVERIFY(panel_->GetCurrentNode() != nullptr);
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("001.jpg"));
    QVERIFY(panel_->GetSelectedNodes().isEmpty());  // current, not selected
    QCOMPARE(List()->verticalScrollBar()->value(), 0);
}

void TestThumbnailPanel::selectAll_filtered_selectsTheShownItemsOnly()
{
    NavigateAndWait(work_);
    panel_->SetFilterText(QStringLiteral("卷"));
    panel_->SelectAll();
    QCOMPARE(Names(panel_->GetSelectedNodes()),
             (QStringList{QStringLiteral("第1卷"), QStringLiteral("第2卷.zip")}));
}

void TestThumbnailPanel::itemsReady_sortedAgainWhileFiltered_filtersTheNewOrder()
{
    NavigateAndWait(work_);
    panel_->SetFilterText(QStringLiteral(".jpg"));
    navigator_->SetSortOptions(SortOptions{SortKey::Name, true});  // ItemsReady() at once
    QVERIFY(panel_->IsFiltered());
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{QStringLiteral("002.jpg"), QStringLiteral("001.jpg")}));
}

void TestThumbnailPanel::itemsReady_listedAgainWhileFiltered_filtersTheNewItems()
{
    // Refreshed (F5), or listed again after a file operation: the same search.
    NavigateAndWait(work_);
    panel_->SetFilterText(QStringLiteral("卷"));
    backend_->AddFolder(work_, {{QStringLiteral("第1卷"), NodeKind::Folder},
                                {QStringLiteral("第2卷.zip"), NodeKind::Archive},
                                {QStringLiteral("第3卷"), NodeKind::Folder},
                                {QStringLiteral("001.jpg"), NodeKind::Image}});
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh();
    QVERIFY(ready.wait());
    QVERIFY(panel_->IsFiltered());
    QCOMPARE(Names(Model()->GetNodes()),
             (QStringList{QStringLiteral("第1卷"), QStringLiteral("第2卷.zip"),
                          QStringLiteral("第3卷")}));
}

void TestThumbnailPanel::itemsReady_selectionHiddenBySearch_clearsTheSearch()
{
    // An item to select once listed again (renamed, pasted) is seen.
    NavigateAndWait(work_);
    panel_->SetFilterText(QStringLiteral("卷"));
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::FilterChanged);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Refresh(VfsPath{work_ + QStringLiteral("/002.jpg"), QString()});
    QVERIFY(ready.wait());
    QCOMPARE(changed.count(), 1);
    QVERIFY(!panel_->IsFiltered());
    QVERIFY(panel_->GetFilterText().isEmpty());
    QCOMPARE(Model()->rowCount(), 4);
    QVERIFY(panel_->GetCurrentNode() != nullptr);
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("002.jpg"));
    QCOMPARE(Names(panel_->GetSelectedNodes()), QStringList{QStringLiteral("002.jpg")});
}

void TestThumbnailPanel::locationChanged_filtered_clearsTheSearch()
{
    // docs/milestones/M16.6-thumbnail-search.md, 換位置時.
    NavigateAndWait(work_);
    panel_->SetFilterText(QStringLiteral("卷"));
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::FilterChanged);
    NavigateAndWait(many_);
    QCOMPARE(changed.count(), 1);
    QVERIFY(!panel_->IsFiltered());
    QVERIFY(panel_->GetFilterText().isEmpty());
    QCOMPARE(Model()->rowCount(), 300);
}

void TestThumbnailPanel::selectItems_hiddenBySearch_clearsTheSearchAndSelectsThem()
{
    // The page left in the preview mode, what was pasted: seen.
    NavigateAndWait(work_);
    panel_->SetFilterText(QStringLiteral("卷"));
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::FilterChanged);
    panel_->SelectItems(QList<VfsPath>{VfsPath{work_ + QStringLiteral("/001.jpg"), QString()}});
    QCOMPARE(changed.count(), 1);
    QVERIFY(!panel_->IsFiltered());
    QCOMPARE(Model()->rowCount(), 4);
    QVERIFY(panel_->GetCurrentNode() != nullptr);
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("001.jpg"));
    QCOMPARE(Names(panel_->GetSelectedNodes()), QStringList{QStringLiteral("001.jpg")});
}

void TestThumbnailPanel::selectItems_shownBySearch_keepsTheSearch()
{
    NavigateAndWait(work_);
    panel_->SetFilterText(QStringLiteral("卷"));
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::FilterChanged);
    panel_->SelectItems(QList<VfsPath>{VfsPath{work_ + QStringLiteral("/第2卷.zip"), QString()}});
    QCOMPARE(changed.count(), 0);
    QVERIFY(panel_->IsFiltered());
    QCOMPARE(Model()->rowCount(), 2);
    QCOMPARE(Names(panel_->GetSelectedNodes()), QStringList{QStringLiteral("第2卷.zip")});
}

void TestThumbnailPanel::searchAction_ctrlF_opensTheBarAtTheTopRight()
{
    // docs/milestones/M16.6-thumbnail-search.md, 圖 1: hidden until Ctrl+F,
    // then over the thumbnails at their top right, left of the scroll bar,
    // 12 pixels in (as the toasts).
    NavigateAndWait(many_);
    ActivatePanel();
    QTRY_VERIFY(List()->verticalScrollBar()->maximum() > 0);  // laid out
    QVERIFY(!panel_->IsSearchOpen());
    QVERIFY(!Bar()->isVisible());
    QTest::keyClick(List(), Qt::Key_F, Qt::ControlModifier);
    QVERIFY(panel_->IsSearchOpen());
    QVERIFY(Bar()->isVisible());
    QTRY_VERIFY(SearchField()->hasFocus());
    const QRect area = ViewportArea();
    QCOMPARE(Bar()->geometry().top(), area.top() + 12);
    QCOMPARE(Bar()->geometry().right(), area.right() - 12);
    // Left of the scroll bar drawn over the thumbnails (M29.5), wide too.
    auto* overlay =
        List()->findChild<OverlayScrollBar*>(QStringLiteral("overlayVerticalScrollBar"));
    const int lane = overlay->width() - OverlayScrollBar::kInset - OverlayScrollBar::kWideWidth;
    QVERIFY(Bar()->geometry().right() < overlay->mapTo(panel_.get(), QPoint(lane, 0)).x());
    QCOMPARE(Bar()->width(), Bar()->GetPreferredWidth());
}

void TestThumbnailPanel::searchBar_typed_filtersTheItems()
{
    NavigateAndWait(many_);
    panel_->OpenSearch();
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::FilterChanged);
    QTest::keyClicks(SearchField(), QStringLiteral("25"));
    QCOMPARE(changed.count(), 2);  // at each key
    QCOMPARE(panel_->GetFilterText(), QStringLiteral("25"));
    QCOMPARE(Model()->rowCount(), 13);
}

void TestThumbnailPanel::searchBar_enter_firstItemFoundGetsTheKeys()
{
    // docs/milestones/M16.6-thumbnail-search.md, 搜尋列中的按鍵: Enter opens
    // nothing from the bar; the next one opens the item.
    NavigateAndWait(many_, VfsPath{many_ + QStringLiteral("/300.jpg"), QString()});
    ActivatePanel();
    QSignalSpy activated(panel_.get(), &ThumbnailPanel::ItemActivated);
    panel_->OpenSearch();
    QTest::keyClicks(SearchField(), QStringLiteral("25"));
    QTest::keyClick(SearchField(), Qt::Key_Return);
    QTRY_VERIFY(List()->hasFocus());
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("025.jpg"));
    QCOMPARE(Names(panel_->GetSelectedNodes()), QStringList{QStringLiteral("025.jpg")});
    QVERIFY(panel_->IsSearchOpen());  // the bar stays, and the search
    QVERIFY(panel_->IsFiltered());
    QCOMPARE(activated.count(), 0);
    // Down is the history's (docs/milestones/M29-search-covers-sort.md,
    // 設計重點 2.6): the keys stay in the bar.
    List()->setCurrentIndex(Model()->index(3));
    panel_->OpenSearch();
    QTRY_VERIFY(SearchField()->hasFocus());
    QTest::keyClick(SearchField(), Qt::Key_Down);
    QVERIFY(SearchField()->hasFocus());
    QCOMPARE(List()->currentIndex().row(), 3);
    QCOMPARE(activated.count(), 0);
}

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.6: what goes in the
// search history.
void TestThumbnailPanel::searchUsed_enterOrAnItemOpened_toldWithTheText()
{
    NavigateAndWait(many_);
    ActivatePanel();
    QSignalSpy used(panel_.get(), &ThumbnailPanel::SearchUsed);
    panel_->OpenSearch();
    QTest::keyClick(SearchField(), Qt::Key_Return);  // no text: nothing
    QCOMPARE(used.count(), 0);
    QTest::keyClicks(SearchField(), QStringLiteral("25"));
    QCOMPARE(used.count(), 0);  // typing: not yet
    QTest::keyClick(SearchField(), Qt::Key_Return);
    QCOMPARE(used.count(), 1);
    QCOMPARE(used.last().at(0).toString(), QStringLiteral("25"));
    panel_->ActivateCurrent();  // a result opened
    QCOMPARE(used.count(), 2);
    QCOMPARE(used.last().at(0).toString(), QStringLiteral("25"));
    // Nothing searched for: opening tells nothing.
    panel_->CloseSearch();
    panel_->ActivateCurrent();
    QCOMPARE(used.count(), 2);
    // The bar's history set from outside.
    panel_->SetSearchHistory({QStringLiteral("25"), QStringLiteral("1")});
    panel_->OpenSearch();
    QTest::keyClick(SearchField(), Qt::Key_Up);
    QCOMPARE(panel_->GetFilterText(), QStringLiteral("25"));
}

void TestThumbnailPanel::searchUsed_typingPaused_keptTypedOnInItsPlace()
{
    // docs/milestones/M29-search-covers-sort.md, M29-06: typing paused, the
    // text is kept; typed on from it, the longer one takes its place.
    NavigateAndWait(many_);
    ActivatePanel();
    QSignalSpy used(panel_.get(), &ThumbnailPanel::SearchUsed);
    panel_->OpenSearch();
    QTest::keyClicks(SearchField(), QStringLiteral("2"));
    QCOMPARE(used.count(), 0);  // not at once
    QVERIFY(used.wait(5000));
    QCOMPARE(used.last().at(0).toString(), QStringLiteral("2"));
    QCOMPARE(used.last().at(1).toString(), QString());
    panel_->SetSearchHistory({QStringLiteral("2")});  // as the window gives it
    QTest::keyClicks(SearchField(), QStringLiteral("5"));
    QVERIFY(used.wait(5000));
    QCOMPARE(used.last().at(0).toString(), QStringLiteral("25"));
    QCOMPARE(used.last().at(1).toString(), QStringLiteral("2"));
    // Back to one kept before this search: not replaced.
    panel_->SetSearchHistory({QStringLiteral("25"), QStringLiteral("9")});
    QTest::keyClick(SearchField(), Qt::Key_Backspace);
    QTest::keyClick(SearchField(), Qt::Key_Backspace);
    QTest::keyClicks(SearchField(), QStringLiteral("9"));
    QVERIFY(used.wait(5000));
    QCOMPARE(used.last().at(0).toString(), QStringLiteral("9"));
    QTest::keyClicks(SearchField(), QStringLiteral("0"));
    QVERIFY(used.wait(5000));
    QCOMPARE(used.last().at(0).toString(), QStringLiteral("90"));
    QCOMPARE(used.last().at(1).toString(), QString());  // 9 was there before
}

void TestThumbnailPanel::searchUsed_fieldLeftOrClosed_keptAtOnceOrNot()
{
    // The field left for the items: kept at once. The bar closed: nothing.
    NavigateAndWait(many_);
    ActivatePanel();
    QSignalSpy used(panel_.get(), &ThumbnailPanel::SearchUsed);
    panel_->OpenSearch();
    QTest::keyClicks(SearchField(), QStringLiteral("25"));
    List()->setFocus(Qt::MouseFocusReason);
    QTRY_COMPARE(used.count(), 1);
    QCOMPARE(used.last().at(0).toString(), QStringLiteral("25"));
    QVERIFY(!used.wait(1500));  // not again as typing paused
    panel_->OpenSearch();
    QTest::keyClicks(SearchField(), QStringLiteral("7"));
    QTest::keyClick(SearchField(), Qt::Key_Escape);
    QVERIFY(!panel_->IsSearchOpen());
    QVERIFY(!used.wait(1500));
    QCOMPARE(used.count(), 1);
}

void TestThumbnailPanel::searchUsed_enterThenTypedOn_notReplaced()
{
    // Code review: a text searched with Enter (or by opening a result) is
    // kept as it is; only one kept as typing paused gives way.
    NavigateAndWait(many_);
    ActivatePanel();
    QSignalSpy used(panel_.get(), &ThumbnailPanel::SearchUsed);
    panel_->OpenSearch();
    QTest::keyClicks(SearchField(), QStringLiteral("2"));
    QTest::keyClick(SearchField(), Qt::Key_Return);
    QCOMPARE(used.count(), 1);
    panel_->SetSearchHistory({QStringLiteral("2")});
    SearchField()->setFocus();
    QTest::keyClicks(SearchField(), QStringLiteral("5"));
    QVERIFY(used.wait(5000));
    QCOMPARE(used.last().at(0).toString(), QStringLiteral("25"));
    QCOMPARE(used.last().at(1).toString(), QString());
    // Kept as typing paused, then with Enter: kept as it is too.
    QTest::keyClicks(SearchField(), QStringLiteral("3"));
    QVERIFY(used.wait(5000));
    QCOMPARE(used.last().at(0).toString(), QStringLiteral("253"));
    QTest::keyClick(SearchField(), Qt::Key_Return);
    SearchField()->setFocus();
    QTest::keyClicks(SearchField(), QStringLiteral("4"));
    QVERIFY(used.wait(5000));
    QCOMPARE(used.last().at(0).toString(), QStringLiteral("2534"));
    QCOMPARE(used.last().at(1).toString(), QString());
}

void TestThumbnailPanel::searchUsed_historySteppedSoonAfterTyping_notKept()
{
    // Code review: Up within the second after typing goes through the
    // history; the entry shown is not kept for the pause, which would put it
    // first and start the history over.
    NavigateAndWait(many_);
    ActivatePanel();
    panel_->SetSearchHistory({QStringLiteral("9"), QStringLiteral("1")});
    QSignalSpy used(panel_.get(), &ThumbnailPanel::SearchUsed);
    panel_->OpenSearch();
    QTest::keyClicks(SearchField(), QStringLiteral("25"));
    QTest::keyClick(SearchField(), Qt::Key_Up);
    QCOMPARE(panel_->GetFilterText(), QStringLiteral("9"));
    QVERIFY(!used.wait(1500));
    QTest::keyClick(SearchField(), Qt::Key_Up);
    QCOMPARE(panel_->GetFilterText(), QStringLiteral("1"));
    QTest::keyClick(SearchField(), Qt::Key_Down);
    QTest::keyClick(SearchField(), Qt::Key_Down);
    QCOMPARE(panel_->GetFilterText(), QStringLiteral("25"));
}

void TestThumbnailPanel::searchBar_enterWithNothingFound_keysStayInTheBar()
{
    NavigateAndWait(many_);
    ActivatePanel();
    panel_->OpenSearch();
    QTest::keyClicks(SearchField(), QStringLiteral("xyz"));
    QTest::keyClick(SearchField(), Qt::Key_Return);
    QVERIFY(SearchField()->hasFocus());
    QVERIFY(panel_->IsSearchOpen());
}

void TestThumbnailPanel::searchBar_escapeOrCloseButton_closesItAndShowsEveryItem()
{
    NavigateAndWait(work_);
    ActivatePanel();
    panel_->OpenSearch();
    SearchField()->insert(QStringLiteral("卷"));  // as an input method commits it
    QCOMPARE(Model()->rowCount(), 2);
    QSignalSpy changed(panel_.get(), &ThumbnailPanel::FilterChanged);
    QTest::keyClick(SearchField(), Qt::Key_Escape);
    QCOMPARE(changed.count(), 1);
    QVERIFY(!panel_->IsSearchOpen());
    QVERIFY(!panel_->IsFiltered());
    QVERIFY(SearchField()->text().isEmpty());
    QCOMPARE(Model()->rowCount(), 4);
    QTRY_VERIFY(List()->hasFocus());
    // Its ×, the same.
    panel_->OpenSearch();
    SearchField()->insert(QStringLiteral("卷"));
    QTest::mouseClick(Bar()->findChild<QToolButton*>(QStringLiteral("searchCloseButton")),
                      Qt::LeftButton);
    QCOMPARE(changed.count(), 3);  // typed, then closed
    QVERIFY(!panel_->IsSearchOpen());
    QVERIFY(!panel_->IsFiltered());
    QCOMPARE(Model()->rowCount(), 4);
    QTRY_VERIFY(List()->hasFocus());
}

void TestThumbnailPanel::searchBar_openedAgain_hasItsTextSelected()
{
    NavigateAndWait(work_);
    ActivatePanel();
    panel_->OpenSearch();
    SearchField()->insert(QStringLiteral("卷"));
    QTest::keyClick(SearchField(), Qt::Key_Return);
    QTRY_VERIFY(List()->hasFocus());
    QTest::keyClick(List(), Qt::Key_F, Qt::ControlModifier);
    QTRY_VERIFY(SearchField()->hasFocus());
    QCOMPARE(SearchField()->selectedText(), QStringLiteral("卷"));  // typed over
    QVERIFY(panel_->IsFiltered());
}

void TestThumbnailPanel::searchBar_locationChanged_closesIt()
{
    // docs/milestones/M16.6-thumbnail-search.md, 換位置時: an empty bar too.
    NavigateAndWait(work_);
    panel_->OpenSearch();
    SearchField()->insert(QStringLiteral("卷"));
    NavigateAndWait(many_);
    QVERIFY(!panel_->IsSearchOpen());
    QVERIFY(SearchField()->text().isEmpty());
    panel_->OpenSearch();
    NavigateAndWait(work_);
    QVERIFY(!panel_->IsSearchOpen());
}

void TestThumbnailPanel::searchBar_itemToSelectHidden_closesIt()
{
    NavigateAndWait(work_);
    panel_->OpenSearch();
    SearchField()->insert(QStringLiteral("卷"));
    panel_->SelectItems(QList<VfsPath>{VfsPath{work_ + QStringLiteral("/001.jpg"), QString()}});
    QVERIFY(!panel_->IsSearchOpen());
    QVERIFY(SearchField()->text().isEmpty());
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("001.jpg"));
}

void TestThumbnailPanel::searchBar_nothingFound_staysOverTheMessage()
{
    // docs/milestones/M16.6-thumbnail-search.md, 圖 2: at the panel's top
    // right then, with no scroll bar.
    NavigateAndWait(many_);
    panel_->OpenSearch();
    QTest::keyClicks(SearchField(), QStringLiteral("xyz"));
    QVERIFY(!IsShowingList());
    QVERIFY(Bar()->isVisible());
    QCOMPARE(Bar()->geometry().top(), 12);
    QCOMPARE(Bar()->geometry().right(), panel_->rect().right() - 12);
    QWidget* on_top = panel_->childAt(Bar()->geometry().center());
    QVERIFY(on_top == Bar() || Bar()->isAncestorOf(on_top));
}

void TestThumbnailPanel::searchBar_narrowView_fitsInIt()
{
    NavigateAndWait(work_);
    panel_->OpenSearch();
    panel_->resize(120, 480);
    QTRY_VERIFY(Bar()->width() <= ViewportArea().width() - 24);
    QVERIFY(Bar()->geometry().left() >= ViewportArea().left() + 12);
    QCOMPARE(Bar()->geometry().right(), ViewportArea().right() - 12);
}

void TestThumbnailPanel::setFilterText_fromOutside_showsTheBarWithTheText()
{
    // The bar shows what is searched for.
    NavigateAndWait(work_);
    panel_->SetFilterText(QStringLiteral("卷"));
    QVERIFY(panel_->IsSearchOpen());
    QCOMPARE(SearchField()->text(), QStringLiteral("卷"));
}

void TestThumbnailPanel::refreshThumbnails_whileSearching_forgetsTheHiddenItemsToo()
{
    // F5 while searching: those the search hides are made again too, once
    // shown (M16.6 code review).
    UseThumbnails();
    QSignalSpy first_screen(panel_.get(), &ThumbnailPanel::FirstScreenShown);
    NavigateAndWait(pictures_);
    QVERIFY(first_screen.wait());
    const VfsNode hidden = *Model()->GetNode(1);  // 02.png
    QVERIFY(service_->Find(hidden, panel_->GetThumbnailBox()) != nullptr);
    panel_->SetFilterText(QStringLiteral("01"));
    QCOMPARE(Model()->rowCount(), 1);
    panel_->RefreshThumbnails();
    QVERIFY(service_->Find(hidden, panel_->GetThumbnailBox()) == nullptr);
}

void TestThumbnailPanel::itemsReady_searchTypedWhileANewLocationIsListed_keepsTheSearch()
{
    // Gone up, the folder left is selected once listed: a search typed
    // meanwhile that hides it stays (M16.6 code review), the first item found
    // current instead.
    NavigateAndWait(work_);
    backend_->Block(root_);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(navigator_->GoUp());
    panel_->OpenSearch();
    SearchField()->insert(QStringLiteral("many"));
    backend_->Unblock(root_);
    QVERIFY(ready.wait());
    QVERIFY(panel_->IsSearchOpen());
    QVERIFY(panel_->IsFiltered());
    QCOMPARE(Names(Model()->GetNodes()), QStringList{QStringLiteral("many")});
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("many"));
}

void TestThumbnailPanel::setFilterText_textLikeHtml_saidAsTyped()
{
    // In the message, the text typed as it is, not as HTML (M16.6 code review).
    NavigateAndWait(work_);
    panel_->SetFilterText(QStringLiteral("<b>x"));
    QVERIFY(!IsShowingList());
    QCOMPARE(Message()->textFormat(), Qt::PlainText);
    QCOMPARE(Message()->text(), QStringLiteral("No names contain \"<b>x\""));
}

void TestThumbnailPanel::drag_onASelectedItem_asksToDragTheSelection()
{
    // M18.3: pressed on a selected item and moved, the selected items are
    // dragged (the main window starts the program's drag), not a band.
    NavigateAndWait(work_);
    QSignalSpy drag(panel_.get(), &ThumbnailPanel::DragRequested);
    QWidget* viewport = List()->viewport();
    const int a = RowOf(QStringLiteral("001.jpg"));
    const int b = RowOf(QStringLiteral("002.jpg"));
    QTest::mouseClick(viewport, Qt::LeftButton, {}, CenterOf(a));
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::ControlModifier, CenterOf(b));
    QTest::mousePress(viewport, Qt::LeftButton, {}, CenterOf(b));
    const QPoint moved = CenterOf(b) + QPoint(QApplication::startDragDistance() + 2, 0);
    QTest::mouseMove(viewport, moved);
    QCOMPARE(drag.count(), 1);
    QCOMPARE(Names(drag.at(0).at(0).value<QList<VfsNode>>()),
             (QStringList{QStringLiteral("001.jpg"), QStringLiteral("002.jpg")}));
    QVERIFY(!drag.at(0).at(1).value<QPixmap>().isNull());
    QCOMPARE(drag.at(0).at(2).toPoint(), viewport->mapToGlobal(moved));
    // On and let go: the drag's, the selection kept.
    QTest::mouseMove(viewport, CenterOf(a));
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, CenterOf(a));
    QCOMPARE(drag.count(), 1);
    QCOMPARE(SelectedNames(), (QStringList{QStringLiteral("001.jpg"), QStringLiteral("002.jpg")}));
}

void TestThumbnailPanel::drag_onAnUnselectedItem_selectsItAloneAndAsksToDragIt()
{
    NavigateAndWait(work_);
    QSignalSpy drag(panel_.get(), &ThumbnailPanel::DragRequested);
    QWidget* viewport = List()->viewport();
    const int a = RowOf(QStringLiteral("001.jpg"));
    const int b = RowOf(QStringLiteral("002.jpg"));
    QTest::mouseClick(viewport, Qt::LeftButton, {}, CenterOf(a));
    QTest::mousePress(viewport, Qt::LeftButton, {}, CenterOf(b));
    QTest::mouseMove(viewport, CenterOf(b) + QPoint(QApplication::startDragDistance() + 2, 0));
    QCOMPARE(drag.count(), 1);
    QCOMPARE(Names(drag.at(0).at(0).value<QList<VfsNode>>()),
             QStringList{QStringLiteral("002.jpg")});
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("002.jpg")});
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, CenterOf(b));
}

void TestThumbnailPanel::drag_onTheEmptySpace_selectsWithABandAsBefore()
{
    NavigateAndWait(work_);
    QSignalSpy drag(panel_.get(), &ThumbnailPanel::DragRequested);
    QWidget* viewport = List()->viewport();
    const QPoint empty(viewport->width() - 5, viewport->height() - 5);
    QVERIFY(!List()->indexAt(empty).isValid());
    QTest::mousePress(viewport, Qt::LeftButton, {}, empty);
    QTest::mouseMove(viewport, CenterOf(0));
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, CenterOf(0));
    QCOMPARE(drag.count(), 0);
    QVERIFY(panel_->HasSelection());
}

void TestThumbnailPanel::dragOver_aFolder_takesItAndShowsItAsTheTarget()
{
    // A folder of the file system: framed while the drag is over it.
    NavigateAndWait(work_);
    const int folder = RowOf(QStringLiteral("第1卷"));
    const auto is_target = [this](int row) {
        return Model()->index(row).data(ThumbnailModel::DropTargetRole).toBool();
    };
    const auto data = ItemsData({VfsPath{work_ + QStringLiteral("/001.jpg"), QString()}});
    QCOMPARE(panel_->DragOver(*data, GlobalOf(folder)), DropAnswer::Take);
    QVERIFY(is_target(folder));
    QCOMPARE(panel_->DragOver(*data, GlobalOf(RowOf(QStringLiteral("002.jpg")))),
             DropAnswer::Refuse);
    QVERIFY(!is_target(folder));
    QCOMPARE(panel_->DragOver(*data, GlobalOf(folder)), DropAnswer::Take);
    panel_->DragLeft();
    QVERIFY(!is_target(folder));
}

void TestThumbnailPanel::dragOver_notAFolderOfTheFileSystem_takesNothing()
{
    // Not an image, an archive (it cannot be written to): they refuse them.
    // The empty space, a folder dragged itself, and other data: nothing there
    // for them (M18.3-02: the arrow, not the forbidden cursor).
    NavigateAndWait(work_);
    const auto data = ItemsData({VfsPath{work_ + QStringLiteral("/001.jpg"), QString()}});
    QCOMPARE(panel_->DragOver(*data, GlobalOf(RowOf(QStringLiteral("002.jpg")))),
             DropAnswer::Refuse);
    QCOMPARE(panel_->DragOver(*data, GlobalOf(RowOf(QStringLiteral("第2卷.zip")))),
             DropAnswer::Refuse);
    QWidget* viewport = List()->viewport();
    QCOMPARE(panel_->DragOver(*data, viewport->mapToGlobal(
                                         QPoint(viewport->width() - 5, viewport->height() - 5))),
             DropAnswer::None);
    const auto itself = ItemsData({VfsPath{work_ + QStringLiteral("/第1卷"), QString()}});
    QCOMPARE(panel_->DragOver(*itself, GlobalOf(RowOf(QStringLiteral("第1卷")))), DropAnswer::None);
    QMimeData other;
    other.setData(QStringLiteral("application/x-tsuzuku-bookmark"), QByteArrayLiteral("1:2"));
    QCOMPARE(panel_->DragOver(other, GlobalOf(RowOf(QStringLiteral("第1卷")))), DropAnswer::None);
    panel_->DragLeft();
}

void TestThumbnailPanel::dragOver_itemsInAnArchiveOrMovingOff_takesNothing()
{
    // Items in an archive cannot be moved; while another file operation
    // runs, nothing is (SetMoveEnabled()).
    NavigateAndWait(work_);
    const QPoint on_folder = GlobalOf(RowOf(QStringLiteral("第1卷")));
    const auto in_archive =
        ItemsData({VfsPath{work_ + QStringLiteral("/第2卷.zip"), QStringLiteral("001.jpg")}});
    QCOMPARE(panel_->DragOver(*in_archive, on_folder), DropAnswer::Refuse);
    const auto data = ItemsData({VfsPath{work_ + QStringLiteral("/001.jpg"), QString()}});
    panel_->SetMoveEnabled(false);
    QCOMPARE(panel_->DragOver(*data, on_folder), DropAnswer::Refuse);
    panel_->SetMoveEnabled(true);
    QCOMPARE(panel_->DragOver(*data, on_folder), DropAnswer::Take);
    panel_->DragLeft();
}

void TestThumbnailPanel::dragOver_itemsFromElsewhere_notWhereTheyAreOrNotMovable()
{
    // docs/milestones/M28.5-left-bar.md, M28.5-19 (the folder tree's items):
    // one from elsewhere goes into a folder here; not into the folder it is
    // in, nor into one inside it (the location dragged: every folder here
    // is); marked not movable, refused there. Let go where refused, told.
    NavigateAndWait(work_);
    const QPoint on_folder = GlobalOf(RowOf(QStringLiteral("第1卷")));
    const VfsPath elsewhere{QDir::tempPath() + QStringLiteral("/elsewhere/特典"), QString()};
    QCOMPARE(panel_->DragOver(*ItemsData({elsewhere}), on_folder), DropAnswer::Take);
    QCOMPARE(
        panel_->DragOver(*ItemsData({VfsPath{work_ + QStringLiteral("/第1卷/特典"), QString()}}),
                         on_folder),
        DropAnswer::Refuse);
    QCOMPARE(panel_->DragOver(*ItemsData({VfsPath{work_, QString()}}), on_folder),
             DropAnswer::Refuse);
    const auto fixed = ItemsData({elsewhere});
    ThumbnailModel::MarkNotMovable(fixed.get());
    QVERIFY(!ThumbnailModel::IsMovable(fixed.get()));
    QCOMPARE(ThumbnailModel::PathsOf(fixed.get()), QList<VfsPath>{elsewhere});
    QCOMPARE(panel_->DragOver(*fixed, on_folder), DropAnswer::Refuse);
    QVERIFY(!Model()
                 ->index(RowOf(QStringLiteral("第1卷")))
                 .data(ThumbnailModel::DropTargetRole)
                 .toBool());
    QSignalSpy move(panel_.get(), &ThumbnailPanel::MoveRequested);
    QSignalSpy refused(panel_.get(), &ThumbnailPanel::MoveRefused);
    panel_->DragLeft();
    panel_->DropRefused(*fixed, on_folder);
    QCOMPARE(refused.count(), 1);
    QCOMPARE(refused.at(0).at(0).value<QList<VfsPath>>(), QList<VfsPath>{elsewhere});
    QCOMPARE(move.count(), 0);
}

void TestThumbnailPanel::drop_onAFolder_asksToMoveTheItemsThere()
{
    NavigateAndWait(work_);
    QSignalSpy move(panel_.get(), &ThumbnailPanel::MoveRequested);
    const QList<VfsPath> items{{work_ + QStringLiteral("/001.jpg"), QString()},
                               {work_ + QStringLiteral("/002.jpg"), QString()}};
    const auto data = ItemsData(items);
    const int folder = RowOf(QStringLiteral("第1卷"));
    QCOMPARE(panel_->DragOver(*data, GlobalOf(folder)), DropAnswer::Take);
    panel_->Drop(*data, GlobalOf(folder));
    QCOMPARE(move.count(), 1);
    QCOMPARE(move.at(0).at(0).value<QList<VfsPath>>(), items);
    QCOMPARE(move.at(0).at(1).value<VfsPath>(),
             (VfsPath{work_ + QStringLiteral("/第1卷"), QString()}));
    QVERIFY(!Model()->index(folder).data(ThumbnailModel::DropTargetRole).toBool());
}

void TestThumbnailPanel::dragOver_nearTheBottomEdge_scrollsDown()
{
    // To reach the folders further down, as the file explorer.
    NavigateAndWait(many_);
    QScrollBar* bar = List()->verticalScrollBar();
    QCOMPARE(bar->value(), 0);
    const auto data = ItemsData({VfsPath{many_ + QStringLiteral("/001.jpg"), QString()}});
    QWidget* viewport = List()->viewport();
    panel_->DragOver(*data,
                     viewport->mapToGlobal(QPoint(viewport->width() / 2, viewport->height() - 2)));
    QTRY_VERIFY(bar->value() > 0);
    panel_->DragLeft();
}

void TestThumbnailPanel::drag_firstSelectedScrolledAway_theImageIsThePressedItems()
{
    // All selected, the first scrolled out of view: the image is the item
    // pressed, in view (review of M18.3).
    NavigateAndWait(many_);
    panel_->SelectAll();
    QScrollBar* bar = List()->verticalScrollBar();
    bar->setValue(bar->maximum());
    QVERIFY(!List()->viewport()->rect().intersects(List()->visualRect(Model()->index(0))));
    QSignalSpy drag(panel_.get(), &ThumbnailPanel::DragRequested);
    QWidget* viewport = List()->viewport();
    const int last = Model()->rowCount() - 1;
    QTest::mousePress(viewport, Qt::LeftButton, {}, CenterOf(last));
    QTest::mouseMove(viewport,
                     CenterOf(last) + QPoint(0, -(QApplication::startDragDistance() + 2)));
    QCOMPARE(drag.count(), 1);
    QCOMPARE(drag.at(0).at(0).value<QList<VfsNode>>().size(), qsizetype(300));
    QVERIFY(!drag.at(0).at(1).value<QPixmap>().isNull());
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, CenterOf(last));
}

void TestThumbnailPanel::drag_ctrlPressTookTheItemOut_movingSelectsNothingElse()
{
    // Ctrl and pressed on a selected item takes it out: moved then, nothing
    // is dragged, and no rubber band selects as it goes (review of M18.3).
    NavigateAndWait(work_);
    QSignalSpy drag(panel_.get(), &ThumbnailPanel::DragRequested);
    QWidget* viewport = List()->viewport();
    const int a = RowOf(QStringLiteral("001.jpg"));
    const int b = RowOf(QStringLiteral("002.jpg"));
    QTest::mouseClick(viewport, Qt::LeftButton, {}, CenterOf(a));
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::ControlModifier, CenterOf(b));
    QTest::mousePress(viewport, Qt::LeftButton, Qt::ControlModifier, CenterOf(b));
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("001.jpg")});
    QTest::mouseMove(viewport, CenterOf(b) + QPoint(QApplication::startDragDistance() + 2, 0));
    QTest::mouseMove(viewport, CenterOf(RowOf(QStringLiteral("第1卷"))));
    QTest::mouseMove(viewport, CenterOf(RowOf(QStringLiteral("第2卷.zip"))));
    QCOMPARE(drag.count(), 0);
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("001.jpg")});
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::ControlModifier,
                        CenterOf(RowOf(QStringLiteral("第2卷.zip"))));
}

void TestThumbnailPanel::dragOver_nothingToMoveNearTheEdge_doesNotScroll()
{
    // Items in an archive, or another file operation running: no folder here
    // takes them, so the view does not scroll for them (review of M18.3).
    NavigateAndWait(many_);
    QWidget* viewport = List()->viewport();
    const QPoint near_bottom =
        viewport->mapToGlobal(QPoint(viewport->width() / 2, viewport->height() - 2));
    const auto in_archive =
        ItemsData({VfsPath{many_ + QStringLiteral("/a.zip"), QStringLiteral("001.jpg")}});
    panel_->DragOver(*in_archive, near_bottom);
    QVERIFY(!panel_->IsDragScrolling());
    const auto data = ItemsData({VfsPath{many_ + QStringLiteral("/001.jpg"), QString()}});
    panel_->SetMoveEnabled(false);
    panel_->DragOver(*data, near_bottom);
    QVERIFY(!panel_->IsDragScrolling());
    panel_->SetMoveEnabled(true);
    panel_->DragOver(*data, near_bottom);
    QVERIFY(panel_->IsDragScrolling());
    panel_->DragLeft();
    QVERIFY(!panel_->IsDragScrolling());
}

void TestThumbnailPanel::drag_endedElsewhere_theMouseIsTheListsAgain()
{
    // The drag ended where the release did not reach the list (Alt+Tab):
    // the list's moves without the button are its own again, not taken
    // until the next press (review of M18.3).
    NavigateAndWait(work_);
    List()->setMouseTracking(true);
    QWidget* viewport = List()->viewport();
    viewport->setMouseTracking(true);
    QSignalSpy drag(panel_.get(), &ThumbnailPanel::DragRequested);
    QSignalSpy entered(List(), &QAbstractItemView::entered);
    const int a = RowOf(QStringLiteral("001.jpg"));
    const int b = RowOf(QStringLiteral("002.jpg"));
    QTest::mousePress(viewport, Qt::LeftButton, {}, CenterOf(a));
    QTest::mouseMove(viewport, CenterOf(a) + QPoint(QApplication::startDragDistance() + 2, 0));
    QCOMPARE(drag.count(), 1);
    // No release here; the mouse moves on without the button.
    QMouseEvent move(QEvent::MouseMove, QPointF(CenterOf(b)),
                     QPointF(viewport->mapToGlobal(CenterOf(b))), Qt::NoButton, Qt::NoButton,
                     Qt::NoModifier);
    QApplication::sendEvent(viewport, &move);
    QVERIFY(!entered.isEmpty());
    QCOMPARE(entered.constLast().at(0).toModelIndex().row(), b);
    QTest::mouseRelease(viewport, Qt::LeftButton, {}, CenterOf(b));  // QTest's state
}

void TestThumbnailPanel::dragOver_theDraggedItemsThemselves_nothingThere()
{
    // M18.3-02: over one of the items dragged, whatever it is, nothing goes
    // there and nothing refuses them (the arrow, not the forbidden cursor);
    // over the others as before.
    NavigateAndWait(work_);
    const auto data = ItemsData({VfsPath{work_ + QStringLiteral("/001.jpg"), QString()},
                                 VfsPath{work_ + QStringLiteral("/第2卷.zip"), QString()}});
    QCOMPARE(panel_->DragOver(*data, GlobalOf(RowOf(QStringLiteral("001.jpg")))), DropAnswer::None);
    QCOMPARE(panel_->DragOver(*data, GlobalOf(RowOf(QStringLiteral("第2卷.zip")))),
             DropAnswer::None);
    QCOMPARE(panel_->DragOver(*data, GlobalOf(RowOf(QStringLiteral("002.jpg")))),
             DropAnswer::Refuse);
    QCOMPARE(panel_->DragOver(*data, GlobalOf(RowOf(QStringLiteral("第1卷")))), DropAnswer::Take);
    panel_->DragLeft();
}

void TestThumbnailPanel::thumbnails_heldOff_areAskedForAgainUntilMade()
{
    // A file operation holds what a cover is in (docs/milestones/
    // M25-fixes-and-release.md, code review): nothing is kept, and it is
    // asked for again a moment later, until the operation is done.
    const QString volume = work_ + QStringLiteral("/第1卷");
    backend_->SetError(volume, VfsError::Kind::Busy);
    UseThumbnails();
    QSignalSpy held(service_.get(), &ThumbnailService::ThumbnailHeldOff);
    NavigateAndWait(work_);
    QVERIFY(held.wait());
    QCOMPARE(StateOf(0), int(ThumbnailModel::ThumbnailState::Loading));  // 第1卷
    QVERIFY(held.wait());                                                // again, while it is held
    backend_->ClearError(volume);
    QTRY_VERIFY(StateOf(0) != int(ThumbnailModel::ThumbnailState::Loading));
}

void TestThumbnailPanel::grouped_headerMenu_groupsOrderedAgainWhileOpen_actsOnItsFolder()
{
    // The groups ordered again while its menu is open (more found, their
    // order turned): it acts on its group's folder, not on the group now in
    // its place (docs/milestones/M31-bug-fixes.md).
    AddSeries();
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    const VfsPath folder = panel_->GetGroupFolder(1);
    const std::unique_ptr<QMenu> menu(panel_->CreateGroupMenu(1, panel_.get()));
    panel_->SetSearchGrouping(SearchGrouping{true, true});
    QVERIFY(!IsSameLocation(panel_->GetGroupFolder(1), folder));
    QAction* select = nullptr;
    for (QAction* action : menu->actions()) {
        if (action->objectName() == QLatin1String("actionSelectGroup")) {
            select = action;
        }
    }
    QVERIFY(select != nullptr);
    select->trigger();
    QCOMPARE(Names(panel_->GetSelectedNodes()), (QStringList{"extra", "extra 01.jpg"}));
}

void TestThumbnailPanel::grouped_headerPressedAndMoved_selectionKept()
{
    // Pressed on a header, the mouse moved a little before it is let go:
    // the header's, no rubber band over the items (docs/milestones/
    // M31-bug-fixes.md).
    AddSeries();
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    const QModelIndex first = List()->model()->index(0, 0);
    const QPoint item = List()->visualRect(first).center();
    QTest::mouseClick(List()->viewport(), Qt::LeftButton, {}, item);
    const QStringList selected = Names(panel_->GetSelectedNodes());
    QCOMPARE(selected.size(), 1);
    // Over another item: a rubber band from where the list was last pressed
    // would select what is between.
    const QPoint other = List()->visualRect(List()->model()->index(2, 0)).center();
    QVERIFY(List()->viewport()->rect().contains(other));
    const QPoint header = panel_->GetGroupHeaderRect(1).center();
    QTest::mousePress(List()->viewport(), Qt::LeftButton, {}, header);
    QMouseEvent move(QEvent::MouseMove, QPointF(other),
                     List()->viewport()->mapToGlobal(QPointF(other)), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier);
    QApplication::sendEvent(List()->viewport(), &move);
    QTest::mouseRelease(List()->viewport(), Qt::LeftButton, {}, other);
    QCOMPARE(Names(panel_->GetSelectedNodes()), selected);
}

void TestThumbnailPanel::subfolderSearch_changedWhileANameIsEdited_editorKeptShownAfter()
{
    // Found while a name is edited (docs/milestones/M31-bug-fixes.md): the
    // editor stays open; what was found is shown once it closes.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    QVERIFY(QTest::qWaitForWindowActive(panel_.get()));
    SearchSubfolders(QStringLiteral("extra"));
    const int count = Model()->rowCount();
    List()->selectionModel()->setCurrentIndex(Model()->index(1),
                                              QItemSelectionModel::ClearAndSelect);
    QVERIFY(panel_->EditSelectedName());
    QLineEdit* editor = NameEditor();
    QVERIFY(editor != nullptr);
    backend_->AddFolder(series_ + QStringLiteral("/Vol 2"), {{QStringLiteral("extra 03.jpg")},
                                                             {QStringLiteral("extra 04.jpg")},
                                                             {QStringLiteral("001.jpg")}});
    QSignalSpy changed(search_.get(), &SubfolderSearch::Changed);
    search_->Relist({series_ + QStringLiteral("/Vol 2")});
    QVERIFY(changed.wait());
    QCOMPARE(NameEditor(), editor);
    QCOMPARE(Model()->rowCount(), count);
    QTest::keyClick(editor, Qt::Key_Escape);
    QTRY_VERIFY(NameEditor() == nullptr);
    QTRY_COMPARE(Model()->rowCount(), count + 1);
}

void TestThumbnailPanel::subfolderSearch_changedBetweenTheClicksOfADoubleClick_opened()
{
    // Found between the two clicks of a double click (docs/milestones/
    // M31-bug-fixes.md): the item is opened, and what was found shown after.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    const int count = Model()->rowCount();
    const QPoint item = List()->visualRect(Model()->index(1)).center();
    QSignalSpy activated(panel_.get(), &ThumbnailPanel::ItemActivated);
    QTest::mouseClick(List()->viewport(), Qt::LeftButton, {}, item);
    backend_->AddFolder(series_ + QStringLiteral("/Vol 2"), {{QStringLiteral("extra 03.jpg")},
                                                             {QStringLiteral("extra 04.jpg")},
                                                             {QStringLiteral("001.jpg")}});
    QSignalSpy changed(search_.get(), &SubfolderSearch::Changed);
    search_->Relist({series_ + QStringLiteral("/Vol 2")});
    QVERIFY(changed.wait());
    QTest::mouseDClick(List()->viewport(), Qt::LeftButton, {}, item);
    QTest::mouseRelease(List()->viewport(), Qt::LeftButton, {}, item);
    QCOMPARE(activated.count(), 1);
    QTRY_COMPARE(Model()->rowCount(), count + 1);
}

void TestThumbnailPanel::subfolderSearch_releaseTakenBeforeTheList_shownAfter()
{
    // A drag of the thumbnails is the bookmark bar's: its filter on the
    // application takes the release, which the list never sees; what was
    // found waited for it for good (code review). The button let go, shown.
    class ReleaseTaker : public QObject {
    protected:
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            return watched->isWidgetType() && event->type() == QEvent::MouseButtonRelease;
        }
    };
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    const int count = Model()->rowCount();
    const QPoint item = List()->visualRect(Model()->index(1)).center();
    QTest::mousePress(List()->viewport(), Qt::LeftButton, {}, item);
    {
        ReleaseTaker taker;
        qApp->installEventFilter(&taker);
        QTest::mouseRelease(List()->viewport(), Qt::LeftButton, {}, item);
        qApp->removeEventFilter(&taker);
    }
    backend_->AddFolder(series_ + QStringLiteral("/Vol 2"), {{QStringLiteral("extra 03.jpg")},
                                                             {QStringLiteral("extra 04.jpg")},
                                                             {QStringLiteral("001.jpg")}});
    QSignalSpy changed(search_.get(), &SubfolderSearch::Changed);
    search_->Relist({series_ + QStringLiteral("/Vol 2")});
    QVERIFY(changed.wait());
    QTRY_COMPARE(Model()->rowCount(), count + 1);
}

void TestThumbnailPanel::subfolderSearch_relistedSame_notShownAgain()
{
    // Nothing shown changed (a folder listed again as it was): the list is
    // not set again, so nothing in it is lost (docs/milestones/
    // M31-bug-fixes.md).
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    QSignalSpy reset(Model(), &QAbstractItemModel::modelReset);
    backend_->AddFolder(series_ + QStringLiteral("/Vol 2"),
                        {{QStringLiteral("extra 03.jpg")},
                         {QStringLiteral("001.jpg")},
                         {QStringLiteral("notes.txt"), NodeKind::Other}});
    QSignalSpy changed(search_.get(), &SubfolderSearch::Changed);
    search_->Relist({series_ + QStringLiteral("/Vol 2")});
    QVERIFY(changed.wait());
    QCOMPARE(reset.count(), 0);
}

void TestThumbnailPanel::subfolderSearch_manyResultsShownAfterThePause_filterChangedTold()
{
    // Shown once typing pauses: told then too, as the status bar counts
    // them (docs/milestones/M31-bug-fixes.md).
    QList<FakeBackend::Entry> pages;
    for (int i = 0; i <= 10'000; ++i) {
        pages.append({QStringLiteral("p%1.jpg").arg(i)});
    }
    backend_->AddFolder(QStringLiteral("D:/c/huge"), {{QStringLiteral("all"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/huge/all"), pages);
    UseSubfolderSearch();
    NavigateAndWait(QStringLiteral("D:/c/huge"));
    SearchSubfolders(QStringLiteral("p1"));
    QSignalSpy filter(panel_.get(), &ThumbnailPanel::FilterChanged);
    panel_->SetFilterText(QStringLiteral("p"));
    QCOMPARE(filter.count(), 1);  // typed
    QTRY_COMPARE(Model()->rowCount(), 10'001);
    QCOMPARE(filter.count(), 2);  // shown
}

void TestThumbnailPanel::searchAccepted_manyResultsWaitingToBeShown_shownTheFirstSelected()
{
    // Enter right after typing, more than 10,000 results waiting for the
    // pause (docs/milestones/M31-bug-fixes.md): they are shown first, and
    // the first of them selected.
    QList<FakeBackend::Entry> pages;
    for (int i = 0; i <= 10'000; ++i) {
        pages.append({QStringLiteral("p%1.jpg").arg(i)});
    }
    backend_->AddFolder(QStringLiteral("D:/c/huge"), {{QStringLiteral("all"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/huge/all"), pages);
    UseSubfolderSearch();
    NavigateAndWait(QStringLiteral("D:/c/huge"));
    SearchSubfolders(QStringLiteral("p1"));
    panel_->SetFilterText(QStringLiteral("p"));
    QVERIFY(Model()->rowCount() < 10'001);  // not yet
    QTest::keyClick(SearchField(), Qt::Key_Return);
    QCOMPARE(Model()->rowCount(), 10'001);
    const QStringList selected = Names(panel_->GetSelectedNodes());
    QCOMPARE(selected, QStringList{Model()->GetNode(0)->name});
}

void TestThumbnailPanel::keyPress_copyNotTakenByAnAction_clipboardKept()
{
    // Ctrl+C reaching the list (the copy action off: in an archive, nothing
    // selected): nothing done, not the item's name put on the clipboard in
    // place of the files cut or copied (docs/milestones/M31-bug-fixes.md).
    NavigateAndWait(work_);
    QGuiApplication::clipboard()->setText(QStringLiteral("kept"));
    List()->setCurrentIndex(Model()->index(2));
    QTest::keyClick(List(), Qt::Key_C, Qt::ControlModifier);
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("kept"));
}

void TestThumbnailPanel::dragOver_resultsOfTwoFoldersOntoTheFolderOfOne_takesThem()
{
    // Results of a search of the subfolders, from two folders, onto the
    // folder of one of them (docs/milestones/M31-bug-fixes.md): taken; only
    // all of them there already is nothing to move.
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    const int folder = RowOf(QStringLiteral("extra"));
    const VfsPath inside{series_ + QStringLiteral("/Vol 1/extra/extra 02.jpg"), QString()};
    const auto both =
        ItemsData({inside, VfsPath{series_ + QStringLiteral("/Vol 2/extra 03.jpg"), QString()}});
    QCOMPARE(panel_->DragOver(*both, GlobalOf(folder)), DropAnswer::Take);
    const auto there = ItemsData({inside});
    QVERIFY(panel_->DragOver(*there, GlobalOf(folder)) != DropAnswer::Take);
    panel_->DragLeft();
}

void TestThumbnailPanel::subfolderSearch_topResultGone_theNextKeptWhereItWas()
{
    // The result at the top of the view deleted (listed again without it):
    // the view stays, the next one where it was; not back at the top (docs/
    // milestones/M31-bug-fixes.md).
    QList<FakeBackend::Entry> pages;
    for (int i = 1; i <= 120; ++i) {
        pages.append({QStringLiteral("x%1.jpg").arg(i, 3, 10, QLatin1Char('0'))});
    }
    backend_->AddFolder(QStringLiteral("D:/c/one"), {{QStringLiteral("A"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/one/A"), pages);
    UseSubfolderSearch();
    NavigateAndWait(QStringLiteral("D:/c/one"));
    SearchSubfolders(QStringLiteral("x"));
    QScrollBar* bar = List()->verticalScrollBar();
    QVERIFY(bar->maximum() > 0);
    bar->setValue(bar->maximum() / 2);
    const QList<int> rows = VisibleRows();
    QVERIFY(rows.size() > 1);
    const QString top = Model()->GetNode(rows.first())->name;
    // The first one of the next line of the view, its place.
    int next = rows.first();
    const int top_y = List()->visualRect(Model()->index(rows.first())).top();
    while (List()->visualRect(Model()->index(next)).top() == top_y) {
        ++next;
    }
    const QString below = Model()->GetNode(next)->name;
    const int below_y = List()->visualRect(Model()->index(next)).top();
    // The whole first line of the view gone.
    pages.removeIf([&](const FakeBackend::Entry& entry) {
        const int row = RowOf(entry.name);
        return row >= rows.first() && row < next;
    });
    backend_->AddFolder(QStringLiteral("D:/c/one/A"), pages);
    QSignalSpy changed(search_.get(), &SubfolderSearch::Changed);
    search_->Relist({QStringLiteral("D:/c/one/A")});
    QVERIFY(changed.wait());
    QTRY_VERIFY(RowOf(top) < 0);
    QVERIFY(bar->value() > 0);
    QCOMPARE(List()->visualRect(Model()->index(RowOf(below))).top(), below_y);
}

void TestThumbnailPanel::grouped_allFolded_noCurrentItemToOpen()
{
    // Every group folded: no item seen, none the current one; Enter, 2 and 3
    // open nothing (docs/milestones/M31-bug-fixes.md).
    AddSeries();
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    panel_->CollapseAllGroups();
    QVERIFY(panel_->GetCurrentNode() == nullptr);
    QSignalSpy activated(panel_.get(), &ThumbnailPanel::ItemActivated);
    panel_->ActivateCurrent();
    QCOMPARE(activated.count(), 0);
}

void TestThumbnailPanel::subfolderSearch_allSelectedShownAgain_oneRange()
{
    // All selected, shown again (more found): one range, not one for each
    // item, which was slow for many (docs/milestones/M31-bug-fixes.md).
    AddSeries();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra"));
    List()->selectAll();
    backend_->AddFolder(series_ + QStringLiteral("/Vol 2"), {{QStringLiteral("extra 03.jpg")},
                                                             {QStringLiteral("extra 04.jpg")},
                                                             {QStringLiteral("001.jpg")}});
    QSignalSpy changed(search_.get(), &SubfolderSearch::Changed);
    search_->Relist({series_ + QStringLiteral("/Vol 2")});
    QVERIFY(changed.wait());
    QTRY_COMPARE(Model()->rowCount(), 6);
    const QItemSelection selection = List()->selectionModel()->selection();
    int selected = 0;
    for (const QItemSelectionRange& range : selection) {
        selected += range.height();
    }
    QCOMPARE(selected, 5);  // the new one not selected
    QVERIFY2(selection.size() <= 2, qPrintable(QString::number(selection.size())));
}

void TestThumbnailPanel::refreshThumbnails_subfolderResults_theirsForgottenToo()
{
    // F5 on the results of a search of the subfolders: their thumbnails are
    // made again too, not only the location's (docs/milestones/
    // M31-bug-fixes.md).
    AddSeries();
    backend_->AddFile(series_ + QStringLiteral("/Vol 2/extra 03.jpg"),
                      ReadTestImage(QStringLiteral("jpeg/baseline.jpg")));
    UseThumbnails();
    UseSubfolderSearch();
    NavigateAndWait(series_);
    SearchSubfolders(QStringLiteral("extra 03"));
    QCOMPARE(Model()->rowCount(), 1);
    const VfsNode node = *Model()->GetNode(0);
    QTRY_VERIFY(service_->Find(node, panel_->GetThumbnailBox()) != nullptr);
    panel_->RefreshThumbnails();
    QVERIFY(service_->Find(node, panel_->GetThumbnailBox()) == nullptr);
}

void TestThumbnailPanel::openSearch_foldersLookedInto_keptAndLookedIntoAgain()
{
    // A search begun again (the bar opened again while browsing the
    // results, say): the folders looked into stay as found, to be looked
    // into again; not forgotten, which left the results browsed only their
    // archives meanwhile (docs/milestones/M31-bug-fixes.md).
    AddSeries();
    UseFolderImagesCheck();
    NavigateAndWait(series_);
    const VfsPath folder{series_ + QStringLiteral("/Vol 1"), QString()};
    QSignalSpy checked(images_check_.get(), &FolderImagesCheck::Checked);
    images_check_->Request({folder});
    QVERIFY(checked.wait());
    QVERIFY(images_check_->Get(folder).has_value());
    panel_->OpenSearch();
    QVERIFY(images_check_->Get(folder).has_value());
    QVERIFY(images_check_->IsStale(folder));
}

void TestThumbnailPanel::AddGroupsOfWidths(int columns)
{
    // A: two lines, the second of 2; B: narrower than a line (2); C: a line
    // and one.
    QList<FakeBackend::Entry> a;
    for (int i = 1; i <= columns + 2; ++i) {
        a.append({QStringLiteral("a%1.jpg").arg(i, 2, 10, QLatin1Char('0'))});
    }
    QList<FakeBackend::Entry> c;
    for (int i = 1; i <= columns + 1; ++i) {
        c.append({QStringLiteral("c%1.jpg").arg(i, 2, 10, QLatin1Char('0'))});
    }
    backend_->AddFolder(QStringLiteral("D:/c/g"), {{QStringLiteral("A"), NodeKind::Folder},
                                                   {QStringLiteral("B"), NodeKind::Folder},
                                                   {QStringLiteral("C"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/g/A"), a);
    backend_->AddFolder(QStringLiteral("D:/c/g/B"),
                        {{QStringLiteral("b01.jpg")}, {QStringLiteral("b02.jpg")}});
    backend_->AddFolder(QStringLiteral("D:/c/g/C"), c);
}

int TestThumbnailPanel::MeasureColumns()
{
    panel_->SetThumbnailSize(96);  // a few in a line
    QList<FakeBackend::Entry> wide;
    for (int i = 1; i <= 40; ++i) {
        wide.append({QStringLiteral("w%1.jpg").arg(i, 2, 10, QLatin1Char('0'))});
    }
    // The folder's name not searched for: the first group is its items.
    backend_->AddFolder(QStringLiteral("D:/c/w"), {{QStringLiteral("Many"), NodeKind::Folder}});
    backend_->AddFolder(QStringLiteral("D:/c/w/Many"), wide);
    NavigateAndWait(QStringLiteral("D:/c/w"));
    SearchSubfolders(QStringLiteral("w"));
    const int columns = ColumnsOfTheGroups();
    panel_->CloseSearch();
    return columns;
}

int TestThumbnailPanel::ColumnsOfTheGroups() const
{
    // The items of the first group in its first line.
    const int top = List()->visualRect(Model()->index(0)).top();
    int columns = 0;
    while (columns < Model()->rowCount() &&
           List()->visualRect(Model()->index(columns)).top() == top) {
        ++columns;
    }
    return columns;
}

void TestThumbnailPanel::grouped_arrowDown_withinAGroupAndIntoANarrowerOne()
{
    // docs/milestones/M31-bug-fixes.md: down a line in the group, the column
    // kept, the line's last item where it is shorter; out of it, the next
    // group's first line, a group narrower than the column too (as File
    // Explorer's).
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    const int columns = MeasureColumns();
    QVERIFY2(columns >= 3, qPrintable(QString::number(columns)));
    AddGroupsOfWidths(columns);
    NavigateAndWait(QStringLiteral("D:/c/g"));
    SearchSubfolders(QStringLiteral("jpg"));
    ActivatePanel();
    const auto at = [this](const QString& name) {
        return Model()->index(RowOf(name));
    };
    const auto name = [](int i) {
        return QStringLiteral("a%1.jpg").arg(i, 2, 10, QLatin1Char('0'));
    };
    List()->setCurrentIndex(at(name(columns)));  // A's first line, its last column
    QTest::keyClick(List(), Qt::Key_Down);
    QCOMPARE(panel_->GetCurrentNode()->name, name(columns + 2));  // the second line's last
    QTest::keyClick(List(), Qt::Key_Down);
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("b02.jpg"));  // B's last
    QTest::keyClick(List(), Qt::Key_Down);
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("c02.jpg"));  // the column kept
}

void TestThumbnailPanel::grouped_arrowUp_intoANarrowerGroupItsLastLine()
{
    // Up out of a group: the previous group's last line, the column kept,
    // its last item where it is shorter (docs/milestones/M31-bug-fixes.md).
    UseSubfolderSearch();
    panel_->SetSearchGrouping(SearchGrouping{});
    const int columns = MeasureColumns();
    QVERIFY2(columns >= 3, qPrintable(QString::number(columns)));
    AddGroupsOfWidths(columns);
    NavigateAndWait(QStringLiteral("D:/c/g"));
    SearchSubfolders(QStringLiteral("jpg"));
    ActivatePanel();
    const auto name = [](QChar group, int i) {
        return QStringLiteral("%1%2.jpg").arg(group).arg(i, 2, 10, QLatin1Char('0'));
    };
    List()->setCurrentIndex(Model()->index(RowOf(name(u'c', columns))));  // C's last column
    QTest::keyClick(List(), Qt::Key_Up);
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("b02.jpg"));
    QTest::keyClick(List(), Qt::Key_Up);
    QCOMPARE(panel_->GetCurrentNode()->name, name(u'a', columns + 2));  // A's last line: 2 items
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestThumbnailPanel)
#include "test_ThumbnailPanel.moc"
